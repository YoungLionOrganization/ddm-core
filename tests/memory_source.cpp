// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/storage.hpp>

#include <algorithm>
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

void ranges() {
    const auto data = std::make_shared<const Buffer>(Buffer{B{99}, B{1}, B{2}, B{3}, B{4}, B{5}, B{98}});
    const auto root = take(MemorySource::from_shared(data, 100));
    const auto parent = take(root.section(1, 5));
    for (std::size_t start = 0; start <= 5; ++start) {
        for (std::size_t count = 0; start + count <= 5; ++count) {
            const auto child = take(parent.section(start, count));
            check(child.origin() == 101 + start && child.size() == count);
            for (std::size_t pos = 0; pos <= 6; ++pos) {
                for (std::size_t length = 0; length <= 6; ++length) {
                    std::array<B, 8> output;
                    output.fill(B{77});
                    auto expected = output;
                    const auto error = child.read_at(pos, std::span{output}.subspan(1, length));
                    const auto view = child.view_at(pos, length);
                    if (pos + length <= count) {
                        check(!error && std::get<ByteView>(view).size() == length);
                        for (std::size_t i = 0; i < length; ++i) {
                            expected[i + 1] = data->at(1 + start + pos + i);
                            check(std::get<ByteView>(view).bytes()[i] == expected[i + 1]);
                        }
                    } else {
                        check(error && error->code == DocumentErrorCode::truncated_input);
                        check(error->offset == 101 + start + count);
                        fails(view, error->code, error->offset);
                    }
                    check(output == expected);
                }
            }
        }
    }
    std::array<B, 1> sentinel{B{88}};
    const auto error = parent.read_at(maximum, sentinel);
    check(error && error->offset == 106 && sentinel[0] == B{88});
}

void container_window() {
    // Raw ddm-conformance fixtures/container-encrypted.md, section 7.
    constexpr unsigned char fixture[]{
        0x44, 0x44, 0x4D, 0x00, 0x01, 0x01, 0x14, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x11, 0x00, 0x00, 0x01,
        0x07, 0x01, 0x03, 0x17, 0x36,
        0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xA3, 0x55, 0x7F, 0x8E, 0xA4, 0xD3, 0x05, 0x28, 0x3E, 0x64, 0x1E, 0x38, 0xE1, 0xD4, 0xC8, 0x14,
        0x8A, 0xE3, 0x0D, 0x3D, 0x4C, 0x60, 0x6A, 0x6E, 0x06, 0x4F, 0xC4, 0xD2, 0xBB, 0xF3, 0x8C, 0x18, 0x72, 0x60,
    };
    const auto raw = std::as_bytes(std::span{fixture});
    std::weak_ptr<const Buffer> owner;
    {
        const auto retained = [&] {
            auto bytes = std::make_shared<const Buffer>(raw.begin(), raw.end());
            owner = bytes;
            const auto root = take(MemorySource::from_shared(bytes));
            const auto section = take(root.section(fixture[21], fixture[22]));
            check(section.origin() == 23 && section.size() == 54);
            fails(section.view_at(54, 1), DocumentErrorCode::truncated_input, 77);
            return take(section.view_at(20, 18));
        }();
        check(!owner.expired() && retained.bytes().data() == owner.lock()->data() + 43);
        const auto part = take(MemorySource::from_view(retained, 43));
        std::array<B, 18> output{};
        for (int attempt = 0; attempt < 2; ++attempt) {
            check(!part.read_at(0, output));
            check(std::ranges::equal(output, raw.subspan(43, 18)));
        }
    }
    check(owner.expired());
}
}  // namespace

int main() {
    lifetime();
    boundaries();
    ranges();
    container_window();
}
