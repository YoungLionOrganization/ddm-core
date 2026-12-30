// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/storage.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>

namespace {
using namespace ddm;
using B = std::byte;
using Path = std::filesystem::path;
constexpr std::size_t window = 65536;

void check(bool ok, int line) {
    if (!ok) {
        std::cerr << "file source check failed at line " << line << '\n';
        std::abort();
    }
}
#define CHECK(condition) check((condition), __LINE__)

FileSource take(DocumentResult<FileSource> result) {
    return std::get<FileSource>(std::move(result));
}

void write_file(const Path& path, std::span<const B> data) {
    std::ofstream out(path, std::ios::binary);
    if (!data.empty()) out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.close();
    CHECK(out.good());
}

void bounds(const Path& path) {
    using enum DocumentErrorCode;
    CHECK(std::get<DocumentError>(FileSource::open(path)).code == io_error);
    CHECK(std::get<DocumentError>(FileSource::open(path.parent_path())).code == io_error);
    write_file(path, {});
    auto invalid = path.native();
    invalid.push_back(0);
    CHECK(std::get<DocumentError>(FileSource::open(Path(invalid))).code == io_error);
    auto empty = take(FileSource::open(path));
    CHECK(empty.size() == 0 && empty.random_access() && !empty.read_at(0, {}));
    CHECK(empty.read_at(1, {})->code == truncated_input);
}

void sections(const Path& path, std::span<const B> data) {
    ReadLimits limits;
    limits.mapping_window_bytes = 0;
    auto child = [&] {
        auto root = take(FileSource::open(path, limits));
        CHECK(root.size() == data.size() && root.origin() == 0);
        auto parent = take(root.section(window - 5, 20));
        return take(parent.section(3, 6));
    }();
    CHECK(child.origin() == window - 2 && child.size() == 6);
    std::array<B, 6> bytes{};
    CHECK(!child.read_at(0, bytes) && !child.is_mapped());
    CHECK(std::ranges::equal(bytes, data.subspan(window - 2, 6)));
    const auto saved = bytes;
    CHECK(child.read_at(1, bytes)->offset == window + 4 && bytes == saved);
    CHECK(!child.read_at(6, {}));
    const auto max = std::numeric_limits<std::uint64_t>::max();
    CHECK(child.read_at(max, bytes)->offset == window + 4 && bytes == saved);
    CHECK(std::get<DocumentError>(child.section(1, max)).offset == window + 4);
    CHECK(take(child.section(6, 0)).origin() == window + 4);
}
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const Path path = std::filesystem::absolute(argv[1]);
    bounds(path);
    std::vector<B> data(2 * window + 13);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = static_cast<B>(i % 251);
    write_file(path, data);
    sections(path, data);
    CHECK(std::filesystem::remove(path));
}
