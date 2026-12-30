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
}  // namespace

int main() {
    test_numeric();
}
