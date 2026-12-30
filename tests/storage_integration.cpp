// SPDX-License-Identifier: LGPL-3.0-only

#include <ddm/blob_stream.hpp>
#include <ddm/lazy.hpp>
#include <ddm/storage.hpp>

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace {
using namespace ddm;
using Bytes = std::vector<std::byte>;

// ddm-conformance fixtures/blob-chunks.md, first vector
constexpr unsigned char fixture[]{
    0x44, 0x44, 0x4D, 0x00, 0x01, 0x01, 0x10, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x00,
    0x00, 0x0A, 0x02,
    0x00, 0x09, 0x09, 0x83, 0x92, 0x06, 0xE3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
    0x00, 0x09, 0x09, 0x83, 0x92, 0x06, 0xE3, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
};

void check(bool ok) {
    if (!ok) std::abort();
}

template<class T>
T take(DocumentResult<T> value) { return std::get<T>(std::move(value)); }

void retained() {
    const auto raw = std::as_bytes(std::span{fixture});
    std::weak_ptr<const Bytes> weak;
    ReadLimits limits;
    limits.context = std::make_shared<OperationContext>();
    {
        auto view = [&] {
            Bytes data(2);
            data.insert(data.end(), raw.begin(), raw.end());
            data.push_back(std::byte{0});
            auto owner = std::make_shared<const Bytes>(std::move(data));
            weak = owner;
            auto root = take(MemorySource::from_shared(owner, 100));
            auto section = take(take(root.section(1, 53)).section(1, 51));
            check(std::holds_alternative<DocumentError>(
                DocumentReader::open_source(take(section.section(0, 50)))));
            OperationLimits low;
            low.max_retained_bytes = 50;
            ReadLimits denied;
            denied.context = std::make_shared<OperationContext>(low);
            check(std::get<DocumentError>(DocumentReader::open_source(section, denied)).code ==
                  DocumentErrorCode::resource_limit);
            auto reader = take(DocumentReader::open_source(section, limits));
            check(!reader.validate_all());
            LazyReader lazy(reader);
            check(take(lazy.blob_range(7, 4)) == Bytes{std::byte{'8'}, std::byte{'9'}, std::byte{'1'}, std::byte{'2'}});
            auto direct = take(reader.byte_view(0, raw.size()));
            check(direct.bytes().data() == owner->data() + 2);
            return direct;
        }();
        check(!weak.expired() && std::ranges::equal(view.bytes(), raw));
        check(limits.context->usage().retained_bytes == raw.size());
    }
    check(weak.expired() && !limits.context->usage().retained_bytes);
}
}  // namespace

int main() {
    retained();
}
