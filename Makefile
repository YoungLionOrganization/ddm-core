# SPDX-License-Identifier: LGPL-3.0-only

CXXFLAGS ?= -O2 -Wall -Wextra -Wconversion
DOCUMENT_SRCS = src/file_source.cpp src/stream_adapter.cpp src/binary.cpp src/document.cpp src/transform.cpp src/compression.cpp

WRITER_SRCS = src/writer.cpp src/integer.cpp src/decimal.cpp
SCHEMA_SRCS = $(DOCUMENT_SRCS) src/numeric.cpp src/schema.cpp src/schema_catalog.cpp src/schema_migration.cpp src/storage.cpp $(WRITER_SRCS) src/profile_writer.cpp

ifeq ($(DDM_WITH_ZSTD),1)
CPPFLAGS += -DDDM_WITH_ZSTD
LDLIBS += -lzstd
endif
ifeq ($(DDM_WITH_OPENSSL),1)
CPPFLAGS += -DDDM_WITH_OPENSSL
LDLIBS += -lcrypto
endif
ifeq ($(DDM_WITH_LZ4),1)
CPPFLAGS += -DDDM_WITH_LZ4
LDLIBS += -llz4
endif
ifeq ($(DDM_WITH_DEFLATE),1)
CPPFLAGS += -DDDM_WITH_DEFLATE
LDLIBS += -lz
endif

# Reuse core objects only inside a single test invocation. Each suite
# starts with an empty directory so provider and sanitizer flags cannot mix.
.PHONY: test
test:
	@set -eu; scratch=$$(mktemp -d); trap 'rm -rf "$$scratch"' EXIT; \
	$(MAKE) --no-print-directory DDM_TEST_DIR="$$scratch" test-suite

ifneq ($(DDM_TEST_DIR),)
test_sources = $(patsubst src/%.cpp,$(DDM_TEST_DIR)/%.o,$(1))
$(DDM_TEST_DIR)/%.o: src/%.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -pthread -std=c++20 -Iinclude -c $< -o $@
else
# Focused test targets remain usable without a prior build.
test_sources = $(1)
endif

TEST_TARGETS = test-overflow-store test-field-transaction test-storage-integration test-stream-adapter test-file-source test-memory-source test-pipeline test-binary test-document test-transforms test-lazy test-view test-integer \
               test-decimal test-blob-stream test-revisions test-compression test-numeric test-type-merge test-type-declaration test-registry-removal test-registry-edit test-field-binding test-typed-path test-nested-arithmetic test-ordered-delta test-schema-migration test-extraction test-merge test-relocation test-scalar-stream test-nested-stream
.PHONY: test-suite $(TEST_TARGETS)
test-suite: $(TEST_TARGETS)

test-pipeline: $(call test_sources,src/pipeline.cpp src/binary.cpp src/transform.cpp) tests/pipeline.cpp
test-binary: $(call test_sources,src/binary.cpp) tests/binary.cpp
test-overflow-store: $(call test_sources,src/overflow_store.cpp) tests/overflow_store.cpp
test-memory-source: $(call test_sources,$(DOCUMENT_SRCS) src/memory_source.cpp) tests/memory_source.cpp
test-storage-integration: $(call test_sources,$(DOCUMENT_SRCS) src/memory_source.cpp src/lazy.cpp src/profile_writer.cpp src/blob_stream.cpp $(WRITER_SRCS)) tests/storage_integration.cpp
test-stream-adapter: $(call test_sources,src/stream_adapter.cpp) tests/stream_adapter.cpp
test-field-transaction: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp src/storage.cpp) tests/field_transaction.cpp
test-field-transaction: test_argument = field-transaction
test-file-source: $(call test_sources,src/file_source.cpp) tests/file_source.cpp
test-file-source: test_argument = file-source.bin
test-document: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp src/storage.cpp) tests/document.cpp
test-transforms: $(call test_sources,src/transform.cpp) tests/transform.cpp
test-lazy: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp src/lazy.cpp) tests/lazy.cpp
test-view: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp) tests/view.cpp
test-integer: $(call test_sources,src/integer.cpp) tests/integer.cpp
test-decimal: $(call test_sources,src/integer.cpp src/decimal.cpp) tests/decimal.cpp
test-blob-stream: $(call test_sources,$(DOCUMENT_SRCS) src/profile_writer.cpp src/blob_stream.cpp) tests/blob_stream.cpp
test-revisions: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp src/storage.cpp src/revisions.cpp src/block_manifest.cpp src/mapped_edit.cpp src/schema_catalog.cpp) tests/revisions.cpp
test-compression: $(call test_sources,src/compression.cpp src/transform.cpp) tests/compression.cpp
test-numeric: $(call test_sources,$(SCHEMA_SRCS) src/semantic_delta.cpp) tests/numeric.cpp
test-type-merge: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp) tests/type_merge.cpp
test-type-declaration: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp) tests/type_declaration.cpp
test-registry-removal: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp) tests/registry_removal.cpp
test-registry-edit: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp) tests/registry_edit.cpp
test-field-binding: $(call test_sources,$(DOCUMENT_SRCS)) tests/field_binding.cpp
test-typed-path: $(call test_sources,$(DOCUMENT_SRCS)) tests/typed_path.cpp
test-nested-arithmetic: $(call test_sources,$(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp) tests/nested_arithmetic.cpp
test-ordered-delta: $(call test_sources,$(SCHEMA_SRCS) src/semantic_delta.cpp) tests/ordered_delta.cpp
test-nested-stream: $(call test_sources,$(DOCUMENT_SRCS) src/storage.cpp $(WRITER_SRCS) src/profile_writer.cpp) tests/nested_stream.cpp
test-scalar-stream: $(call test_sources,$(DOCUMENT_SRCS) src/storage.cpp $(WRITER_SRCS) src/profile_writer.cpp) tests/scalar_stream.cpp
test-relocation: $(call test_sources,$(DOCUMENT_SRCS) src/merge.cpp src/extraction.cpp src/storage.cpp $(WRITER_SRCS) src/profile_writer.cpp) tests/relocation.cpp
test-merge: $(call test_sources,$(DOCUMENT_SRCS) src/merge.cpp src/storage.cpp $(WRITER_SRCS) src/profile_writer.cpp) tests/merge.cpp
test-extraction: $(call test_sources,$(DOCUMENT_SRCS) src/extraction.cpp src/storage.cpp $(WRITER_SRCS) src/profile_writer.cpp) tests/extraction.cpp
test-schema-migration: $(call test_sources,$(SCHEMA_SRCS)) tests/schema_migration.cpp

test-document: test_argument = standard.ddm
test-ordered-delta: test_argument = ordered-delta
test-revisions: test_argument = revisions
test-nested-stream: test_argument = nested-stream
test-scalar-stream: test_argument = scalar-stream
test-relocation: test_argument = relocation
test-merge: test_argument = merge
test-extraction: test_argument = extraction
test-schema-migration: test_argument = migration
test-view: test_argument = view.ddm
$(TEST_TARGETS):
	@set -eu; scratch=$$(mktemp -d); trap 'rm -rf "$$scratch"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -pthread -std=c++20 -Iinclude $^ $(LDFLAGS) $(LDLIBS) -o "$$scratch/test"; \
	"$$scratch/test" $(if $(test_argument),"$$scratch/$(test_argument)")

.PHONY: all
all: ddm-inspect

ddm-inspect: include/ddm/schema.hpp tools/ddm-inspect.cpp src/revisions.cpp $(SCHEMA_SRCS) include/ddm/writer.hpp include/ddm/storage.hpp include/ddm/binary.hpp include/ddm/floating.hpp include/ddm/document.hpp include/ddm/revisions.hpp include/ddm/context.hpp src/error_boundary.hpp src/header.hpp src/width_plan.hpp src/list_registry.hpp src/list_scratch.hpp src/packed_bits.hpp src/blob_codec.hpp src/stream_io.hpp src/revision_buffer.hpp src/reencode.hpp include/ddm/compression.hpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude tools/ddm-inspect.cpp src/revisions.cpp $(SCHEMA_SRCS) $(LDFLAGS) $(LDLIBS) -o $@

.PHONY: test-inspect
test-inspect: ddm-inspect
	python3 tests/inspect.py ./ddm-inspect

.PHONY: fuzz-smoke
fuzz-smoke:
	@set -eu; scratch=$$(mktemp -d); trap 'rm -rf "$$scratch"' EXIT; \
	mkdir "$$scratch/corpus"; \
	python3 -c 'import sys; from pathlib import Path; Path(sys.argv[1]).write_bytes(bytes.fromhex(Path("tests/fixtures/standard-field.hex").read_text()))' "$$scratch/corpus/standard"; \
	$(CXX) $(CPPFLAGS) -std=c++20 -O1 -g -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer -Iinclude $(DOCUMENT_SRCS) tests/fuzz_document.cpp $(LDFLAGS) $(LDLIBS) -o "$$scratch/fuzz"; \
	"$$scratch/fuzz" -runs=2000 -max_len=4096 -print_final_stats=1 "$$scratch/corpus"

.PHONY: bench
bench: ddm-bench
	./ddm-bench

ddm-bench: benchmarks/bench.cpp $(DOCUMENT_SRCS) $(WRITER_SRCS) src/profile_writer.cpp src/storage.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude $^ $(LDFLAGS) $(LDLIBS) -o $@
