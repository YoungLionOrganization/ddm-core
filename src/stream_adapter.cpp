// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/storage.hpp"
#include "error_boundary.hpp"
#include "stream_io.hpp"

#include <type_traits>

namespace ddm {

std::optional<DocumentError> StreamCursor::seek(std::uint64_t offset) noexcept {
    using enum DocumentErrorCode;
    if (!random_access()) return DocumentError{unsupported_feature, offset, {}};
    if (options_.extent && offset > *options_.extent) {
        return DocumentError{input_ ? truncated_input : resource_limit, *options_.extent, {}};
    }
    if (offset > detail::max_stream_seek) return DocumentError{resource_limit, offset, {}};
    if (options_.context) {
        const auto status = options_.context->checkpoint();
        if (status != OperationStatus::ok) return DocumentError{detail::from_operation_status(status), offset, {}};
    }
    uncertain_ = true;
    try {
        const std::streampos target{static_cast<std::streamoff>(offset)};
        if (buffer_.pubseekpos(target, input_ ? std::ios::in : std::ios::out) != target) {
            return DocumentError{io_error, offset, {}};
        }
    } catch (const std::bad_alloc&) {
        return DocumentError{resource_limit, offset, {}};
    } catch (...) {
        return DocumentError{io_error, offset, {}};
    }
    uncertain_ = false;
    position_ = offset;
    return {};
}

template<class Byte>
StreamTransfer StreamCursor::transfer(std::span<Byte> bytes) noexcept {
    using enum DocumentErrorCode;
    constexpr bool writing = std::is_const_v<Byte>;
    const auto start = position_;
    const auto fail = [&](DocumentErrorCode code) {
        return StreamTransfer{DocumentError{code, position_, {}}, position_ - start};
    };
    if (uncertain_) return fail(io_error);
    if (bytes.size() > detail::max_stream_offset - position_) return fail(resource_limit);
    if (options_.extent && position_ + bytes.size() > *options_.extent) {
        return {DocumentError{writing ? resource_limit : truncated_input, *options_.extent, {}}, 0};
    }
    const auto& context = options_.context;
    if (context) {
        const auto status = writing ? context->charge_output(bytes.size()) : context->charge_input(bytes.size());
        if (status != OperationStatus::ok) return fail(detail::from_operation_status(status));
    }
    while (!bytes.empty()) {
        if (context) {
            const auto status = context->checkpoint();
            if (status != OperationStatus::ok) return fail(detail::from_operation_status(status));
        }
        const auto count = static_cast<std::streamsize>(
            std::min<std::uintmax_t>({bytes.size(), detail::max_stream_transfer, 65536}));
        std::streamsize done = 0;
        // A throwing buffer may have advanced without reporting its count.
        uncertain_ = true;
        try {
            if constexpr (writing) done = buffer_.sputn(reinterpret_cast<const char*>(bytes.data()), count);
            else done = buffer_.sgetn(reinterpret_cast<char*>(bytes.data()), count);
        } catch (const std::bad_alloc&) {
            return fail(resource_limit);
        } catch (...) {
            return fail(io_error);
        }
        if (done < 0 || done > count) return fail(io_error);
        uncertain_ = false;
        if (!done) return fail(writing ? io_error : truncated_input);
        position_ += static_cast<std::uint64_t>(done);
        bytes = bytes.subspan(static_cast<std::size_t>(done));
    }
    return {std::nullopt, position_ - start};
}

StreamTransfer StreamSource::read_exact(std::span<std::byte> bytes) noexcept {
    return transfer(bytes);
}

StreamTransfer StreamSink::write_exact(std::span<const std::byte> bytes) noexcept {
    return transfer(bytes);
}

}  // namespace ddm
