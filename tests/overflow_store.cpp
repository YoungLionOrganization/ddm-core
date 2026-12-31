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
        for (std::size_t i = 0; i < values.size(); ++i) verify(*store, handles[i], values[i]);
    }
}
} // namespace

int main() {
    boundaries();
    budgets();
    transfer_limits();
    model();
}
