// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/pipeline.hpp"

#include <cstdlib>
#include <cstdio>

namespace {
using namespace ddm;
using enum PipelineStage;
using enum TransformError;
using B = std::byte;
using Bytes = std::vector<B>;
constexpr PipelineLimits limits{100, 1024, 1024, 1024, 100};

void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

void test_numeric() {
    const std::array frames{frame, bitpack};
    const std::array changes{delta, bitpack};
    const Bytes raw{B{1}, B{2}, B{7}, B{4}};
    const auto exact = [&](PipelineSpec spec, const Bytes& expected) {
        auto block = std::get<PipelineBlock>(encode_pipeline(raw, spec, limits));
        check(std::get<Bytes>(block.data) == expected && block.stored_bytes == expected.size(),
              "exact packed buffer");
        check(std::get<Bytes>(decode_pipeline(block, spec, limits)) == raw, "numeric reconstruction");
    };
    exact({frames, 1}, {B{1}, B{136}, B{7}});
    exact({changes, 1, 3}, {B{1}, B{4}, B{0}, B{41}});
    Bytes wide(3 * 17, B{255});
    wide[17] = B{0};
    for (auto spec : {PipelineSpec{frames,17}, PipelineSpec{changes,17,2}}) {
        const auto block = std::get<PipelineBlock>(encode_pipeline(wide, spec, limits));
        check(std::get<Bytes>(decode_pipeline(block, spec, limits)) == wide, "wide slots");
    }
}
void test_repetition() {
    const std::array dict{dictionary};
    const std::array runs{rle};
    const auto exact = [](PipelineSpec spec, const Bytes& raw, const Bytes& expected) {
        auto block = std::get<PipelineBlock>(encode_pipeline(raw, spec, limits));
        check(std::get<Bytes>(block.data) == expected, "repetition bytes");
        block.data = expected;
        check(std::get<Bytes>(decode_pipeline(block, spec, limits)) == raw, "repetition inverse");
    };
    const Bytes raw{B{7},B{7},B{0},B{7},B{7}};
    exact({dict,1}, raw, {B{7},B{0}, B{0},B{0},B{1},B{0},B{0}});
    exact({runs,1}, raw, {B{7},B{0},B{7}, B{2},B{1},B{2}});
    Bytes wide(17, B{255});
    Bytes repeated(51, B{255});
    wide.push_back(B{3});
    exact({runs,17}, repeated, wide);
    wide.back() = B{0};
    wide.resize(20);
    exact({dict,17}, repeated, wide);
}

void test_limits() {
    const Bytes raw{B{1}, B{2}, B{7}, B{4}};
    const std::array stages{delta, bitpack};
    const PipelineSpec spec{stages, 1, 3};
    const PipelineLimits exact{4, 4, 4, 4, 3};
    auto block = std::get<PipelineBlock>(encode_pipeline(raw, spec, exact));
    check(std::get<Bytes>(decode_pipeline(block, spec, exact)) == raw, "exact limits");
    for (auto small : {PipelineLimits{3,4,4,4,3}, PipelineLimits{4,3,4,4,3},
                       PipelineLimits{4,4,3,4,3}, PipelineLimits{4,4,4,3,3}, PipelineLimits{4,4,4,4,2}}) {
        check(std::get<TransformError>(encode_pipeline(raw, spec, small)) == resource_limit &&
              std::get<TransformError>(decode_pipeline(block, spec, small)) == resource_limit, "short budgets");
    }
    const std::array missing{delta};
    const std::array reversed{opaque, aes_gcm, zstd};
    const std::array duplicate{opaque, zstd, zstd};
    const std::array unknown{opaque, static_cast<PipelineStage>(99)};
    for (auto bad : {PipelineSpec{{}}, PipelineSpec{missing,1,3}, PipelineSpec{reversed},
                     PipelineSpec{duplicate}, PipelineSpec{unknown}, PipelineSpec{stages,1,0},
                     PipelineSpec{stages,1,3,2}, PipelineSpec{stages,3,2}}) {
        check(std::get<TransformError>(encode_pipeline(raw, bad, limits)) == invalid_input, "invalid order");
    }
    const auto fails = [&] { return std::get<TransformError>(decode_pipeline(block, spec, limits)) == invalid_input; };
    auto& bytes = std::get<Bytes>(block.data);
    bytes.push_back(B{0});
    check(fails(), "extra byte");
    bytes.pop_back();
    bytes.back() |= B{128};
    check(fails(), "dirty padding");
    bytes.back() = B{41};
    bytes.front() = B{255};
    check(fails(), "intermediate overflow");
    bytes.pop_back();
    check(fails(), "short input");
    ++std::get<IntegerDeltaPlan>(block.shape).sign_bytes;
    check(fails(), "inconsistent dimensions");
}

void test_providers() {
    const std::array plain{opaque};
    const std::array compressed{opaque, zstd};
    const std::array encrypted{opaque, aes_gcm};
    const std::array all{frame, bitpack, zstd, aes_gcm};
    const std::array differences{delta, bitpack, zstd, aes_gcm};
    const Bytes raw{B{1}, B{2}, B{7}, B{4}};
    const Aes256Key key{};
    const Bytes aad{B{19}};
    const PipelineProtection protection{&key, aad};
    check(std::get<TransformError>(encode_pipeline(raw, {encrypted}, limits)) == invalid_input &&
          std::get<TransformError>(encode_pipeline(raw, {plain}, limits, protection)) == invalid_input,
          "key policy");
    // Independent PackedDDM dictionary and RLE vectors, treated as opaque bytes.
    const Bytes header{B{68},B{68},B{77},B{0},B{1},B{1},B{3},B{0},B{1},B{1},B{2},B{1},B{2},B{1},B{18},B{0},B{0},B{0}};
    Bytes dictionary = header, runs = header;
    dictionary.insert(dictionary.end(), {B{9},B{3},B{0},B{5},B{2},B{0},B{1},B{0},B{65},B{2},B{0},B{66},B{67},B{1},B{0},B{1}});
    runs.insert(runs.end(), {B{7},B{5},B{0},B{3},B{2},B{0},B{3},B{0},B{1},B{0},B{42},B{2},B{0},B{2},B{0},B{0},B{1}});
    for (const auto& input : {Bytes{}, dictionary, runs}) {
        for (auto spec : {PipelineSpec{plain}, PipelineSpec{compressed}, PipelineSpec{encrypted}}) {
            const auto auth = spec.stages.back() == aes_gcm ? protection : PipelineProtection{};
            const auto result = encode_pipeline(input, spec, limits, auth);
            if ((auth.key && !aes_gcm_available()) || (spec.stages.back() == zstd && !zstd_available())) {
                check(std::get<TransformError>(result) == provider_unavailable, "disabled provider");
            } else {
                check(std::get<Bytes>(decode_pipeline(std::get<PipelineBlock>(result), spec, limits, auth)) == input,
                      "opaque bytes");
            }
        }
    }
    if (!aes_gcm_available() || !zstd_available()) return;
    for (auto spec : {PipelineSpec{all,1}, PipelineSpec{differences,1,3}}) {
        auto block = std::get<PipelineBlock>(encode_pipeline(raw, spec, limits, protection));
        check(std::get<Bytes>(decode_pipeline(block, spec, limits, protection)) == raw, "protected numeric");
        check(std::get<TransformError>(decode_pipeline(block, spec, limits, {&key, raw})) == authentication_failed,
              "wrong AAD");
        auto& sealed = std::get<AesGcmBlock>(block.data);
        sealed.ciphertext.front() ^= B{1};
        check(std::get<TransformError>(decode_pipeline(block, spec, limits, protection)) == authentication_failed,
              "ciphertext tampering");
        sealed = std::get<AesGcmBlock>(encrypt_aes256_gcm(raw, key, aad, limits.stored_bytes));
        block.stored_bytes = raw.size();
        check(std::get<TransformError>(decode_pipeline(block, spec, limits, protection)) == invalid_input,
              "authenticated malformed Zstd");
        sealed.tag.front() ^= B{1};
        check(std::get<TransformError>(decode_pipeline(block, spec, limits, protection)) == authentication_failed,
              "authenticate before decompressing malformed bytes");
    }
}
}  // namespace

int main() {
    test_repetition();
    test_limits();
    test_providers();
    test_numeric();
}
