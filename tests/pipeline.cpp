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

void test_repetition_limits() {
    const std::array dict{dictionary};
    const std::array runs{rle};
    const Bytes raw{B{7}, B{7}, B{0}, B{7}, B{7}};
    const auto reject = [&](PipelineSpec spec, Bytes bytes, std::size_t entries) {
        PipelineBlock block{RepetitionShape{spec.stages.front(), 5, 1, entries}, bytes.size(), bytes};
        check(std::get<TransformError>(decode_pipeline(block, spec, limits)) == invalid_input, "invalid repetition");
    };
    reject({dict,1}, {B{7},B{0}, B{0},B{0},B{1},B{0},B{2}}, 2);
    reject({dict,1}, {B{7},B{0}, B{1},B{0},B{1},B{0},B{1}}, 2);
    reject({dict,1}, {B{7},B{7}, B{0},B{0},B{1},B{0},B{0}}, 2);
    reject({dict,1}, {B{7},B{0}, B{0},B{0},B{0},B{0},B{0}}, 2);
    reject({runs,1}, {B{7},B{0}, B{5},B{0}}, 2);
    reject({runs,1}, {B{7},B{0}, B{2},B{2}}, 2);
    reject({runs,1}, {B{7},B{0}, B{2},B{4}}, 2);
    reject({runs,1}, {B{7},B{7}, B{2},B{3}}, 2);
    const std::array mixed{dictionary, rle};
    const std::array packed{rle, bitpack};
    for (auto bad : {PipelineSpec{mixed,1}, PipelineSpec{packed,1}, PipelineSpec{dict,1,1},
                     PipelineSpec{runs,0}, PipelineSpec{dict,2}}) {
        check(std::get<TransformError>(encode_pipeline(raw, bad, limits)) == invalid_input, "repetition order");
    }
    for (auto spec : {PipelineSpec{dict,1}, PipelineSpec{runs,1}}) {
        const std::size_t n = spec.stages.front() == dictionary ? 7 : 6;
        const PipelineLimits exact{5,5,n,n,0};
        auto block = std::get<PipelineBlock>(encode_pipeline(raw, spec, exact));
        check(std::get<Bytes>(decode_pipeline(block, spec, exact)) == raw, "exact repetition budget");
        for (auto small : {PipelineLimits{4,5,n,n,0}, PipelineLimits{5,4,n,n,0},
                           PipelineLimits{5,5,n-1,n,0}, PipelineLimits{5,5,n,n-1,0}}) {
            check(std::get<TransformError>(encode_pipeline(raw, spec, small)) == resource_limit &&
                  std::get<TransformError>(decode_pipeline(block, spec, small)) == resource_limit, "short budget");
        }
        const auto fails = [&] { return std::get<TransformError>(decode_pipeline(block, spec, limits)) == invalid_input; };
        auto& bytes = std::get<Bytes>(block.data);
        bytes.push_back(B{0});
        check(fails(), "extra repetition byte");
        bytes.resize(n - 1);
        check(fails(), "short repetition buffer");
        block = std::get<PipelineBlock>(encode_pipeline(raw, spec, exact));
        auto& shape = std::get<RepetitionShape>(block.shape);
        shape.entries = 0;
        check(fails(), "zero entries");
        shape.entries = 6;
        check(fails(), "excess entries");
        shape.count = shape.entries = std::numeric_limits<std::size_t>::max();
        check(fails(), "overflow in inner extent");
    }
    constexpr PipelineLimits large{300,1024,2048,2048,0};
    for (std::size_t n : {255u, 256u, 257u}) {
        Bytes unique;
        for (std::size_t i = 0; i < n; ++i) {
            unique.push_back(static_cast<B>(i & 255u));
            unique.push_back(static_cast<B>(i >> 8));
        }
        const auto d = std::get<PipelineBlock>(encode_pipeline(unique, {dict,2}, large));
        check(d.stored_bytes == n * (n > 256 ? 4u : 3u) &&
              std::get<Bytes>(decode_pipeline(d, {dict,2}, large)) == unique, "index transition");
        const Bytes constant(n, B{1});
        const auto r = std::get<PipelineBlock>(encode_pipeline(constant, {runs,1}, large));
        check(r.stored_bytes == (n > 255 ? 3u : 2u) &&
              std::get<Bytes>(decode_pipeline(r, {runs,1}, large)) == constant, "repeat transition");
    }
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
    const std::array dict_stages{dictionary, zstd, aes_gcm};
    const std::array run_stages{rle, zstd, aes_gcm};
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
    if (!aes_gcm_available() || !zstd_available()) {
        for (auto spec : {PipelineSpec{dict_stages,1}, PipelineSpec{run_stages,1}}) {
            check(std::get<TransformError>(encode_pipeline(raw, spec, limits, protection)) == provider_unavailable,
                  "missing repetition provider");
        }
        return;
    }
    for (auto spec : {PipelineSpec{all,1}, PipelineSpec{differences,1,3},
                      PipelineSpec{dict_stages,1}, PipelineSpec{run_stages,1}}) {
        auto block = std::get<PipelineBlock>(encode_pipeline(raw, spec, limits, protection));
        check(std::get<Bytes>(decode_pipeline(block, spec, limits, protection)) == raw, "protected pipeline");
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
    test_repetition_limits();
    test_repetition();
    test_limits();
    test_providers();
    test_numeric();
}
