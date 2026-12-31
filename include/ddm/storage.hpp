// SPDX-License-Identifier: LGPL-3.0-only

#pragma once

#include "ddm/document.hpp"
#include "ddm/transform.hpp"
#include "ddm/writer.hpp"

#include <utility>

namespace ddm {
// Process-local identity. Copies do not keep the store or its bytes alive.
class OverflowHandle {
public:
    [[nodiscard]] std::size_t id() const noexcept { return id_; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }

private:
    friend class OverflowStore;
    OverflowHandle(const std::shared_ptr<const std::byte>& owner, std::size_t index,
                   std::size_t id, std::uint64_t generation) noexcept
        : owner_(owner), index_(index), id_(id), generation_(generation) {}

    std::weak_ptr<const std::byte> owner_;
    std::size_t index_;
    std::size_t id_;
    std::uint64_t generation_;
};

// Copies share protection until the last pin disappears. A pin does
// not extend the lifetime of its store or expose a physical address.
class OverflowPin {
public:
    [[nodiscard]] OverflowHandle handle() const noexcept { return handle_; }

private:
    friend class OverflowStore;
    OverflowPin(OverflowHandle handle, std::shared_ptr<OperationContext::AllocationLease> token) noexcept
        : handle_(std::move(handle)), token_(std::move(token)) {}

    OverflowHandle handle_;
    std::shared_ptr<OperationContext::AllocationLease> token_;
};

// Payload accounting only. Free capacity is logical. Fragmented bytes
// are holes in the packed allocation still held by other live values.
struct OverflowSpace {
    std::size_t used_bytes;
    std::size_t allocated_bytes;
    std::size_t free_bytes;
    std::size_t fragmented_bytes;
    std::size_t relocation_bytes;
};

// Caller-serialized staging for arbitrary bytes. Each entry has an owned
// extent. max_bytes caps current payloads. Context limits also cover staging.
class OverflowStore {
public:
    [[nodiscard]] static DocumentResult<std::unique_ptr<OverflowStore>> create(
        std::size_t max_entries, std::size_t max_bytes, std::shared_ptr<OperationContext> context = {});
    ~OverflowStore();
    OverflowStore(const OverflowStore&) = delete;
    OverflowStore& operator=(const OverflowStore&) = delete;

    [[nodiscard]] DocumentResult<OverflowHandle> allocate(std::span<const std::byte> bytes);
    [[nodiscard]] DocumentResult<std::size_t> size(const OverflowHandle& handle) const;
    // Exact copy. Errors leave the destination untouched.
    [[nodiscard]] std::optional<DocumentError> read(
        const OverflowHandle& handle, std::uint64_t offset, std::span<std::byte> destination) const;
    // Pinned values can move but cannot be released or replaced.
    [[nodiscard]] DocumentResult<OverflowPin> pin(const OverflowHandle& handle);
    [[nodiscard]] std::optional<DocumentError> relocate(const OverflowHandle& handle);
    [[nodiscard]] std::optional<DocumentError> release(const OverflowHandle& handle);
    [[nodiscard]] OverflowSpace space() const noexcept;
    // Consolidate live payloads without invalidating handles or pins.
    // Returns bytes copied, zero when no consolidation is needed.
    [[nodiscard]] DocumentResult<std::size_t> compact(std::size_t max_copy_bytes);
    // Success invalidates every copy of the old generation.
    [[nodiscard]] DocumentResult<OverflowHandle> replace(
        const OverflowHandle& handle, std::span<const std::byte> bytes);

private:
    struct Buffer {
        OperationContext::AllocationLease allocation;
        OperationContext::RetainedLease retained;
        std::unique_ptr<std::byte[]> data;
        std::size_t size = 0;

        Buffer() = default;
        Buffer(std::size_t bytes, const std::shared_ptr<OperationContext>& context);
    };
    struct Slot;
    void detach(Slot& slot) noexcept;
    void copy_into(Slot& slot, std::span<const std::byte> bytes);
    [[nodiscard]] const std::byte* payload(const Slot& slot) const noexcept;
    OverflowStore() = default;
    [[nodiscard]] bool current(const OverflowHandle& handle) const noexcept;
    DocumentResult<OverflowHandle> write(const OverflowHandle* handle, std::span<const std::byte> bytes);

    std::shared_ptr<OperationContext> context_;
    std::shared_ptr<const std::byte> owner_;
    OperationContext::AllocationLease metadata_;
    std::unique_ptr<Slot[]> slots_;
    std::size_t capacity_ = 0;
    std::size_t initialized_ = 0;
    std::size_t free_head_ = 0; // One-based slot number or zero.
    std::size_t last_id_ = 0;
    std::size_t remaining_ = 0;
    std::size_t limit_ = 0;
    std::size_t nonempty_ = 0;
    Buffer packed_;
    std::size_t packed_used_ = 0;
};

struct StreamOptions {
    bool seekable = false;
    std::optional<std::uint64_t> extent{};  // Absolute exclusive bound, if known.
    std::shared_ptr<OperationContext> context{};
    std::uint64_t initial_position = 0;
};

struct StreamTransfer {
    std::optional<DocumentError> error;
    std::uint64_t transferred = 0;  // Confirmed prefix, including on failure.
};

// Borrow a binary buffer exclusively at its declared initial position.
// No implicit tell, seek, flush or close. Seek offsets are absolute.
class StreamCursor {
public:
    StreamCursor(const StreamCursor&) = delete;
    StreamCursor& operator=(const StreamCursor&) = delete;
    [[nodiscard]] std::shared_ptr<OperationContext> operation_context() const noexcept { return options_.context; }
    [[nodiscard]] bool random_access() const noexcept { return options_.seekable; }
    [[nodiscard]] std::optional<std::uint64_t> extent() const noexcept { return options_.extent; }
    [[nodiscard]] std::uint64_t position() const noexcept { return position_; }
    [[nodiscard]] std::optional<DocumentError> seek(std::uint64_t offset) noexcept;

protected:
    ~StreamCursor() = default;

private:
    friend class StreamSource;
    friend class StreamSink;
    StreamCursor(std::streambuf& buffer, StreamOptions options, bool input) noexcept
        : buffer_(buffer), options_(std::move(options)), position_(options_.initial_position), input_(input) {}
    template<class Byte>
    StreamTransfer transfer(std::span<Byte> bytes) noexcept;

    std::streambuf& buffer_;
    StreamOptions options_;
    std::uint64_t position_;
    bool input_;
    bool uncertain_ = false;
};

class StreamSource final : public StreamCursor {
public:
    explicit StreamSource(std::streambuf& buffer, StreamOptions options = {}) noexcept
        : StreamCursor(buffer, std::move(options), true) {}
    [[nodiscard]] StreamTransfer read_exact(std::span<std::byte> bytes) noexcept;
};

class StreamSink final : public StreamCursor {
public:
    explicit StreamSink(std::streambuf& buffer, StreamOptions options = {}) noexcept
        : StreamCursor(buffer, std::move(options), false) {}
    [[nodiscard]] StreamTransfer write_exact(std::span<const std::byte> bytes) noexcept;
};


// A stable regular file shared by all sections. Do not modify or truncate
// its bytes while in use. Zero mapping_window_bytes selects buffered IO.
class FileSource {
public:
    [[nodiscard]] static DocumentResult<FileSource> open(
        const std::filesystem::path& path, ReadLimits limits = {});
    [[nodiscard]] constexpr bool random_access() const noexcept { return true; }
    [[nodiscard]] std::uint64_t size() const noexcept { return length_; }
    [[nodiscard]] std::uint64_t origin() const noexcept { return origin_; }
    // Whether the shared cache currently holds a mapped window.
    [[nodiscard]] bool is_mapped() const;
    [[nodiscard]] DocumentResult<FileSource> section(
        std::uint64_t offset, std::uint64_t length) const noexcept;
    // Relative range failures report the absolute section end. Discard
    // destination on IO failure or cancellation during transfer.
    [[nodiscard]] std::optional<DocumentError> read_at(
        std::uint64_t offset, std::span<std::byte> destination) const;

private:
    struct State;
    FileSource(std::shared_ptr<State> state, std::uint64_t origin, std::uint64_t length) noexcept
        : state_(std::move(state)), origin_(origin), length_(length) {}
    std::shared_ptr<State> state_;
    std::uint64_t origin_;
    std::uint64_t length_;
};


// Immutable random-access window. All requests are relative to this
// window. Errors crossing its bounds report its absolute exclusive end.
// Keep the backing bytes stable and immutable through all aliases.
class MemorySource {
public:
    [[nodiscard]] static DocumentResult<MemorySource> from_shared(
        std::shared_ptr<const std::vector<std::byte>> bytes, std::uint64_t origin = 0) noexcept;
    [[nodiscard]] static DocumentResult<MemorySource> from_view(
        ByteView view, std::uint64_t origin = 0) noexcept;

    [[nodiscard]] constexpr bool random_access() const noexcept { return true; }
    [[nodiscard]] std::uint64_t origin() const noexcept { return origin_; }
    [[nodiscard]] std::uint64_t size() const noexcept { return view_.size(); }

    [[nodiscard]] DocumentResult<MemorySource> section(
        std::uint64_t offset, std::uint64_t length) const noexcept;
    [[nodiscard]] DocumentResult<ByteView> view_at(
        std::uint64_t offset, std::uint64_t length) const noexcept;

    // Destination must be disjoint from the immutable backing storage.
    // A failed read leaves the entire destination unchanged.
    [[nodiscard]] std::optional<DocumentError> read_at(
        std::uint64_t offset, std::span<std::byte> destination) const noexcept;

private:
    friend class DocumentReader;
    MemorySource(ByteView view, std::uint64_t origin) noexcept
        : view_(std::move(view)), origin_(origin) {}

    ByteView view_;
    std::uint64_t origin_;
};

// Publication paths require a stable caller-controlled parent directory.
// Embedded NUL, parent traversal and empty or dot basenames are rejected.
// Create-only publication treats a final symlink as occupied. POSIX
// replacement changes its directory entry, never its referent.
// Validate and atomically replace target using a temporary file in its
// directory. A failed operation leaves an existing target intact.
// Callers must control the directory and serialize concurrent updates.
[[nodiscard]] std::optional<DocumentError> publish_document(
    const std::filesystem::path& target, std::span<const std::byte> bytes,
    ReadLimits limits = {});

struct StandardFieldEdit {
    std::span<const FieldDefinition> declarations{};
    std::span<const FieldRename> renames{};
    std::span<const FieldMutation> changes{};
};

// Replace one existing regular file after planning and full staged validation.
// The caller controls the directory, serializes writers and keeps edit data
// stable until return. max_bytes bounds each file and the editor workspace.
[[nodiscard]] DocumentResult<WidthPlanOutcome> commit_standard_fields(
    const std::filesystem::path& target, StandardFieldEdit edit, WidthGrowthPolicy policy,
    std::size_t max_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// POSIX cooperative compare and replace. Borrow the entire expected file
// unchanged until return. Conflict means stale contents or a busy directory.
// Writers must share the MappedEdit directory lock protocol. Windows returns
// unsupported_feature. See docs/CONDITIONAL-FIELDS.md for retry semantics.
[[nodiscard]] DocumentResult<WidthPlanOutcome> commit_standard_fields_if_unchanged(
    const std::filesystem::path& target, std::span<const std::byte> expected,
    StandardFieldEdit edit, WidthGrowthPolicy policy,
    std::size_t max_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Same publication and caller requirements as commit_standard_fields.
// Replace one or more present root STRING or BYTES fields. Strict caps each
// replacement at its original byte length. value_grow permits larger values.
// widths independently controls metadata reencoding. No inserts or removals.
[[nodiscard]] DocumentResult<WidthPlanOutcome> replace_standard_fields(
    const std::filesystem::path& target, std::span<const FieldMutation> changes,
    ValueGrowthPolicy values, WidthGrowthPolicy widths,
    std::size_t max_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Copy one known-size encoded StandardDDM field root into private staging.
// Validate all nested fields before creating a fresh file. Failures may
// consume input. The shared input budget covers both copy and reopening.
[[nodiscard]] std::optional<DocumentError> import_standard_fields(
    const std::filesystem::path& target, std::istream& input, std::uint64_t file_bytes,
    ReadLimits limits = {});

struct StreamedTree;

// Each supplied scalar source ends at EOF. Use zero lengths and distinct
// binary streams. Null pointers denote empty payloads. Discard output on error.
[[nodiscard]] std::optional<DocumentError> write_standard_eof_tree(
    const std::filesystem::path& directory, StreamedTree tree, std::ostream& output,
    std::uint64_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Same EOF convention. Hold the payload spool alongside the encoded
// stage until full verification and create-only publication.
[[nodiscard]] std::optional<DocumentError> publish_standard_eof_tree(
    const std::filesystem::path& target, StreamedTree tree,
    std::uint64_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Construct a StandardDDM 1.1 tree privately and validate it in full
// before creating the destination. See ddm/writer.hpp for node lifetimes.
[[nodiscard]] std::optional<DocumentError> publish_standard_tree(
    const std::filesystem::path& target, StreamedTree tree,
    std::uint64_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

struct StreamedScalarField;

// Stage a StandardDDM scalar root, validate every stored payload in chunks
// and atomically create a new file. Failure may consume input streams.
[[nodiscard]] std::optional<DocumentError> publish_standard_scalar_fields(
    const std::filesystem::path& target, std::span<const StreamedScalarField> fields,
    std::uint64_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Each distinct binary stream supplies one value up to EOF. Keep names and
// streams alive during the call. Inputs can be consumed even on failure.
struct EofScalarField {
    std::uint64_t id;
    std::string_view name;
    ValueType type;
    std::istream& input;
};

// Spool once in a caller-controlled directory. Discard partial output on error.
[[nodiscard]] std::optional<DocumentError> write_standard_eof_fields(
    const std::filesystem::path& directory, std::span<const EofScalarField> fields,
    std::ostream& output, std::uint64_t max_output_bytes = 64 * 1024 * 1024,
    ReadLimits limits = {});

// Hold the payload spool and verified stage together until fresh publication.
[[nodiscard]] std::optional<DocumentError> publish_standard_eof_fields(
    const std::filesystem::path& target, std::span<const EofScalarField> fields,
    std::uint64_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

struct StreamedSection {
    std::uint64_t id;
    std::uint8_t profile;
    bool required;
    std::istream& input;
    std::uint64_t length;
    bool encrypted = false;
    // Optional absolute position for copying an extent of a seekable input.
    std::optional<std::uint64_t> source_offset{};
};

// Consume exactly length stored bytes from each stream in directory order.
// Inputs with no source_offset need not seek. Validate the staged 1.1 container before
// atomically replacing target. A failure may consume a prefix of the inputs.
[[nodiscard]] std::optional<DocumentError> publish_streamed_container(
    const std::filesystem::path& target, std::span<const StreamedSection> sections,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {},
    std::span<const FeatureEnvelope> features = {});

// Append one required plaintext StandardDDM 1.1 field segment to a
// validated 1.1 container. Publish only at a fresh name. Keep source
// stable and control both directories. Failure can consume input.
[[nodiscard]] std::optional<DocumentError> publish_new_segment(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t id, std::istream& input, std::uint64_t length, WidthGrowthPolicy policy,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Rewrite a verified container with a single replacement stored extent.
// Keep the directory order, IDs, profiles, flags, envelopes and all other
// stored bytes. Keep the source stable until publication completes.
[[nodiscard]] std::optional<DocumentError> replace_streamed_section(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::uint64_t id, std::istream& replacement, std::uint64_t length,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Preserve the existing profile, payloads and section-relative offsets.
// Validate both the source and the staged 1.1 destination.
[[nodiscard]] std::optional<DocumentError> upgrade_document_file(
    const std::filesystem::path& source, const std::filesystem::path& target,
    std::size_t max_file_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

// Publish a validated document atomically at a fresh path. An existing
// snapshot is never replaced by this operation.
[[nodiscard]] std::optional<DocumentError> publish_snapshot(
    const std::filesystem::path& target, std::span<const std::byte> bytes,
    ReadLimits limits = {});

// POSIX durable publication flushes the staged file and its parent directory.
// durability_uncertain means publication is visible, but directory sync failed.
// Other errors preserve any existing target. Windows returns unsupported_feature
// for this explicit directory-sync contract.
[[nodiscard]] std::optional<DocumentError> publish_durable_document(
    const std::filesystem::path& target, std::span<const std::byte> bytes,
    ReadLimits limits = {});

[[nodiscard]] std::optional<DocumentError> publish_durable_snapshot(
    const std::filesystem::path& target, std::span<const std::byte> bytes,
    ReadLimits limits = {});

struct DeltaEdit {
    std::uint64_t offset;
    std::uint64_t remove_bytes;
    std::span<const std::byte> inserted;
};

// Apply ordered, non-overlapping edits addressed against the original base.
// Verify its SHA-256 identity and publish the valid result at a fresh path.
[[nodiscard]] std::optional<DocumentError> apply_snapshot_delta(
    std::span<const std::byte> base, const Sha256Digest& expected_base,
    std::span<const DeltaEdit> edits, const std::filesystem::path& target,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

[[nodiscard]] DocumentResult<std::vector<std::byte>> encode_delta_document(
    DeltaInfo info, std::span<const DeltaEdit> edits,
    std::size_t max_output_bytes = 64 * 1024 * 1024,
    std::span<const FeatureEnvelope> features = {},
    std::shared_ptr<OperationContext> context = {});

// Verify both digests and validate the reconstructed document in memory.
[[nodiscard]] DocumentResult<std::vector<std::byte>> reconstruct_delta_document(
    std::span<const std::byte> base, const DocumentReader& delta,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

[[nodiscard]] std::optional<DocumentError> apply_delta_document(
    std::span<const std::byte> base, const DocumentReader& delta, const std::filesystem::path& target,
    std::size_t max_output_bytes = 64 * 1024 * 1024, ReadLimits limits = {});

}  // namespace ddm
