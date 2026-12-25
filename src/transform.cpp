// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/transform.hpp"

#include <algorithm>
#include <limits>
#include <istream>
#include <optional>
#include <memory>

#ifdef DDM_WITH_ZSTD
#include <zstd.h>
#include <zstd_errors.h>
#endif

#ifdef DDM_WITH_OPENSSL
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

namespace ddm {

std::uint32_t crc32c(std::span<const std::byte> bytes) noexcept {
    static constexpr auto table = [] {
        std::array<std::uint32_t, 256> entries{};
        for (std::uint32_t i = 0; i < entries.size(); ++i) {
            auto remainder = i;
            for (unsigned bit = 0; bit < 8; ++bit) {
                remainder = (remainder >> 1) ^ ((remainder & 1u) ? 0x82f63b78u : 0u);
            }
            entries[i] = remainder;
        }
        return entries;
    }();
    std::uint32_t result = 0xffffffffu;
    for (const auto value : bytes) {
        result = (result >> 8) ^ table[(result ^ std::to_integer<unsigned>(value)) & 0xffu];
    }
    return ~result;
}

TransformResult<Sha256Digest> sha256([[maybe_unused]] std::span<const std::byte> bytes) {
#ifdef DDM_WITH_OPENSSL
    Sha256Digest result{};
    unsigned size = 0;
    if (EVP_Digest(bytes.data(), bytes.size(), reinterpret_cast<unsigned char*>(result.data()),
                   &size, EVP_sha256(), nullptr) != 1 || size != result.size()) {
        return TransformError::provider_failure;
    }
    return result;
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<Sha256Digest> sha256_stream(
    [[maybe_unused]] std::istream& input, [[maybe_unused]] std::uint64_t size) {
#ifdef DDM_WITH_OPENSSL
    const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!context || EVP_DigestInit_ex(context.get(), EVP_sha256(), nullptr) != 1) {
        return TransformError::provider_failure;
    }
    std::array<char, 64 * 1024> buffer;
    try {
        while (size != 0) {
            const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(size, buffer.size()));
            if (!input.read(buffer.data(), static_cast<std::streamsize>(count))) {
                return TransformError::invalid_input;
            }
            if (EVP_DigestUpdate(context.get(), buffer.data(), count) != 1) {
                return TransformError::provider_failure;
            }
            size -= count;
        }
    } catch (const std::ios_base::failure&) {
        return TransformError::invalid_input;
    }
    Sha256Digest result;
    unsigned written = 0;
    if (EVP_DigestFinal_ex(context.get(), reinterpret_cast<unsigned char*>(result.data()), &written) != 1 ||
        written != result.size()) {
        return TransformError::provider_failure;
    }
    return result;
#else
    return TransformError::provider_unavailable;
#endif
}

bool zstd_available() noexcept {
#ifdef DDM_WITH_ZSTD
    return true;
#else
    return false;
#endif
}

bool aes_gcm_available() noexcept {
#ifdef DDM_WITH_OPENSSL
    return true;
#else
    return false;
#endif
}

TransformResult<std::vector<std::byte>> compress_zstd(
    [[maybe_unused]] std::span<const std::byte> input, [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_ZSTD
    const auto bound = ZSTD_compressBound(input.size());
    if (bound == 0 || max_output_bytes == 0) {
        return TransformError::resource_limit;
    }
    std::vector<std::byte> output;
    output.resize(std::min({bound, max_output_bytes, output.max_size()}));
    const auto written = ZSTD_compress(output.data(), output.size(), input.data(), input.size(), 3);
    if (ZSTD_isError(written)) {
        return ZSTD_getErrorCode(written) == ZSTD_error_dstSize_tooSmall
            ? TransformError::resource_limit : TransformError::provider_failure;
    }
    output.resize(written);
    return output;
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<std::vector<std::byte>> decompress_zstd(
    [[maybe_unused]] std::span<const std::byte> input, [[maybe_unused]] std::size_t expected_bytes,
    [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_ZSTD
    std::vector<std::byte> output;
    if (expected_bytes > max_output_bytes || expected_bytes > output.max_size()) {
        return TransformError::resource_limit;
    }
    if (input.size() < 4 || input[0] != std::byte{0x28} || input[1] != std::byte{0xb5} ||
        input[2] != std::byte{0x2f} || input[3] != std::byte{0xfd}) {
        return TransformError::invalid_input;
    }
    const auto frame = ZSTD_findFrameCompressedSize(input.data(), input.size());
    if (ZSTD_isError(frame) || frame != input.size()) {
        return TransformError::invalid_input;
    }
    const auto size = ZSTD_getFrameContentSize(input.data(), input.size());
    if (size == ZSTD_CONTENTSIZE_ERROR ||
        (size != ZSTD_CONTENTSIZE_UNKNOWN && size != expected_bytes)) {
        return TransformError::invalid_input;
    }
    output.resize(expected_bytes);
    const auto read = ZSTD_decompress(output.data(), output.size(), input.data(), input.size());
    if (ZSTD_isError(read) || read != expected_bytes) {
        return TransformError::invalid_input;
    }
    return output;
#else
    return TransformError::provider_unavailable;
#endif
}

#ifdef DDM_WITH_OPENSSL
namespace {

using Cipher = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

const unsigned char* view(std::span<const std::byte> bytes) noexcept {
    return reinterpret_cast<const unsigned char*>(bytes.data());
}

bool fits_provider(std::size_t size, std::size_t aad_size, std::size_t limit) {
    const auto maximum = static_cast<std::size_t>(std::numeric_limits<int>::max());
    return size <= limit && size <= maximum && aad_size <= maximum &&
           size <= std::vector<std::byte>{}.max_size();
}

}  // namespace
#endif

TransformResult<AesGcmBlock> encrypt_aes256_gcm(
    [[maybe_unused]] std::span<const std::byte> plaintext, [[maybe_unused]] const Aes256Key& key,
    [[maybe_unused]] std::span<const std::byte> aad, [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_OPENSSL
    if (!fits_provider(plaintext.size(), aad.size(), max_output_bytes)) {
        return TransformError::resource_limit;
    }
    AesGcmBlock block{};
    block.ciphertext.resize(plaintext.size());
    Cipher cipher(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!cipher || RAND_bytes(reinterpret_cast<unsigned char*>(block.nonce.data()),
                             static_cast<int>(block.nonce.size())) != 1 ||
        EVP_EncryptInit_ex(cipher.get(), EVP_aes_256_gcm(), nullptr, view(key), view(block.nonce)) != 1) {
        return TransformError::provider_failure;
    }
    int size = 0;
    if (!aad.empty() &&
        EVP_EncryptUpdate(cipher.get(), nullptr, &size, view(aad), static_cast<int>(aad.size())) != 1) {
        return TransformError::provider_failure;
    }
    if (!plaintext.empty() &&
        (EVP_EncryptUpdate(cipher.get(), reinterpret_cast<unsigned char*>(block.ciphertext.data()),
                           &size, view(plaintext), static_cast<int>(plaintext.size())) != 1 ||
         size != static_cast<int>(plaintext.size()))) {
        return TransformError::provider_failure;
    }
    std::array<unsigned char, 16> tail{};
    if (EVP_EncryptFinal_ex(cipher.get(), tail.data(), &size) != 1 || size != 0 ||
        EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_GET_TAG,
                           static_cast<int>(block.tag.size()), block.tag.data()) != 1) {
        return TransformError::provider_failure;
    }
    return block;
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<std::vector<std::byte>> decrypt_aes256_gcm(
    [[maybe_unused]] const AesGcmBlock& block, [[maybe_unused]] const Aes256Key& key,
    [[maybe_unused]] std::span<const std::byte> aad, [[maybe_unused]] std::size_t max_output_bytes) {
#ifdef DDM_WITH_OPENSSL
    if (!fits_provider(block.ciphertext.size(), aad.size(), max_output_bytes)) {
        return TransformError::resource_limit;
    }
    Cipher cipher(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    auto tag = block.tag;
    if (!cipher || EVP_DecryptInit_ex(cipher.get(), EVP_aes_256_gcm(), nullptr,
                                      view(key), view(block.nonce)) != 1 ||
        EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_SET_TAG,
                           static_cast<int>(tag.size()), tag.data()) != 1) {
        return TransformError::provider_failure;
    }
    int size = 0;
    if (!aad.empty() &&
        EVP_DecryptUpdate(cipher.get(), nullptr, &size, view(aad), static_cast<int>(aad.size())) != 1) {
        return TransformError::provider_failure;
    }
    std::vector<std::byte> output(block.ciphertext.size());
    const auto discard = [&]() {
        if (!output.empty()) {
            OPENSSL_cleanse(output.data(), output.size());
        }
    };
    if (!block.ciphertext.empty() &&
        (EVP_DecryptUpdate(cipher.get(), reinterpret_cast<unsigned char*>(output.data()), &size,
                           view(block.ciphertext), static_cast<int>(block.ciphertext.size())) != 1 ||
         size != static_cast<int>(block.ciphertext.size()))) {
        discard();
        return TransformError::provider_failure;
    }
    std::array<unsigned char, 16> tail{};
    if (EVP_DecryptFinal_ex(cipher.get(), tail.data(), &size) != 1 || size != 0) {
        discard();
        return TransformError::authentication_failed;
    }
    return output;
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<Sha256Digest> merkle_root(std::span<const Sha256Digest> leaves) {
    const auto branch = [](const Sha256Digest& left, const Sha256Digest& right) {
        std::array<std::byte, 65> bytes{};
        bytes[0] = std::byte{1};
        std::ranges::copy(left, bytes.begin() + 1);
        std::ranges::copy(right, bytes.begin() + 33);
        return sha256(bytes);
    };
    std::array<Sha256Digest, std::numeric_limits<std::size_t>::digits> frontier{};
    std::size_t completed = 0;
    for (const auto& leaf : leaves) {
        std::array<std::byte, 33> bytes{};
        std::ranges::copy(leaf, bytes.begin() + 1);
        auto node = sha256(bytes);
        std::size_t height = 0;
        for (auto occupied = completed; (occupied & 1) != 0; occupied >>= 1, ++height) {
            if (const auto* error = std::get_if<TransformError>(&node)) {
                return *error;
            }
            node = branch(frontier[height], std::get<Sha256Digest>(node));
        }
        if (const auto* error = std::get_if<TransformError>(&node)) {
            return *error;
        }
        frontier[height] = std::get<Sha256Digest>(node);
        ++completed;
    }
    if (completed == 0) {
        return sha256({});
    }
    std::optional<Sha256Digest> right;
    for (std::size_t height = 0; completed != 0; completed >>= 1, ++height) {
        if ((completed & 1) == 0) {
            continue;
        }
        if (right) {
            const auto root = branch(frontier[height], *right);
            if (const auto* error = std::get_if<TransformError>(&root)) {
                return *error;
            }
            right = std::get<Sha256Digest>(root);
        } else {
            right = frontier[height];
        }
    }
    return *right;
}

struct Sha256Hasher::Impl {
#ifdef DDM_WITH_OPENSSL
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx{nullptr, EVP_MD_CTX_free};
    bool finished = false;
#endif
};

Sha256Hasher::Sha256Hasher(Sha256Hasher&& other) noexcept : impl_(other.impl_) {
    other.impl_ = nullptr;
}

Sha256Hasher& Sha256Hasher::operator=(Sha256Hasher&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = other.impl_;
        other.impl_ = nullptr;
    }
    return *this;
}

Sha256Hasher::~Sha256Hasher() {
    delete impl_;
}

TransformResult<Sha256Hasher> Sha256Hasher::create() {
#ifdef DDM_WITH_OPENSSL
    std::unique_ptr<Impl> impl;
    try {
        impl = std::make_unique<Impl>();
    } catch (const std::bad_alloc&) {
        return TransformError::resource_limit;
    }
    impl->ctx.reset(EVP_MD_CTX_new());
    if (!impl->ctx || EVP_DigestInit_ex(impl->ctx.get(), EVP_sha256(), nullptr) != 1) {
        return TransformError::provider_failure;
    }
    return Sha256Hasher(impl.release());
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<bool> Sha256Hasher::update([[maybe_unused]] std::span<const std::byte> bytes) {
    if (!impl_) {
        return TransformError::invalid_input;
    }
#ifdef DDM_WITH_OPENSSL
    if (impl_->finished) {
        return TransformError::invalid_input;
    }
    const auto chunk_limit = static_cast<std::size_t>(std::numeric_limits<int>::max());
    while (!bytes.empty()) {
        const auto chunk = bytes.first(std::min(bytes.size(), chunk_limit));
        if (EVP_DigestUpdate(impl_->ctx.get(), reinterpret_cast<const unsigned char*>(chunk.data()),
                             static_cast<int>(chunk.size())) != 1) {
            return TransformError::provider_failure;
        }
        bytes = bytes.subspan(chunk.size());
    }
    return true;
#else
    return TransformError::provider_unavailable;
#endif
}

TransformResult<Sha256Digest> Sha256Hasher::finish() {
    if (!impl_) {
        return TransformError::invalid_input;
    }
#ifdef DDM_WITH_OPENSSL
    if (impl_->finished) {
        return TransformError::invalid_input;
    }
    impl_->finished = true;
    Sha256Digest digest{};
    unsigned int size = 0;
    if (EVP_DigestFinal_ex(impl_->ctx.get(), reinterpret_cast<unsigned char*>(digest.data()), &size) != 1 ||
        size != digest.size()) {
        return TransformError::provider_failure;
    }
    return digest;
#else
    return TransformError::provider_unavailable;
#endif
}

}  // namespace ddm
