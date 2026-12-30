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

void transfers(const Path& path, std::span<const B> data, std::size_t width, std::size_t retention) {
    std::size_t reads = 0;
    std::uint64_t last = 0;
    ReadLimits limits;
    limits.trace_read = [&](std::uint64_t offset, std::size_t) { ++reads; last = offset; };
    limits.mapping_window_bytes = width;
    OperationLimits budget;
    budget.max_retained_bytes = retention;
    limits.context = std::make_shared<OperationContext>(budget);
    {
        const auto source = take(FileSource::open(path, limits));
        const auto copy = source;
        CHECK(!source.is_mapped());
        std::array<B, 8> out{};
        std::uint64_t total = 0;
        for (auto pos : std::array<std::size_t, 7>{1, 1, window, window - 3, 2 * window + 5, window - 8, 0}) {
            const auto before = reads;
            CHECK(!copy.read_at(pos, out));
            total += out.size();
            CHECK(limits.context->usage().input_bytes == total);
            CHECK(std::ranges::equal(out, data.subspan(pos, out.size())));
            if (reads != before) CHECK(reads == before + 1 && last == pos);
            if (pos == window - 3 || width < window || !retention) CHECK(reads == before + 1);
#ifdef DDM_DISABLE_MMAP
            CHECK(reads == before + 1 && !source.is_mapped());
#else
            if (width == window && retention == window && pos != window - 3) {
                CHECK(source.is_mapped() && reads == before);
                CHECK(limits.context->usage().retained_bytes == (pos >= 2 * window ? 13 : window));
            } else if (width < window || !retention) {
                CHECK(!source.is_mapped());
            }
#endif
        }
        CHECK(limits.context->usage().peak_retained_bytes <= retention);
        std::cout << "window=" << width << " retention=" << retention << " buffered=" << reads << "/7\n";
    }
    CHECK(limits.context->usage().retained_bytes == 0);
}

void budgets(const Path& path, std::size_t length) {
    using enum DocumentErrorCode;
    ReadLimits limits;
    limits.max_file_bytes = length - 1;
    CHECK(std::get<DocumentError>(FileSource::open(path, limits)).code == resource_limit);
    limits.max_file_bytes = length;
    CancellationToken token;
    OperationLimits budget;
    budget.max_input_bytes = 4;
    limits.context = std::make_shared<OperationContext>(budget, token);
    const auto root = take(FileSource::open(path, limits));
    const auto child = take(root.section(10, 5));
    std::array<B, 2> out{};
    CHECK(child.read_at(4, out)->code == truncated_input);
    CHECK(limits.context->usage().input_bytes == 0);
    CHECK(!root.read_at(0, out) && !child.read_at(0, out));
    const auto saved = out;
    const auto error = child.read_at(1, out);
    CHECK(error && error->code == resource_limit && error->offset == 11 && saved == out);
    token.cancel();
    CHECK(child.read_at(0, out)->code == cancelled && saved == out);
    CHECK(std::get<DocumentError>(FileSource::open(path, limits)).code == cancelled);
    CHECK(limits.context->usage().input_bytes == 4);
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
    transfers(path, data, window, window);
    transfers(path, data, 1, window);
    transfers(path, data, window, 0);
    transfers(path, data, 0, window);
    budgets(path, data.size());
    CHECK(std::filesystem::remove(path));
}
