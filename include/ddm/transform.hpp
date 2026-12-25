// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <span>
#include <variant>
#include <vector>

namespace ddm {

enum class TransformError {
    provider_unavailable,
    resource_limit,
    invalid_input,
    authentication_failed,
    provider_failure,
};

template<class T>
using TransformResult = std::variant<T, TransformError>;

[[nodiscard]] std::uint32_t crc32c(std::span<const std::byte> bytes) noexcept;
[[nodiscard]] bool zstd_available() noexcept;
[[nodiscard]] bool aes_gcm_available() noexcept;

[[nodiscard]] TransformResult<std::vector<std::byte>> compress_zstd(
    std::span<const std::byte> input, std::size_t max_output_bytes);

[[nodiscard]] TransformResult<std::vector<std::byte>> decompress_zstd(
    std::span<const std::byte> input, std::size_t expected_bytes, std::size_t max_output_bytes);

using Sha256Digest = std::array<std::byte, 32>;
[[nodiscard]] TransformResult<Sha256Digest> sha256(std::span<const std::byte> bytes);
// Consume exactly size bytes from the current stream position.
[[nodiscard]] TransformResult<Sha256Digest> sha256_stream(std::istream& input, std::uint64_t size);

// Incremental SHA-256 hasher for streaming digests without buffering full payloads.
class Sha256Hasher {
public:
    Sha256Hasher(Sha256Hasher&& other) noexcept;
    Sha256Hasher& operator=(Sha256Hasher&& other) noexcept;
    Sha256Hasher(const Sha256Hasher&) = delete;
    Sha256Hasher& operator=(const Sha256Hasher&) = delete;
    ~Sha256Hasher();

    [[nodiscard]] static TransformResult<Sha256Hasher> create();
    [[nodiscard]] TransformResult<bool> update(std::span<const std::byte> bytes);
    [[nodiscard]] TransformResult<Sha256Digest> finish();

private:
    struct Impl;
    explicit Sha256Hasher(Impl* impl) noexcept : impl_(impl) {}
    Impl* impl_ = nullptr;
};

// Merkle root over ordered content digests. Uses SHA256(0x00 || digest)
// for leaves, SHA256(0x01 || left || right) for branches, and SHA256(empty)
// for the empty tree. An incomplete subtree is promoted without padding.
[[nodiscard]] TransformResult<Sha256Digest> merkle_root(std::span<const Sha256Digest> leaves);

using Aes256Key = std::array<std::byte, 32>;

struct AesGcmBlock {
    std::array<std::byte, 12> nonce;
    std::array<std::byte, 16> tag;
    std::vector<std::byte> ciphertext;
};

// Nonces come from the provider's cryptographic RNG. Callers own key
// management, AAD selection and per-key usage limits.
[[nodiscard]] TransformResult<AesGcmBlock> encrypt_aes256_gcm(
    std::span<const std::byte> plaintext, const Aes256Key& key,
    std::span<const std::byte> aad, std::size_t max_output_bytes);

[[nodiscard]] TransformResult<std::vector<std::byte>> decrypt_aes256_gcm(
    const AesGcmBlock& block, const Aes256Key& key,
    std::span<const std::byte> aad, std::size_t max_output_bytes);

}  // namespace ddm
