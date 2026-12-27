// SPDX-License-Identifier: LGPL-3.0-only
// Linux linker wrappers affect only this test executable.
#include "ddm/storage.hpp"
#include "ddm/mapped_edit.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <sys/mman.h>
#include <sys/stat.h>
#include <new>
#include <sstream>
#include <unistd.h>

namespace {
enum class Fault { none, mapping, collision, cancel, short_write, full, flush, interrupt, replace, directory };
Fault fault = Fault::none;
int staged = -1;
bool injected = false;
ddm::CancellationToken token;

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}
}  // namespace

extern "C" {
#ifndef DDM_DISABLE_MMAP
void* __real_mmap(void*, size_t, int, int, int, off_t);

void* __wrap_mmap(void* addr, size_t size, int prot, int flags, int fd, off_t offset) {
    if (fault == Fault::mapping && fd >= 0 && prot == PROT_READ) {
        injected = true;
        errno = ENOMEM;
        return MAP_FAILED;
    }
    return __real_mmap(addr, size, prot, flags, fd, offset);
}
#endif
int __real_mkostemp(char*, int);
int __real_fsync(int);
int __real_rename(const char*, const char*);
ssize_t __real_write(int, const void*, size_t);

int __wrap_mkostemp(char* path, int flags) {
    if (fault == Fault::collision) {
        injected = true;
        errno = EEXIST;
        return -1;
    }
    staged = __real_mkostemp(path, flags);
    if (fault == Fault::cancel && staged >= 0) {
        injected = true;
        token.cancel();
    }
    return staged;
}

ssize_t __wrap_write(int fd, const void* bytes, size_t count) {
    if (fd == staged && !injected && fault == Fault::short_write && count > 1) {
        injected = true;
        return __real_write(fd, bytes, 1);
    }
    if (fd == staged && fault == Fault::full) {
        injected = true;
        errno = ENOSPC;
        return -1;
    }
    return __real_write(fd, bytes, count);
}

int __wrap_fsync(int fd) {
    struct stat info{};
    if (!injected && fstat(fd, &info) == 0) {
        const bool directory = S_ISDIR(info.st_mode);
        if ((directory && fault == Fault::directory) ||
            (!directory && (fault == Fault::flush || fault == Fault::interrupt))) {
            injected = true;
            errno = fault == Fault::interrupt ? EINTR : EIO;
            return -1;
        }
    }
    return __real_fsync(fd);
}

int __wrap_rename(const char* from, const char* to) {
    if (fault == Fault::replace) {
        injected = true;
        errno = EIO;
        return -1;
    }
    return __real_rename(from, to);
}
}

int main(int argc, char** argv) {
    using namespace ddm;
    namespace fs = std::filesystem;
    check(argc == 2, "expected test directory");
    const fs::path directory = argv[1];
    fs::create_directories(directory);
    const auto target = directory / "current.ddm";
    const auto before = std::get<std::vector<std::byte>>(encode_standard_fields_v1_1({}));
    const std::array extra{FeatureEnvelope{610, false, {std::byte{42}}}};
    const auto after = std::get<std::vector<std::byte>>(encode_standard_fields_v1_1(
        {}, extra));
    const auto verify = [&](const auto& expected) {
        std::ifstream input(target, std::ios::binary);
        const std::string data{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        check(std::ranges::equal(std::as_bytes(std::span{data}), expected), "unexpected published bytes");
        check(std::distance(fs::directory_iterator(directory), fs::directory_iterator{}) == 1,
              "staged file leaked");
    };
    for (const auto point : {Fault::collision, Fault::full, Fault::flush, Fault::replace,
                             Fault::short_write, Fault::interrupt, Fault::directory, Fault::cancel}) {
        check(!publish_document(target, before), "publish original");
        fault = point;
        injected = false;
        staged = -1;
        const auto context = OperationContext::create({}, token);
        const auto error = publish_durable_document(target, after, {.context = context});
        fault = Fault::none;
        check(injected && context->usage().temp_storage_bytes == 0, "expected fault and released staging lease");
        if (staged >= 0) {
            check(fcntl(staged, F_GETFD) == -1 && errno == EBADF, "staged descriptor leaked");
        }
        if (point == Fault::short_write || point == Fault::interrupt) {
            check(!error, "retry short write or interrupted fsync");
            verify(after);
        } else if (point == Fault::directory) {
            check(error && error->code == DocumentErrorCode::durability_uncertain, "report visible replacement");
            verify(after);
        } else {
            const auto code = point == Fault::cancel ? DocumentErrorCode::cancelled : DocumentErrorCode::io_error;
            check(error && error->code == code, "expected pre-publication error");
            verify(before);
        }
    }
    for (const auto point : {Fault::full, Fault::flush, Fault::replace, Fault::directory}) {
        check(!publish_document(target, before), "restore base");
        auto edit = std::get<MappedEdit>(MappedEdit::open_conditional(target));
        check(!edit.resize(after.size()), "grow private bytes");
        std::ranges::copy(after, edit.bytes().begin());
        fault = point;
        staged = -1;
        injected = false;
        const auto error = edit.commit(target, EditPolicy::replace_if_unchanged, true);
        fault = Fault::none;
        const bool visible = point == Fault::directory;
        check(injected && error && error->code == (visible ? DocumentErrorCode::durability_uncertain
                                                          : DocumentErrorCode::io_error),
              "report failure at the transaction boundary");
        verify(visible ? after : before);
        check(edit.active() != visible, "retry only before visibility");
        if (!visible) {
            check(!edit.commit(target, EditPolicy::replace_if_unchanged, true), "retry failed commit");
            verify(after);
        }
    }
    check(!publish_document(target, before), "restore pre-fault bytes");
    // Swap the name while validation holds the original open. The foreign
    // file must neither become visible at target nor be removed by cleanup.
    {
        const auto other = directory / "other";
        fs::path displaced;
        ReadLimits limits;
        limits.context = OperationContext::create();
        limits.trace_read = [&](auto, auto) {
            if (!displaced.empty()) return;
            for (const auto& entry : fs::directory_iterator(directory)) {
                if (entry.path().filename().string().starts_with(".ddm-")) {
                    displaced = entry.path();
                    fs::rename(displaced, other);
                    fs::create_symlink(other.filename(), displaced);
                    break;
                }
            }
        };
        const auto result = publish_document(target, after, limits);
        check(!displaced.empty() && result && result->code == DocumentErrorCode::io_error &&
              fs::is_symlink(displaced) && !fs::is_symlink(target) &&
              limits.context->usage().temp_storage_bytes == 0, "do not publish or delete a substituted stage");
        fs::remove(displaced);
        fs::remove(other);
        verify(before);
    }
    // Fail after directory staging but before any payload is committed.
    struct NoMemory : std::streambuf {
        std::streamsize xsgetn(char*, std::streamsize) override { throw std::bad_alloc{}; }
    } failing;
    std::istream exhausted(&failing);
    exhausted.exceptions(std::ios::badbit);
    std::istringstream short_input("x");
    for (const auto& [source, expected] : {
             std::pair<std::istream*, DocumentErrorCode>{&short_input, DocumentErrorCode::truncated_input},
             std::pair<std::istream*, DocumentErrorCode>{&exhausted, DocumentErrorCode::resource_limit}}) {
        const auto context = OperationContext::create();
        const std::array sections{StreamedSection{3, 0xff, false, *source, 2}};
        const auto error = publish_streamed_container(target, sections, 1024, {.context = context});
        check(error && error->code == expected && context->usage().temp_storage_bytes == 0 &&
              context->usage().live_allocated_bytes == 0, "stream failure must release staging resources");
        verify(before);
    }
#ifndef DDM_DISABLE_MMAP
    fault = Fault::mapping;
    injected = false;
    const auto context = OperationContext::create();
    {
        const auto opened = DocumentReader::open_mapped(target, {.context = context});
        fault = Fault::none;
        const auto* reader = std::get_if<DocumentReader>(&opened);
        check(injected && reader && !reader->is_mapped() && !reader->validate_all(),
              "mapping allocation failure falls back to buffered validation");
    }
    check(context->usage().retained_bytes == 0, "mapping failure releases retained budget");
    verify(before);
#endif
    fs::remove(target);
    fs::remove(directory);
}
