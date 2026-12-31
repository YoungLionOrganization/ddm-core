// SPDX-License-Identifier: LGPL-3.0-only
// 5.2.5.1 Native overflow storage.
#include <ddm/storage.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace ddm;
using B = std::byte;
using Bytes = std::vector<B>;
using Code = DocumentErrorCode;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "overflow check failed at line %d\n", line);
        std::abort();
    }
}
#define CHECK(x) check((x), __LINE__)

template<class T>
T take(DocumentResult<T> result) { return std::get<T>(std::move(result)); }

template<class T>
Code failure(DocumentResult<T> result) { return std::get<DocumentError>(result).code; }

void verify(const OverflowStore& store, OverflowHandle handle, const Bytes& expected) {
    Bytes out(expected.size());
    CHECK(take(store.size(handle)) == out.size());
    CHECK(!store.read(handle, 0, out) && out == expected);
}

void boundaries() {
    CHECK(failure(OverflowStore::create(0, 10)) == Code::invalid_structure);
    CHECK(failure(OverflowStore::create(std::numeric_limits<std::size_t>::max(), 10)) == Code::resource_limit);
    auto store = take(OverflowStore::create(2, 5));
    Bytes abc{B{65}, B{66}, B{67}};
    const auto a = take(store->allocate(abc));
    abc[0] = B{0};
    verify(*store, a, {B{65}, B{66}, B{67}});
    CHECK(failure(store->allocate(abc)) == Code::resource_limit);
    const auto b = take(store->allocate({}));
    CHECK(a.id() == 1 && b.id() == 2 && a.generation() == 1);
    CHECK(failure(store->allocate({})) == Code::resource_limit);
    verify(*store, b, {});
    Bytes part(2);
    CHECK(!store->read(a, 1, part) && part[0] == B{66} && part[1] == B{67});
    CHECK(!store->read(a, 3, {}));
    const auto saved = part;
    CHECK(store->read(a, 2, part)->code == Code::truncated_input && part == saved);
    CHECK(store->read(a, UINT64_MAX, {})->code == Code::truncated_input);
    const auto same = take(store->replace(a, abc));
    CHECK(same.id() == a.id() && same.generation() == 2);
    CHECK(store->read(a, 0, part)->code == Code::conflict && part == saved);
    CHECK(failure(store->replace(a, {})) == Code::conflict);
    CHECK(failure(store->size(a)) == Code::conflict);
    CHECK(failure(store->replace(b, abc)) == Code::resource_limit);
    verify(*store, same, abc);
    const auto smaller = take(store->replace(same, part));
    const auto larger = take(store->replace(b, abc));
    verify(*store, smaller, part);
    verify(*store, larger, abc);
    auto other = take(OverflowStore::create(1, 0));
    auto empty = take(other->allocate({}));
    CHECK(empty.id() == a.id() && empty.generation() == a.generation());
    CHECK(failure(other->replace(a, {})) == Code::conflict);
    store.reset();
    CHECK(other->read(a, 0, {})->code == Code::conflict);
    verify(*other, empty, {});
}

void budgets() {
    auto ctx = OperationContext::create({.max_retained_bytes = 5});
    auto store = take(OverflowStore::create(1, 5, ctx));
    const auto base = ctx->usage().live_allocated_bytes;
    CHECK(base > 0);
    const Bytes bytes(3, B{7});
    auto old = take(store->allocate(bytes));
    CHECK(failure(store->replace(old, bytes)) == Code::resource_limit);
    CHECK(ctx->usage().live_allocated_bytes == base + 3 && ctx->usage().retained_bytes == 3);
    verify(*store, old, bytes);
    auto next = take(store->replace(old, Bytes(2)));
    CHECK(ctx->usage().peak_retained_bytes == 5 && ctx->usage().live_allocated_bytes == base + 2);
    ctx->cancel();
    Bytes out(2, B{1});
    CHECK(store->read(next, 0, out)->code == Code::cancelled && out == Bytes(2, B{1}));
    CHECK(failure(store->replace(next, {})) == Code::cancelled);
    store.reset();
    CHECK(!ctx->usage().live_allocated_bytes && !ctx->usage().retained_bytes);
    auto tight = OperationContext::create({.max_live_allocated_bytes = base + 5});
    auto limited = take(OverflowStore::create(1, 5, tight));
    auto value = take(limited->allocate(bytes));
    CHECK(failure(limited->replace(value, bytes)) == Code::resource_limit);
    verify(*limited, value, bytes);
    auto denied = OperationContext::create({.max_live_allocated_bytes = 1});
    CHECK(failure(OverflowStore::create(1, 1, denied)) == Code::resource_limit);
    auto work = OperationContext::create({.max_work = 1});
    auto bounded = take(OverflowStore::create(1, 5, work));
    CHECK(failure(bounded->allocate(bytes)) == Code::resource_limit);
}

void transfer_limits() {
    auto ctx = OperationContext::create({.max_input_bytes = 3, .max_output_bytes = 3});
    auto store = take(OverflowStore::create(2, 6, ctx));
    const Bytes abc{B{65}, B{66}, B{67}};
    const auto first = take(store->allocate(abc));
    CHECK(failure(store->replace(first, Bytes(1))) == Code::resource_limit);
    CHECK(failure(store->allocate(Bytes(1))) == Code::resource_limit);
    const auto second = take(store->allocate({}));
    CHECK(second.id() == 2);
    verify(*store, first, abc);
    Bytes out(1, B{42});
    CHECK(store->read(first, 0, out)->code == Code::resource_limit && out.front() == B{42});
    CHECK(ctx->usage().input_bytes == 3 && ctx->usage().output_bytes == 3);
    const auto cleared = take(store->replace(first, {}));
    CHECK(!take(store->size(cleared)) && !ctx->usage().retained_bytes);
    store.reset();
    CHECK(!ctx->usage().live_allocated_bytes);

    // Even after destruction, a new store with identical numbers cannot
    // adopt a handle issued by the old one.
    auto fresh = take(OverflowStore::create(1, 3));
    const auto current = take(fresh->allocate(abc));
    CHECK(current.id() == first.id() && current.generation() == first.generation());
    CHECK(failure(fresh->replace(first, {})) == Code::conflict);
    verify(*fresh, current, abc);
}

// 5.2.5.2. A pin protects logical contents across physical moves.
void lifetime() {
    auto ctx = OperationContext::create();
    auto store = take(OverflowStore::create(2, 3, ctx));
    const Bytes data{B{65}, B{66}, B{67}};
    const auto stale = take(store->allocate({}));
    const auto a = take(store->replace(stale, data));
    const auto b = take(store->allocate({}));
    CHECK(failure(store->pin(stale)) == Code::conflict);
    CHECK(store->release(stale)->code == Code::conflict);
    CHECK(store->relocate(stale)->code == Code::conflict);
    {
        auto first = take(store->pin(a));
        {
            auto second = take(store->pin(a));
            auto copy = second;
            CHECK(!store->relocate(a));
            CHECK(ctx->usage().peak_retained_bytes == 6 && ctx->usage().retained_bytes == 3);
            verify(*store, copy.handle(), data);
            CHECK(store->release(a)->code == Code::conflict);
        }
        CHECK(store->release(a)->code == Code::conflict);
        CHECK(failure(store->replace(first.handle(), {})) == Code::conflict);
        CHECK(!store->relocate(b));
    }
    CHECK(!store->release(a) && !ctx->usage().retained_bytes);
    CHECK(store->release(a)->code == Code::conflict);
    CHECK(failure(store->allocate(Bytes(4))) == Code::resource_limit);
    const auto c = take(store->allocate(data));
    CHECK(c.id() == 3 && c.generation() == 1);
    CHECK(failure(store->size(a)) == Code::conflict && failure(store->pin(stale)) == Code::conflict);
    verify(*store, b, {});
    verify(*store, c, data);
    auto other = take(OverflowStore::create(2, 3));
    auto foreign = take(other->allocate({}));
    CHECK(other->release(stale)->code == Code::conflict && other->relocate(stale)->code == Code::conflict);
    CHECK(failure(other->pin(stale)) == Code::conflict);
    verify(*other, foreign, {});
    {
        auto survivor = take(store->pin(c));
        store.reset();
        CHECK(!ctx->usage().retained_bytes);
        CHECK(failure(other->pin(survivor.handle())) == Code::conflict);
    }
    CHECK(!ctx->usage().live_allocated_bytes);
}

void rollback() {
    auto ctx = OperationContext::create({.max_retained_bytes = 5, .max_reference_steps = 1});
    auto store = take(OverflowStore::create(1, 3, ctx));
    const Bytes bytes(3, B{8});
    auto handle = take(store->allocate(bytes));
    {
        auto pin = take(store->pin(handle));
        const auto live = ctx->usage().live_allocated_bytes;
        CHECK(failure(store->pin(handle)) == Code::resource_limit);
        CHECK(store->relocate(handle)->code == Code::resource_limit);
        CHECK(ctx->usage().live_allocated_bytes == live && ctx->usage().retained_bytes == 3);
        CHECK(store->release(handle)->code == Code::conflict);
        verify(*store, pin.handle(), bytes);
    }
    CHECK(!store->release(handle));
    auto next = take(store->allocate(bytes));
    ctx->cancel();
    CHECK(store->release(next)->code == Code::cancelled);
    CHECK(store->relocate(next)->code == Code::cancelled);
    CHECK(failure(store->pin(next)) == Code::cancelled);
    CHECK(ctx->usage().retained_bytes == 3);
}

void pin_copy_and_reuse_failure() {
    auto ctx = OperationContext::create({.max_retained_bytes = 2});
    auto store = take(OverflowStore::create(1, 4, ctx));
    const auto old = take(store->allocate({}));
    const auto baseline = ctx->usage().live_allocated_bytes;
    std::optional<OverflowPin> last;
    {
        const auto original = take(store->pin(old));
        last = original;
    }
    CHECK(store->release(old)->code == Code::conflict);
    CHECK(failure(store->replace(old, Bytes(1))) == Code::conflict);
    CHECK(!store->relocate(last->handle()));
    last.reset();
    CHECK(ctx->usage().live_allocated_bytes == baseline);
    CHECK(!store->release(old));
    // Fits the logical limit. Staging fails after allocation is charged.
    CHECK(failure(store->allocate(Bytes(3))) == Code::resource_limit);
    CHECK(ctx->usage().live_allocated_bytes == baseline && !ctx->usage().retained_bytes);
    const auto fresh = take(store->allocate(Bytes(2)));
    CHECK(fresh.id() == old.id() + 1 && fresh.generation() == old.generation());
    CHECK(store->release(old)->code == Code::conflict);
    CHECK(store->relocate(old)->code == Code::conflict);
    CHECK(failure(store->pin(old)) == Code::conflict);
    CHECK(failure(store->replace(old, {})) == Code::conflict);
    verify(*store, fresh, Bytes(2));
}

void reuse() {
    auto store = take(OverflowStore::create(4, 32));
    std::array<Bytes, 4> values;
    std::vector<OverflowHandle> handles;
    for (const auto& bytes : values) handles.push_back(take(store->allocate(bytes)));
    std::vector<OverflowHandle> retired;
    for (std::size_t round = 0; round < 256; ++round) {
        const auto left = round % 4;
        const auto right = (left + 1) % 4;
        for (auto i : {left, right}) {
            retired.push_back(handles[i]);
            CHECK(!store->release(handles[i]));
        }
        for (auto i : {left, right}) {
            values[i] = Bytes((round + i) % 9, static_cast<B>(round));
            handles[i] = take(store->allocate(values[i]));
            CHECK(!store->relocate(handles[i]));
        }
        for (const auto& old : retired) CHECK(failure(store->size(old)) == Code::conflict);
        for (std::size_t i = 0; i < values.size(); ++i) verify(*store, handles[i], values[i]);
    }
}

// 5.2.5.3. Physical holes and logical capacity are different quantities.
void compaction() {
    auto ctx = OperationContext::create();
    auto store = take(OverflowStore::create(4, 10, ctx));
    const auto report = [&](std::size_t used, std::size_t allocated, std::size_t cost) {
        const auto stats = store->space();
        CHECK(stats.used_bytes == used && stats.allocated_bytes == allocated);
        CHECK(stats.free_bytes == 10 - used && stats.fragmented_bytes == allocated - used);
        CHECK(stats.relocation_bytes == cost && ctx->usage().retained_bytes == allocated);
    };
    report(0, 0, 0);
    CHECK(take(store->compact(0)) == 0);
    const Bytes abc{B{65}, B{66}, B{67}}, middle(5, B{99}), end{B{0}, B{255}};
    const auto a = take(store->allocate(abc));
    const auto b = take(store->allocate(middle));
    const auto c = take(store->allocate(end));
    const auto empty = take(store->allocate({}));
    auto pin = take(store->pin(a));
    report(10, 10, 10);
    CHECK(failure(store->compact(9)) == Code::resource_limit);
    report(10, 10, 10);
    CHECK(take(store->compact(10)) == 10);
    report(10, 10, 0);
    CHECK(ctx->usage().peak_retained_bytes == 20 && ctx->usage().input_bytes == 10 &&
          ctx->usage().output_bytes == 0);
    const auto allocated = ctx->usage().allocated_bytes;
    CHECK(take(store->compact(0)) == 0 && ctx->usage().allocated_bytes == allocated);
    CHECK(store->release(a)->code == Code::conflict && failure(store->replace(a, {})) == Code::conflict);
    verify(*store, pin.handle(), abc);
    verify(*store, empty, {});
    Bytes suffix(1);
    CHECK(!store->read(c, 1, suffix) && suffix[0] == B{255});
    CHECK(!store->release(b));
    report(5, 10, 5);
    CHECK(!store->relocate(c));
    report(5, 12, 5);
    auto fresh = take(store->allocate(middle));
    report(10, 17, 10);
    CHECK(take(store->compact(10)) == 10);
    report(10, 10, 0);
    CHECK(failure(store->size(b)) == Code::conflict);
    auto smaller = take(store->replace(fresh, end));
    CHECK(failure(store->size(fresh)) == Code::conflict);
    report(7, 12, 7);
    verify(*store, smaller, end);
    verify(*store, c, end);
    CHECK(!store->release(c));
    report(5, 12, 5);
    CHECK(!store->relocate(a));
    report(5, 5, 5);
    CHECK(!store->release(smaller));
    report(3, 3, 0);
    verify(*store, pin.handle(), abc);
    store.reset();
    CHECK(!ctx->usage().retained_bytes);
}

void compaction_limits() {
    auto ctx = OperationContext::create({.max_retained_bytes = 11});
    auto store = take(OverflowStore::create(3, 6, ctx));
    const Bytes pair{B{4}, B{8}};
    auto a = take(store->allocate(pair));
    auto b = take(store->allocate(pair));
    auto c = take(store->allocate(pair));
    auto pin = take(store->pin(b));
    const auto prior = ctx->usage().live_allocated_bytes;
    CHECK(failure(store->compact(6)) == Code::resource_limit);
    CHECK(ctx->usage().live_allocated_bytes == prior && ctx->usage().retained_bytes == 6);
    CHECK(store->space().relocation_bytes == 6 && store->release(b)->code == Code::conflict);
    verify(*store, a, pair);
    verify(*store, pin.handle(), pair);
    verify(*store, c, pair);
    CHECK(!store->release(a) && take(store->compact(4)) == 4);
    CHECK(!store->release(c));
    CHECK(store->space().fragmented_bytes == 2 && take(store->compact(2)) == 2);
    CHECK(store->space().fragmented_bytes == 0 && ctx->usage().retained_bytes == 2);
    auto next = take(store->allocate(pair));
    CHECK(next.id() == 4 && failure(store->size(c)) == Code::conflict);
    verify(*store, pin.handle(), pair);
    ctx->cancel();
    CHECK(failure(store->compact(4)) == Code::cancelled && store->space().relocation_bytes == 4);
    auto work = OperationContext::create({.max_work = 6});
    auto tight = take(OverflowStore::create(2, 4, work));
    take(tight->allocate(pair));
    take(tight->allocate(pair));
    CHECK(failure(tight->compact(4)) == Code::resource_limit && tight->space().allocated_bytes == 4);
}

void fragmented_rollback() {
    auto probe = OperationContext::create();
    auto sample = take(OverflowStore::create(3, 6, probe));
    const auto base = probe->usage().live_allocated_bytes;
    auto ctx = OperationContext::create({.max_live_allocated_bytes = base + 12});
    auto store = take(OverflowStore::create(3, 6, ctx));
    const Bytes pair{B{1}, B{2}};
    const auto first = take(store->allocate(pair));
    const auto old = take(store->allocate(pair));
    const auto last = take(store->allocate(pair));
    CHECK(take(store->compact(6)) == 6);
    const Bytes changed{B{3}, B{4}};
    const auto fresh = take(store->replace(old, changed));
    // Six packed bytes plus two private bytes fit. A second six-byte
    // destination would require fourteen live payload bytes.
    CHECK(failure(store->compact(6)) == Code::resource_limit);
    const auto stats = store->space();
    CHECK(stats.allocated_bytes == 8 && stats.fragmented_bytes == 2 && stats.free_bytes == 0);
    CHECK(ctx->usage().live_allocated_bytes == base + 8 && ctx->usage().retained_bytes == 8);
    CHECK(failure(store->size(old)) == Code::conflict);
    verify(*store, first, pair);
    verify(*store, last, pair);
    verify(*store, fresh, changed);
    CHECK(!store->release(fresh));
    CHECK(take(store->compact(4)) == 4 && store->space().allocated_bytes == 4);
    CHECK(ctx->usage().live_allocated_bytes == base + 4);
    CHECK(!store->release(last) && !store->release(first));
    CHECK(store->space().allocated_bytes == 0 && store->space().free_bytes == 6);
    CHECK(!ctx->usage().retained_bytes);
    store.reset();
    CHECK(!ctx->usage().live_allocated_bytes);
}

void model() {
    auto store = take(OverflowStore::create(8, 64));
    std::array<Bytes, 8> values;
    std::vector<OverflowHandle> handles;
    for (const auto& value : values) handles.push_back(take(store->allocate(value)));
    std::uint32_t seed = 61;
    for (unsigned step = 0; step < 1024; ++step) {
        seed = seed * 1664525u + 1013904223u;
        const auto index = (seed >> 16) % values.size();
        Bytes candidate(seed % 23, static_cast<B>(step % 256));
        std::size_t total = candidate.size();
        for (std::size_t i = 0; i < values.size(); ++i) if (i != index) total += values[i].size();
        const auto prior = handles[index];
        auto result = store->replace(prior, candidate);
        if (total > 64) {
            CHECK(failure(result) == Code::resource_limit);
        } else {
            handles[index] = take(result);
            CHECK(handles[index].id() == prior.id() && handles[index].generation() == prior.generation() + 1);
            CHECK(failure(store->size(prior)) == Code::conflict);
            values[index] = std::move(candidate);
        }
        std::size_t used = 0;
        for (const auto& bytes : values) used += bytes.size();
        const auto stats = store->space();
        CHECK(stats.used_bytes == used && stats.free_bytes == 64 - used);
        CHECK(stats.allocated_bytes == used + stats.fragmented_bytes);
        if (step % 7 == 0) {
            CHECK(take(store->compact(used)) == stats.relocation_bytes);
            CHECK(store->space().allocated_bytes == used && store->space().relocation_bytes == 0);
        }
        for (std::size_t i = 0; i < values.size(); ++i) verify(*store, handles[i], values[i]);
    }
}
} // namespace

int main() {
    boundaries();
    budgets();
    transfer_limits();
    model();
    compaction();
    compaction_limits();
    fragmented_rollback();
    lifetime();
    rollback();
    pin_copy_and_reuse_failure();
    reuse();
}
