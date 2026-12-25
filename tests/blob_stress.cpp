// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/binary.hpp"
#include "ddm/revisions.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ddm;
namespace fs = std::filesystem;
constexpr std::size_t block = 1024 * 1024;
constexpr std::uint64_t count = 10 * 1024;
constexpr std::uint64_t size = count * block;

// Repeat a writer-produced raw frame, leaving the zero payloads sparse.
void make_source(const fs::path& path) {
    const std::vector<std::byte> zeros(block);
    const std::array chunks{BlobChunkInput{zeros}};
    auto bytes = std::get<std::vector<std::byte>>(encode_blob(chunks));
    const auto info = std::get<DocumentReader>(DocumentReader::open_memory(bytes)).info();
    const auto start = static_cast<std::size_t>(info.header_bytes) + 1;
    BinaryWriter fields(std::span{bytes}.subspan(start));
    if (fields.write_uint_le(info.length_width, count) != BinaryError::none) {
        throw std::runtime_error("cannot represent chunk count");
    }
    const auto prefix = start + info.length_width;
    const auto header = bytes.size() - block - prefix;
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    const auto* data = reinterpret_cast<const char*>(bytes.data());
    out.write(data, static_cast<std::streamsize>(prefix));
    for (std::uint64_t i = 0; i < count; ++i) {
        out.write(data + prefix, static_cast<std::streamsize>(header));
        out.seekp(block, std::ios::cur);
    }
    out.seekp(-1, std::ios::cur);
    out.put(0);
    out.close();
}

bool exercise(const fs::path& source, const fs::path& target) {
    make_source(source);
    constexpr auto live = 16 * block;
    auto context = OperationContext::create({.max_live_allocated_bytes = live});
    ReadLimits limits;
    limits.max_validation_bytes = size * 2;
    limits.max_reader_allocation_bytes = size * 2;
    limits.context = context;
    std::array<std::byte, 4096> patch;
    patch.fill(std::byte{0x37});
    constexpr auto offset = size / 2 - patch.size() / 2;
    const auto original = std::get<DocumentReader>(DocumentReader::open_file(source));
    if (auto error = splice_blob_file(source, target, offset, patch.size(), patch, block,
                                      fs::file_size(source), limits)) {
        std::cerr << "splice error " << static_cast<int>(error->code) << " at " << error->offset << '\n';
        return false;
    }
    const auto usage = context->usage();
    std::cout << "logical=" << size << " peak_live=" << usage.peak_allocated_bytes
              << " cumulative=" << usage.allocated_bytes << '\n';
    const auto result = std::get<DocumentReader>(DocumentReader::open_file(target));
    const auto window = [](const DocumentReader& reader, std::uint64_t at) {
        return std::get<std::vector<std::byte>>(reader.blob_range(at, 4098));
    };
    const std::vector<std::byte> zeros(4098);
    auto expected = zeros;
    std::ranges::copy(patch, expected.begin() + 1);
    return usage.peak_allocated_bytes <= live && usage.live_allocated_bytes == 0 &&
           usage.temp_storage_bytes == 0 && usage.allocated_bytes >= 2 * size &&
           result.blob_size() == size && original.blob_size() == size &&
           fs::file_size(source) == fs::file_size(target) &&
           window(original, offset - 1) == zeros && window(result, offset - 1) == expected &&
           window(result, 0) == zeros && window(result, size - zeros.size()) == zeros;
}
}  // namespace

#ifdef __linux__
#include "blob_measure.hpp"
#endif

int main(int argc, char** argv) {
#ifdef __linux__
    if (argc == 4) return measure(argv[1], argv[2], std::stoul(argv[3]));
#endif
    if (argc != 2 || !fs::create_directory(argv[1])) {
        std::cerr << "Pass a fresh working directory on a volume with 22 GiB free.\n";
        return EXIT_FAILURE;
    }
    const fs::path directory(argv[1]);
    const auto source = directory / "source.ddm";
    const auto target = directory / "target.ddm";
    bool ok = false;
    try {
        ok = exercise(source, target);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    fs::remove(target);
    fs::remove(source);
    fs::remove(directory);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
