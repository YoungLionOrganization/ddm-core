// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/document.hpp"

#include <filesystem>
#include <ios>
#include <new>
#include <stdexcept>

namespace ddm::detail {

[[nodiscard]] inline DocumentErrorCode from_operation_status(OperationStatus status) noexcept {
    return status == OperationStatus::cancelled ? DocumentErrorCode::cancelled
                                                : DocumentErrorCode::resource_limit;
}

inline void require_status(OperationStatus status, std::uint64_t offset = 0,
                           std::optional<std::uint64_t> field_id = std::nullopt) {
    if (status != OperationStatus::ok) {
        throw DocumentError{from_operation_status(status), offset, field_id};
    }
}

inline void context_checkpoint(const std::shared_ptr<OperationContext>& context,
                               std::uint64_t offset = 0,
                               std::optional<std::uint64_t> field_id = std::nullopt) {
    if (context) {
        require_status(context->checkpoint(), offset, field_id);
    }
}

template<class Fn>
auto translate_document_result(Fn&& fn, std::uint64_t offset = 0)
    -> decltype(fn()) {
    using Result = decltype(fn());
    try {
        return fn();
    } catch (const DocumentError& error) {
        return Result{error};
    } catch (const std::bad_alloc&) {
        return Result{DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt}};
    } catch (const std::length_error&) {
        return Result{DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt}};
    } catch (const std::filesystem::filesystem_error&) {
        return Result{DocumentError{DocumentErrorCode::io_error, offset, std::nullopt}};
    } catch (const std::ios_base::failure&) {
        return Result{DocumentError{DocumentErrorCode::io_error, offset, std::nullopt}};
    }
}

template<class Fn>
std::optional<DocumentError> translate_optional_error(Fn&& fn, std::uint64_t offset = 0) noexcept {
    try {
        return fn();
    } catch (const DocumentError& error) {
        return error;
    } catch (const std::bad_alloc&) {
        return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
    } catch (const std::length_error&) {
        return DocumentError{DocumentErrorCode::resource_limit, offset, std::nullopt};
    } catch (const std::filesystem::filesystem_error&) {
        return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
    } catch (const std::ios_base::failure&) {
        return DocumentError{DocumentErrorCode::io_error, offset, std::nullopt};
    }
}

}  // namespace ddm::detail
