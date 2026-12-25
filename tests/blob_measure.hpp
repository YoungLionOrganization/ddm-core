// SPDX-License-Identifier: LGPL-3.0-only
// Linux measurement mode added 2026-12-25 for DDM-03.
#include "ddm/blob_stream.hpp"
#include "ddm/lazy.hpp"
#include <chrono>
#include <random>
#include <sys/resource.h>
#include <sys/stat.h>

namespace {
struct Pattern : std::streambuf {
    std::vector<char> data = std::vector<char>(block);
    int left = 128;
    Pattern() {
        std::mt19937 rng(73);
        for (auto& c : data) c = static_cast<char>(rng() % 16);
    }
    int_type underflow() override {
        if (!left--) return traits_type::eof();
        setg(data.data(), data.data(), data.data() + data.size());
        return traits_type::to_int_type(data.front());
    }
};

struct Verify : std::streambuf {
    Pattern pattern;
    bool sparse = false;
    std::uint64_t seen = 0;
    std::streamsize xsputn(const char* p, std::streamsize n) override {
        if (!sparse) {
            if (n != block || !std::equal(pattern.data.begin(), pattern.data.end(), p)) return 0;
        } else {
            for (auto k : {0L, 1L, n-2, n-1}) {
                const auto expected = n == 37 && k == 35 ? 0 :
                    1 + (73 + 17*k + 31*static_cast<long>((seen/block)%7)) % 255;
                if (static_cast<unsigned char>(p[k]) != expected) return 0;
            }
        }
        seen += static_cast<std::uint64_t>(n);
        return n;
    }
};

// Reuse the measured files, with a disposable copy for each fault.
// The fixed auth writer input uses LEN3, a 47-byte prefix and 39 bytes
// per descriptor including nonce and tag.
int provider_check(const std::string& mode, const fs::path& path, std::size_t workers) {
    ReadLimits limits;
    limits.context = OperationContext::create({.max_live_allocated_bytes = 32*block});
    limits.blob_workers = workers;
    limits.blob_key = [](auto) { return Aes256Key{}; };
    const auto stored = fs::file_size(path);
    for (bool pipe : {false, true}) {
        if (!pipe && mode == "short") continue;
        Verify sink;
        std::ostream output(&sink);
        std::ifstream input(path, std::ios::binary);
        auto error = pipe ? DocumentReader::read_streamed_blob_range(
                input, stored + (mode == "short" ? 1 : 0), 0, 128*block, output, limits)
            : std::get<DocumentReader>(DocumentReader::open_file(path, limits))
                  .stream_blob_range(0, 128*block, output);
        using C = DocumentErrorCode;
        if (mode == "broken") {
            if (!error || error->code != C::integrity_failure ||
                error->offset != 86 + 64*(block+39) || sink.seen != 64*block) return 1;
        } else if (mode == "short") {
            if (!error || error->code != C::truncated_input ||
                error->offset != stored || sink.seen != 127*block) return 1;
        } else if (mode == "absent") {
            if (!error || error->code != C::provider_unavailable || sink.seen) return 1;
        } else if (error || sink.seen != 128*block) return 1;
        if (limits.context->usage().live_allocated_bytes) return 1;
    }
    std::cout << mode << " passed " << path.filename() << '\n';
    return 0;
}

int measure(std::string mode, const fs::path& path, unsigned long workers) {
    if (mode == "check" || mode == "broken" || mode == "short" || mode == "absent")
        return provider_check(mode, path, workers);
    if (mode != "raw" && mode != "auth" && mode != "zstd") return 2;
    if (!workers) {
        if (mode == "raw" || fs::exists(path)) return 2;
        Pattern pattern;
        std::istream input(&pattern);
        std::ofstream output(path, std::ios::binary);
        BlobIdentity id{};
        std::random_device random;
        for (auto& b : id) b = static_cast<std::byte>(random() & 255);
        auto err = mode == "auth"
            ? write_authenticated_blob_stream(input, output, 128*block, block, id, 9, {})
            : write_blob_stream_with_codec(input, output, 128*block, block, CompressionCodec::zstd);
        output.close();
        return err || !output;
    }
    Verify sink;
    sink.sparse = mode == "raw";
    std::ostream out(&sink);
    ReadLimits limits;
    limits.context = OperationContext::create({.max_live_allocated_bytes = 32*block});
    limits.blob_key = [](auto) { return Aes256Key{}; };
    std::atomic_uint64_t calls{};
    limits.trace_read = [&](auto, auto) { ++calls; };
    limits.blob_workers = static_cast<std::size_t>(workers);
    using Clock = std::chrono::steady_clock;
    auto elapsed = [](auto t) { return std::chrono::duration<double>(Clock::now()-t).count(); };
    auto start = Clock::now();
    auto reader = std::get<DocumentReader>(DocumentReader::open_file(path, limits));
    auto open = elapsed(start);
    auto metadata = calls.exchange(0);
    const auto bytes = reader.blob_size().value();
    if (bytes != (sink.sparse ? (1ULL<<32)+37 : 128*block)) return 1;
    const auto at = bytes/2;
    auto read = [&](const auto& r, auto pos) {
        return std::get<std::vector<std::byte>>(r.blob_range(pos, 8));
    };
    auto first = read(reader, at);
    auto cold = calls.exchange(0);
    start = Clock::now();
    for (int i=0; i<50; ++i) if (read(reader, at) != first) return 1;
    auto repeat = elapsed(start);
    auto repeated = calls.exchange(0);
    LazyReader lazy(reader);
    if (read(lazy, at) != first) return 1;
    auto lazy_first = calls.exchange(0);
    if (read(lazy, at) != first) return 1;
    auto hit = calls.exchange(0);
    std::mt19937_64 rng(73);
    std::array<double,100> latencies{};
    for (auto& latency : latencies) {
        auto pos = rng() % (bytes-7);
        start = Clock::now();
        if (read(reader, pos).size() != 8) return 1;
        latency = elapsed(start)*1e6;
    }
    std::ranges::sort(latencies);
    auto random_calls = calls.exchange(0);
    start = Clock::now();
    if (reader.stream_blob_range(0, bytes, out) || sink.seen != bytes) return 1;
    auto seconds = elapsed(start);
    rusage rss{};
    struct stat file{};
    if (getrusage(RUSAGE_SELF, &rss) || stat(path.c_str(), &file)) return 1;
    std::cout << mode << ' ' << workers << ' ' << bytes << ' ' << file.st_size << ' '
              << file.st_blocks*512 << ' ' << open*1000 << ' ' << metadata << ' ' << cold
              << ' ' << repeated << ' ' << repeat*20'000 << ' ' << lazy_first << ' ' << hit
              << ' ' << random_calls << ' ' << latencies[49] << ' ' << latencies[94]
              << ' ' << calls << ' ' << bytes/block/seconds << ' ' << rss.ru_maxrss
              << ' ' << limits.context->usage().peak_allocated_bytes << '\n';
    return 0;
}
}
