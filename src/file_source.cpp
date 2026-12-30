// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/storage.hpp"
#include "window_source.hpp"

namespace ddm {

struct FileSource::State {
    detail::WindowSource file;
    ReadLimits limits;
};

DocumentResult<FileSource> FileSource::open(const std::filesystem::path& path, ReadLimits limits) {
    return detail::translate_document_result([&]() -> DocumentResult<FileSource> {
        detail::context_checkpoint(limits.context);
#ifdef DDM_DISABLE_MMAP
        limits.mapping_window_bytes = 0;
#endif
        auto state = std::make_shared<State>();
        if (path.native().find(std::filesystem::path::value_type{}) != std::filesystem::path::string_type::npos ||
            !state->file.open(path, limits.mapping_window_bytes)) {
            return DocumentError{DocumentErrorCode::io_error, 0, {}};
        }
        const auto length = state->file.size();
        if (length > limits.max_file_bytes) return DocumentError{DocumentErrorCode::resource_limit, 0, {}};
        state->limits = std::move(limits);
        return FileSource(std::move(state), 0, length);
    });
}

bool FileSource::is_mapped() const {
    return state_ && state_->file.mapped();
}

DocumentResult<FileSource> FileSource::section(std::uint64_t offset, std::uint64_t length) const noexcept {
    if (!state_) return DocumentError{DocumentErrorCode::io_error, origin_, {}};
    if (offset > length_ || length > length_ - offset) {
        return DocumentError{DocumentErrorCode::truncated_input, origin_ + length_, {}};
    }
    return FileSource(state_, origin_ + offset, length);
}

std::optional<DocumentError> FileSource::read_at(
    std::uint64_t offset, std::span<std::byte> destination) const {
    const auto range = section(offset, destination.size());
    if (const auto* error = std::get_if<DocumentError>(&range)) return *error;
    const auto absolute = std::get<FileSource>(range).origin();
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        const auto& limits = state_->limits;
        if (limits.context) detail::require_status(limits.context->charge_input(destination.size()), absolute);
        if (!destination.empty()) state_->file.read(absolute, destination, limits);
        return std::nullopt;
    }, absolute);
}

}  // namespace ddm
