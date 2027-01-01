// SPDX-License-Identifier: LGPL-3.0-only

#include "ddm/revisions.hpp"
#include "ddm/blocks.hpp"
#include "ddm/mapped_edit.hpp"
#include "ddm/schema.hpp"
#include "ddm/storage.hpp"
#include "ddm/writer.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>

namespace {

using namespace ddm;
using B = std::byte;
using Code = DocumentErrorCode;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

void check_error(const std::optional<DocumentError>& error, Code code, const char* message) {
    check(error && error->code == code, message);
}

void write_bytes(const std::filesystem::path& path, std::span<const B> bytes) {
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    output.close();
    check(static_cast<bool>(output), "write the revision fixture");
}

std::vector<B> read_bytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = input.tellg();
    check(size >= 0, "open the revision output");
    std::vector<B> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    check(static_cast<bool>(input), "read the revision output");
    return bytes;
}

std::vector<B> document(std::string_view content) {
    const std::array fields{StandardField{1, "content", ValueType::string,
                                         std::as_bytes(std::span{content})}};
    return std::get<std::vector<B>>(encode_standard_fields_v1_1(fields));
}

void exercise_blob_splice(const std::filesystem::path& directory) {
    const auto source = directory / "source-blob.ddm";
    const auto target = directory / "new-blob.ddm";
    const auto data = [](std::string_view text) { return std::as_bytes(std::span{text}); };
    const auto encode = [&](std::initializer_list<std::string_view> fields) {
        std::vector<BlobChunkInput> chunks;
        for (const auto field : fields) {
            chunks.push_back({data(field)});
        }
        return std::get<std::vector<B>>(encode_blob(chunks, 255));
    };
    const auto original = encode({"abcd", "efgh", "ij"});
    write_bytes(source, original);
    const auto expect = [&](std::uint64_t start, std::uint64_t count, std::string_view insert,
                            std::initializer_list<std::string_view> expected) {
        const auto output = encode(expected);
        check(!splice_blob_file(source, target, start, count, data(insert), 4,
                                std::max(original.size(), output.size())), "publish a bounded blob edit");
        check(read_bytes(target) == output && read_bytes(source) == original,
              "blob splice preserves source and exact unchanged frames");
        check_error(splice_blob_file(source, target, 0, 0, {}), Code::destination_exists,
                    "never overwrite an existing blob snapshot");
        check(read_bytes(target) == output, "collision preserves the prior snapshot");
        std::filesystem::remove(target);
    };
    expect(3, 3, "XY", {"abcX", "Ygh", "ij"});
    expect(4, 4, "", {"abcd", "ij"});
    expect(4, 0, "12345", {"abcd", "1234", "5", "efgh", "ij"});
    expect(5, 0, "Z", {"abcd", "eZfg", "h", "ij"});
    expect(10, 0, "k", {"abcd", "efgh", "ij", "k"});
    expect(9, 1, "", {"abcd", "efgh", "i"});
    expect(9, 0, "", {"abcd", "efgh", "ij"});
    expect(0, 10, "", {});
    const auto uneven = encode({"a", "bcde", "fg"});
#ifndef _WIN32
    {
        const auto retained = std::get<DocumentReader>(DocumentReader::open_file(source));
        write_bytes(target, uneven);
        std::filesystem::rename(target, source);
        const auto fresh = std::get<DocumentReader>(DocumentReader::open_file(source));
        check(std::ranges::equal(std::get<std::vector<B>>(retained.blob_range(7, 3)), data("hij")) &&
              std::ranges::equal(std::get<std::vector<B>>(fresh.blob_range(4, 3)), data("efg")),
              "replacement rebuilds blob extents without invalidating the retained file");
    }
#endif
    write_bytes(source, uneven);
    const auto edit_chunks = [&](std::uint64_t first, std::uint64_t count, std::string_view insert,
                                 std::initializer_list<std::string_view> expected) {
        check(!splice_blob_chunks_file(source, target, first, count, data(insert), 3) &&
                  read_bytes(target) == encode(expected) && read_bytes(source) == uneven,
              "chunk coordinates respect variable logical lengths");
        std::filesystem::remove(target);
    };
    edit_chunks(3, 0, "h", {"a", "bcde", "fg", "h"});
    edit_chunks(1, 1, "1234", {"a", "123", "4", "fg"});
    edit_chunks(1, 2, "", {"a"});
    edit_chunks(0, 3, "", {});
    check_error(splice_blob_chunks_file(source, target, 1, UINT64_MAX, {}), Code::invalid_structure,
                "reject wrapping chunk interval");
    check_error(splice_blob_chunks_file(source, target, 4, 0, {}), Code::invalid_structure,
                "reject insertion beyond last boundary");
    check_error(splice_blob_chunks_file(source, target, 3, 1, {}), Code::invalid_structure,
                "reject deletion past last chunk");
    check(!std::filesystem::exists(target) && read_bytes(source) == uneven, "invalid edits publish nothing");
    write_bytes(source, original);
    check_error(splice_blob_file(source, target, 10, 1, {}), Code::invalid_structure, "past EOF");
    check_error(splice_blob_file(source, target, 0, 0, data("x"), 0), Code::invalid_structure, "zero chunk");
    check_error(splice_blob_file(source, target, 10, 0, data("x"), 4, original.size() + 7),
                Code::resource_limit, "one byte short of the new raw frame");
    check_error(splice_blob_file(source, target, 4, 0, data("Z"), 1, 1024, {.max_fields = 3}),
                Code::resource_limit, "bound revised chunk count");
    const auto denied = OperationContext::create({.max_output_bytes = 1});
    check_error(splice_blob_file(source, target, 0, 1, {}, 4, 1024, {.context = denied}),
                Code::resource_limit, "deny publication after staging");
    check(denied->usage().temp_storage_bytes == 0 && denied->usage().peak_temp_storage_bytes != 0,
          "release staged storage on failure");
    auto corrupt = original;
    corrupt.back() ^= B{1};
    write_bytes(source, corrupt);
    check_error(splice_blob_file(source, target, 8, 2, {}), Code::integrity_failure,
                "reject corruption even in a removed chunk");
    check(!std::filesystem::exists(target) && read_bytes(source) == corrupt, "no publication or source change");
    {
        constexpr std::size_t block_size = 64 * 1024;
        const std::vector<B> block(block_size, B{0x31});
        const std::vector<BlobChunkInput> chunks(16, BlobChunkInput{block});
        const auto large = std::get<std::vector<B>>(encode_blob(chunks));
        write_bytes(source, large);
        constexpr std::size_t live_limit = 3 * block_size;
        const auto context = OperationContext::create({.max_live_allocated_bytes = live_limit});
        const std::vector<B> patch(4096, B{0x32});
        const auto middle = block_size * 8 - patch.size() / 2;
        check(!splice_blob_file(source, target, middle, patch.size(), patch, block_size, large.size(),
                                {.context = context}), "change 4 KiB across chunks under a sub-file live budget");
        const auto usage = context->usage();
        check(usage.live_allocated_bytes == 0 && usage.peak_allocated_bytes <= live_limit &&
                  usage.allocated_bytes >= 2 * 1024 * 1024 && usage.temp_storage_bytes == 0,
              "track cumulative validation work separately from live chunk storage");
        {
            const auto checked = std::get<DocumentReader>(DocumentReader::open_file(target));
            auto expected = std::vector<B>(block.size() * chunks.size(), B{0x31});
            std::ranges::copy(patch, expected.begin() + static_cast<std::ptrdiff_t>(middle));
            check(std::get<std::vector<B>>(checked.blob_range(0, expected.size())) == expected &&
                      read_bytes(source) == large, "only the requested logical bytes change");
        }
        std::filesystem::remove(target);
    }
    write_bytes(source, encode({}));
    check(!splice_blob_file(source, target, 0, 0, data("new")) && read_bytes(target) == encode({"new"}),
          "append to a zero-chunk blob");
    std::filesystem::remove(target);

    if (zstd_available()) {
        const std::array chunks{BlobChunkInput{data("first"), true}, BlobChunkInput{data("last"), true}};
        const auto compressed = std::get<std::vector<B>>(encode_blob(chunks, 255));
        write_bytes(source, compressed);
        check(!splice_blob_file(source, target, 6, 2, data("X")), "edit compressed chunk");
        const auto output = read_bytes(target);
        const auto before = std::get<DocumentReader>(DocumentReader::open_memory(compressed));
        const auto after = std::get<DocumentReader>(DocumentReader::open_memory(output));
        const auto boundary = std::get<BlobSplicePlan>(before.plan_blob_splice(6, 2, 1)).stored_begin;
        check(std::ranges::equal(std::span{compressed}.first(static_cast<std::size_t>(boundary)),
                                 std::span{output}.first(static_cast<std::size_t>(boundary))) &&
                  std::ranges::equal(std::get<std::vector<B>>(after.blob_range(0, 8)), data("firstlXt")),
              "keep untouched compressed bytes and decode the edited boundary");
        std::filesystem::remove(target);
    }
    if (aes_gcm_available()) {
        const std::array chunks{BlobCodecChunk{data("sealed")}};
        const auto sealed = std::get<std::vector<B>>(encode_authenticated_blob(chunks, {}, 1, {}, 512));
        write_bytes(source, sealed);
        check_error(splice_blob_file(source, target, 0, 1, {}), Code::unsupported_feature,
                    "no implicit authenticated chunk rewrite");
        check(!std::filesystem::exists(target) && read_bytes(source) == sealed, "sealed snapshot remains intact");
    }
    std::filesystem::remove(source);
}

void exercise_streamed_ranges(const std::filesystem::path& directory) {
    if (!aes_gcm_available()) return;
    const auto base = directory / "ranges-base.ddm";
    const auto target = directory / "ranges-revised.ddm";
    const auto delta = directory / "ranges-delta.ddm";
    const auto restored = directory / "ranges-restored.ddm";
    std::string body(80'000, 'a');
    write_bytes(base, document(body));
    body.front() = 'X';
    body.back() = 'Y';
    const auto revised = document(body);
    write_bytes(target, revised);
    check(!create_delta_file_streaming(base, target, delta), "stream distant replacements");
    check(std::filesystem::file_size(delta) == 163, "omit the unchanged 79998-byte gap");
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_file(delta));
        check(reader.info().entry_count == 2, "separate distant replacements");
    }
    check(!apply_delta_file(base, delta, restored) && read_bytes(restored) == revised,
          "reconstruct both streamed ranges");
    const auto original = read_bytes(base);
    const auto patch = read_bytes(delta);
    check_error(create_delta_file_streaming(base, target, delta), Code::destination_exists,
                "streaming never overwrites a patch");
    check(read_bytes(delta) == patch, "preserve the first patch");
    std::filesystem::remove(delta);
    std::filesystem::remove(restored);

    // The simple interval would exceed the file cap. Select the smaller
    // candidate before rejecting, and account for every staged byte.
    const auto exact = OperationContext::create({.max_output_bytes = 163, .max_temp_storage_bytes = 163});
    check(!create_delta_file_streaming(base, target, delta, revised.size(), {.context = exact}) &&
              read_bytes(delta) == patch && exact->usage().output_bytes == 163,
          "admit an exact multi-range budget");
    std::filesystem::remove(delta);
    const auto deny = [&](OperationLimits budget, CancellationToken token, Code code) {
        const auto context = OperationContext::create(budget, token);
        check_error(create_delta_file_streaming(base, target, delta, revised.size(), {.context = context}),
                    code, "fail bounded streaming operation");
        check(!std::filesystem::exists(delta) && !context->usage().temp_storage_bytes &&
                  read_bytes(base) == original && read_bytes(target) == revised, "no published or retained data");
    };
    deny({.max_output_bytes = 162}, {}, Code::resource_limit);
    deny({.max_temp_storage_bytes = 162}, {}, Code::resource_limit);
    deny({.max_input_bytes = exact->usage().input_bytes - 1}, {}, Code::resource_limit);
    deny({.max_work = exact->usage().work - 1}, {}, Code::resource_limit);
    CancellationToken cancelled;
    cancelled.cancel();
    deny({}, cancelled, Code::cancelled);

    const auto compare = [&](const std::string& old_text, const std::string& new_text,
                             std::uint64_t entries, std::uint64_t bytes, ReadLimits limits = {}) {
        const auto left = document(old_text);
        const auto right = document(new_text);
        write_bytes(base, left);
        write_bytes(target, right);
        check(!create_delta_file_streaming(base, target, delta, 1024 * 1024, limits),
              "publish a bounded range plan");
        {
            const auto reader = std::get<DocumentReader>(DocumentReader::open_file(delta));
            check(reader.info().entry_count == entries && reader.info().file_bytes == bytes,
                  "check selected directory count and complete cost");
        }
        check(!apply_delta_file(base, delta, restored) && read_bytes(restored) == right,
              "streamed plan reconstructs the exact revised bytes");
        std::filesystem::remove(delta);
        std::filesystem::remove(restored);
    };
    compare(body, body, 0, 113);
    compare(std::string(26, 'a'), "X" + std::string(24, 'a') + "Y", 1, 163);
    compare(std::string(27, 'a'), "X" + std::string(25, 'a') + "Y", 2, 163);
    compare(std::string(27, 'a'), "X" + std::string(25, 'a') + "Y", 1, 164, {.max_fields = 1});

    std::string shifted(80'000, 'a');
    shifted.replace(75'000, 3, "PQR");
    auto edited = shifted;
    edited.erase(75'000, 3);
    edited.insert(65'535, "XYZ");
    edited.front() = 'X';
    edited.back() = 'Y';
    compare(shifted, edited, 4, 113 + 4 * 24 + 5);
    compare(edited, shifted, 4, 113 + 4 * 24 + 5);

    // Retain a long island even after exhausting the shift search count.
    compare(std::string(80'000, 'a'), std::string(70'000, 'x') + std::string(9'999, 'a') + "Y",
            3, 113 + 3 * 24 + 70'001);
    // A 257th disjoint range discards the candidate, including its prefix.
    std::string scattered(256 * 32 + 1, 'a');
    for (std::size_t i = 0; i < scattered.size(); i += 32) scattered[i] = 'z';
    compare(std::string(scattered.size(), 'a'), scattered, 1, 113 + 24 + scattered.size());
}

void exercise_streamed_delta(const std::filesystem::path& directory) {
    const auto base = directory / "streamed-base.ddm";
    const auto target = directory / "streamed-revised.ddm";
    const auto delta = directory / "streamed-delta.ddm";
    const auto restored = directory / "streamed-restored.ddm";
    const auto old_bytes = document(std::string(70'000, 'a'));
    const auto new_bytes = document(std::string(137'000, 'b'));
    write_bytes(base, old_bytes);
    write_bytes(target, new_bytes);
    if (aes_gcm_available()) {
        const auto denied = OperationContext::create({.max_output_bytes = 0});
        check_error(create_delta_file_streaming(base, target, delta, 1024 * 1024, {.context = denied}),
                    Code::resource_limit, "reject delta exceeding output budget");
        check(!std::filesystem::exists(delta), "no delta published on budget failure");
    }
    const auto generated = create_delta_file_streaming(base, target, delta);
    if (!aes_gcm_available()) {
        check_error(generated, Code::provider_unavailable, "streamed delta generation needs SHA-256");
        return;
    }
    check(!generated, "generate a delta without buffering whole revisions");
    const auto reader = std::get<DocumentReader>(DocumentReader::open_file(delta));
    check(reader.info().entry_count >= 3, "split a large replacement into bounded edit extents");
    const auto limited = OperationContext::create({.max_output_bytes = new_bytes.size() - 1});
    check_error(apply_delta_file(base, delta, restored, 1024 * 1024, {.context = limited}),
                Code::resource_limit, "reject reconstructed target exceeding output budget");
    check(!std::filesystem::exists(restored), "no reconstruction published on budget failure");
    check(!apply_delta_file(base, delta, restored) && read_bytes(restored) == new_bytes,
          "reconstruct a revised document from an independently streamed delta");
}

void exercise_mapped_edit(const std::filesystem::path& directory) {
    const auto source = directory / "mapped-source.ddm";
    const auto target = directory / "mapped-target.ddm";
    const auto original = document("abc");
    write_bytes(source, original);
    auto edit = std::get<MappedEdit>(MappedEdit::open(source, original.size() + 1));
    check(edit.bytes().back() == B{'c'}, "open a private writable snapshot mapping");
    edit.bytes().back() = B{0xff};
    check_error(edit.publish(target), Code::invalid_utf8, "reject an invalid staged edit");
    check(!std::filesystem::exists(target) && read_bytes(source) == original, "preserve the original and destination");
    edit.bytes().back() = B{'d'};
    check(!edit.resize(original.size() + 1) && edit.bytes().back() == B{0}, "bounded growth zero-fills new bytes");
    check(!edit.resize(original.size()), "resize back to the verified extent");
    check_error(edit.resize(original.size() + 2), Code::resource_limit, "enforce the edit limit");
    check(!edit.publish(target), "publish a valid private edit as a fresh snapshot");
    auto expected = original;
    expected.back() = B{'d'};
    check(read_bytes(target) == expected && read_bytes(source) == original, "publish without modifying the source");
    check_error(edit.publish(target), Code::destination_exists, "a repeated edit cannot replace the published snapshot");
    auto moved = std::move(edit);
    check(!edit.active() && edit.bytes().empty(), "moved edit is inactive");
    check_error(edit.resize(1), Code::conflict, "reject resize after move");
    moved.abort();
    check_error(moved.commit(target), Code::conflict, "abort is terminal");
    auto first = MappedEdit::open_conditional(source);
#ifdef _WIN32
    check(std::get<DocumentError>(first).code == Code::unsupported_feature, "unsupported directory lock");
#else
    auto second = std::get<MappedEdit>(MappedEdit::open_conditional(source));
    auto& winner = std::get<MappedEdit>(first);
    winner.bytes().back() = B{'d'};
    check_error(winner.commit(source), Code::destination_exists, "default commit is create only");
    check(!winner.commit(source, EditPolicy::replace_if_unchanged) && !winner.active(), "commit once");
    check_error(second.commit(source, EditPolicy::replace_if_unchanged), Code::conflict, "reject stale writer");
    check(second.active() && read_bytes(source) == expected, "conflict preserves winner and private bytes");
    auto changed = std::get<MappedEdit>(MappedEdit::open_conditional(source));
    const auto stamp = std::filesystem::last_write_time(source);
    write_bytes(source, original);
    std::filesystem::last_write_time(source, stamp);
    check_error(changed.commit(source, EditPolicy::replace_if_unchanged), Code::conflict,
                "detect unchanged inode, size and timestamp with different content");
#endif
}

void exercise_blocks(const std::filesystem::path& directory) {
    const auto block_dir = directory / "blocks";
    check(std::filesystem::create_directory(block_dir), "create block directory");
    const auto data = document(std::string(96, 'x'));
    constexpr std::size_t block_bytes = 8;
    const auto first = std::span<const B>(data).first(block_bytes);
    const auto source = directory / "blocks-source.ddm";
    write_bytes(source, data);
    const auto initial = store_block(block_dir, first, block_bytes);
    if (!aes_gcm_available()) {
        check(std::get<DocumentError>(initial).code == Code::provider_unavailable,
              "block store reports a missing digest provider");
        check(std::get<DocumentError>(store_block_snapshot_file(block_dir, source, block_bytes)).code ==
              Code::provider_unavailable, "stream creation reports a missing digest provider");
        check(std::filesystem::is_empty(block_dir), "unavailable provider leaves no blocks");
        return;
    }

    const auto digest = std::get<Sha256Digest>(initial);
    const auto first_file = std::filesystem::directory_iterator(block_dir)->path();
    check(std::get<std::vector<B>>(load_block(block_dir, digest, block_bytes)) ==
          std::vector<B>(first.begin(), first.end()), "verify a content-addressed block");
    check(std::get<DocumentError>(load_block(block_dir, digest, block_bytes - 1)).code == Code::resource_limit,
          "bound block retrieval before allocation");
    const auto manifest = std::get<BlockSnapshot>(store_block_snapshot(block_dir, data, block_bytes));
    check(manifest.blocks.front() == digest &&
          static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator(block_dir),
                                                std::filesystem::directory_iterator{})) < manifest.blocks.size(),
          "reuse identical blocks across and within snapshots");
    const auto repeated = std::get<BlockSnapshot>(store_block_snapshot(block_dir, data, block_bytes));
    check(repeated.blocks == manifest.blocks && repeated.merkle == manifest.merkle, "snapshot replay is stable");
    const auto streamed = std::get<BlockSnapshot>(store_block_snapshot_file(block_dir, source, block_bytes));
    check(streamed.blocks == manifest.blocks && streamed.merkle == manifest.merkle &&
          streamed.logical_bytes == data.size(), "stream file blocks with unchanged identities");
    auto broken = data;
    broken.back() = B{0xff};
    const auto broken_source = directory / "blocks-invalid.ddm";
    write_bytes(broken_source, broken);
    check(std::get<DocumentError>(store_block_snapshot_file(block_dir, broken_source, block_bytes)).code ==
          Code::invalid_utf8, "validate input before storing its blocks");
    ReadLimits short_index;
    short_index.max_fields = 3;
    check(std::get<DocumentError>(store_block_snapshot_file(block_dir, source, block_bytes, short_index)).code ==
          Code::resource_limit, "bound the streaming manifest index");
    auto encoded = std::get<std::vector<B>>(encode_block_manifest(manifest));
    check(encoded.size() == 64 + manifest.blocks.size() * 32 &&
          std::to_integer<unsigned>(encoded[8]) == block_bytes, "write exact manifest framing");
    const auto decoded = std::get<BlockSnapshot>(decode_block_manifest(encoded));
    check(decoded.blocks == manifest.blocks && decoded.merkle == manifest.merkle &&
          decoded.logical_bytes == data.size(), "round-trip the persisted block manifest");
    check(std::get<DocumentError>(decode_block_manifest(std::span(encoded).first(encoded.size() - 1))).code ==
          Code::truncated_input, "reject an incomplete final digest");
    check(std::get<DocumentError>(decode_block_manifest(encoded, manifest.blocks.size() - 1)).code ==
          Code::resource_limit, "bound manifest count before allocation");
    encoded[4] = B{2};
    check(std::get<DocumentError>(decode_block_manifest(encoded)).code == Code::unsupported_feature,
          "reject an unknown manifest version");
    const auto restored = directory / "blocks-restored.ddm";
    auto incorrect = manifest;
    incorrect.merkle[0] ^= B{1};
    check_error(restore_block_snapshot(block_dir, incorrect, restored), Code::integrity_failure, "reject incorrect Merkle root");
    check(!std::filesystem::exists(restored), "do not publish an invalid manifest");
    check_error(restore_block_snapshot(block_dir, decoded, restored, data.size() - 1), Code::resource_limit,
                "reject a restore above the output budget before publication");
    const auto denied = OperationContext::create({.max_output_bytes = data.size() - 1});
    check_error(restore_block_snapshot(block_dir, decoded, restored, data.size(), {.context = denied}),
                Code::resource_limit, "check output budget before linking a restored snapshot");
    check(!std::filesystem::exists(restored), "no restored snapshot on budget failure");
    check(!restore_block_snapshot(block_dir, decoded, restored, data.size()) && read_bytes(restored) == data,
          "restore a verified snapshot at a fresh path");
    check_error(restore_block_snapshot(block_dir, manifest, restored), Code::destination_exists,
                "never overwrite a previous immutable restore");
    std::vector<B> corrupt(first.begin(), first.end());
    corrupt[0] ^= B{1};
    write_bytes(first_file, corrupt);
    check(std::get<DocumentError>(store_block(block_dir, first)).code == Code::integrity_failure &&
          read_bytes(first_file) == corrupt, "refuse silent repair or replacement of an invalid block");
    const auto absent = directory / "blocked.ddm";
    check_error(restore_block_snapshot(block_dir, manifest, absent), Code::integrity_failure,
                "reject corrupted content during reconstruction");
    check(!std::filesystem::exists(absent), "do not publish corrupted bytes");

    // Valid block hashes alone do not imply a valid DDM document.
    const auto invalid_digest = std::get<Sha256Digest>(store_block(block_dir, broken));
    BlockSnapshot invalid{broken.size(), broken.size(), {invalid_digest},
                          std::get<Sha256Digest>(merkle_root(std::span{&invalid_digest, 1}))};
    check_error(restore_block_snapshot(block_dir, invalid, absent), Code::invalid_utf8,
                "validate reconstructed framing and payloads before publication");
    check(!std::filesystem::exists(absent), "do not publish a malformed document");
}

void exercise_overflow_relocation(const std::filesystem::path& directory) {
    const auto source = directory / "original-records.ddm";
    const auto target = directory / "relocated-records.ddm";
    const auto value = [](std::string_view text) {
        return RecordValueInput{ValueType::string, std::as_bytes(std::span{text})};
    };
    const auto read_string = [](const DocumentReader& reader, std::uint64_t row, std::uint64_t id) {
        const auto field = std::get<std::optional<FieldValue>>(reader.record_field(row, id)).value();
        return std::string(reinterpret_cast<const char*>(field.bytes.data()), field.bytes.size());
    };
    const std::array fields{SchemaFieldInput{1, ValueType::string, 2, false, false, {}, true},
                            SchemaFieldInput{2, ValueType::string, 2, false, false, {}, true}};
    using Row = std::array<std::optional<RecordValueInput>, 2>;
    const Row first{value("ABC"), value("DEFG")};
    const Row last{value("xyz"), value("1234")};
    const std::array records{RecordInput{first}, RecordInput{last}};
    for (auto layout : {SchemaLayout::capacity, SchemaLayout::hybrid_capacity}) {
        const auto bytes = std::get<std::vector<B>>(encode_schema_records(
            {1, 1}, fields, records, layout, {1, 1, 1, 1, 1}));
        check(!publish_document(source, bytes), "publish original capacity records");
        const auto old = std::get<DocumentReader>(DocumentReader::open_file(source));
        const auto boundary = std::get<std::uint64_t>(old.record_boundary(1));
        for (std::string_view next : {"XY", "LONG!"}) {
            const auto edited = std::get<std::vector<B>>(replace_schema_field(bytes, 0, 1, value(next)));
            check(!publish_document(target, edited), "publish relocated row");
            const auto reopened = std::get<DocumentReader>(DocumentReader::open_file(
                target, {.list_checkpoint_interval = 1}));
            const auto moved = std::get<std::uint64_t>(reopened.record_boundary(1));
            check(moved == (next.size() == 2 ? boundary - 3 : boundary + 2) &&
                      read_string(reopened, 0, 1) == next && read_string(reopened, 0, 2) == "DEFG" &&
                      read_string(reopened, 1, 1) == "xyz" && read_string(reopened, 1, 2) == "1234" &&
                      !reopened.validate_all(), "resolve relocated values and untouched neighbor after publication");
            check(std::ranges::equal(std::span{bytes}.subspan(static_cast<std::size_t>(boundary)),
                                     std::span{edited}.subspan(static_cast<std::size_t>(moved))) &&
                      read_string(old, 0, 1) == "ABC" && read_bytes(source) == bytes,
                  "preserve original reader and exact neighbor frame");
        }
        const auto previous = read_bytes(target);
        auto broken = previous;
        broken.pop_back();
        const auto problem = publish_document(target, broken);
        check(problem && read_bytes(target) == previous && !old.validate_all(),
              "reject incomplete relocation while retaining both snapshots");
    }
}

void exercise_schema_catalog(const std::filesystem::path& directory) {
    const auto catalog = directory / "schemas";
    check(std::filesystem::create_directory(catalog), "create a schema catalog directory");
    constexpr SchemaInfo logical{23, 4};
    constexpr SchemaCatalogKey first{logical, 8, 1};
    constexpr SchemaCatalogKey second{logical, 9, 2};
    constexpr SchemaCatalogKey different{logical, 9, 3};
    constexpr std::array fields{SchemaFieldInput{1, ValueType::unsigned_integer, 1}};
    const auto compact = std::get<std::vector<B>>(encode_schema_records(
        logical, fields, {}, SchemaLayout::inline_fields, {1, 1, 1, 1, 1}));
    const auto wide = std::get<std::vector<B>>(encode_schema_records(
        logical, fields, {}, SchemaLayout::presence, {2, 2, 2, 2, 2}));
    check(!std::get<std::optional<DocumentReader>>(open_schema_layout(catalog, first)),
          "an absent catalog entry is a missing result");
    check(!publish_schema_layout(catalog, first, compact) && !publish_schema_layout(catalog, second, wide),
          "publish two physical layouts for one logical schema");
    const auto reopened_first = std::get<std::optional<DocumentReader>>(open_schema_layout(catalog, first));
    const auto reopened_second = std::get<std::optional<DocumentReader>>(open_schema_layout(catalog, second));
    check(reopened_first && reopened_first->schema_layout()->mode == 5 &&
          reopened_second && reopened_second->schema_layout()->mode == 7 &&
          reopened_second->info().entry_count == 0 && reopened_second->info().id_width == 2,
          "return the selected on-disk layout without rewriting older catalog entries");
    check_error(publish_schema_layout(catalog, first, wide), Code::destination_exists,
                "reject replacement of an existing layout key");
    check_error(publish_schema_layout(catalog, {{24, 4}, 8, 1}, compact), Code::constraint_violation,
                "reject a schema ID that disagrees with the descriptor");
    std::filesystem::copy_file(catalog / "schema-23-4-9-2.ddm", catalog / "schema-23-4-9-3.ddm");
    check(std::get<DocumentError>(open_schema_layout(catalog, different)).code == Code::integrity_failure,
          "detect catalog contents stored under a different key");
}

void exercise_revisions(const std::filesystem::path& directory) {
    const auto base = directory / "base.ddm";
    const auto revised = directory / "revised.ddm";
    const auto snapshot = directory / "snapshot.ddm";
    const auto delta = directory / "change.ddm";
    const auto applied = directory / "applied.ddm";
    const auto invalid = directory / "invalid.ddm";
    const auto base_bytes = document("first fox and common suffix");
    const auto revised_bytes = document("first cat and common suffix");
    write_bytes(base, base_bytes);
    write_bytes(revised, revised_bytes);

    check(!copy_snapshot_file(base, snapshot, base_bytes.size()), "copy a snapshot at the exact input limit");
    check(read_bytes(snapshot) == base_bytes, "copy the exact encoded bytes");
    check_error(copy_snapshot_file(revised, snapshot), Code::destination_exists, "reject a snapshot overwrite");
    check_error(copy_snapshot_file(base, applied, base_bytes.size() - 1), Code::resource_limit,
                "bound snapshot file reads");
    check(read_bytes(snapshot) == base_bytes && !std::filesystem::exists(applied),
          "leave destination bytes intact after snapshot failures");

    const std::array flag{B{1}};
    const std::array fields{StandardField{1, "flag", ValueType::boolean, flag}};
    auto malformed = std::get<std::vector<B>>(encode_standard_fields_v1_1(fields));
    malformed.back() = B{2};
    write_bytes(invalid, malformed);
    check_error(copy_snapshot_file(invalid, applied), Code::invalid_structure, "validate snapshot payloads");
    check(!std::filesystem::exists(applied), "reject publication of an invalid snapshot");
    check_error(create_delta_file(invalid, revised, delta), Code::invalid_structure, "validate delta bases");
    check_error(create_delta_file(base, invalid, delta), Code::invalid_structure, "validate revised payloads");

    if (std::holds_alternative<TransformError>(sha256(base_bytes))) {
        check_error(create_delta_file(base, revised, delta), Code::provider_unavailable, "report missing SHA-256");
        check(!std::filesystem::exists(delta), "reject publication without SHA-256");
        return;
    }

    check_error(create_delta_file(base, revised, delta, base_bytes.size()), Code::resource_limit,
                "bound the encoded patch size");
    check(!std::filesystem::exists(delta), "reject publication of invalid and over-limit patches");

    check(!create_delta_file(base, revised, delta), "generate a persistent patch");
    auto patch_bytes = read_bytes(delta);
    {
        const auto opened = std::get<DocumentReader>(DocumentReader::open_memory(patch_bytes));
        const auto info = opened.delta_info().value();
        check(info.base_bytes == base_bytes.size() && info.target_bytes == revised_bytes.size() &&
              info.base_digest == std::get<Sha256Digest>(sha256(base_bytes)) &&
              info.target_digest == std::get<Sha256Digest>(sha256(revised_bytes)),
              "store complete document sizes and digests");
        const auto edit = std::get<std::optional<StoredDeltaEdit>>(opened.delta_edit(0)).value();
        check(opened.info().entry_count == 1 && edit.remove_bytes == 3 &&
              edit.inserted == std::vector{B{'c'}, B{'a'}, B{'t'}} &&
              std::equal(edit.inserted.begin(), edit.inserted.end(), revised_bytes.begin() +
                         static_cast<std::ptrdiff_t>(edit.offset)), "exclude the common prefix and suffix");
    }
    check_error(create_delta_file(revised, base, delta), Code::destination_exists, "reject patch overwrite");
    check(read_bytes(delta) == patch_bytes, "retain the existing patch");
    check_error(apply_delta_file(revised, delta, applied), Code::integrity_failure, "reject a wrong base digest");
    check_error(apply_delta_file(base, revised, applied), Code::invalid_structure, "reject a non-delta patch");
    check_error(apply_delta_file(base, delta, applied, patch_bytes.size() - 1), Code::resource_limit,
                "bound patch file reads");
    patch_bytes.back() ^= B{1};
    write_bytes(invalid, patch_bytes);
    check_error(apply_delta_file(base, invalid, applied), Code::integrity_failure, "reject a wrong target digest");
    check(!std::filesystem::exists(applied), "publish no snapshot after patch failures");

    check(!apply_delta_file(base, delta, applied), "apply the persistent patch");
    check(read_bytes(applied) == revised_bytes && read_bytes(base) == base_bytes, "preserve both revisions");
    check_error(apply_delta_file(base, delta, snapshot), Code::destination_exists, "reject an applied overwrite");
    check(read_bytes(snapshot) == base_bytes, "retain the original snapshot after a patch conflict");

    const auto next = directory / "next.ddm";
    const auto compacted = directory / "compacted.ddm";
    check(!create_delta_file(revised, base, next), "generate a second linked patch");
    const std::array chain{delta, next};
    const std::array broken_chain{delta, delta};
    check_error(compact_delta_chain(base, chain, compacted, 1), Code::resource_limit,
                "bound delta chain length");
    check_error(compact_delta_chain(base, broken_chain, compacted), Code::integrity_failure,
                "reject a broken digest link");
    check(!std::filesystem::exists(compacted), "publish nothing for an invalid chain");
    check(!compact_delta_chain(base, chain, compacted) && read_bytes(compacted) == base_bytes,
          "compact a verified chain to the final original-format snapshot");
    check_error(compact_delta_chain(base, {}, compacted), Code::destination_exists,
                "preserve an existing compacted snapshot");

    std::filesystem::remove(delta);
    std::filesystem::remove(applied);
    check(!create_delta_file(base, snapshot, delta), "generate a no-op patch for identical documents");
    {
        const auto empty_patch = std::get<DocumentReader>(DocumentReader::open_file(delta));
        check(empty_patch.info().entry_count == 0, "encode zero edits for identical documents");
    }
    check(!apply_delta_file(base, delta, applied) && read_bytes(applied) == base_bytes,
          "apply an empty patch without changing the bytes");

    std::filesystem::remove(delta);
    std::filesystem::remove(applied);
    const std::string common_suffix(128, 'z');
    const auto shorter = document("alpha" + common_suffix);
    const auto longer = document("alpha inserted" + common_suffix);
    write_bytes(base, shorter);
    write_bytes(revised, longer);
    check(!create_delta_file(base, revised, delta), "generate a patch for a larger revision");
    check(read_bytes(delta).size() <= shorter.size(), "make the output bound smaller than only the target");
    {
        const auto patch = std::get<DocumentReader>(DocumentReader::open_file(delta));
        ReadLimits limits;
        limits.max_file_bytes = shorter.size();
        limits.context = OperationContext::create();
        const auto denied = reconstruct_delta_document(shorter, patch, longer.size(), limits);
        check(std::get<DocumentError>(denied).code == Code::resource_limit &&
                  limits.context->usage().allocated_bytes == 0 && limits.context->usage().output_bytes == 0,
              "reject declared target beyond reader limit before collecting or applying edits");
    }
    {
        const auto patch = std::get<DocumentReader>(DocumentReader::open_file(delta));
        const auto context = OperationContext::create();
        const auto exact = reconstruct_delta_document(shorter, patch, longer.size(), {.context = context});
        check(std::get<std::vector<B>>(exact) == longer && context->usage().live_allocated_bytes == 0,
              "return the exact-limit result without retaining temporary buffers");
    }
    check_error(apply_delta_file(base, delta, applied, shorter.size()), Code::resource_limit,
                "bound reconstruction before publishing");
    check(!std::filesystem::exists(applied), "leave over-limit reconstruction unpublished");
    check(!apply_delta_file(base, delta, applied) && read_bytes(applied) == longer,
          "apply a larger revision");

    std::filesystem::remove(delta);
    std::filesystem::remove(applied);
    check(!create_delta_file(revised, base, delta), "generate a patch for a smaller revision");
    check(!apply_delta_file(revised, delta, applied) && read_bytes(applied) == shorter,
          "apply a smaller revision");

    std::filesystem::remove(delta);
    std::filesystem::remove(applied);
    const std::string unchanged(80, 'x');
    const auto disconnected_base = document("A" + unchanged + "B");
    const auto disconnected_revised = document("C" + unchanged + "D");
    write_bytes(base, disconnected_base);
    write_bytes(revised, disconnected_revised);
    check(!create_delta_file(base, revised, delta), "generate a patch for distant equal-size replacements");
    {
        const auto reader = std::get<DocumentReader>(DocumentReader::open_file(delta));
        check(reader.info().entry_count == 2, "keep distant replacements separate");
        for (std::uint64_t i = 0; i < reader.info().entry_count; ++i) {
            const auto edit = std::get<std::optional<StoredDeltaEdit>>(reader.delta_edit(i)).value();
            check(edit.remove_bytes == 1 && edit.inserted.size() == 1, "omit unchanged bytes from edit extents");
        }
    }
    check(!apply_delta_file(base, delta, applied) && read_bytes(applied) == disconnected_revised,
          "reconstruct a target from multiple disjoint ranges");
}

void exercise_operation_context(const std::filesystem::path& directory) {
    const auto base = directory / "ctx-base.ddm";
    const auto revised = directory / "ctx-revised.ddm";
    const auto published = directory / "ctx-published.ddm";
    const auto over_temp = directory / "ctx-over-temp.ddm";
    const auto delta = directory / "ctx-delta.ddm";
    const auto applied = directory / "ctx-applied.ddm";
    const auto base_bytes = document("operation context base snapshot");
    const auto revised_bytes = document("operation context revised snapshot");
    write_bytes(base, base_bytes);
    write_bytes(revised, revised_bytes);

    // A stricter reader limit must reject the extent before the full-file
    // read, even when the operation itself accepts a larger file.
    ReadLimits short_read;
    short_read.context = OperationContext::create();
    short_read.max_file_bytes = base_bytes.size() - 1;
    const auto oversized = directory / "ctx-oversized.ddm";
    check_error(copy_snapshot_file(base, oversized, 4096, short_read), Code::resource_limit,
                "preflight snapshot source size");
    check_error(upgrade_document_file(base, oversized, 4096, short_read), Code::resource_limit,
                "preflight version conversion source size");
    check_error(create_delta_file(base, revised, oversized, 4096, short_read), Code::resource_limit,
                "preflight buffered delta source size");
    const std::array chain{delta};
    check_error(compact_delta_chain(base, chain, oversized, 1, 4096, short_read), Code::resource_limit,
                "preflight compaction base size");
    check(short_read.context->usage().input_bytes == 0 && !std::filesystem::exists(oversized),
          "reject oversized sources before charging input or creating output");

    short_read.max_file_bytes = base_bytes.size();
    const std::array large_patch{revised};
    check_error(compact_delta_chain(base, large_patch, oversized, 1, 4096, short_read), Code::resource_limit,
                "preflight each patch independently of the base");
    check(short_read.context->usage().input_bytes == base_bytes.size() && !std::filesystem::exists(oversized),
          "read the exact-limit base only");

    // The base and a patch are live at the same time. Each fits separately.
    auto live = OperationContext::create({.max_live_allocated_bytes =
        base_bytes.size() + revised_bytes.size() - 1});
    check_error(compact_delta_chain(base, large_patch, oversized, 1, 4096, {.context = live}),
                Code::resource_limit, "budget the overlapping base and patch before decoding");
    check(live->usage().live_allocated_bytes == 0 && live->usage().allocated_bytes == base_bytes.size() &&
              !std::filesystem::exists(oversized),
          "release the base and do not allocate a patch beyond the live budget");

    auto ctx = OperationContext::create();
    check(!publish_document(published, base_bytes, {.context = ctx}),
          "publish snapshot under OperationContext");
    check(ctx->usage().peak_temp_storage_bytes >= base_bytes.size() &&
              ctx->usage().temp_storage_bytes == 0,
          "account temporary disk storage and release lease on publish");

    if (aes_gcm_available()) {
        check(!create_delta_file(base, revised, delta, 64 * 1024 * 1024, {.context = ctx}),
              "create delta under shared OperationContext");
        check(!apply_delta_file(base, delta, applied, 64 * 1024 * 1024, {.context = ctx}),
              "apply delta under shared OperationContext");
        check(read_bytes(applied) == revised_bytes && ctx->usage().temp_storage_bytes == 0,
              "delta pipeline releases temp storage after publication");
    }

    OperationLimits tiny_temp;
    tiny_temp.max_temp_storage_bytes = 4;
    auto tiny_ctx = OperationContext::create(tiny_temp);
    check_error(publish_document(over_temp, base_bytes, {.context = tiny_ctx}),
                Code::resource_limit, "enforce temp storage ceiling before staging");
    check(!std::filesystem::exists(over_temp) && tiny_ctx->usage().temp_storage_bytes == 0,
          "no file published and no temp leak when temp storage limit trips");

    CancellationToken token;
    token.cancel();
    auto cancel_ctx = OperationContext::create({}, token);
    check_error(publish_document(published, revised_bytes, {.context = cancel_ctx}),
                Code::cancelled, "cancelled publish stops cleanly");
    check(read_bytes(published) == base_bytes, "cancelled publish preserves existing target");
    const auto absent = directory / "ctx-cancel-new.ddm";
    check_error(publish_document(absent, revised_bytes, {.context = cancel_ctx}),
                Code::cancelled, "cancelled publish creates no fresh target");
    check(!std::filesystem::exists(absent), "cancelled publish leaves absent target missing");

    check_error(publish_document(directory / "missing-parent-dir" / "out.ddm", base_bytes),
                Code::io_error, "missing parent directory translates to io_error");

    // Moving from a mapping to a buffer, then growing the buffer, must
    // account for the old and new allocations at the same time.
    const auto capacity = base_bytes.size() + 4;
    const auto resize_ctx = OperationContext::create({.max_live_allocated_bytes = 2 * capacity});
    {
        auto edit = std::get<MappedEdit>(MappedEdit::open(base, capacity + 1, resize_ctx));
        check(!edit.resize(capacity) && !edit.is_mapped(), "materialize private bytes on resize");
        edit.bytes().back() = B{42};
        check_error(edit.resize(capacity + 1), Code::resource_limit, "bound both buffers during growth");
        check(edit.bytes().size() == capacity && edit.bytes().back() == B{42} &&
                  resize_ctx->usage().live_allocated_bytes == capacity,
              "rejected growth leaves data and charge unchanged");
        const auto allocated = resize_ctx->usage().allocated_bytes;
        check(!edit.resize(base_bytes.size()) && resize_ctx->usage().live_allocated_bytes == capacity,
              "shrinking a vector keeps its reserved capacity charged");
        check(!edit.resize(capacity) && edit.bytes().back() == B{0} &&
                  resize_ctx->usage().allocated_bytes == allocated,
              "reuse charged capacity without exposing old bytes");
    }
    check(resize_ctx->usage().live_allocated_bytes == 0 && resize_ctx->usage().retained_bytes == 0,
          "release private edit storage on destruction");

    OperationLimits tight_ret;
#ifdef DDM_DISABLE_MMAP
    tight_ret.max_live_allocated_bytes = 1;
#else
    tight_ret.max_retained_bytes = 1;
#endif
    auto tight_ret_ctx = OperationContext::create(tight_ret);
    const auto rejected_edit = MappedEdit::open(base, base_bytes.size(), tight_ret_ctx);
    check(std::holds_alternative<DocumentError>(rejected_edit) &&
              std::get<DocumentError>(rejected_edit).code == Code::resource_limit &&
              tight_ret_ctx->usage().retained_bytes == 0 && tight_ret_ctx->usage().live_allocated_bytes == 0,
          "MappedEdit enforces the backing budget before loading the file");

    auto edit_ctx = OperationContext::create();
    {
        auto edit = std::get<MappedEdit>(MappedEdit::open(base, base_bytes.size() + 8, edit_ctx));
        check(edit_ctx->usage().retained_bytes == (edit.is_mapped() ? base_bytes.size() : 0) &&
                  edit_ctx->usage().live_allocated_bytes == (edit.is_mapped() ? 0 : base_bytes.size()) &&
                  std::ranges::equal(edit.bytes(), base_bytes),
              "MappedEdit charges its mapped or buffered backing once");
    }
    check(edit_ctx->usage().retained_bytes == 0 && edit_ctx->usage().live_allocated_bytes == 0,
          "MappedEdit releases its backing on drop");
}

void publication_paths(const std::filesystem::path& directory) {
    const auto data = [](std::string_view text) { return std::as_bytes(std::span{text}); };
    namespace fs = std::filesystem;
    const auto target = directory / "preserved.ddm";
    const auto valid = std::get<std::vector<B>>(encode_standard_fields_v1_1({}));
    write_bytes(target, data("sentinel"));
    const auto ctx = OperationContext::create();
    auto nul = target.native();
    nul.push_back(0);
    nul += fs::path(".extra").native();
    fs::create_directory(directory / "child");
    for (const auto& path : {fs::path(nul), directory / "child" / ".." / target.filename(),
                             directory / ".", directory / "", fs::path{}}) {
        check_error(publish_document(path, valid, {.context = ctx}), Code::io_error,
                    "reject ambiguous output name before staging");
        check(ctx->usage().peak_temp_storage_bytes == 0 &&
              std::ranges::equal(read_bytes(target), data("sentinel")), "invalid path changed destination");
    }
#ifndef _WIN32
    const auto alias = directory / "alias";
    fs::create_symlink(target.filename(), alias);
    check_error(publish_snapshot(alias, valid), Code::destination_exists, "link occupies snapshot name");
    check(!publish_document(alias, valid) && !fs::is_symlink(alias) && read_bytes(alias) == valid &&
          std::ranges::equal(read_bytes(target), data("sentinel")), "replace name without following symlink");
#endif
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 2, "provide a dedicated revision test directory");
    const std::filesystem::path directory(argv[1]);
    check(std::filesystem::create_directory(directory), "create a fresh revision test directory");
    publication_paths(directory);
    exercise_revisions(directory);
    exercise_blocks(directory);
    exercise_blob_splice(directory);
    exercise_mapped_edit(directory);
    exercise_schema_catalog(directory);
    exercise_overflow_relocation(directory);
    exercise_streamed_delta(directory);
    exercise_streamed_ranges(directory);
    exercise_operation_context(directory);
    std::filesystem::remove_all(directory);
}
