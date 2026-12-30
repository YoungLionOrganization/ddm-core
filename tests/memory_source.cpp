// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/storage.hpp>

#include <array>
#include <cstdlib>
#include <limits>

namespace {
using namespace ddm;
using B = std::byte;
using Buffer = std::vector<B>;
constexpr auto maximum = std::numeric_limits<std::uint64_t>::max();

void check(bool condition) {
    if (!condition) std::abort();
}

template<class T>
T take(DocumentResult<T> result) {
    return std::get<T>(std::move(result));
}

template<class T>
void fails(const DocumentResult<T>& result, DocumentErrorCode code, std::uint64_t offset) {
    const auto& error = std::get<DocumentError>(result);
    check(error.code == code && error.offset == offset);
}

void lifetime() {
    std::weak_ptr<const Buffer> weak;
    const auto child = [&] {
        auto bytes = std::make_shared<const Buffer>(Buffer{B{5}, B{7}, B{9}, B{11}});
        weak = bytes;
        auto root = take(MemorySource::from_shared(bytes, maximum - 4));
        check(root.size() == 4 && root.random_access() && root.origin() == maximum - 4);
        const auto copy = root;
        auto moved = std::move(root);
        check(root.size() == 0);
        fails(root.view_at(0, 1), DocumentErrorCode::truncated_input, maximum - 4);
        auto section = take(moved.section(1, 3));
        auto nested = take(section.section(1, 1));
        check(nested.origin() == maximum - 2 && nested.size() == 1);
        auto view = take(nested.view_at(0, 1));
        check(view.bytes().data() == bytes->data() + 2);
        check(take(copy.section(4, 0)).origin() == maximum);
        fails(nested.section(maximum, 0), DocumentErrorCode::truncated_input, maximum - 1);
        fails(nested.view_at(0, maximum), DocumentErrorCode::truncated_input, maximum - 1);
        return nested;
    }();
    check(!weak.expired());
    const auto view = take(child.view_at(0, 1));
    check(view.bytes()[0] == B{9});
    auto source = take(MemorySource::from_view(view, 42));
    check(source.origin() == 42 && source.size() == 1);
    fails(MemorySource::from_view(view, maximum), DocumentErrorCode::invalid_structure, maximum);
}

void boundaries() {
    fails(MemorySource::from_shared(nullptr, 7), DocumentErrorCode::invalid_structure, 7);
    const Buffer local{};
    const std::shared_ptr<const Buffer> unowned(std::shared_ptr<const Buffer>{}, &local);
    fails(MemorySource::from_shared(unowned), DocumentErrorCode::invalid_structure, 0);
    auto empty = take(MemorySource::from_shared(std::make_shared<const Buffer>(), maximum));
    check(take(empty.view_at(0, 0)).size() == 0);
    check(take(empty.section(0, 0)).origin() == maximum);
    fails(empty.section(1, 0), DocumentErrorCode::truncated_input, maximum);
    fails(MemorySource::from_shared(std::make_shared<const Buffer>(1), maximum),
          DocumentErrorCode::invalid_structure, maximum);
}
}  // namespace

int main() {
    lifetime();
    boundaries();
}
