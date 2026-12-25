// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/lazy.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <future>

namespace {

using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Value = std::optional<FieldValue>;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

auto encode_items(ValueType type) {
    constexpr std::array values{B{0}, B{1}, B{0}, B{1}, B{0}};
    std::array<RecordValueInput, values.size()> input;
    for (std::size_t index = 0; index < input.size(); ++index) {
        input[index] = {type, std::span(values).subspan(index, 1)};
    }
    return std::get<Bytes>(encode_sequence(Profile::standard, SequenceLayout::fixed, type,
                                           input, {1, 1, 1, 1, 1}));
}

void expect_item(const LazyReader& reader, std::uint64_t index) {
    const auto item = std::get<Value>(reader.at(index));
    check(item && item->bytes == Bytes{B{static_cast<unsigned char>(index % 2)}},
          "read indexed value");
}

void test_eviction() {
    const auto bytes = encode_items(ValueType::unsigned_integer);
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const LazyReader probe(source);
    expect_item(probe, 0);
    const auto unit = probe.stats().bytes;
    check(unit > 1 && probe.stats().entries == 1, "charge payload and entry metadata");

    const LazyReader lru(source, {LazyCachePolicy::lru, 2 * unit});
    const auto copy = lru;
    expect_item(lru, 0);
    expect_item(lru, 1);
    expect_item(copy, 0);
    expect_item(lru, 2);
    expect_item(lru, 0);
    check(copy.stats().hits == 2 && lru.stats().evictions == 1, "LRU promotes recently used entries");
    expect_item(lru, 1);
    check(lru.stats().misses == 4 && lru.stats().bytes == 2 * unit, "LRU evicts within budget");

    const LazyReader fifo(source, {LazyCachePolicy::size_bounded, 2 * unit});
    expect_item(fifo, 0);
    expect_item(fifo, 1);
    expect_item(fifo, 0);
    expect_item(fifo, 2);
    expect_item(fifo, 0);
    check(fifo.stats().hits == 1 && fifo.stats().evictions == 2, "size bounded cache evicts oldest insertions");

    const LazyReader clock(source, {LazyCachePolicy::clock, 3 * unit});
    expect_item(clock, 0);
    expect_item(clock, 1);
    expect_item(clock, 2);
    expect_item(clock, 3);
    expect_item(clock, 1);
    expect_item(clock, 4);
    expect_item(clock, 1);
    check(clock.stats().hits == 2 && clock.stats().evictions == 2, "CLOCK gives referenced entries a second chance");
    expect_item(clock, 2);
    check(clock.stats().misses == 6 && clock.stats().bytes == 3 * unit, "CLOCK replaces an unreferenced entry");

    const LazyReader disabled(source, {LazyCachePolicy::none, 2 * unit, true});
    expect_item(disabled, 0);
    expect_item(disabled, 1);
    expect_item(disabled, 0);
    check(disabled.stats().hits == 0 && disabled.stats().entries == 0 && disabled.stats().prefetched == 0,
          "disabled cache skips caching and prefetch");

    const LazyReader tiny(source, {LazyCachePolicy::lru, unit - 1});
    expect_item(tiny, 0);
    expect_item(tiny, 0);
    check(tiny.stats().hits == 0 && tiny.stats().bytes == 0, "individual entry must fit the budget");
}

void test_invalidation() {
    const auto bytes = encode_items(ValueType::boolean);
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const LazyReader sequence(source, {LazyCachePolicy::clock, 4096, true});
    expect_item(sequence, 0);
    sequence.clear_cache();
    expect_item(sequence, 1);
    check(sequence.stats().entries == 1 && sequence.stats().prefetched == 0,
          "no speculative read across a cache reset");
    if (!aes_gcm_available()) {
        return;
    }
    // Clear synchronously during a cache miss, without timing a thread race.
    const std::array payload{B{7}};
    const std::array chunks{BlobCodecChunk{payload}};
    const auto sealed = std::get<Bytes>(encode_authenticated_blob(chunks, {}, 1, {}, 512));
    bool grant = true;
    ReadLimits revocable;
    revocable.blob_key = [&](std::uint64_t) -> std::optional<Aes256Key> {
        return grant ? std::optional{Aes256Key{}} : std::nullopt;
    };
    const LazyReader changing(std::get<DocumentReader>(DocumentReader::open_memory(sealed, revocable)));
    check(std::get<Bytes>(changing.blob_range(0, 1)) == Bytes{B{7}}, "first authorized read");
    grant = false;
    const auto revoked = changing.blob_range(0, 1);
    check(std::holds_alternative<DocumentError>(revoked) &&
              std::get<DocumentError>(revoked).code == DocumentErrorCode::key_unavailable &&
              changing.stats().entries == 0, "repeat range read must respect key withdrawal");

    grant = true;
    const auto authorized = std::get<Value>(changing.at(0));
    check(authorized && authorized->bytes == Bytes{B{7}}, "first authorized chunk");
    grant = false;
    const auto denied = changing.at(0);
    check(std::holds_alternative<DocumentError>(denied) &&
              std::get<DocumentError>(denied).code == DocumentErrorCode::key_unavailable &&
              changing.stats().entries == 0, "repeat chunk read must respect key withdrawal");

    // Sequential speculation must not resolve additional keys when the
    // resulting plaintext cannot be retained.
    const std::array series{chunks.front(), chunks.front(), chunks.front()};
    const auto multiple = std::get<Bytes>(encode_authenticated_blob(series, {}, 1, {}, 512));
    unsigned calls = 0;
    revocable.blob_key = [&](std::uint64_t) {
        ++calls;
        return std::optional{Aes256Key{}};
    };
    const LazyReader sequential(std::get<DocumentReader>(DocumentReader::open_memory(multiple, revocable)),
                                {.sequential_prefetch = true});
    check(std::get<Value>(sequential.at(0)) && std::get<Value>(sequential.at(1)) &&
              calls == 2 && sequential.stats().entries == 0 && sequential.stats().prefetched == 0,
          "revocable chunks do not resolve speculative keys");

    std::optional<LazyReader> reader;
    bool reset = true;
    ReadLimits limits;
    limits.blob_key = [&](std::uint64_t) {
        if (reset) {
            reader->clear_cache();
            reset = false;
        }
        return Aes256Key{};
    };
    reader.emplace(std::get<DocumentReader>(DocumentReader::open_memory(sealed, limits)),
                   LazyOptions{.cache_authenticated_ranges = true});
    check(std::get<Bytes>(reader->blob_range(0, 1)) == Bytes{B{7}} && reader->stats().entries == 0,
          "in-flight read returns its value without reintroducing the old entry");
    check(std::get<Bytes>(reader->blob_range(0, 1)) == Bytes{B{7}} &&
              reader->stats().entries == 1 && reader->stats().misses == 2,
          "new reads cache normally after invalidation");
    check(std::get<Bytes>(reader->blob_range(0, 1)) == Bytes{B{7}} && reader->stats().hits == 1,
          "explicit fixed authorization permits reuse of verified bytes");
}

void test_chunk_admission() {
    const Bytes data(1024, B{5});
    for (const bool compressed : {false, true}) {
        if (compressed && !zstd_available()) {
            continue;
        }
        const std::array chunks{BlobChunkInput{data, compressed}};
        const auto input = std::get<Bytes>(encode_blob(chunks));
        const LazyReader reader(std::get<DocumentReader>(DocumentReader::open_memory(input)));
        for (int i = 0; i < 2; ++i) {
            const auto result = std::get<Value>(reader.at(0));
            check(result && result->bytes == data, "return verified uncompressed bytes");
        }
        check(reader.stats().hits == 1 && reader.stats().bytes >= data.size(),
              "account for decoded chunk size on admission");
        auto damaged = input;
        damaged.back() ^= B{1};
        const LazyReader broken(std::get<DocumentReader>(DocumentReader::open_memory(damaged)));
        for (int i = 0; i < 2; ++i) {
            const auto failure = std::get<DocumentError>(broken.at(0));
            check(failure.code == DocumentErrorCode::integrity_failure && failure.path.logical_index == 0,
                  "recheck invalid chunk");
        }
        check(broken.stats().misses == 2 && broken.stats().entries == 0,
              "failed integrity check never enters the cache");
    }
}

void test_prefetch() {
    auto bytes = encode_items(ValueType::boolean);
    auto source = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const LazyReader reader(source, {LazyCachePolicy::lru, 4096, true});
    expect_item(reader, 0);
    expect_item(reader, 3);
    check(reader.stats().prefetched == 0, "random reads do not prefetch");
    expect_item(reader, 1);
    expect_item(reader, 2);
    check(reader.stats().prefetched == 0, "prefetch skips an already cached item");
    expect_item(reader, 3);
    check(reader.stats().prefetched == 1, "prefetch next sequential item");
    expect_item(reader, 4);
    check(reader.stats().hits == 2 && reader.stats().prefetched == 1, "prefetch respects list end");

    auto damaged = bytes;
    damaged.back() = B{2};
    source = std::get<DocumentReader>(DocumentReader::open_memory(damaged));
    const LazyReader partial(source, {LazyCachePolicy::lru, 4096, true});
    expect_item(partial, 2);
    expect_item(partial, 3);
    check(partial.stats().prefetched == 0, "speculative value validation failure is not cached");
    const auto original = std::get<DocumentError>(source.at(4));
    const auto failure = std::get<DocumentError>(partial.at(4));
    check(failure.code == original.code && failure.offset == original.offset, "direct read still validates its value");
}

void test_lazy_sections() {
    const auto child = encode_items(ValueType::unsigned_integer);
    const std::array sections{ContainerSection{1, 1, true, child},
                              ContainerSection{3, 0xff, false, child}};
    auto bytes = std::get<Bytes>(encode_container(sections));
    CancellationToken token;
    OperationLimits budget;
    budget.max_reference_steps = 1;
    ReadLimits limits;
    limits.context = std::make_shared<OperationContext>(budget, token);
    LazyReader root(std::get<DocumentReader>(DocumentReader::open_memory(bytes, limits)));
    using Section = std::optional<DocumentReader>;
    const auto origin = std::get<Section>(root.section(1)).value();
    check(!std::get<Section>(root.section(2)), "absent section");
    check(!std::get<Section>(root.section(3)) && !std::get<Section>(root.section(3)) &&
          root.stats().hits == 1, "warm unknown optional section stays absent");
    check(std::get<Section>(root.section(1))->info().entry_count == 5 && root.stats().hits == 2,
          "warm known section retains the reader");
    const FieldValue ref{ValueType::reference, {B{1}}};
    check(std::holds_alternative<DocumentReader>(root.resolve_reference(origin, ref)), "single cycle hop");
    check(std::get<DocumentError>(root.resolve_reference(origin, ref)).code ==
          DocumentErrorCode::resource_limit, "charge even warm hops");
    token.cancel();
    check(std::get<DocumentError>(root.section(1)).code == DocumentErrorCode::cancelled,
          "cancel warm section lookup");
    bytes.pop_back();
    check(std::holds_alternative<DocumentError>(DocumentReader::open_memory(bytes)),
          "reject directory extent past source");
}

void test_lazy_views() {
    constexpr std::array path{std::uint64_t{0}};
    constexpr std::array missing{std::uint64_t{2}};
    auto view = [&] {
        const Bytes list{B{2}, B{3}, B{1}, B{42}, B{3}, B{1}, B{7}};
        const std::array fields{StandardField{1, "x", ValueType::list, list}};
        auto bytes = std::get<Bytes>(encode_standard_fields_v1_1(fields, {}, {1, 1, 1, 1, 1}));
        ReadLimits limits;
        limits.context = std::make_shared<OperationContext>();
        LazyReader reader(std::get<DocumentReader>(DocumentReader::open_memory(bytes, limits)));
        using View = std::optional<FieldValueView>;
        const auto before = limits.context->usage().materialized_bytes;
        auto first = std::get<View>(reader.field_path_view(1, path)).value();
        check(limits.context->usage().materialized_bytes == before + 1, "only materialize selected leaf");
        check(!std::get<View>(reader.field_path_view(1, missing)), "missing position");
        const auto eager = std::get<Value>(reader.field(1)).value();
        const auto item = std::get<Value>(reader.reader().nested_at(eager, 0)).value();
        check(first.type == item.type && std::ranges::equal(first.payload.bytes(), item.bytes),
              "match eager item");
        return first;
    }();
    check(view.payload.read_uint_le(0, 1) == 42, "leaf survives borrowed source destruction");
}

void test_fields() {
    constexpr std::array payload{B{5}, B{6}};
    const std::array fields{StandardField{7, "item", ValueType::bytes, payload}};
    const auto bytes = std::get<Bytes>(encode_standard_fields(fields));
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const LazyReader reader(source);
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto value = std::get<Value>(reader.field(7));
        check(value && value->bytes == Bytes{B{5}, B{6}}, "read field by ID");
        check(!std::get<Value>(reader.field(8)), "missing field stays absent");
        check(std::holds_alternative<DocumentError>(reader.at(7)), "list lookup preserves root mismatch");
    }
    check(reader.stats().hits == 2 && reader.stats().misses == 4 && reader.stats().entries == 2,
          "cache valid absence and keep lookup failures out of the cache");
    const auto alias = reader;
    alias.clear_cache();
    check(reader.stats().bytes == 0 && reader.stats().entries == 0 && reader.stats().evictions == 0,
          "explicit invalidation releases entries across copies without counting evictions");
    check(!std::get<Value>(reader.field(8)) && alias.stats().misses == 5,
          "an absent field must be looked up again after invalidation");
}

void test_record_blob_and_concurrency() {
    constexpr std::array payload{B{5}, B{6}, B{7}};
    constexpr std::array fields{SchemaFieldInput{3, ValueType::bytes, 1}};
    const std::array values{std::optional{RecordValueInput{ValueType::bytes, std::span(payload).first(1)}}};
    const std::array records{RecordInput{values}, RecordInput{values}, RecordInput{values}};
    const auto bytes = std::get<Bytes>(
        encode_schema_records({3, 4}, fields, records, SchemaLayout::inline_fields, {1, 1, 1, 1, 1}));
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const LazyReader reader(source, {LazyCachePolicy::lru, 4096, true});
    for (std::uint64_t index = 0; index < 3; ++index) {
        const auto field = std::get<Value>(reader.record_field(index, 3));
        check(field && field->bytes == Bytes{B{5}}, "read record field");
    }
    check(reader.stats().hits == 1 && reader.stats().prefetched == 1, "prefetch same field from next record");
    check(std::get<Value>(reader.resolved_record_field(0, 3)).has_value(), "read resolved record field");
    check(reader.stats().misses == 3, "field resolution has its own cache identity");

    const std::array chunks{BlobChunkInput{payload}};
    const auto blob = std::get<Bytes>(encode_blob(chunks));
    const LazyReader blob_reader(std::get<DocumentReader>(DocumentReader::open_memory(blob)));
    const auto slice = std::get<ByteView>(blob_reader.blob_view(2, 1));
    check(slice.read_uint_le(0, 1) == 7, "last blob byte");
    check(std::get<ByteView>(blob_reader.blob_view(3, 0)).size() == 0, "empty end view");
    check(std::holds_alternative<DocumentError>(blob_reader.blob_view(3, 1)), "past blob end");
    blob_reader.clear_cache();
    check(std::get<Bytes>(blob_reader.blob_range(0, 2)) == Bytes{B{5}, B{6}}, "read blob range");
    check(std::get<Bytes>(blob_reader.blob_range(0, 1)) == Bytes{B{5}}, "range length participates in cache identity");
    check(std::get<Bytes>(blob_reader.blob_range(1, 2)) == Bytes{B{6}, B{7}}, "range offset participates in cache identity");
    auto cache_read = [blob_reader] {
        for (int attempt = 0; attempt < 100; ++attempt) {
            auto copy = std::get<Bytes>(blob_reader.blob_range(1, 2));
            check(copy == Bytes{B{6}, B{7}}, "read blob range from shared cache");
            copy.front() = B{0};
        }
    };
    {
        auto first = std::async(std::launch::async, cache_read);
        auto second = std::async(std::launch::async, cache_read);
        first.get();
        second.get();
    }
    check(blob_reader.stats().hits == 200 && blob_reader.stats().entries == 3, "concurrent readers share consistent owning values");
}

void test_shared_metadata_budget() {
    constexpr std::array payload{B{9}};
    constexpr std::array fields{SchemaFieldInput{3, ValueType::bytes, 1}};
    const std::array values{std::optional{RecordValueInput{ValueType::bytes, payload}}};
    const std::array rows{RecordInput{values}};
    auto schema = std::get<Bytes>(encode_schema_records(
        {3, 4}, fields, rows, SchemaLayout::inline_fields, {1, 1, 1, 1, 1}));
    const std::array sections{ContainerSection{1, 2, true, schema}};
    const auto bytes = std::get<Bytes>(encode_container(sections));
    std::size_t reads = 0;
    ReadLimits limits;
    limits.trace_read = [&](auto, auto) { ++reads; };
    limits.context = std::make_shared<OperationContext>();
    using Child = std::optional<DocumentReader>;
    LazyReader root(std::get<DocumentReader>(DocumentReader::open_memory(bytes, limits)));
    const auto child = std::get<Child>(root.section(1)).value();
    LazyReader rows_reader(child);
    reads = 0;
    const auto cold = std::get<Value>(rows_reader.resolved_record_field(0, 3)).value();
    const auto total = root.stats().bytes + rows_reader.stats().bytes;
    check(reads && cold.bytes == Bytes{B{9}} && limits.context->usage().retained_bytes == total,
          "shared schema and resolved value charge");
    reads = 0;
    const auto warm = std::get<Value>(rows_reader.resolved_record_field(0, 3)).value();
    check(!reads && cold.bytes == warm.bytes && limits.context->usage().peak_retained_bytes == total,
          "warm resolution adds no reads or retained bytes");
    rows_reader.clear_cache();
    root.clear_cache();
    check(!limits.context->usage().retained_bytes && child.schema_info(), "live child after cache clear");

    OperationLimits tight;
    tight.max_retained_bytes = total - 1;
    limits.context = std::make_shared<OperationContext>(tight);
    LazyReader bounded(std::get<DocumentReader>(DocumentReader::open_memory(bytes, limits)));
    LazyReader second(std::get<Child>(bounded.section(1)).value());
    check(std::get<Value>(second.resolved_record_field(0, 3))->bytes == cold.bytes &&
          bounded.stats().entries == 1 && second.stats().entries == 0,
          "shared cap denies value admission while metadata is resident");
}

void test_cache_budgets() {
    const auto bytes = encode_items(ValueType::boolean);
    const auto source = std::get<DocumentReader>(DocumentReader::open_memory(bytes));
    const auto tight = OperationContext::create({.max_live_allocated_bytes = 1});
    const LazyReader denied(source, {LazyCachePolicy::clock, 4096, false, tight});
    expect_item(denied, 0);
    check(denied.stats().entries == 0 && tight->usage().retained_bytes == 0 &&
              tight->usage().live_allocated_bytes == 0, "decline an unaffordable cache copy without failing the read");

    const auto cache = OperationContext::create({.max_materialized_bytes = 1});
    const LazyReader reader(source, {LazyCachePolicy::lru, 4096, false, cache});
    expect_item(reader, 0);
    check(cache->usage().live_allocated_bytes == reader.stats().bytes,
          "cached storage counts toward the live budget");
    expect_item(reader, 0);
    const auto exhausted = reader.at(0);
    check(std::holds_alternative<DocumentError>(exhausted) &&
              std::get<DocumentError>(exhausted).code == DocumentErrorCode::resource_limit &&
              reader.stats().hits == 1, "a second owning copy exceeds the warm-read materialization budget");
    reader.clear_cache();
    check(cache->usage().live_allocated_bytes == 0 && cache->usage().retained_bytes == 0,
          "clear releases both charges");
}

void test_operation_context() {
    const auto list_bytes = encode_items(ValueType::unsigned_integer);
    auto ctx = OperationContext::create();
    {
        ReadLimits limits;
        limits.context = ctx;
        const auto source = std::get<DocumentReader>(DocumentReader::open_memory(list_bytes, limits));
        const LazyReader reader(source, {LazyCachePolicy::lru, 4096, false, ctx});
        expect_item(reader, 0);
        expect_item(reader, 1);
        check(ctx->usage().retained_bytes > 0 &&
                  ctx->usage().peak_retained_bytes >= ctx->usage().retained_bytes,
              "lazy cache accounts retained bytes to shared context");
        reader.clear_cache();
        check(ctx->usage().retained_bytes == 0, "clear releases cached bytes before reader destruction");
        expect_item(reader, 1);
    }
    check(ctx->usage().retained_bytes == 0, "dropping lazy reader releases retained cache lease");

    OperationLimits tight_limits;
    tight_limits.max_retained_bytes = 1;
    auto tight_ctx = OperationContext::create(tight_limits);
    {
        ReadLimits limits;
        limits.context = tight_ctx;
        const auto source = std::get<DocumentReader>(DocumentReader::open_memory(list_bytes, limits));
        const LazyReader reader(source, {LazyCachePolicy::lru, 4096, false, tight_ctx});
        expect_item(reader, 0);
        check(reader.stats().entries == 0 && tight_ctx->usage().retained_bytes == 0,
              "skip retaining cache entry when context retained budget is exhausted");
    }

    constexpr std::array payload{B{5}, B{6}, B{7}};
    const std::array fields{StandardField{7, "item", ValueType::bytes, payload}};
    const auto field_bytes = std::get<Bytes>(encode_standard_fields(fields));
    const std::array chunks{BlobChunkInput{payload}};
    const auto blob_bytes = std::get<Bytes>(encode_blob(chunks));

    CancellationToken token;
    auto cancel_ctx = OperationContext::create({}, token);
    const LazyReader list_lazy(
        std::get<DocumentReader>(DocumentReader::open_memory(list_bytes, {.context = cancel_ctx})),
        {LazyCachePolicy::lru, 4096, false, cancel_ctx});
    const LazyReader field_lazy(
        std::get<DocumentReader>(DocumentReader::open_memory(field_bytes, {.context = cancel_ctx})),
        {LazyCachePolicy::lru, 4096, false, cancel_ctx});
    const LazyReader blob_lazy(
        std::get<DocumentReader>(DocumentReader::open_memory(blob_bytes, {.context = cancel_ctx})),
        {LazyCachePolicy::lru, 4096, false, cancel_ctx});

    expect_item(list_lazy, 0);
    check(std::holds_alternative<Value>(field_lazy.field(7)), "warm field cache");
    check(std::get<Bytes>(blob_lazy.blob_range(0, 2)) == Bytes{B{5}, B{6}}, "warm blob cache");

    const LazyReader split(list_lazy.reader(),
                           {LazyCachePolicy::lru, 4096, false, OperationContext::create()});
    expect_item(split, 0);
    token.cancel();
    const auto denied = split.at(0);
    check(std::holds_alternative<DocumentError>(denied) &&
              std::get<DocumentError>(denied).code == DocumentErrorCode::cancelled &&
              split.stats().hits == 0, "cache context cannot hide source cancellation");
    check(std::get<DocumentError>(list_lazy.at(0)).code == DocumentErrorCode::cancelled,
          "cancelled list lookup fails even on cache hit");
    check(std::get<DocumentError>(field_lazy.field(7)).code == DocumentErrorCode::cancelled,
          "cancelled field lookup fails even on cache hit");
    check(std::get<DocumentError>(blob_lazy.blob_range(0, 2)).code == DocumentErrorCode::cancelled,
          "cancelled blob lookup fails even on cache hit");
}

}  // namespace

int main() {
    test_eviction();
    test_chunk_admission();
    test_prefetch();
    test_invalidation();
    test_lazy_sections();
    test_lazy_views();
    test_fields();
    test_record_blob_and_concurrency();
    test_shared_metadata_budget();
    test_cache_budgets();
    test_operation_context();
}
