// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/storage.hpp"
#include "ddm/blocks.hpp"
#include "ddm/binary.hpp"
#include "ddm/revisions.hpp"
#include "error_boundary.hpp"
#include "directory_lock.hpp"
#include "stream_io.hpp"
#include "scalar_stream.hpp"
#include "ddm/writer.hpp"
#include "revision_buffer.hpp"
#include "header.hpp"
#include "width_plan.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <random>
#else
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ddm {
namespace {

// DDM-04 (2026-12-27). Caller supplies a trusted, stable directory.
// Never let a native path API silently shorten the supplied output name.
bool valid_destination(const std::filesystem::path& target) {
    using Path = std::filesystem::path;
    if (target.filename().empty() || target.filename() == "." ||
        target.native().find(Path::value_type{}) != Path::string_type::npos) return false;
    for (const auto& part : target.relative_path()) {
        if (part == "..") return false;
#ifdef _WIN32
        const auto& name = part.native();
        if (name.find(L':') != std::wstring::npos ||
            (part != "." && !name.empty() && (name.back() == L'.' || name.back() == L' '))) return false;
#endif
    }
    return true;
}

DocumentError io_error(std::uint64_t offset = 0) {
    return {DocumentErrorCode::io_error, offset, std::nullopt};
}

#ifndef _WIN32
struct FileDescriptor {
    int fd = -1;
    int finish() { return close(std::exchange(fd, -1)); }
    ~FileDescriptor() { if (fd >= 0) close(fd); }
};

bool sync_file(int fd) {
    int status;
    do {
        status = fsync(fd);
    } while (status < 0 && errno == EINTR);
    return status == 0;
}
#else
struct StagedHandle {
    HANDLE handle = INVALID_HANDLE_VALUE;
    bool finish() { return CloseHandle(std::exchange(handle, INVALID_HANDLE_VALUE)) != 0; }
    ~StagedHandle() { if (handle != INVALID_HANDLE_VALUE) finish(); }
};
#endif

// All output goes through the exclusive creation handle. A second reference
// pins the file identity across close, validation, publication and cleanup.
// As with rename itself, callers must control the containing directory.
struct TemporaryFile final : std::streambuf {
    OperationContext::TempStorageLease temp_lease;
#ifdef _WIN32
    std::filesystem::path path;
    StagedHandle file, pin;
#else
    // Move the native pattern without allocating after successful creation.
    std::string path;
    FileDescriptor file, pin;
#endif
    TemporaryFile() = default;
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    bool create(const std::filesystem::path& directory) {
#ifdef _WIN32
        std::random_device random;
        for (int i = 0; i < 64; ++i) {
            auto candidate = directory / (L".ddm-" + std::to_wstring(random()) + L".tmp");
            file.handle = CreateFileW(candidate.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file.handle != INVALID_HANDLE_VALUE) {
                path = std::move(candidate);
                pin.handle = ReOpenFile(file.handle, FILE_READ_ATTRIBUTES,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0);
                return pin.handle != INVALID_HANDLE_VALUE;
            }
            const auto error = GetLastError();
            if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) break;
        }
        return false;
#else
        auto pattern = (directory / ".ddm-XXXXXX").native();
#ifdef __linux__
        file.fd = mkostemp(pattern.data(), O_CLOEXEC);
#else
        file.fd = mkstemp(pattern.data());
#endif
        if (file.fd < 0) return false;
        path = std::move(pattern);
#ifndef __linux__
        if (fcntl(file.fd, F_SETFD, FD_CLOEXEC) == -1) return false;
#endif
        pin.fd = fcntl(file.fd, F_DUPFD_CLOEXEC, 0);
        return pin.fd >= 0;
#endif
    }

    bool owns_name() const noexcept {
        if (path.empty()) return false;
#ifdef _WIN32
        const auto original = pin.handle != INVALID_HANDLE_VALUE ? pin.handle : file.handle;
        BY_HANDLE_FILE_INFORMATION a{}, b{};
        StagedHandle named{CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
        return GetFileInformationByHandle(original, &a) && GetFileInformationByHandle(named.handle, &b) &&
               !(b.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
               a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
               a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
#else
        struct stat a{}, b{};
        return fstat(pin.fd >= 0 ? pin.fd : file.fd, &a) == 0 && lstat(path.c_str(), &b) == 0 &&
               S_ISREG(b.st_mode) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
#endif
    }

    std::size_t write_some(const char* bytes, std::size_t size) {
        const auto count = std::min<std::size_t>(size, 1024 * 1024);
#ifdef _WIN32
        DWORD written = 0;
        return WriteFile(file.handle, bytes, static_cast<DWORD>(count), &written, nullptr) ? written : 0;
#else
        ssize_t written;
        do {
            written = ::write(file.fd, bytes, count);
        } while (written < 0 && errno == EINTR);
        return written > 0 ? static_cast<std::size_t>(written) : 0;
#endif
    }

    std::streamsize xsputn(const char* bytes, std::streamsize count) override {
        std::streamsize done = 0;
        while (done < count) {
            const auto n = write_some(bytes + done, static_cast<std::size_t>(count - done));
            if (!n) break;
            done += static_cast<std::streamsize>(n);
        }
        return done;
    }

    bool finish() {
#ifdef _WIN32
        const bool flushed = FlushFileBuffers(file.handle) != 0;
        const bool closed = file.finish();
#else
        const bool flushed = sync_file(file.fd);
        const bool closed = file.finish() == 0;
#endif
        return flushed && closed && owns_name();
    }

    void clear_committed() noexcept {
        path.clear();
        temp_lease.release();
    }

    ~TemporaryFile() override {
        if (!owns_name()) return;
#ifdef _WIN32
        if (file.handle != INVALID_HANDLE_VALUE) file.finish();
        DeleteFileW(path.c_str());
#else
        ::unlink(path.c_str());
#endif
    }
};

std::optional<DocumentError> write_temp(const std::filesystem::path& directory,
                                       std::span<const std::byte> bytes, TemporaryFile& temp,
                                       const std::shared_ptr<OperationContext>& context = {}) {
    detail::context_checkpoint(context);
    if (context) {
        auto [status, lease] = OperationContext::TempStorageLease::acquire(context, bytes.size());
        detail::require_status(status);
        temp.temp_lease = std::move(lease);
    }
    if (!temp.create(directory)) return io_error();
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        detail::context_checkpoint(context, offset);
        const auto n = temp.write_some(reinterpret_cast<const char*>(bytes.data() + offset), bytes.size() - offset);
        if (!n) return io_error(offset);
        offset += n;
    }
    return std::nullopt;
}

std::optional<DocumentError> move_staged(TemporaryFile& temp, const std::filesystem::path& target,
                                         bool replace, std::uint64_t output_bytes,
                                         const std::shared_ptr<OperationContext>& context) {
    // Complete fallible budget checks before the atomic filesystem change.
    // Like other cumulative charges, a reservation survives a failed move.
    if (context) {
        detail::require_status(context->charge_output(output_bytes));
    }
    detail::context_checkpoint(context);
    if (!temp.owns_name()) return io_error();
#ifdef _WIN32
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExW(temp.path.c_str(), target.c_str(), flags)) {
        const auto failure = GetLastError();
        if (!replace && (failure == ERROR_FILE_EXISTS || failure == ERROR_ALREADY_EXISTS)) {
            return DocumentError{DocumentErrorCode::destination_exists, 0, std::nullopt};
        }
        return io_error();
    }
    temp.clear_committed();
    return std::nullopt;
#else
    if (!replace) {
        if (::link(temp.path.c_str(), target.c_str()) != 0) {
            if (errno == EEXIST) {
                return DocumentError{DocumentErrorCode::destination_exists, 0, std::nullopt};
            }
            return io_error();
        }
        // Remove the staging name before syncing a durable directory.
        // If unlink fails the scope guard will make a second cleanup attempt.
        if (temp.owns_name() && ::unlink(temp.path.c_str()) == 0) {
            temp.clear_committed();
        }
    } else {
        if (std::rename(temp.path.c_str(), target.c_str()) != 0) {
            return io_error();
        }
        temp.clear_committed();
    }
    return std::nullopt;
#endif
}

enum class PayloadKind { document, content_block };

std::optional<DocumentError> publish_impl(const std::filesystem::path& target,
                                          std::span<const std::byte> bytes,
                                          ReadLimits limits, bool replace, bool durable = false,
                                          PayloadKind payload = PayloadKind::document) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.context);
        if (!valid_destination(target)) {
            return io_error();
        }
        const auto directory = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
#ifdef _WIN32
        if (durable) {
            return DocumentError{DocumentErrorCode::unsupported_feature, 0, std::nullopt};
        }
#else
        const FileDescriptor directory_handle{
            durable ? ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1,
        };
        if (durable && directory_handle.fd < 0) {
            return io_error();
        }
#endif
        TemporaryFile temp;
        if (const auto error = write_temp(directory, bytes, temp, limits.context)) {
            return error;
        }
        if (!temp.finish()) return io_error(bytes.size());
        if (payload == PayloadKind::document) {
            const auto opened = DocumentReader::open_file(temp.path, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) {
                return *error;
            }
            if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
                return error;
            }
        }
        if (const auto error = move_staged(temp, target, replace, bytes.size(), limits.context)) {
            return error;
        }
#ifndef _WIN32
        if (durable && !sync_file(directory_handle.fd)) {
            return DocumentError{DocumentErrorCode::durability_uncertain, 0, std::nullopt};
        }
#endif
        return std::nullopt;
    });
}

}  // namespace

std::optional<DocumentError> publish_document(const std::filesystem::path& target,
                                              std::span<const std::byte> bytes,
                                              ReadLimits limits) {
    return publish_impl(target, bytes, std::move(limits), true);
}

static DocumentResult<WidthPlanOutcome> commit_field_transaction(
    const std::filesystem::path& target, StandardFieldEdit edit, WidthGrowthPolicy policy,
    std::size_t max_bytes, ReadLimits limits, std::optional<ValueGrowthPolicy> growth,
    std::optional<std::span<const std::byte>> expected = std::nullopt) {
    return detail::translate_document_result([&]() -> DocumentResult<WidthPlanOutcome> {
        using Code = DocumentErrorCode;
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        if (policy != WidthGrowthPolicy::reject && policy != WidthGrowthPolicy::reencode) {
            return DocumentError{Code::invalid_structure, 0, {}};
        }
        if (!valid_destination(target)) return io_error();
#ifdef _WIN32
        if (expected) return DocumentError{Code::unsupported_feature, 0, {}};
#else
        std::optional<detail::DirectoryLock> lock;
        if (expected) lock.emplace(target);
#endif
        if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(target))) {
            return io_error();
        }

        limits.max_file_bytes = std::min<std::uint64_t>(max_bytes, limits.max_file_bytes);
        OperationContext::AllocationLease output_lease;
        std::vector<std::byte> replacement;
        WidthPlanOutcome outcome;
        {
            auto opened = FileSource::open(target, limits);
            if (auto* error = std::get_if<DocumentError>(&opened)) return *error;
            auto& source = std::get<FileSource>(opened);
            if (expected && expected->size() != source.size()) {
                return DocumentError{Code::conflict, 0, {}};
            }
            if (source.size() > std::vector<std::byte>{}.max_size() ||
                (context && source.size() > context->remaining().input_bytes)) {
                return DocumentError{Code::resource_limit, 0, {}};
            }
            auto [status, lease] = OperationContext::AllocationLease::acquire(context, source.size());
            detail::require_status(status);
            std::vector<std::byte> original(static_cast<std::size_t>(source.size()));
            if (auto error = source.read_at(0, original)) return *error;

            if (expected) {
                if (context) detail::require_status(context->charge_work(original.size()));
                if (!std::ranges::equal(original, *expected)) return DocumentError{Code::conflict, 0, {}};
            }

            auto planned = detail::plan_standard_fields_edit(original, edit.declarations, edit.renames,
                                                              edit.changes, policy, max_bytes, limits, {}, {}, growth);
            if (auto* error = std::get_if<DocumentError>(&planned)) return *error;
            auto& plan = std::get<detail::PlannedStandardEdit>(planned);
            if (plan.outcome.action == WidthPlanAction::reject) return *plan.outcome.reason;
            const auto size = plan.outcome.total_bytes;
            if (size > limits.max_file_bytes) return DocumentError{Code::resource_limit, 0, {}};
            if (context) {
                const auto remaining = context->remaining();
                if (size > remaining.output_bytes || size > remaining.temp_storage_bytes) {
                    return DocumentError{Code::resource_limit, 0, {}};
                }
            }
            // Keep the allocation live until publication. move_staged charges output.
            auto encoded = detail::apply_planned_standard_edit(plan, max_bytes, limits, {}, {}, &output_lease);
            if (auto* error = std::get_if<DocumentError>(&encoded)) return *error;
            replacement = std::get<std::vector<std::byte>>(std::move(encoded));
            if (replacement.size() != size) return DocumentError{Code::invalid_structure, 0, {}};
            outcome = std::move(plan.outcome);
        }
        if (auto error = publish_document(target, replacement, std::move(limits))) return *error;
        return outcome;
    });
}

DocumentResult<WidthPlanOutcome> commit_standard_fields(
    const std::filesystem::path& target, StandardFieldEdit edit, WidthGrowthPolicy policy,
    std::size_t max_bytes, ReadLimits limits) {
    return commit_field_transaction(target, edit, policy, max_bytes, std::move(limits), std::nullopt);
}

DocumentResult<WidthPlanOutcome> commit_standard_fields_if_unchanged(
    const std::filesystem::path& target, std::span<const std::byte> expected,
    StandardFieldEdit edit, WidthGrowthPolicy policy, std::size_t max_bytes, ReadLimits limits) {
    return commit_field_transaction(target, edit, policy, max_bytes, std::move(limits), std::nullopt, expected);
}

DocumentResult<WidthPlanOutcome> replace_standard_fields(
    const std::filesystem::path& target, std::span<const FieldMutation> changes,
    ValueGrowthPolicy values, WidthGrowthPolicy widths, std::size_t max_bytes, ReadLimits limits) {
    if (changes.empty() || (values != ValueGrowthPolicy::strict && values != ValueGrowthPolicy::value_grow)) {
        return DocumentError{DocumentErrorCode::invalid_structure, 0, {}};
    }
    return commit_field_transaction(target, {{}, {}, changes}, widths, max_bytes, std::move(limits), values);
}

std::optional<DocumentError> import_standard_fields(
    const std::filesystem::path& target, std::istream& input, std::uint64_t file_bytes,
    ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        if (!valid_destination(target)) return io_error();
        if (file_bytes > limits.max_file_bytes)
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        if (file_bytes < detail::bootstrap_size)
            return DocumentError{Code::truncated_input, 0, std::nullopt};
        const auto chunk = static_cast<std::size_t>(std::min<std::uint64_t>(
            {file_bytes, 64 * 1024, limits.max_reader_allocation_bytes, limits.max_value_bytes}));
        // Opening the staged file charges a second input extent.
        if (!chunk || (context && file_bytes > context->remaining().input_bytes / 2))
            return DocumentError{Code::resource_limit, 0, std::nullopt};

        const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        TemporaryFile staged;
        if (auto error = write_temp(parent, {}, staged, context)) return error;
        detail::require_status(staged.temp_lease.resize_to(file_bytes));
        if (context) {
            detail::require_status(context->charge_input(file_bytes));
            detail::require_status(context->charge_output(file_bytes));
            detail::require_status(context->charge_work(file_bytes));
        }
        {
            auto [status, lease] = OperationContext::AllocationLease::acquire(context, chunk);
            detail::require_status(status);
            std::vector<std::byte> buffer(chunk);
            std::ostream output(&staged);
            for (std::uint64_t offset = 0; offset < file_bytes;) {
                detail::context_checkpoint(context, offset);
                const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(chunk, file_bytes - offset));
                const auto bytes = std::span{buffer}.first(n);
                if (auto error = detail::read_exact(input, offset, bytes)) return error;
                detail::context_checkpoint(context, offset);
                if (auto error = detail::write_exact(output, offset, bytes)) return error;
                offset += n;
            }
            if (!output || !staged.finish()) return io_error(file_bytes);
        }
        {
            limits.index_fields = false;
            const auto opened = DocumentReader::open_file(staged.path, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) return *error;
            if (auto error = std::get<DocumentReader>(opened).validate_nested_fields()) return error;
        }
        return move_staged(staged, target, false, 0, context);
    });
}

template<class Emit, class Validate>
static std::optional<DocumentError> publish_fields(
    const std::filesystem::path& target, ReadLimits& limits, std::size_t fields, Emit emit, Validate validate) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        if (!valid_destination(target)) return io_error();
        if (fields > limits.max_fields)
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        TemporaryFile staged;
        if (auto error = write_temp(parent, {}, staged, context)) return error;
        {
            std::ostream output(&staged);
            if (auto error = emit(output, staged.temp_lease)) return error;
            if (!output || !staged.finish()) return io_error();
        }
        {
            limits.index_fields = false;
            const auto opened = DocumentReader::open_file(staged.path, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) return *error;
            if (auto error = (std::get<DocumentReader>(opened).*validate)()) return error;
        }
        // The writer reserved the complete output before consuming any input.
        return move_staged(staged, target, false, 0, context);
    });
}

std::optional<DocumentError> publish_standard_tree(
    const std::filesystem::path& target, StreamedTree tree, std::uint64_t max_output_bytes, ReadLimits limits) {
    return publish_fields(target, limits, tree.registry.size(), [&](std::ostream& output, auto& lease) {
        return detail::stage_tree(tree, &output, max_output_bytes, limits, &lease);
    }, &DocumentReader::validate_nested_fields);
}

std::optional<DocumentError> publish_standard_scalar_fields(
    const std::filesystem::path& target, std::span<const StreamedScalarField> fields,
    std::uint64_t max_output_bytes, ReadLimits limits) {
    return publish_fields(target, limits, fields.size(), [&](std::ostream& output, auto& lease) {
        return detail::stage_scalar_fields(fields, output,
            std::min(max_output_bytes, limits.max_file_bytes), limits.context, lease);
    }, &DocumentReader::validate_scalar_fields);
}

namespace {
using ScalarError = std::optional<DocumentError>;

ScalarError capture_value(const EofScalarField& field, TemporaryFile& spool,
                          std::span<std::byte> buffer, std::uint64_t& room,
                          std::uint64_t& length, const std::shared_ptr<OperationContext>& context) {
    using Code = DocumentErrorCode;
    length = 0;
    auto& source = field.input;
    if (!source.good()) return DocumentError{Code::io_error, 0, field.id};
    for (;;) {
        detail::context_checkpoint(context, length, field.id);
        auto request = std::min<std::uint64_t>(room, buffer.size());
        if (context) {
            const auto left = context->remaining();
            request = std::min({request, left.input_bytes, left.temp_storage_bytes, left.work});
        }
        if (!request) {
            // Probe EOF without consuming an over-budget byte.
            try {
                if (source.peek() != std::istream::traits_type::eof())
                    return DocumentError{Code::resource_limit, length, field.id};
            } catch (...) {
                if (!source.eof() || source.bad()) return DocumentError{Code::io_error, length, field.id};
            }
            if (source.bad() || !source.eof()) return DocumentError{Code::io_error, length, field.id};
            break;
        }
        auto read = detail::read_exact_checked(source, length, buffer.first(static_cast<std::size_t>(request)));
        if (read.error && read.error->code != Code::truncated_input) {
            read.error->field_id = read.error->path.field_id = field.id;
            return read.error;
        }
        const auto n = read.transferred;
        if (context) {
            detail::require_status(context->charge_input(n), length, field.id);
            detail::require_status(context->charge_work(n), length, field.id);
            detail::require_status(spool.temp_lease.add(n), length, field.id);
        }
        if (spool.sputn(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(n))
                != static_cast<std::streamsize>(n)) return DocumentError{Code::io_error, length, field.id};
        room -= n;
        length += n;
        if (read.error) break;
    }
    return std::nullopt;
}

template<class Capture>
ScalarError capture_spool(const std::filesystem::path& directory, TemporaryFile& spool,
                          std::ifstream& replay, std::uint64_t size,
                          const std::shared_ptr<OperationContext>& context, Capture capture) {
    if (directory.empty() || directory.native().find(std::filesystem::path::value_type{}) !=
            std::filesystem::path::string_type::npos) return io_error();
    if (auto error = write_temp(directory, {}, spool, context)) return error;
    {
        const auto chunk = static_cast<std::size_t>(size);
        auto [allocated, storage] = OperationContext::AllocationLease::acquire(context, chunk);
        detail::require_status(allocated);
        std::vector<std::byte> buffer(chunk);
        if (auto error = capture(buffer)) return error;
    }
    if (!spool.finish()) return io_error();
    replay.open(spool.path, std::ios::binary);
    if (!replay) return io_error();
    return std::nullopt;
}

template<class Emit>
ScalarError spool_fields(const std::filesystem::path& directory, std::span<const EofScalarField> fields,
                         std::uint64_t cap, const ReadLimits& limits, Emit emit) {
    const auto& context = limits.context;
    detail::context_checkpoint(context);
    cap = std::min(cap, limits.max_file_bytes);
    if (context) cap = std::min(cap, context->remaining().output_bytes);
    // The header is limited to 65535 bytes and every declaration needs at least three.
    if (fields.size() > limits.max_fields || fields.size() > 65535 / 3)
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    auto [status, metadata] = OperationContext::AllocationLease::acquire(context,
        fields.size() * sizeof(StreamedScalarField));
    detail::require_status(status);
    TemporaryFile spool;
    std::ifstream replay;
    std::vector<StreamedScalarField> measured;
    measured.reserve(fields.size());
    for (const auto& field : fields) {
        measured.push_back({field.id, field.name, field.type, replay, detail::minimum_payload(field.type,0)});
    }
    if (auto error = detail::check_scalar_plan(measured, cap, context)) return error;
    auto capture = [&](std::span<std::byte> buffer) -> ScalarError {
        auto room = cap;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (auto error = capture_value(fields[i], spool, buffer, room, measured[i].length, context))
                return error;
        }
        return std::nullopt;
    };
    if (auto error = capture_spool(directory,spool,replay,std::min<std::uint64_t>(cap,64*1024),
                                   context,capture)) return error;
    return emit(measured, cap);
}

template<class Emit>
ScalarError spool_tree(const std::filesystem::path& directory, StreamedTree tree,
                       std::uint64_t cap, const ReadLimits& limits, Emit emit) {
    using Code = DocumentErrorCode;
    const auto& ctx = limits.context;
    detail::context_checkpoint(ctx);
    cap = std::min(cap,limits.max_file_bytes);
    if (ctx) cap = std::min(cap,ctx->remaining().output_bytes);

    // Retain a private descriptor copy and allow for one stream identity per node.
    constexpr auto per = sizeof(StreamedNode)+128;
    if (tree.nodes.size() > limits.max_validation_nodes || tree.nodes.size() > UINT64_MAX/per)
        return DocumentError{Code::resource_limit,0,std::nullopt};
    auto [status, metadata] = OperationContext::AllocationLease::acquire(ctx,tree.nodes.size()*per);
    detail::require_status(status);
    std::vector<StreamedNode> measured(tree.nodes.begin(),tree.nodes.end());
    std::set<std::streambuf*> sources;
    for (auto& node : measured) {
        detail::context_checkpoint(ctx);
        if (node.length) return DocumentError{Code::invalid_structure,0,node.id};
        if (node.input) {
            if (!node.input->good()) return DocumentError{Code::io_error,0,node.id};
            if (!sources.insert(node.input->rdbuf()).second)
                return DocumentError{Code::invalid_structure,0,node.id};
        }
    }
    const StreamedTree plan{tree.registry,measured,tree.widths,tree.type_registry,tree.features};
    if (auto error = detail::stage_tree(plan,nullptr,cap,limits,nullptr)) return error;

    TemporaryFile spool;
    std::ifstream replay;
    const auto chunk = std::min<std::uint64_t>({cap,64*1024,limits.max_value_bytes,
                                                limits.max_reader_allocation_bytes});
    if (!chunk && !sources.empty()) return DocumentError{Code::resource_limit,0,std::nullopt};
    auto capture = [&](std::span<std::byte> buffer) -> ScalarError {
        auto room = cap;
        std::uint64_t id = 0;
        for (auto& node : measured) {
            if (node.id) id = *node.id;
            if (!node.input) continue;
            if (auto error = capture_value({id,{},node.type,*node.input},spool,buffer,room,node.length,ctx))
                return error;
            node.input = &replay;
        }
        return std::nullopt;
    };
    if (auto error = capture_spool(directory,spool,replay,chunk,ctx,capture)) return error;
    return emit(plan,cap);
}
} // namespace

std::optional<DocumentError> write_standard_eof_tree(
    const std::filesystem::path& directory, StreamedTree tree, std::ostream& output,
    std::uint64_t max_output_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() {
        return spool_tree(directory,tree,max_output_bytes,limits,[&](StreamedTree plan,auto cap) {
            return write_standard_tree(plan,output,cap,limits);
        });
    });
}

std::optional<DocumentError> write_standard_eof_fields(
    const std::filesystem::path& directory, std::span<const EofScalarField> fields,
    std::ostream& output, std::uint64_t max_output_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() {
        return spool_fields(directory, fields, max_output_bytes, limits, [&](const auto& measured, auto cap) {
            return write_standard_scalar_fields(measured, output, cap, limits.context);
        });
    });
}

std::optional<DocumentError> publish_standard_eof_tree(
    const std::filesystem::path& target, StreamedTree tree,
    std::uint64_t max_output_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> ScalarError {
        if (!valid_destination(target)) return io_error();
        const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        return spool_tree(parent,tree,max_output_bytes,limits,[&](StreamedTree plan,auto cap) {
            return publish_standard_tree(target,plan,cap,limits);
        });
    });
}

std::optional<DocumentError> publish_standard_eof_fields(
    const std::filesystem::path& target, std::span<const EofScalarField> fields,
    std::uint64_t max_output_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> ScalarError {
        if (!valid_destination(target)) return io_error();
        const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        return spool_fields(parent, fields, max_output_bytes, limits, [&](const auto& measured, auto cap) {
            return publish_standard_scalar_fields(target, measured, cap, limits);
        });
    });
}

namespace {
struct NewSegment {
    MetadataWidths parent_widths;
    WidthGrowthPolicy policy;
};

std::optional<DocumentError> stage_container(
    const std::filesystem::path& target, std::span<const StreamedSection> sections,
    std::size_t max_output_bytes, ReadLimits limits, std::span<const FeatureEnvelope> features,
    std::optional<NewSegment> append) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        const auto& context = limits.context;
        detail::context_checkpoint(context);
        if (!valid_destination(target)) {
            return io_error();
        }
        const DocumentError resource{Code::resource_limit, 0, std::nullopt};
        if (sections.size() > limits.max_fields ||
            sections.size() > limits.max_reader_allocation_bytes / 128) {
            return resource;
        }
        // Reserve a conservative allowance for duplicate-ID checks and
        // width planning, even when the payloads are tiny.
        auto [status, metadata] = OperationContext::AllocationLease::acquire(context, sections.size() * 128ULL);
        detail::require_status(status);
        const auto planned = detail::plan_container_extents(
            sections, [](const auto& section) { return section.length; }, features,
            append ? std::optional{append->parent_widths} : std::nullopt,
            append ? append->policy : WidthGrowthPolicy::reencode, max_output_bytes, context);
        if (const auto* error = std::get_if<DocumentError>(&planned)) {
            return *error;
        }
        const auto& plan = std::get<WidthPlanOutcome>(planned);
        if (plan.action == WidthPlanAction::reject) return plan.reason;
        const auto widths = plan.planned_widths;
        // The planner already checked each sum and product against max_output_bytes.
        const auto prefix = static_cast<std::size_t>(plan.header_bytes) + widths.length +
            sections.size() * (widths.id + 2 + widths.offset + widths.length);
        if (plan.total_bytes > limits.max_file_bytes || plan.header_bytes > limits.max_header_bytes ||
            prefix > limits.max_reader_allocation_bytes || plan.total_bytes < prefix) {
            return resource;
        }
        const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        TemporaryFile staged;
        {
            const auto chunk = std::min<std::uint64_t>({65536, plan.total_bytes - prefix,
                                                        limits.max_reader_allocation_bytes});
            const auto capacity = std::max<std::uint64_t>(prefix, chunk);
            if (context) {
                detail::require_status(metadata.add(capacity));
            }
            std::vector<std::byte> buffer(static_cast<std::size_t>(capacity));
            if (auto error = detail::write_bootstrap(std::span{buffer}.first<detail::bootstrap_size>(),
                    {1, 1}, Profile::container, RootKind::sections, widths,
                    static_cast<std::uint16_t>(plan.header_bytes))) {
                return error;
            }
            BinaryWriter writer(std::span{buffer}.first(prefix));
            const auto put = [&](std::size_t width, std::uint64_t value) {
                if (writer.write_uint_le(width, value) != BinaryError::none) {
                    throw DocumentError{Code::invalid_width, writer.position(), std::nullopt};
                }
            };
            if (writer.seek(detail::bootstrap_size) != BinaryError::none) {
                return resource;
            }
            put(widths.length, 0);
            if (auto error = detail::write_feature_envelopes(writer, features)) {
                return error;
            }
            put(widths.length, sections.size());
            std::uint64_t offset = prefix;
            for (const auto& section : sections) {
                detail::context_checkpoint(context);
                put(widths.id, section.id);
                put(1, section.profile);
                put(1, (section.required ? 1u : 0u) | (section.encrypted ? 2u : 0u));
                put(widths.offset, offset);
                put(widths.length, section.length);
                offset += section.length;
            }
            if (writer.position() != prefix || offset != plan.total_bytes) {
                return DocumentError{Code::invalid_structure, writer.position(), std::nullopt};
            }
            if (auto error = write_temp(parent, std::span{buffer}.first(prefix), staged, context)) {
                return error;
            }
            detail::require_status(staged.temp_lease.resize_to(plan.total_bytes));
            std::ostream output(&staged);
            if (!output) {
                return io_error(prefix);
            }
            if (context) {
                detail::require_status(context->charge_input(plan.total_bytes - prefix));
            }
            offset = prefix;
            for (const auto& section : sections) {
                if (section.source_offset) {
                    detail::StreamReadCursor input(section.input);
                    if (auto error = input.seek(*section.source_offset)) {
                        error->path.section_chain.push_back(section.id);
                        return error;
                    }
                }
                auto remaining = section.length;
                while (remaining) {
                    detail::context_checkpoint(context, offset);
                    const auto size = static_cast<std::size_t>(std::min(remaining, chunk));
                    const auto bytes = std::span{buffer}.first(size);
                    if (auto error = detail::read_exact(section.input, offset, bytes)) {
                        error->path.section_chain.push_back(section.id);
                        return error;
                    }
                    if (auto error = detail::write_exact(output, offset, bytes)) {
                        return error;
                    }
                    remaining -= size;
                    offset += size;
                }
            }
            if (!output || !staged.finish()) {
                return io_error(offset);
            }
        }
        {
            const auto opened = DocumentReader::open_file(staged.path, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) {
                return *error;
            }
            if (auto error = std::get<DocumentReader>(opened).validate_all()) {
                return error;
            }
            if (append) {
                // Cross-section references become meaningful in the final directory.
                const auto id = sections.back().id;
                auto child = std::get<DocumentReader>(opened).section(id);
                if (auto* error = std::get_if<DocumentError>(&child)) return *error;
                const auto& segment = std::get<std::optional<DocumentReader>>(child);
                if (!segment || segment->version() != FormatVersion{1, 1} ||
                    segment->profile() != Profile::standard || segment->root_kind() != RootKind::fields) {
                    return DocumentError{Code::unsupported_feature, plan.total_bytes - sections.back().length, {}};
                }
            }
        }
        return move_staged(staged, target, !append, plan.total_bytes, context);
    });
}

std::optional<DocumentError> edit_streamed_container(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t id, std::istream& replacement, std::uint64_t length,
    std::size_t max_output_bytes, ReadLimits limits, std::optional<WidthGrowthPolicy> append) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        detail::context_checkpoint(limits.context);
        if (append && *append != WidthGrowthPolicy::reject && *append != WidthGrowthPolicy::reencode) {
            return DocumentError{Code::invalid_structure, 0, {}};
        }
        if (length == 0) {
            return DocumentError{Code::invalid_structure, 0, std::nullopt};
        }
        const auto opened = DocumentReader::open_file(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (reader.profile() != Profile::container || (append && reader.version() != FormatVersion{1, 1})) {
            return DocumentError{Code::unsupported_feature, 6, std::nullopt};
        }
        const auto entries = reader.sections();
        const bool exists = std::ranges::find(entries, id, &SectionInfo::id) != entries.end();
        if (exists == append.has_value()) {
            return DocumentError{Code::invalid_structure, reader.info().header_bytes, std::nullopt};
        }
        if (auto error = reader.validate_all()) {
            return error;
        }
        std::ifstream original(source, std::ios::binary);
        if (!original) {
            return io_error();
        }
        std::vector<StreamedSection> sections;
        const auto count = entries.size() + (append ? 1u : 0u);
        if (count > sections.max_size() || count > limits.max_fields ||
            count > limits.max_reader_allocation_bytes / sizeof(StreamedSection)) {
            return DocumentError{Code::resource_limit, 0, std::nullopt};
        }
        auto [status, lease] = OperationContext::AllocationLease::acquire(
            limits.context, count * sizeof(StreamedSection));
        detail::require_status(status);
        sections.reserve(count);
        for (const auto& entry : entries) {
            detail::context_checkpoint(limits.context, entry.offset);
            const bool replace = entry.id == id;
            sections.push_back({entry.id, static_cast<std::uint8_t>(entry.profile), entry.required,
                                replace ? replacement : original, replace ? length : entry.length,
                                entry.encrypted, replace ? std::nullopt : std::optional{entry.offset}});
        }
        if (append) {
            sections.push_back({id, static_cast<std::uint8_t>(Profile::standard), true, replacement, length});
            const auto info = reader.info();
            const MetadataWidths widths{info.id_width, info.type_width, info.length_width,
                                        info.ref_width, info.offset_width};
            return stage_container(target, sections, max_output_bytes, limits, reader.features(),
                                   NewSegment{widths, *append});
        }
        return publish_streamed_container(target, sections, max_output_bytes, limits, reader.features());
    });
}

}  // namespace

std::optional<DocumentError> publish_streamed_container(
    const std::filesystem::path& target, std::span<const StreamedSection> sections,
    std::size_t max_output_bytes, ReadLimits limits, std::span<const FeatureEnvelope> features) {
    return stage_container(target, sections, max_output_bytes, std::move(limits), features, std::nullopt);
}

std::optional<DocumentError> replace_streamed_section(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t id, std::istream& replacement, std::uint64_t length,
    std::size_t max_output_bytes, ReadLimits limits) {
    return edit_streamed_container(source, target, id, replacement, length, max_output_bytes,
                                   std::move(limits), std::nullopt);
}

std::optional<DocumentError> publish_new_segment(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t id, std::istream& input, std::uint64_t length, WidthGrowthPolicy policy,
    std::size_t max_output_bytes, ReadLimits limits) {
    return edit_streamed_container(source, target, id, input, length, max_output_bytes, std::move(limits), policy);
}

std::optional<DocumentError> publish_snapshot(const std::filesystem::path& target,
                                              std::span<const std::byte> bytes,
                                              ReadLimits limits) {
    return publish_impl(target, bytes, std::move(limits), false);
}

std::optional<DocumentError> publish_durable_document(const std::filesystem::path& target,
                                                      std::span<const std::byte> bytes,
                                                      ReadLimits limits) {
    return publish_impl(target, bytes, std::move(limits), true, true);
}

std::optional<DocumentError> publish_durable_snapshot(const std::filesystem::path& target,
                                                      std::span<const std::byte> bytes,
                                                      ReadLimits limits) {
    return publish_impl(target, bytes, std::move(limits), false, true);
}

namespace {

template<class Edit>
DocumentResult<detail::RevisionBuffer> reconstruct_snapshot(
    std::span<const std::byte> base, const Sha256Digest& expected_base,
    std::span<const Edit> edits, std::size_t max_output_bytes, const ReadLimits& limits) {
    detail::context_checkpoint(limits.context);
    if (base.size() > limits.max_file_bytes || edits.size() > limits.max_fields) {
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    }
    if (limits.context) {
        detail::require_status(limits.context->charge_work(base.size()));
    }
    const auto digest = sha256(base);
    if (const auto* error = std::get_if<TransformError>(&digest)) {
        return *error == TransformError::provider_unavailable
            ? DocumentError{DocumentErrorCode::provider_unavailable, 0, std::nullopt} : io_error();
    }
    if (std::get<Sha256Digest>(digest) != expected_base) {
        return DocumentError{DocumentErrorCode::integrity_failure, 0, std::nullopt};
    }
    const auto opened = DocumentReader::open_memory(base, limits);
    if (const auto* error = std::get_if<DocumentError>(&opened)) {
        return *error;
    }
    if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
        return *error;
    }
    // Validate the complete edit plan before reserving a single target buffer.
    std::vector<std::byte> output;
    const auto bound = std::min<std::uint64_t>(std::min(max_output_bytes, output.max_size()), limits.max_file_bytes);
    std::size_t size = 0;
    std::size_t cursor = 0;
    for (const auto& edit : edits) {
        detail::context_checkpoint(limits.context, edit.offset);
        if (edit.offset < cursor || edit.offset > base.size() ||
            edit.remove_bytes > base.size() - edit.offset) {
            return DocumentError{DocumentErrorCode::invalid_structure, edit.offset, std::nullopt};
        }
        const auto start = static_cast<std::size_t>(edit.offset);
        const auto kept = start - cursor;
        if (kept > bound - size || edit.inserted.size() > bound - size - kept ||
            edit.inserted.size() > limits.max_value_bytes) {
            return DocumentError{DocumentErrorCode::resource_limit, edit.offset, std::nullopt};
        }
        size += kept + edit.inserted.size();
        cursor = start + static_cast<std::size_t>(edit.remove_bytes);
    }
    if (base.size() - cursor > bound - size) {
        return DocumentError{DocumentErrorCode::resource_limit, cursor, std::nullopt};
    }
    size += base.size() - cursor;
    if (limits.context) {
        detail::require_status(limits.context->charge_output(size));
    }
    auto [status, alloc_lease] = OperationContext::AllocationLease::acquire(limits.context, size);
    detail::require_status(status);
    output.reserve(size);
    const auto append = [&](std::span<const std::byte> bytes) {
        output.insert(output.end(), bytes.begin(), bytes.end());
    };
    cursor = 0;
    for (const auto& edit : edits) {
        detail::context_checkpoint(limits.context, edit.offset);
        const auto start = static_cast<std::size_t>(edit.offset);
        append(base.subspan(cursor, start - cursor));
        append(edit.inserted);
        cursor = start + static_cast<std::size_t>(edit.remove_bytes);
    }
    append(base.subspan(cursor));
    return detail::RevisionBuffer{std::move(alloc_lease), std::move(output)};
}

}  // namespace

std::optional<DocumentError> apply_snapshot_delta(
    std::span<const std::byte> base, const Sha256Digest& expected_base,
    std::span<const DeltaEdit> edits, const std::filesystem::path& target,
    std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        auto output = reconstruct_snapshot(base, expected_base, edits, max_output_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&output)) {
            return *error;
        }
        return publish_snapshot(target, std::get<detail::RevisionBuffer>(output).bytes, limits);
    });
}

DocumentResult<std::vector<std::byte>> reconstruct_delta_document(
    std::span<const std::byte> base, const DocumentReader& delta,
    std::size_t max_output_bytes, ReadLimits limits) {
    auto result = detail::reconstruct_revision(base, delta, max_output_bytes, std::move(limits));
    if (const auto* error = std::get_if<DocumentError>(&result)) {
        return *error;
    }
    return std::move(std::get<detail::RevisionBuffer>(result).bytes);
}

DocumentResult<detail::RevisionBuffer> detail::reconstruct_revision(
    std::span<const std::byte> base, const DocumentReader& delta,
    std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<detail::RevisionBuffer> {
        if (!limits.context) {
            limits.context = delta.operation_context();
        }
        detail::context_checkpoint(limits.context);
        const auto info = delta.delta_info();
        if (!info || info->base_bytes != base.size()) {
            return DocumentError{DocumentErrorCode::invalid_structure, 0, std::nullopt};
        }
        const auto count = delta.info().entry_count;
        if (info->target_bytes > max_output_bytes || info->target_bytes > limits.max_file_bytes ||
            info->base_bytes > limits.max_file_bytes || count > limits.max_fields ||
            count > std::vector<StoredDeltaEdit>{}.max_size()) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        auto [edit_status, edit_lease] = OperationContext::AllocationLease::acquire(
            limits.context, count * sizeof(StoredDeltaEdit));
        detail::require_status(edit_status);
        std::vector<StoredDeltaEdit> stored;
        stored.reserve(static_cast<std::size_t>(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            detail::context_checkpoint(limits.context);
            auto edit = delta.delta_edit(i);
            if (const auto* error = std::get_if<DocumentError>(&edit)) {
                return *error;
            }
            auto& entry = std::get<std::optional<StoredDeltaEdit>>(edit).value();
            if (entry.inserted.size() > limits.max_value_bytes) {
                return DocumentError{DocumentErrorCode::resource_limit, entry.offset, std::nullopt};
            }
            stored.push_back(std::move(entry));
        }
        auto output = reconstruct_snapshot(base, info->base_digest, std::span<const StoredDeltaEdit>{stored},
                                           max_output_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&output)) {
            return *error;
        }
        const auto& bytes = std::get<detail::RevisionBuffer>(output).bytes;
        const auto digest = sha256(bytes);
        const auto* target_digest = std::get_if<Sha256Digest>(&digest);
        if (bytes.size() != info->target_bytes || !target_digest || *target_digest != info->target_digest) {
            return DocumentError{DocumentErrorCode::integrity_failure, 0, std::nullopt};
        }
        const auto document = DocumentReader::open_memory(bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&document)) {
            return *error;
        }
        if (const auto error = std::get<DocumentReader>(document).validate_all()) {
            return *error;
        }
        return output;
    });
}

std::optional<DocumentError> apply_delta_document(
    std::span<const std::byte> base, const DocumentReader& delta, const std::filesystem::path& target,
    std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        if (!limits.context) {
            limits.context = delta.operation_context();
        }
        const auto reconstructed = detail::reconstruct_revision(base, delta, max_output_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&reconstructed)) {
            return *error;
        }
        return publish_snapshot(target, std::get<detail::RevisionBuffer>(reconstructed).bytes, limits);
    });
}

namespace {

// Mode 11 with eight-byte lengths and offsets. Positions always refer to
// the two original streams, including after a length-changing edit.
constexpr std::size_t delta_header_bytes = 113;
constexpr std::size_t delta_entry_bytes = 24;
struct StreamRange {
    std::uint64_t base, target, removed, inserted;
};

struct PatchCost {
    std::uint64_t bytes = delta_header_bytes;
    std::uint64_t edits = 0;
};

std::optional<PatchCost> patch_cost(std::span<const StreamRange> ranges, std::size_t piece,
                                    const ReadLimits& limits) {
    PatchCost cost;
    if (cost.bytes > limits.max_file_bytes) return std::nullopt;
    for (const auto& range : ranges) {
        if (range.inserted && !piece) return std::nullopt;
        const auto count = range.inserted ? 1 + (range.inserted - 1) / piece : 1;
        if (count > limits.max_fields - cost.edits ||
            range.inserted > limits.max_file_bytes - cost.bytes) return std::nullopt;
        cost.bytes += range.inserted;
        if (count > (limits.max_file_bytes - cost.bytes) / delta_entry_bytes) return std::nullopt;
        cost.bytes += count * delta_entry_bytes;
        cost.edits += count;
    }
    return cost;
}

void read_delta_block(std::istream& stream, std::uint64_t position, std::span<std::byte> bytes,
                      const ReadLimits& limits) {
    if (limits.context) {
        detail::require_status(limits.context->charge_input(bytes.size()), position);
        detail::require_status(limits.context->charge_work(bytes.size()), position);
    }
    if (const auto error = detail::read_exact_at(stream, position, bytes)) throw *error;
}

// Saving one new directory entry must pay for at least its own metadata.
// Prefer an aligned substitution before trying short insertions/deletions.
constexpr std::size_t anchor = delta_entry_bytes + 1;
constexpr std::size_t max_shift = 128;

std::pair<std::size_t, std::size_t> find_shift(std::span<const std::byte> a,
                                               std::span<const std::byte> b,
                                               const ReadLimits& limits) {
    const auto matches = [&](std::size_t i, std::size_t j) {
        if (i + anchor > a.size() || j + anchor > b.size()) return false;
        if (limits.context) detail::require_status(limits.context->charge_work(anchor));
        return std::ranges::equal(a.subspan(i, anchor), b.subspan(j, anchor));
    };
    if (!matches(1, 1)) {
        for (std::size_t k = 1; k <= max_shift; ++k) {
            if (matches(k, 0)) return {k, 0};
            if (matches(0, k)) return {0, k};
        }
    }
    return {1, 1};
}

// Keep only coordinates. On capacity exhaustion discard the entire candidate.
// Short equal runs remain in the pending edit, including across block edges.
std::size_t stream_ranges(std::istream& left, std::istream& right, const StreamRange& middle,
                          std::span<std::byte> before, std::span<std::byte> after,
                          std::span<StreamRange> ranges, const ReadLimits& limits) {
    const auto end_a = middle.base + middle.removed;
    const auto end_b = middle.target + middle.inserted;
    auto x = middle.base, y = middle.target;
    auto start_a = x, start_b = y;
    std::size_t count = 0, equal = 0, searches = 0;
    const auto append = [&](std::uint64_t a, std::uint64_t b) {
        if (a == start_a && b == start_b) return true;
        if (count == ranges.size()) return false;
        ranges[count++] = {start_a, start_b, a - start_a, b - start_b};
        return true;
    };
    // Re-read lookahead at the next block so a shift near the edge has
    // the same search window as one in the middle.
    const auto load = [&](std::istream& stream, std::span<std::byte> buffer,
                          std::uint64_t pos, std::uint64_t end) {
        const auto size = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), end - pos));
        read_delta_block(stream, pos, buffer.first(size), limits);
        return buffer.first(size);
    };
    while (x < end_a && y < end_b) {
        const auto a = load(left, before, x, end_a);
        const auto b = load(right, after, y, end_b);
        const auto stop_a = a.size() - (end_a - x > a.size() ? max_shift + anchor : 0);
        const auto stop_b = b.size() - (end_b - y > b.size() ? max_shift + anchor : 0);
        std::size_t i = 0, j = 0;
        while (i < stop_a && j < stop_b) {
            if (a[i] == b[j]) {
                ++i;
                ++j;
                if (equal < anchor && ++equal == anchor && !append(x + i - anchor, y + j - anchor))
                    return 0;
                if (equal == anchor) {
                    start_a = x + i;
                    start_b = y + j;
                }
            } else {
                equal = 0;
                if (searches < 1024) {
                    ++searches;
                    const auto [skip_a, skip_b] = find_shift(a.subspan(i), b.subspan(j), limits);
                    i += skip_a;
                    j += skip_b;
                } else {
                    ++i;
                    ++j;
                }
            }
        }
        x += i;
        y += j;
    }
    return append(end_a, end_b) ? count : 0;
}

}  // namespace

std::optional<DocumentError> create_delta_file_streaming(
    const std::filesystem::path& base, const std::filesystem::path& revised,
    const std::filesystem::path& delta, std::size_t max_file_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        const auto failure = [](Code code) { return DocumentError{code, 0, std::nullopt}; };
        detail::context_checkpoint(limits.context);
        limits.max_file_bytes = std::min<std::uint64_t>(limits.max_file_bytes, max_file_bytes);
        std::error_code status;
        if (!valid_destination(delta) || !std::filesystem::is_regular_file(base, status) ||
            !std::filesystem::is_regular_file(revised, status)) {
            return io_error();
        }
        std::ifstream left(base, std::ios::binary);
        std::ifstream right(revised, std::ios::binary);
        if (!left || !right) {
            return io_error();
        }
        std::array<std::uint64_t, 2> sizes{};
        std::array<Sha256Digest, 2> hashes{};
        const std::array paths{&base, &revised};
        const std::array streams{&left, &right};
        for (std::size_t i = 0; i < paths.size(); ++i) {
            detail::context_checkpoint(limits.context);
            const auto opened = DocumentReader::open_file(*paths[i], limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) {
                return *error;
            }
            const auto& document = std::get<DocumentReader>(opened);
            if (const auto error = document.validate_all()) {
                return error;
            }
            sizes[i] = document.info().file_bytes;
            if (limits.context) {
                detail::require_status(limits.context->charge_input(sizes[i]));
                detail::require_status(limits.context->charge_work(sizes[i]));
            }
            const auto hash = sha256_stream(*streams[i], sizes[i]);
            if (const auto* error = std::get_if<TransformError>(&hash)) {
                return failure(*error == TransformError::provider_unavailable ? Code::provider_unavailable
                                                                               : Code::io_error);
            }
            hashes[i] = std::get<Sha256Digest>(hash);
        }

        std::array<std::byte, 64 * 1024> before;
        std::array<std::byte, 64 * 1024> after;
        const auto common = [&](std::uint64_t length, bool from_end) -> std::uint64_t {
            std::uint64_t matched = 0;
            while (matched < length) {
                detail::context_checkpoint(limits.context, matched);
                const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(length - matched, before.size()));
                const auto left_pos = from_end ? sizes[0] - matched - count : matched;
                const auto right_pos = from_end ? sizes[1] - matched - count : matched;
                const auto a = std::span{before}.first(count);
                const auto b = std::span{after}.first(count);
                read_delta_block(left, left_pos, a, limits);
                read_delta_block(right, right_pos, b, limits);
                const auto overlap = from_end
                    ? static_cast<std::size_t>(std::mismatch(a.rbegin(), a.rend(), b.rbegin()).first - a.rbegin())
                    : static_cast<std::size_t>(std::mismatch(a.begin(), a.end(), b.begin()).first - a.begin());
                matched += overlap;
                if (overlap != count) {
                    break;
                }
            }
            return matched;
        };
        const auto shortest = std::min(sizes[0], sizes[1]);
        const auto prefix = common(shortest, false);
        const auto suffix = common(shortest - prefix, true);
        const StreamRange middle{prefix, prefix, sizes[0] - prefix - suffix,
                                 sizes[1] - prefix - suffix};
        const auto piece = std::min(after.size(), limits.max_value_bytes);
        std::span<const StreamRange> plan(&middle, middle.removed || middle.inserted ? 1 : 0);
        auto cost = patch_cost(plan, piece, limits);
        std::array<StreamRange, 256> ranges;
        if (std::min(middle.removed, middle.inserted) >= anchor) {
            const auto count = stream_ranges(left, right, middle, before, after, ranges, limits);
            if (count) {
                const auto candidate = std::span{ranges}.first(count);
                const auto smaller = patch_cost(candidate, piece, limits);
                if (smaller && (!cost || smaller->bytes < cost->bytes)) {
                    plan = candidate;
                    cost = smaller;
                }
            }
        }
        if (!cost) return failure(Code::resource_limit);

        const auto directory = delta.has_parent_path() ? delta.parent_path() : std::filesystem::path(".");
        TemporaryFile temp;
        if (const auto error = write_temp(directory, {}, temp, limits.context)) {
            return error;
        }
        std::ostream output(&temp);
        std::uint64_t output_offset = 0;
        const auto write = [&](std::span<const std::byte> bytes) {
            if (limits.context) {
                detail::require_status(temp.temp_lease.add(bytes.size()), output_offset);
            }
            if (detail::write_exact(output, output_offset, bytes)) {
                return false;
            }
            output_offset += bytes.size();
            return true;
        };
        std::array<std::byte, delta_header_bytes> header{};
        if (detail::write_bootstrap(std::span{header}.first<detail::bootstrap_size>(), {1, 1}, Profile::delta,
                                    RootKind::list, MetadataWidths{1, 1, 8, 1, 8},
                                    static_cast<std::uint16_t>(detail::bootstrap_size + 8)) !=
            std::nullopt) {
            return io_error();
        }
        BinaryWriter writer(std::span{header}.subspan(detail::bootstrap_size));
        if (writer.write_uint_le(8, 0) != BinaryError::none ||
            writer.write_uint_le(1, 11) != BinaryError::none ||
            writer.write_uint_le(8, cost->edits) != BinaryError::none ||
            writer.write_uint_le(8, sizes[0]) != BinaryError::none ||
            writer.write_uint_le(8, sizes[1]) != BinaryError::none ||
            writer.write_bytes(hashes[0]) != BinaryError::none ||
            writer.write_bytes(hashes[1]) != BinaryError::none || !write(header)) {
            return io_error();
        }

        for (const auto& range : plan) {
            std::uint64_t sent = 0;
            do {
                detail::context_checkpoint(limits.context, output_offset);
                const auto count = static_cast<std::size_t>(
                    std::min<std::uint64_t>(range.inserted - sent, piece));
                const auto offset = sent == 0 ? range.base : range.base + range.removed;
                std::array<std::byte, delta_entry_bytes> entry;
                BinaryWriter fields(entry);
                if (fields.write_uint_le(8, offset) != BinaryError::none ||
                    fields.write_uint_le(8, sent == 0 ? range.removed : 0) != BinaryError::none ||
                    fields.write_uint_le(8, count) != BinaryError::none || !write(entry)) {
                    return io_error();
                }
                if (count) {
                    const auto bytes = std::span{after}.first(count);
                    read_delta_block(right, range.target + sent, bytes, limits);
                    if (!write(bytes)) return io_error();
                }
                sent += count;
            } while (sent < range.inserted);
        }
        if (!output || output_offset != cost->bytes || !temp.finish()) {
            return io_error();
        }
        {
            const auto opened = DocumentReader::open_file(temp.path, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) {
                return *error;
            }
            if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
                return error;
            }
        }
        if (const auto error = move_staged(temp, delta, false, output_offset, limits.context)) {
            return error;
        }
        return std::nullopt;
    });
}

std::optional<DocumentError> apply_delta_file(
    const std::filesystem::path& base, const std::filesystem::path& delta,
    const std::filesystem::path& target, std::size_t max_file_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        const auto failure = [](Code code) { return DocumentError{code, 0, std::nullopt}; };
        detail::context_checkpoint(limits.context);
        std::error_code status;
        if (!valid_destination(target) || !std::filesystem::is_regular_file(base, status) ||
            !std::filesystem::is_regular_file(delta, status)) {
            return io_error();
        }
        limits.max_file_bytes = std::min<std::uint64_t>(limits.max_file_bytes, max_file_bytes);
        std::ifstream input(base, std::ios::binary | std::ios::ate);
        const auto end = input.tellg();
        if (end < 0) {
            return io_error();
        }
        const auto base_size = static_cast<std::uint64_t>(end);
        if (base_size > limits.max_file_bytes) {
            return failure(Code::resource_limit);
        }
        if (limits.context) {
            detail::require_status(limits.context->charge_input(base_size));
        }
        const auto opened = DocumentReader::open_file(delta, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        const auto& patch = std::get<DocumentReader>(opened);
        const auto info = patch.delta_info();
        if (!info || info->base_bytes != base_size) {
            return failure(Code::invalid_structure);
        }
        if (info->target_bytes > limits.max_file_bytes) {
            return failure(Code::resource_limit);
        }
        // The caller charges the base input and temporary file separately.
        // Reuse a single fixed buffer for both digest passes and staging.
        std::array<std::byte, 64 * 1024> buffer;
        const auto verify_digest = [&](std::istream& stream, std::uint64_t length,
                                       const Sha256Digest& expected) -> std::optional<DocumentError> {
            detail::context_checkpoint(limits.context);
            if (limits.context) {
                detail::require_status(limits.context->charge_work(length));
            }
            auto created = Sha256Hasher::create();
            if (auto* error = std::get_if<TransformError>(&created)) {
                if (*error == TransformError::resource_limit) return failure(Code::resource_limit);
                return failure(*error == TransformError::provider_unavailable ? Code::provider_unavailable
                                                                              : Code::io_error);
            }
            auto& hasher = std::get<Sha256Hasher>(created);
            StreamSource source(*stream.rdbuf(), {false, length});
            while (source.position() < length) {
                detail::context_checkpoint(limits.context, source.position());
                const auto count = std::min<std::uint64_t>(length - source.position(), buffer.size());
                auto bytes = std::span{buffer}.first(static_cast<std::size_t>(count));
                if (source.read_exact(bytes).error || std::holds_alternative<TransformError>(hasher.update(bytes))) {
                    return io_error();
                }
            }
            const auto value = hasher.finish();
            if (const auto* problem = std::get_if<TransformError>(&value)) {
                return failure(*problem == TransformError::provider_unavailable ? Code::provider_unavailable
                                                                                  : Code::io_error);
            }
            if (std::get<Sha256Digest>(value) != expected) {
                return failure(Code::integrity_failure);
            }
            return std::nullopt;
        };
        if (!input.seekg(0)) {
            return io_error();
        }
        if (const auto error = verify_digest(input, base_size, info->base_digest)) {
            return error;
        }
        const auto validate_file = [&](const std::filesystem::path& path) -> std::optional<DocumentError> {
            const auto document = DocumentReader::open_file(path, limits);
            if (const auto* error = std::get_if<DocumentError>(&document)) {
                return *error;
            }
            return std::get<DocumentReader>(document).validate_all();
        };
        if (const auto error = validate_file(base)) {
            return error;
        }
        if (!input.seekg(0)) {
            return io_error();
        }

        const auto directory = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        TemporaryFile temp;
        if (const auto error = write_temp(directory, {}, temp, limits.context)) {
            return error;
        }
        StreamSource source(*input.rdbuf(), {true, base_size});
        StreamSink output(temp, {false, info->target_bytes});
        auto cursor = std::uint64_t{0};
        const auto copy_to = [&](std::uint64_t destination) {
            while (cursor < destination) {
                detail::context_checkpoint(limits.context, cursor);
                const auto count = static_cast<std::size_t>(
                    std::min<std::uint64_t>(destination - cursor, buffer.size()));
                if (limits.context) {
                    detail::require_status(temp.temp_lease.add(static_cast<std::uint64_t>(count)), cursor);
                }
                auto bytes = std::span{buffer}.first(count);
                if (source.read_exact(bytes).error || output.write_exact(bytes).error) {
                    return false;
                }
                cursor += static_cast<std::uint64_t>(count);
            }
            return true;
        };
        for (std::uint64_t index = 0; index < patch.info().entry_count; ++index) {
            detail::context_checkpoint(limits.context, cursor);
            const auto result = patch.delta_edit(index);
            if (const auto* error = std::get_if<DocumentError>(&result)) {
                return *error;
            }
            const auto& edit = std::get<std::optional<StoredDeltaEdit>>(result).value();
            if (!copy_to(edit.offset)) {
                return io_error(cursor);
            }
            cursor += edit.remove_bytes; // The delta reader validates base-coordinate extents.
            if (source.seek(cursor)) {
                return io_error(cursor);
            }
            if (edit.inserted.size() > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
                return failure(Code::resource_limit);
            }
            if (limits.context && !edit.inserted.empty()) {
                detail::require_status(temp.temp_lease.add(edit.inserted.size()), cursor);
            }
            if (!edit.inserted.empty() && output.write_exact(edit.inserted).error) {
                return io_error(cursor);
            }
        }
        if (!copy_to(base_size)) {
            return io_error(cursor);
        }
        if (!temp.finish()) {
            return io_error();
        }
        {
            std::ifstream staged(temp.path, std::ios::binary | std::ios::ate);
            const auto size = staged.tellg();
            if (size < 0 || static_cast<std::uint64_t>(size) != info->target_bytes || !staged.seekg(0)) {
                return failure(Code::integrity_failure);
            }
            if (const auto error = verify_digest(staged, info->target_bytes, info->target_digest)) {
                return error;
            }
        }
        if (const auto error = validate_file(temp.path)) {
            return error;
        }
        if (const auto error = move_staged(temp, target, false, info->target_bytes, limits.context)) {
            return error;
        }
        return std::nullopt;
    });
}

namespace {
enum class BlobUnit { bytes, chunks };

std::optional<DocumentError> splice_blob(BlobUnit unit,
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t offset, std::uint64_t count, std::span<const std::byte> inserted,
    std::size_t chunk_bytes, std::uint64_t max_file_bytes, ReadLimits& limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        using Code = DocumentErrorCode;
        const auto& context = limits.context;
        detail::context_checkpoint(context, offset);
        if (!valid_destination(target)) {
            return io_error();
        }
        if (chunk_bytes == 0) {
            return DocumentError{Code::invalid_structure, offset, std::nullopt};
        }
        limits.max_file_bytes = std::min(max_file_bytes, limits.max_file_bytes);
        const auto opened = DocumentReader::open_file(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        const auto& reader = std::get<DocumentReader>(opened);
        if (unit == BlobUnit::chunks) {
            if (count > std::numeric_limits<std::uint64_t>::max() - offset) {
                return DocumentError{Code::invalid_structure, offset, std::nullopt};
            }
            const auto first = reader.blob_chunk_offset(offset);
            const auto end = reader.blob_chunk_offset(offset + count);
            if (!first || !end) {
                return DocumentError{reader.blob_size() ? Code::invalid_structure : Code::unsupported_feature,
                                     offset, std::nullopt};
            }
            offset = *first;
            count = *end - *first;
        }
        const auto planned = reader.plan_blob_splice(offset, count, inserted.size());
        if (const auto* error = std::get_if<DocumentError>(&planned)) {
            return *error;
        }
        const auto& plan = std::get<BlobSplicePlan>(planned);
        const auto info = reader.info();
        const auto width = info.length_width;
        const auto largest = std::numeric_limits<std::uint64_t>::max() >> ((8 - width) * 8);
        const auto chunk_size = static_cast<std::size_t>(
            std::min<std::uint64_t>({chunk_bytes, largest, limits.max_value_bytes}));
        const DocumentError resource{Code::resource_limit, offset, std::nullopt};
        if (chunk_size == 0 || plan.keep_prefix > limits.max_value_bytes ||
            plan.keep_suffix > limits.max_value_bytes) {
            return resource;
        }
        // The two retained fragments and insertion are disjoint parts of
        // result_bytes, whose sum was checked by the directory planner.
        const auto changed = plan.keep_prefix + inserted.size() + plan.keep_suffix;
        const auto unchanged = info.entry_count - (plan.past_last_chunk - plan.first_chunk);
        const auto additional = changed / chunk_size + (changed % chunk_size != 0);
        if (additional > limits.max_fields - unchanged || additional > largest - unchanged) {
            return resource;
        }
        const auto kept = info.file_bytes - (plan.stored_end - plan.stored_begin);
        const auto overhead = 5 + 2 * width;
        if (changed > limits.max_file_bytes - kept ||
            additional > (limits.max_file_bytes - kept - changed) / overhead) {
            return resource;
        }
        const auto total = kept + changed + additional * overhead;
        if (context) {
            detail::require_status(context->charge_input(inserted.size()), offset);
            detail::require_status(context->charge_work(changed), offset);
        }
        // Deleted chunks must also be valid. Do not launder a corrupt input
        // by discarding its damaged region during an edit.
        if (const auto error = reader.validate_all()) {
            return error;
        }

        const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        TemporaryFile staged;
        if (const auto error = write_temp(parent, {}, staged, context)) {
            return error;
        }
        if (context) {
            detail::require_status(staged.temp_lease.add(total));
        }
        {
            std::ostream output(&staged);
            if (!output) {
                return io_error();
            }
            std::uint64_t position = 0;
            const auto write = [&](std::span<const std::byte> data) {
                detail::context_checkpoint(context, position);
                if (const auto error = detail::write_exact(output, position, data)) {
                    throw *error;
                }
                position += data.size();
            };
            const auto copy = [&](std::uint64_t begin, std::uint64_t end) {
                while (begin < end) {
                    const auto n = static_cast<std::size_t>(
                        std::min<std::uint64_t>({end - begin, limits.max_value_bytes, 64 * 1024}));
                    const auto view = reader.byte_view(begin, n);
                    if (const auto* error = std::get_if<DocumentError>(&view)) {
                        throw *error;
                    }
                    write(std::get<ByteView>(view).bytes());
                    begin += n;
                }
            };
            copy(0, info.header_bytes + 1);
            std::array<std::byte, 21> header{};
            BinaryWriter count(header);
            if (count.write_uint_le(width, unchanged + additional) != BinaryError::none) {
                return resource;
            }
            write(std::span{header}.first(width));
            copy(info.header_bytes + 1 + width, plan.stored_begin);

            const auto capacity = static_cast<std::size_t>(std::min<std::uint64_t>(changed, chunk_size));
            auto [status, lease] = OperationContext::AllocationLease::acquire(context, capacity);
            detail::require_status(status);
            std::vector<std::byte> buffer;
            buffer.reserve(capacity);
            const auto flush = [&] {
                if (buffer.empty()) {
                    return;
                }
                BinaryWriter fields(header);
                if (fields.write_uint_le(1, 0) != BinaryError::none ||
                    fields.write_uint_le(width, buffer.size()) != BinaryError::none ||
                    fields.write_uint_le(width, buffer.size()) != BinaryError::none ||
                    fields.write_uint_le(4, crc32c(buffer)) != BinaryError::none) {
                    throw resource;
                }
                write(std::span{header}.first(overhead));
                write(buffer);
                buffer.clear();
            };
            const auto feed = [&](std::span<const std::byte> data) {
                while (!data.empty()) {
                    detail::context_checkpoint(context, position);
                    const auto part = data.first(std::min(data.size(), capacity - buffer.size()));
                    buffer.insert(buffer.end(), part.begin(), part.end());
                    data = data.subspan(part.size());
                    if (buffer.size() == capacity) {
                        flush();
                    }
                }
            };
            // Decode only the two boundary chunks. Consume slices directly
            // instead of allocating a second copy of either logical range.
            const auto fragment = [&](std::uint64_t index, std::uint64_t length, bool prefix) {
                const auto part = reader.at(index);
                if (const auto* error = std::get_if<DocumentError>(&part)) {
                    throw *error;
                }
                const auto& value = std::get<std::optional<FieldValue>>(part);
                if (!value || length > value->bytes.size()) {
                    throw DocumentError{Code::invalid_structure, offset, std::nullopt};
                }
                const auto data = std::span{value->bytes};
                const auto n = static_cast<std::size_t>(length);
                feed(prefix ? data.first(n) : data.last(n));
            };
            if (plan.keep_prefix != 0) {
                fragment(plan.first_chunk, plan.keep_prefix, true);
            }
            feed(inserted);
            if (plan.keep_suffix != 0) {
                fragment(plan.past_last_chunk - 1, plan.keep_suffix, false);
            }
            flush();
            copy(plan.stored_end, info.file_bytes);
            if (!output || position != total || !staged.finish()) {
                return io_error(position);
            }
        }
        {
            const auto candidate = DocumentReader::open_file(staged.path, limits);
            if (const auto* error = std::get_if<DocumentError>(&candidate)) {
                return *error;
            }
            const auto& staged_reader = std::get<DocumentReader>(candidate);
            if (staged_reader.blob_size() != plan.result_bytes) {
                return DocumentError{Code::invalid_structure, offset, std::nullopt};
            }
            if (const auto error = staged_reader.validate_all()) {
                return error;
            }
        }
        return move_staged(staged, target, false, total, context);
    });
}

}  // namespace

std::optional<DocumentError> splice_blob_file(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t offset, std::uint64_t remove_bytes, std::span<const std::byte> inserted,
    std::size_t chunk_bytes, std::uint64_t max_file_bytes, ReadLimits limits) {
    return splice_blob(BlobUnit::bytes, source, target, offset, remove_bytes, inserted,
                       chunk_bytes, max_file_bytes, limits);
}

std::optional<DocumentError> splice_blob_chunks_file(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t first_chunk, std::uint64_t remove_chunks, std::span<const std::byte> inserted,
    std::size_t chunk_bytes, std::uint64_t max_file_bytes, ReadLimits limits) {
    return splice_blob(BlobUnit::chunks, source, target, first_chunk, remove_chunks, inserted,
                       chunk_bytes, max_file_bytes, limits);
}

std::optional<DocumentError> upgrade_document_file(const std::filesystem::path& source,
                                                   const std::filesystem::path& target,
                                                   std::size_t max_file_bytes,
                                                   ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.context);
        std::vector<std::byte> bytes;
        OperationContext::AllocationLease alloc_lease;
        {
            std::ifstream input(source, std::ios::binary | std::ios::ate);
            const auto end = input.tellg();
            if (end < 0) {
                return io_error();
            }
            const auto size = static_cast<std::uint64_t>(end);
            if (size > max_file_bytes || size > limits.max_file_bytes || size > bytes.max_size() ||
                size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
                return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
            }
            if (limits.context) {
                detail::require_status(limits.context->charge_input(size));
                auto [alloc_status, acquired] = OperationContext::AllocationLease::acquire(limits.context, size);
                detail::require_status(alloc_status);
                alloc_lease = std::move(acquired);
            }
            bytes.resize(static_cast<std::size_t>(size));
            if (!input.seekg(0) ||
                (!bytes.empty() && !input.read(reinterpret_cast<char*>(bytes.data()),
                                              static_cast<std::streamsize>(bytes.size())))) {
                return io_error();
            }
        }
        const auto opened = DocumentReader::open_memory(bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
            return error;
        }
        bytes[5] = std::byte{1};
        return publish_document(target, bytes, limits);
    });
}

namespace {

using Bytes = std::vector<std::byte>;

DocumentError block_error(TransformError reason) {
    return {reason == TransformError::provider_unavailable ? DocumentErrorCode::provider_unavailable
                                                           : DocumentErrorCode::io_error,
            0, std::nullopt};
}

std::filesystem::path block_path(const std::filesystem::path& directory, const Sha256Digest& digest) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string name;
    name.reserve(digest.size() * 2 + 10);
    for (const auto byte : digest) {
        const auto value = std::to_integer<unsigned>(byte);
        name.push_back(digits[value >> 4]);
        name.push_back(digits[value & 15u]);
    }
    return directory / (name + ".ddm-block");
}

DocumentResult<Sha256Digest> store_block_with_limits(const std::filesystem::path& directory,
                                                     std::span<const std::byte> bytes,
                                                     std::size_t max_block_bytes,
                                                     const ReadLimits& limits) {
    detail::context_checkpoint(limits.context);
    if (bytes.size() > max_block_bytes) {
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    }
    if (limits.context) {
        detail::require_status(limits.context->charge_work(bytes.size()));
    }
    const auto hashed = sha256(bytes);
    if (const auto* error = std::get_if<TransformError>(&hashed)) {
        return block_error(*error);
    }
    const auto& digest = std::get<Sha256Digest>(hashed);
    const auto path = block_path(directory, digest);
    std::error_code status_error;
    if (!std::filesystem::exists(std::filesystem::symlink_status(path, status_error))) {
        const auto publication = publish_impl(path, bytes, limits, false, false, PayloadKind::content_block);
        if (!publication) {
            return digest;
        }
        if (publication->code != DocumentErrorCode::destination_exists) {
            return *publication;
        }
    }
    const auto existing = load_block(directory, digest, max_block_bytes);
    if (const auto* error = std::get_if<DocumentError>(&existing)) {
        return *error;
    }
    if (!std::ranges::equal(std::get<Bytes>(existing), bytes)) {
        return DocumentError{DocumentErrorCode::integrity_failure, 0, std::nullopt};
    }
    return digest;
}

}  // namespace

DocumentResult<Bytes> load_block(const std::filesystem::path& directory, const Sha256Digest& digest,
                                std::size_t max_block_bytes) {
    return detail::translate_document_result([&]() -> DocumentResult<Bytes> {
        const auto path = block_path(directory, digest);
        std::error_code status_error;
        if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, status_error))) {
            return io_error();
        }
        std::ifstream stream(path, std::ios::binary | std::ios::ate);
        const auto end = stream.tellg();
        if (end < 0) {
            return io_error();
        }
        const auto size = static_cast<std::uintmax_t>(end);
        Bytes bytes;
        if (size > max_block_bytes || size > bytes.max_size() ||
            size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        bytes.resize(static_cast<std::size_t>(size));
        if (!stream.seekg(0) || (!bytes.empty() && !stream.read(
                reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))) {
            return io_error();
        }
        const auto actual = sha256(bytes);
        if (const auto* error = std::get_if<TransformError>(&actual)) {
            return block_error(*error);
        }
        if (std::get<Sha256Digest>(actual) != digest) {
            return DocumentError{DocumentErrorCode::integrity_failure, 0, std::nullopt};
        }
        return bytes;
    });
}

DocumentResult<Sha256Digest> store_block(const std::filesystem::path& directory,
                                        std::span<const std::byte> bytes,
                                        std::size_t max_block_bytes) {
    return detail::translate_document_result([&]() -> DocumentResult<Sha256Digest> {
        return store_block_with_limits(directory, bytes, max_block_bytes, {});
    });
}

namespace {

template<class ReadBlock>
DocumentResult<BlockSnapshot> collect_snapshot(const std::filesystem::path& directory,
                                               std::uint64_t size, std::size_t block_bytes,
                                               const ReadLimits& limits, ReadBlock read) {
    detail::context_checkpoint(limits.context);
    const auto count = size / block_bytes + (size % block_bytes != 0);
    BlockSnapshot snapshot{size, block_bytes, {}, {}};
    if (count > limits.max_fields || count > snapshot.blocks.max_size()) {
        return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
    }
    OperationContext::AllocationLease alloc_lease;
    if (limits.context) {
        auto [alloc_status, acquired] = OperationContext::AllocationLease::acquire(
            limits.context, count * sizeof(Sha256Digest));
        detail::require_status(alloc_status);
        alloc_lease = std::move(acquired);
    }
    snapshot.blocks.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t offset = 0; offset < size;) {
        detail::context_checkpoint(limits.context, offset);
        const auto length = static_cast<std::size_t>(std::min<std::uint64_t>(block_bytes, size - offset));
        const auto input = read(offset, length);
        if (const auto* error = std::get_if<DocumentError>(&input)) {
            return *error;
        }
        const auto stored = store_block_with_limits(
            directory, std::get<std::span<const std::byte>>(input), block_bytes, limits);
        if (const auto* error = std::get_if<DocumentError>(&stored)) {
            return *error;
        }
        snapshot.blocks.push_back(std::get<Sha256Digest>(stored));
        offset += length;
    }
    const auto root = merkle_root(snapshot.blocks);
    if (const auto* error = std::get_if<TransformError>(&root)) {
        return block_error(*error);
    }
    snapshot.merkle = std::get<Sha256Digest>(root);
    return snapshot;
}

}  // namespace

DocumentResult<BlockSnapshot> store_block_snapshot(
    const std::filesystem::path& directory, std::span<const std::byte> document,
    std::size_t block_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<BlockSnapshot> {
        detail::context_checkpoint(limits.context);
        if (block_bytes == 0) {
            return DocumentError{DocumentErrorCode::invalid_width, 0, std::nullopt};
        }
        const auto count = document.size() / block_bytes + (document.size() % block_bytes != 0);
        if (count > limits.max_fields) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        const auto opened = DocumentReader::open_memory(document, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
            return *error;
        }
        return collect_snapshot(directory, document.size(), block_bytes, limits,
            [document](std::uint64_t offset, std::size_t length) -> DocumentResult<std::span<const std::byte>> {
                return document.subspan(static_cast<std::size_t>(offset), length);
            });
    });
}

DocumentResult<BlockSnapshot> store_block_snapshot_file(
    const std::filesystem::path& directory, const std::filesystem::path& source,
    std::size_t block_bytes, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<BlockSnapshot> {
        detail::context_checkpoint(limits.context);
        if (block_bytes == 0) {
            return DocumentError{DocumentErrorCode::invalid_width, 0, std::nullopt};
        }
        std::error_code status;
        if (!std::filesystem::is_regular_file(source, status)) {
            return io_error();
        }
        const auto opened = DocumentReader::open_file(source, limits);
        if (const auto* error = std::get_if<DocumentError>(&opened)) {
            return *error;
        }
        const auto& document = std::get<DocumentReader>(opened);
        const auto size = document.info().file_bytes;
        if (size / block_bytes + (size % block_bytes != 0) > limits.max_fields) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        if (const auto error = document.validate_all()) {
            return *error;
        }
        std::ifstream input(source, std::ios::binary | std::ios::ate);
        const auto end = input.tellg();
        if (end < 0 || static_cast<std::uint64_t>(end) != size || !input.seekg(0)) {
            return io_error();
        }
        Bytes buffer;
        const auto capacity = std::min<std::uint64_t>(block_bytes, size);
        if (capacity > buffer.max_size() || capacity > detail::max_stream_transfer) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        return collect_snapshot(directory, size, block_bytes, limits,
            [&](std::uint64_t offset, std::size_t length) -> DocumentResult<std::span<const std::byte>> {
                buffer.resize(length);
                if (const auto error = detail::read_exact(input, offset, buffer)) {
                    return *error;
                }
                return std::span<const std::byte>{buffer};
            });
    });
}

std::optional<DocumentError> restore_block_snapshot(
    const std::filesystem::path& directory, const BlockSnapshot& snapshot,
    const std::filesystem::path& target, std::size_t max_output_bytes, ReadLimits limits) {
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(limits.context);
        if (snapshot.block_bytes == 0 || snapshot.logical_bytes == 0 ||
            snapshot.blocks.size() != snapshot.logical_bytes / snapshot.block_bytes +
                                      (snapshot.logical_bytes % snapshot.block_bytes != 0)) {
            return DocumentError{DocumentErrorCode::invalid_structure, 0, std::nullopt};
        }
        if (snapshot.logical_bytes > max_output_bytes || snapshot.logical_bytes > limits.max_file_bytes ||
            snapshot.blocks.size() > limits.max_fields) {
            return DocumentError{DocumentErrorCode::resource_limit, 0, std::nullopt};
        }
        const auto root = merkle_root(snapshot.blocks);
        if (const auto* error = std::get_if<TransformError>(&root)) {
            return block_error(*error);
        }
        if (std::get<Sha256Digest>(root) != snapshot.merkle) {
            return DocumentError{DocumentErrorCode::integrity_failure, 0, std::nullopt};
        }
        if (!valid_destination(target)) {
            return io_error();
        }
        const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
        TemporaryFile staged;
        if (const auto error = write_temp(parent, {}, staged, limits.context)) {
            return error;
        }
        std::ostream output(&staged);
        if (!output) {
            return io_error();
        }
        std::uint64_t offset = 0;
        for (const auto& digest : snapshot.blocks) {
            detail::context_checkpoint(limits.context, offset);
            const auto length = static_cast<std::size_t>(
                std::min<std::uint64_t>(snapshot.block_bytes, snapshot.logical_bytes - offset));
            const auto block = load_block(directory, digest, length);
            if (const auto* error = std::get_if<DocumentError>(&block)) {
                return *error;
            }
            const auto& bytes = std::get<Bytes>(block);
            if (bytes.size() != length) {
                return DocumentError{DocumentErrorCode::integrity_failure, offset, std::nullopt};
            }
            if (limits.context) {
                detail::require_status(staged.temp_lease.add(bytes.size()), offset);
            }
            if (const auto error = detail::write_exact(output, offset, bytes)) {
                return error;
            }
            offset += length;
        }
        if (!output || !staged.finish()) {
            return io_error(offset);
        }
        {
            const auto opened = DocumentReader::open_file(staged.path, limits);
            if (const auto* error = std::get_if<DocumentError>(&opened)) {
                return *error;
            }
            if (const auto error = std::get<DocumentReader>(opened).validate_all()) {
                return error;
            }
        }
        if (const auto error = move_staged(staged, target, false, offset, limits.context)) {
            return error;
        }
        return std::nullopt;
    });
}

}  // namespace ddm
