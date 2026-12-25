// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/transform.hpp"

#include <cstdlib>
#include <sstream>
#include <string_view>

bool test_merkle() {
    using B = std::byte;
    std::array<ddm::Sha256Digest, 3> leaves{};
    leaves[1].fill(B{1});
    leaves[2].fill(B{2});
    const auto root = ddm::merkle_root(leaves);
    if (!ddm::aes_gcm_available()) {
        return std::get<ddm::TransformError>(root) == ddm::TransformError::provider_unavailable;
    }
    constexpr ddm::Sha256Digest expected{
        B{0xba}, B{0x8d}, B{0x94}, B{0xb7}, B{0xfb}, B{0xce}, B{0xca}, B{0xe7},
        B{0xb8}, B{0x1c}, B{0x4c}, B{0x80}, B{0x57}, B{0x4f}, B{0xe2}, B{0x47},
        B{0x34}, B{0xa6}, B{0x91}, B{0x7b}, B{0xf9}, B{0xc1}, B{0xec}, B{0xd6},
        B{0x6f}, B{0xf3}, B{0xe0}, B{0xc3}, B{0x4e}, B{0xad}, B{0x46}, B{0x20},
    };
    std::swap(leaves[0], leaves[1]);
    return std::get<ddm::Sha256Digest>(root) == expected &&
           std::get<ddm::Sha256Digest>(ddm::merkle_root(leaves)) != expected &&
           ddm::merkle_root({}) == ddm::sha256({});
}

int main() {
    const std::string content(160000, 'x');
    std::istringstream stream(content + "tail");
    const auto stream_digest = ddm::sha256_stream(stream, content.size());
    if (stream_digest != ddm::sha256(std::as_bytes(std::span{content}))) {
        return EXIT_FAILURE;
    }
    if (ddm::aes_gcm_available()) {
        if (stream.peek() != 't' ||
            ddm::sha256_stream(stream, 5) != ddm::TransformResult<ddm::Sha256Digest>{ddm::TransformError::invalid_input}) {
            return EXIT_FAILURE;
        }
    }

    if (!test_merkle()) {
        return EXIT_FAILURE;
    }
    const std::string_view text = "123456789";
    const auto input = std::as_bytes(std::span{text.data(), text.size()});
    const std::vector expected(input.begin(), input.end());
    if (ddm::crc32c(input) != 0xe3069283u) {
        return EXIT_FAILURE;
    }
    // Compare every prefix against the bit-at-a-time Castagnoli recurrence.
    std::array<std::byte, 256> sequence{};
    std::uint32_t reference = 0xffffffffu;
    if (ddm::crc32c({}) != 0) {
        return EXIT_FAILURE;
    }
    for (std::size_t i = 0; i < sequence.size(); ++i) {
        sequence[i] = static_cast<std::byte>(i);
        reference ^= static_cast<std::uint32_t>(i);
        for (unsigned bit = 0; bit < 8; ++bit) {
            reference = (reference >> 1) ^ ((reference & 1u) ? 0x82f63b78u : 0u);
        }
        if (ddm::crc32c(std::span{sequence}.first(i + 1)) != ~reference) {
            return EXIT_FAILURE;
        }
    }
    if (ddm::zstd_available()) {
        auto frame = std::get<std::vector<std::byte>>(ddm::compress_zstd(input, 1024));
        if (std::get<std::vector<std::byte>>(ddm::decompress_zstd(frame, input.size(), 1024)) != expected ||
            std::get<ddm::TransformError>(ddm::decompress_zstd(frame, input.size(), 4)) !=
                ddm::TransformError::resource_limit) {
            return EXIT_FAILURE;
        }
        frame.push_back(std::byte{0});
        if (std::get<ddm::TransformError>(ddm::decompress_zstd(frame, input.size(), 1024)) !=
            ddm::TransformError::invalid_input) {
            return EXIT_FAILURE;
        }
    } else if (std::get<ddm::TransformError>(ddm::compress_zstd(input, 1024)) !=
               ddm::TransformError::provider_unavailable) {
        return EXIT_FAILURE;
    }

    const ddm::Aes256Key key{};
    if (ddm::aes_gcm_available()) {
        constexpr std::array context{std::byte{0xab}};
        auto block = std::get<ddm::AesGcmBlock>(ddm::encrypt_aes256_gcm(input, key, context, 1024));
        if (std::get<std::vector<std::byte>>(ddm::decrypt_aes256_gcm(block, key, context, 1024)) != expected ||
            std::get<ddm::TransformError>(ddm::decrypt_aes256_gcm(block, key, {}, 1024)) !=
                ddm::TransformError::authentication_failed) {
            return EXIT_FAILURE;
        }
        block.tag[0] ^= std::byte{1};
        if (std::get<ddm::TransformError>(ddm::decrypt_aes256_gcm(block, key, context, 1024)) !=
            ddm::TransformError::authentication_failed) {
            return EXIT_FAILURE;
        }
        // AES-256-GCM known-answer vector for a zero key, IV and plaintext.
        ddm::AesGcmBlock known{};
        known.ciphertext = {
            std::byte{0xce}, std::byte{0xa7}, std::byte{0x40}, std::byte{0x3d},
            std::byte{0x4d}, std::byte{0x60}, std::byte{0x6b}, std::byte{0x6e},
            std::byte{0x07}, std::byte{0x4e}, std::byte{0xc5}, std::byte{0xd3},
            std::byte{0xba}, std::byte{0xf3}, std::byte{0x9d}, std::byte{0x18},
        };
        known.tag = {
            std::byte{0xd0}, std::byte{0xd1}, std::byte{0xc8}, std::byte{0xa7},
            std::byte{0x99}, std::byte{0x99}, std::byte{0x6b}, std::byte{0xf0},
            std::byte{0x26}, std::byte{0x5b}, std::byte{0x98}, std::byte{0xb5},
            std::byte{0xd4}, std::byte{0x8a}, std::byte{0xb9}, std::byte{0x19},
        };
        if (std::get<std::vector<std::byte>>(ddm::decrypt_aes256_gcm(known, key, {}, 16)) !=
            std::vector<std::byte>(16)) {
            return EXIT_FAILURE;
        }
    } else if (std::get<ddm::TransformError>(ddm::encrypt_aes256_gcm(input, key, {}, 1024)) !=
               ddm::TransformError::provider_unavailable) {
        return EXIT_FAILURE;
    }

    auto hasher_result = ddm::Sha256Hasher::create();
    if (const auto empty_expected = ddm::sha256({}); std::holds_alternative<ddm::Sha256Digest>(empty_expected)) {
        if (!std::holds_alternative<ddm::Sha256Hasher>(hasher_result)) {
            return EXIT_FAILURE;
        }
        auto empty_hasher = std::get<ddm::Sha256Hasher>(std::move(hasher_result));
        auto empty_digest = empty_hasher.finish();
        if (!std::holds_alternative<ddm::Sha256Digest>(empty_digest) ||
            std::get<ddm::Sha256Digest>(empty_digest) != std::get<ddm::Sha256Digest>(empty_expected)) {
            return EXIT_FAILURE;
        }
        if (std::get<ddm::TransformError>(empty_hasher.update(input)) != ddm::TransformError::invalid_input ||
            std::get<ddm::TransformError>(empty_hasher.finish()) != ddm::TransformError::invalid_input) {
            return EXIT_FAILURE;
        }

        auto stream = std::get<ddm::Sha256Hasher>(ddm::Sha256Hasher::create());
        if (!std::holds_alternative<bool>(stream.update(std::span{input}.first(2))) ||
            !std::holds_alternative<bool>(stream.update(std::span{input}.first(0)))) {
            return EXIT_FAILURE;
        }
        auto moved = std::move(stream);
        if (std::get<ddm::TransformError>(stream.update(input)) != ddm::TransformError::invalid_input ||
            !std::holds_alternative<bool>(moved.update(std::span{input}.subspan(2)))) {
            return EXIT_FAILURE;
        }
        const auto expected = std::get<ddm::Sha256Digest>(ddm::sha256(input));
        const auto actual = std::get<ddm::Sha256Digest>(moved.finish());
        if (actual != expected) {
            return EXIT_FAILURE;
        }
    } else if (std::get<ddm::TransformError>(hasher_result) != ddm::TransformError::provider_unavailable) {
        return EXIT_FAILURE;
    }
}
