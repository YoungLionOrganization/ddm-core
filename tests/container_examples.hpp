// SPDX-License-Identifier: LGPL-3.0-only
#pragma once

#include <cstddef>
#include <initializer_list>
#include <vector>

namespace container_examples {
using Bytes = std::vector<std::byte>;
inline Bytes literal(std::initializer_list<unsigned char> values) {
    Bytes result;
    for (auto b : values) result.push_back(std::byte{b});
    return result;
}

// ddm-conformance 8821845, standard-field.md, STD-FIELD-001.
inline const Bytes target = literal({
    0x44,0x44,0x4d,0,1,0,1,0,1,1,2,1,2,0,42,0,3,0,
    1,5,4,0,110,97,109,101,2,3,3,0,97,103,101,3,5,5,0,115,99,111,112,101,
    3,0,1,3,0,65,108,105,2,1,0,20,3,4,0,114,101,97,100});
inline const Bytes link_child = literal({
    0x44,0x44,0x4d,0,1,1,1,0,1,1,1,1,1,0,21,0,1,1,0x15,1,114,1,1,1,9});
inline const Bytes prefix = literal({0x44,0x44,0x4d,0,1,1,0x14,0,1,1,1,1,1,0,17,0,0});

inline Bytes join(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}
inline const Bytes source = join({prefix, literal({3,7,1,1,33,25, 4,255,0,58,1, 9,1,1,59,61}),
                           link_child,literal({0xab}),target});
inline const Bytes expected = join({prefix, literal({2,7,1,1,28,25, 9,1,1,53,61}),link_child,target});
} // namespace container_examples
