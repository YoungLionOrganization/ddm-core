// SPDX-License-Identifier: LGPL-3.0-only
// Linux linker wrappers affect only this test executable.
#include "ddm/storage.hpp"
#include "ddm/mapped_edit.hpp"
#include "ddm/semantic_delta.hpp"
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
enum class Fault { none, mapping, collision, cancel, short_write, full, flush, interrupt, replace, directory,
                   write_interrupt, partial_full, close_error, link_error, cleanup, after_link, stream_full,
                   deny_create, deny_rename, partial_interrupt };
Fault fault = Fault::none;
int staged = -1;
bool injected = false;
unsigned progress = 0;
std::filesystem::path replacement;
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
int __real_close(int);
int __real_link(const char*, const char*);
int __real_unlink(const char*);

int __wrap_close(int fd) {
    const int result = __real_close(fd);
    if (fd == staged && fault == Fault::close_error && !injected) {
        injected = true;
        errno = EIO;
        return -1;
    }
    return result;
}

int __wrap_link(const char* from, const char* to) {
    if (fault == Fault::link_error) {
        injected = true;
        errno = EIO;
        return -1;
    }
    if (fault == Fault::after_link && __real_link(from, to) == 0) {
        replacement = from;
        injected = __real_unlink(from) == 0 && symlink("foreign", from) == 0;
        return 0;
    }
    return __real_link(from, to);
}

int __wrap_unlink(const char* path) {
    if (fault == Fault::cleanup && !injected) {
        injected = true;
        errno = EIO;
        return -1;
    }
    return __real_unlink(path);
}

int __real_mkostemp(char*, int);
int __real_fsync(int);
int __real_rename(const char*, const char*);
ssize_t __real_write(int, const void*, size_t);

int __wrap_mkostemp(char* path, int flags) {
    if (fault == Fault::collision || fault == Fault::deny_create) {
        injected = true;
        errno = fault == Fault::collision ? EEXIST : EACCES;
        return -1;
    }
    staged = __real_mkostemp(path, flags);
    if (staged >= 0) {
        struct stat info{};
        check(fstat(staged, &info) == 0 && (info.st_mode & 077) == 0 &&
              (fcntl(staged, F_GETFD) & FD_CLOEXEC), "stage must be private and close-on-exec");
    }
    if (fault == Fault::cancel && staged >= 0) {
        injected = true;
        token.cancel();
    }
    return staged;
}

ssize_t __wrap_write(int fd, const void* bytes, size_t count) {
    if (fd == staged && fault == Fault::write_interrupt && !injected) {
        injected = true;
        errno = EINTR;
        return -1;
    }
    if (fd == staged && (fault == Fault::partial_full || (fault == Fault::partial_interrupt && !injected))) {
        if (progress == 0) {
            const auto n = __real_write(fd, bytes, 1);
            if (n == 1) ++progress;
            return n;
        }
        injected = true;
        errno = fault == Fault::partial_full ? ENOSPC : EINTR;
        return -1;
    }
    if (fd == staged && fault == Fault::stream_full && ++progress == 2) {
        injected = true;
        errno = ENOSPC;
        return -1;
    }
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
    if (fault == Fault::replace || fault == Fault::deny_rename) {
        injected = true;
        errno = fault == Fault::replace ? EIO : EACCES;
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
    // Change the staging name after the successful link but before cleanup.
    // The snapshot is committed. The substituted name belongs to someone else.
    {
        const auto fresh = directory / "linked";
        fault = Fault::after_link;
        injected = false;
        const auto result = publish_snapshot(fresh, after);
        fault = Fault::none;
        check(injected && !result && fs::is_symlink(replacement) &&
              fs::read_symlink(replacement) == "foreign", "preserve replacement at cleanup");
        fs::remove(replacement);
        check(fs::is_regular_file(fresh) && fs::file_size(fresh) == after.size(), "linked snapshot remains");
        fs::remove(fresh);
        verify(before);
    }
    // Standard 1.0 base from fixtures/snapshot-delta.md. Fail only after
    // both additions have produced a private result.
    {
        constexpr unsigned char raw[]{
            0x44, 0x44, 0x4d, 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 21, 0,
            1, 1, 3, 1, 'a', 1, 1, 1, 20};
        const auto literal = std::as_bytes(std::span{raw});
        const std::vector<std::byte> source(literal.begin(), literal.end());
        constexpr std::array one{std::byte{1}};
        const FieldTransactionStep add = FieldDelta{1, FieldDeltaKind::add, one};
        const std::array steps{add, add};
        const auto fresh = directory / "transaction.ddm";
        for (const auto point : {Fault::partial_full, Fault::link_error}) {
            const auto ctx = OperationContext::create();
            injected = false;
            staged = -1;
            progress = 0;
            fault = point;
            const auto result = publish_field_transaction(source, steps, fresh, {}, {.context = ctx});
            fault = Fault::none;
            check(injected && result && result->code == DocumentErrorCode::io_error &&
                  !fs::exists(fresh), "roll back ordered publication");
            if (point == Fault::partial_full) check(result->offset == 1, "one byte written before ENOSPC");
            const auto usage = ctx->usage();
            check(!usage.temp_storage_bytes && !usage.live_allocated_bytes && !usage.retained_bytes &&
                  std::ranges::equal(source, literal), "release transaction and preserve input");
            verify(before);
        }
    }
    // Each error is checked against the visibility boundary, not merely
    // against the returned code. Use a fresh context after cancellation.
    for (auto point : {Fault::partial_full, Fault::close_error, Fault::write_interrupt}) {
        fault = point;
        injected = false;
        progress = 0;
        const auto ctx = OperationContext::create();
        const auto result = publish_document(target, after, {.context = ctx});
        fault = Fault::none;
        check(injected && !ctx->usage().temp_storage_bytes && !ctx->usage().live_allocated_bytes &&
              fcntl(staged, F_GETFD) == -1 && errno == EBADF, "release stage on finalization failure");
        if (point == Fault::write_interrupt) {
            check(!result, "retry interrupted write");
            verify(after);
        } else {
            check(result && result->code == DocumentErrorCode::io_error &&
                  result->offset == (point == Fault::partial_full ? 1 : after.size()), "report write progress");
            verify(before);
        }
        check(!publish_document(target, before), "reopen after write fault");
    }
    for (auto point : {Fault::link_error, Fault::cleanup}) {
        const auto fresh = directory / "fresh";
        const auto ctx = OperationContext::create();
        fault = point;
        injected = false;
        const auto result = publish_durable_snapshot(fresh, after, {.context = ctx});
        fault = Fault::none;
        check(injected && !ctx->usage().temp_storage_bytes, "fresh commit fault fired");
        if (point == Fault::link_error) {
            check(result && result->code == DocumentErrorCode::io_error && !fs::exists(fresh),
                  "failed link leaves no target");
            check(!publish_snapshot(fresh, after), "retry fresh commit");
        } else {
            check(!result, "transient staging unlink cannot undo visible link");
        }
        std::ifstream input(fresh, std::ios::binary);
        const std::string data{std::istreambuf_iterator<char>(input), {}};
        check(std::ranges::equal(std::as_bytes(std::span{data}), after), "fresh snapshot complete");
        fs::remove(fresh);
        verify(before);
    }
    {
        auto invalid = after;
        invalid[0] ^= std::byte{1};
        const auto ctx = OperationContext::create();
        const auto result = publish_document(target, invalid, {.context = ctx});
        check(result && result->code == DocumentErrorCode::invalid_magic && result->offset == 0 &&
              ctx->usage().peak_temp_storage_bytes == invalid.size() && !ctx->usage().temp_storage_bytes,
              "reject invalid staged document");
        verify(before);
        const auto small = OperationContext::create({.max_temp_storage_bytes = after.size()-1});
        const auto denied = publish_document(target, after, {.context = small});
        check(denied && denied->code == DocumentErrorCode::resource_limit &&
              !small->usage().peak_temp_storage_bytes, "reject over-budget stage before creation");
        verify(before);
    }
    {
        const auto ctx = OperationContext::create();
        std::istringstream payload("ab");
        const std::array inputs{StreamedSection{3, 0xff, false, payload, 2}};
        progress = 0;
        injected = false;
        fault = Fault::stream_full;
        const auto result = publish_streamed_container(target, inputs, 1024, {.context = ctx});
        fault = Fault::none;
        check(injected && result && result->code == DocumentErrorCode::io_error && result->offset > 0 &&
              !ctx->usage().temp_storage_bytes && !ctx->usage().live_allocated_bytes,
              "disk full after container directory");
        verify(before);
    }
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
    // 5.2.8. Keep an old descriptor across rollback, retry and stale replay.
    const std::vector<std::byte> initial(32, std::byte{0x42});
    const std::array fields{StandardField{1, "data", ValueType::bytes, initial}};
    const auto baseline = std::get<std::vector<std::byte>>(encode_standard_fields_v1_1(fields));
    const std::vector<std::byte> updated(initial.size(), std::byte{0x77});
    const std::array changes{FieldMutation{1, updated}};
    auto expected_bytes = baseline;
    std::copy(updated.rbegin(), updated.rend(), expected_bytes.rbegin());
    for (const auto point : {Fault::deny_create, Fault::partial_full, Fault::partial_interrupt,
                             Fault::deny_rename}) {
        check(!publish_document(target, baseline), "publish field baseline");
        auto reader = std::get<FileSource>(FileSource::open(target));
        const auto retained = [&] {
            std::vector<std::byte> bytes(baseline.size());
            check(!reader.read_at(0, bytes) && bytes == baseline, "changed retained field reader");
        };
        const auto commit = [&](ReadLimits limits = {}) {
            return commit_standard_fields_if_unchanged(target, baseline, {{}, {}, changes},
                                                        WidthGrowthPolicy::reject, 1024, limits);
        };
        const auto operation = OperationContext::create();
        staged = -1;
        progress = 0;
        injected = false;
        fault = point;
        const auto result = commit({.context = operation});
        fault = Fault::none;
        check(injected, "conditional publication missed fault");
        const auto usage = operation->usage();
        check(usage.peak_temp_storage_bytes == baseline.size() && !usage.temp_storage_bytes &&
              !usage.live_allocated_bytes, "conditional operation leaked resources");
        check(staged < 0 || (fcntl(staged, F_GETFD) == -1 && errno == EBADF), "open stage descriptor");
        if (point == Fault::partial_interrupt) {
            check(progress == 1 && std::holds_alternative<WidthPlanOutcome>(result),
                  "resume interrupted conditional write");
        } else {
            const auto* error = std::get_if<DocumentError>(&result);
            check(error && error->code == DocumentErrorCode::io_error &&
                  error->offset == (point == Fault::partial_full ? 1U : 0U), "conditional fault offset");
            verify(baseline);
            retained();
            check(std::holds_alternative<WidthPlanOutcome>(commit()), "retry conditional transaction");
        }
        verify(expected_bytes);
        retained();
        check(std::get<DocumentError>(commit()).code == DocumentErrorCode::conflict,
              "stale replay after recovery");
        verify(expected_bytes);
    }
    fs::remove(target);
    fs::remove(directory);
}
