// SPDX-License-Identifier: LGPL-3.0-only
// Built only against the historical 1.0 API by version_skew.py.
#include "ddm/writer.hpp"

#include <array>
#include <fstream>

int main(int argc, char** argv) {
    if (argc != 2) {
        return 2;
    }
    constexpr std::array payload{std::byte{42}};
    const std::array fields{ddm::StandardField{1, "a", ddm::ValueType::unsigned_integer, payload}};
    const auto result = ddm::encode_standard_fields(fields);
    const auto* bytes = std::get_if<std::vector<std::byte>>(&result);
    if (!bytes) {
        return 1;
    }
    std::ofstream file(argv[1], std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    file.close();
    return file ? 0 : 1;
}
