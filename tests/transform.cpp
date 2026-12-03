// SPDX-License-Identifier: GPL-3.0-only

#include "ddm/transform.hpp"

#include <cstdlib>
#include <string_view>

int main() {
    const std::string_view text = "123456789";
    const auto input = std::as_bytes(std::span{text.data(), text.size()});
    const std::vector expected(input.begin(), input.end());
    if (ddm::crc32c(input) != 0xe3069283u) {
        return EXIT_FAILURE;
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
}
