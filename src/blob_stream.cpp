// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/blob_stream.hpp"
#include "ddm/storage.hpp"

#include <type_traits>
#include "blob_codec.hpp"
#include "error_boundary.hpp"
#include "stream_io.hpp"
#include "header.hpp"

#include "ddm/binary.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <istream>
#include <limits>
#include <new>
#include <ostream>

namespace ddm {
namespace {

using Code = DocumentErrorCode;

using detail::max_stream_offset;
using detail::max_stream_transfer;

[[noreturn]] void fail(Code code, std::uint64_t offset) {
    throw DocumentError{code, offset, std::nullopt};
}

void append(std::ostream& output, std::uint64_t& offset, std::span<const std::byte> bytes) {
    if (const auto error = detail::write_exact(output, offset, bytes)) {
        throw *error;
    }
    offset += bytes.size();
}

void append(StreamSink& output, std::uint64_t& offset, std::span<const std::byte> bytes) {
    if (auto error = output.write_exact(bytes).error) throw *error;
    offset += bytes.size();
}

void require_eof(std::istream& input, std::uint64_t offset) {
    auto next = std::istream::traits_type::eof();
    try {
        next = input.peek();
    } catch (const std::bad_alloc&) {
        fail(Code::resource_limit, offset);
    } catch (...) {
        if (input.bad() || !input.eof()) {
            fail(Code::io_error, offset);
        }
    }
    if (next != std::istream::traits_type::eof()) {
        fail(Code::invalid_structure, offset);
    }
    if (input.bad() || !input.eof()) {
        fail(Code::io_error, offset);
    }
}

void write_number(BinaryWriter& writer, std::size_t width, std::uint64_t value, std::uint64_t offset) {
    if (writer.write_uint_le(width, value) != BinaryError::none) {
        fail(Code::invalid_width, offset);
    }
}

template<class T>
T require_transform(TransformResult<T> result, std::uint64_t offset) {
    if (const auto* error = std::get_if<TransformError>(&result)) {
        fail(*error == TransformError::provider_unavailable ? Code::provider_unavailable
            : *error == TransformError::resource_limit ? Code::resource_limit : Code::integrity_failure,
            offset);
    }
    return std::get<T>(std::move(result));
}

template<class Input, class Output>
std::optional<DocumentError> write_stream(
    Input& input, Output& output, std::uint64_t logical_size,
    std::size_t chunk_size, CompressionCodec codec, const detail::BlobSeal* seal,
    std::uint64_t max_output_bytes, const std::shared_ptr<OperationContext>& context,
    std::optional<Sha256Digest>* digest = nullptr) {
    std::uint64_t output_offset = 0;
    return detail::translate_optional_error([&]() -> std::optional<DocumentError> {
        detail::context_checkpoint(context, 0);
        if (chunk_size == 0 || (seal && logical_size == 0)) {
            fail(Code::invalid_structure, 0);
        }
        constexpr bool adapted = std::is_same_v<Input, StreamSource>;
        if constexpr (!adapted) {
            if (!input || !output) fail(Code::io_error, 0);
        }
        const auto wire_id = detail::blob_codec_id(codec);
        if (!wire_id) {
            fail(Code::unsupported_feature, 0);
        }
        const bool compressed = codec != CompressionCodec::none;
        if ((seal && !aes_gcm_available()) || (logical_size != 0 && !compression_available(codec))) {
            fail(Code::provider_unavailable, 0);
        }

        const auto max_chunk = std::min<std::uint64_t>(chunk_size, logical_size);
        std::uint64_t chunk_count = 0;
        if (checked_ceil_div<std::uint64_t>(logical_size, chunk_size, chunk_count) != BinaryError::none) {
            fail(Code::invalid_structure, 0);
        }
        // A compressed frame may be larger than its logical chunk.
        const auto length_width = compressed && chunk_count != 0 ? std::size_t{8}
            : min_uint_width(std::max(max_chunk, chunk_count));
        const auto blob_metadata_size = seal ? seal->identity.size() + sizeof(seal->key_id) : 0;
        const auto prefix_size = 17 + 2 * length_width + blob_metadata_size;
        const auto chunk_header_size = 5 + 2 * length_width;
        const auto chunk_overhead = chunk_header_size + (seal ? detail::blob_auth_overhead : 0);
        const auto minimum_payload = compressed ? chunk_count : logical_size;
        std::uint64_t chunk_min_total = 0;
        std::uint64_t total_min = 0;
        if (checked_mul<std::uint64_t>(chunk_count, chunk_overhead, chunk_min_total) != BinaryError::none ||
            checked_add<std::uint64_t>(prefix_size, minimum_payload, total_min) != BinaryError::none ||
            checked_add<std::uint64_t>(total_min, chunk_min_total, total_min) != BinaryError::none ||
            total_min > max_output_bytes) {
            fail(Code::resource_limit, 0);
        }

        std::optional<Sha256Hasher> hasher;
        if (digest) hasher.emplace(require_transform(Sha256Hasher::create(), 0));
        std::vector<std::byte> chunk;
        std::size_t chunk_alloc = 0;
        if (max_chunk > max_stream_transfer || narrow_to_size(max_chunk, chunk_alloc) != BinaryError::none ||
            chunk_alloc > chunk.max_size() ||
            (seal && !compressed && max_chunk > static_cast<unsigned>(std::numeric_limits<int>::max()))) {
            fail(Code::resource_limit, 0);
        }
        auto [chunk_status, chunk_lease] = OperationContext::AllocationLease::acquire(context, chunk_alloc);
        detail::require_status(chunk_status, 0);
        chunk.resize(chunk_alloc);
        if constexpr (!adapted) {
            if (chunk.empty()) require_eof(input, 0);
        }
        if (context && !adapted) {
            detail::require_status(context->charge_output(prefix_size), 0);
        }

        std::array<std::byte, 57> prefix{};
        if (const auto problem = detail::write_bootstrap(
                std::span{prefix}.first<detail::bootstrap_size>(), {1, 1}, Profile::blob, RootKind::list,
                MetadataWidths{1, 1, length_width, 1, 1},
                static_cast<std::uint16_t>(detail::bootstrap_size + length_width))) {
            throw *problem;
        }
        BinaryWriter prefix_writer(std::span{prefix}.subspan(detail::bootstrap_size));
        write_number(prefix_writer, length_width, 0, 0);
        write_number(prefix_writer, 1, seal ? 13 : 10, 0);
        write_number(prefix_writer, length_width, chunk_count, 0);
        if (seal) {
            if (prefix_writer.write_bytes(seal->identity) != BinaryError::none) {
                fail(Code::invalid_width, 0);
            }
            write_number(prefix_writer, 8, seal->key_id, 0);
        }
        append(output, output_offset, std::span{prefix}.first(prefix_size));

        for (std::uint64_t logical_offset = 0; logical_offset < logical_size;) {
            detail::context_checkpoint(context, output_offset);
            const auto size = std::min(max_chunk, logical_size - logical_offset);
            const auto bytes = std::span{chunk}.first(static_cast<std::size_t>(size));
            if constexpr (adapted) {
                if (auto error = input.read_exact(bytes).error) throw *error;
            } else {
                if (auto error = detail::read_exact(input, logical_offset, bytes)) throw *error;
                if (context) detail::require_status(context->charge_input(size), output_offset);
                if (size == logical_size - logical_offset) require_eof(input, logical_size);
            }

            if (hasher) {
                if (context) detail::require_status(context->charge_work(size), output_offset);
                require_transform(hasher->update(bytes), output_offset);
            }
            if (max_output_bytes - output_offset < chunk_overhead) {
                fail(Code::resource_limit, output_offset);
            }
            const auto remaining = max_output_bytes - output_offset - chunk_overhead;
            std::vector<std::byte> frame;
            std::span<const std::byte> stored = bytes;
            OperationContext::AllocationLease transform_lease;
            if (compressed) {
                if (context) {
                    detail::require_status(context->charge_work(size), output_offset);
                }
                const auto budget = std::min<std::uintmax_t>({remaining, max_stream_transfer, frame.max_size()});
                frame = require_transform(compress(codec, bytes, static_cast<std::size_t>(budget)),
                                          output_offset);
                if (context) {
                    auto [frame_status, acquired] =
                        OperationContext::AllocationLease::acquire(context, frame.capacity());
                    detail::require_status(frame_status, output_offset);
                    transform_lease = std::move(acquired);
                }
                stored = frame;
            }

            AesGcmBlock block;
            OperationContext::AllocationLease cipher_lease;
            if (seal) {
                if (context) {
                    detail::require_status(context->charge_work(stored.size()), output_offset);
                    auto [cipher_status, acquired] =
                        OperationContext::AllocationLease::acquire(context, stored.size());
                    detail::require_status(cipher_status, output_offset);
                    cipher_lease = std::move(acquired);
                }
                const auto aad = detail::blob_aad(seal->identity, *wire_id, seal->key_id, chunk_count,
                                                  logical_offset, stored.size(), size);
                const auto budget = static_cast<std::size_t>(std::min<std::uintmax_t>(remaining, stored.size()));
                auto encrypted = encrypt_aes256_gcm(stored, seal->key, aad, budget);
                if (const auto* error = std::get_if<TransformError>(&encrypted)) {
                    fail(*error == TransformError::provider_unavailable ? Code::provider_unavailable
                        : *error == TransformError::resource_limit ? Code::resource_limit : Code::integrity_failure,
                        output_offset);
                }
                block = std::get<AesGcmBlock>(std::move(encrypted));
                stored = block.ciphertext;
            }

            const auto chunk_total = chunk_header_size + (seal ? detail::blob_auth_overhead : 0) + stored.size();
            if (context && !adapted) {
                detail::require_status(context->charge_output(chunk_total), output_offset);
            }

            std::array<std::byte, 21> header{};
            BinaryWriter writer(header);
            write_number(writer, 1, *wire_id, output_offset);
            write_number(writer, length_width, stored.size(), output_offset);
            write_number(writer, length_width, size, output_offset);
            write_number(writer, 4, crc32c(stored), output_offset);
            append(output, output_offset, std::span{header}.first(chunk_header_size));
            if (seal) {
                append(output, output_offset, block.nonce);
                append(output, output_offset, block.tag);
            }
            append(output, output_offset, stored);
            logical_offset += size;
        }
        if (hasher) *digest = require_transform(hasher->finish(), output_offset);
        return std::nullopt;
    });
}

}  // namespace

std::optional<DocumentError> write_blob_stream(
    StreamSource& input, StreamSink& output, std::uint64_t logical_size,
    std::size_t chunk_size, bool compress) {
    const auto result = write_blob_stream_exact(input, output, logical_size, chunk_size,
                                                compress ? CompressionCodec::zstd : CompressionCodec::none);
    if (const auto* error = std::get_if<DocumentError>(&result)) return *error;
    return std::nullopt;
}

DocumentResult<BlobStreamReport> write_blob_stream_exact(
    StreamSource& input, StreamSink& output, std::uint64_t logical_size,
    std::size_t chunk_size, CompressionCodec codec, bool hash_logical) {
    const auto context = input.operation_context();
    if (context != output.operation_context()) return DocumentError{Code::invalid_structure, 0, {}};
    const auto start = input.position();
    const auto base = output.position();
    std::optional<Sha256Digest> digest;
    if (auto error = write_stream(input, output, logical_size, chunk_size, codec, nullptr,
                                  max_stream_offset, context, hash_logical ? &digest : nullptr)) {
        return *error;
    }
    return BlobStreamReport{input.position() - start, output.position() - base, digest};
}

std::optional<DocumentError> write_blob_stream_with_codec(
    std::istream& input, std::ostream& output, std::uint64_t logical_size,
    std::size_t chunk_size, CompressionCodec codec,
    std::shared_ptr<OperationContext> context) {
    return write_stream(input, output, logical_size, chunk_size, codec, nullptr, max_stream_offset, context);
}

std::optional<DocumentError> write_authenticated_blob_stream(
    std::istream& input, std::ostream& output, std::uint64_t logical_size,
    std::size_t chunk_size, const BlobIdentity& identity, std::uint64_t key_id,
    const Aes256Key& key, CompressionCodec codec, std::uint64_t max_output_bytes,
    std::shared_ptr<OperationContext> context) {
    const detail::BlobSeal seal{identity, key, key_id};
    return write_stream(input, output, logical_size, chunk_size, codec, &seal, max_output_bytes, context);
}

std::optional<DocumentError> write_blob_stream(std::istream& input, std::ostream& output,
                                              std::uint64_t logical_size, std::size_t chunk_size,
                                              bool compress,
                                              std::shared_ptr<OperationContext> context) {
    return write_blob_stream_with_codec(input, output, logical_size, chunk_size,
                                        compress ? CompressionCodec::zstd : CompressionCodec::none,
                                        std::move(context));
}

}  // namespace ddm
