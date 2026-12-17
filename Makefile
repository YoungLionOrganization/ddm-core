# SPDX-License-Identifier: GPL-3.0-only

CXXFLAGS ?= -O2 -Wall -Wextra -Wconversion
DOCUMENT_SRCS = src/binary.cpp src/document.cpp src/transform.cpp src/compression.cpp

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

.PHONY: test
test: test-transforms test-lazy test-view test-integer test-decimal test-blob-stream test-revisions test-compression test-numeric
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude src/binary.cpp tests/binary.cpp $(LDFLAGS) -o "$$executable"; \
	"$$executable"
	@set -eu; scratch=$$(mktemp -d); trap 'rm -rf "$$scratch"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude $(DOCUMENT_SRCS) src/writer.cpp src/profile_writer.cpp src/storage.cpp tests/document.cpp $(LDFLAGS) $(LDLIBS) -o "$$scratch/test"; \
	"$$scratch/test" "$$scratch/standard.ddm"

.PHONY: all
all: ddm-inspect

ddm-inspect: tools/ddm-inspect.cpp src/revisions.cpp $(DOCUMENT_SRCS) src/storage.cpp src/profile_writer.cpp src/writer.cpp include/ddm/writer.hpp include/ddm/storage.hpp include/ddm/binary.hpp include/ddm/floating.hpp include/ddm/document.hpp include/ddm/revisions.hpp include/ddm/context.hpp src/error_boundary.hpp src/header.hpp src/width_plan.hpp src/list_registry.hpp src/blob_codec.hpp src/stream_io.hpp src/reencode.hpp include/ddm/compression.hpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude tools/ddm-inspect.cpp src/revisions.cpp $(DOCUMENT_SRCS) src/storage.cpp src/profile_writer.cpp src/writer.cpp $(LDFLAGS) $(LDLIBS) -o $@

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


.PHONY: test-transforms
test-transforms:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude src/transform.cpp tests/transform.cpp $(LDFLAGS) $(LDLIBS) -o "$$executable"; \
	"$$executable"


.PHONY: test-lazy
test-lazy:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -pthread -std=c++20 -Iinclude $(DOCUMENT_SRCS) src/writer.cpp src/profile_writer.cpp src/lazy.cpp tests/lazy.cpp $(LDFLAGS) $(LDLIBS) -o "$$executable"; \
	"$$executable"


.PHONY: test-view
test-view:
	@set -eu; scratch=$$(mktemp -d); trap 'rm -rf "$$scratch"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude $(DOCUMENT_SRCS) src/writer.cpp src/profile_writer.cpp tests/view.cpp $(LDFLAGS) $(LDLIBS) -o "$$scratch/test"; \
	"$$scratch/test" "$$scratch/view.ddm"


.PHONY: test-integer
test-integer:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude src/integer.cpp tests/integer.cpp $(LDFLAGS) -o "$$executable"; \
	"$$executable"


.PHONY: bench
bench: ddm-bench
	./ddm-bench

ddm-bench: benchmarks/bench.cpp $(DOCUMENT_SRCS) src/writer.cpp src/profile_writer.cpp src/storage.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude $^ $(LDFLAGS) $(LDLIBS) -o $@


.PHONY: test-decimal
test-decimal:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude src/integer.cpp src/decimal.cpp tests/decimal.cpp $(LDFLAGS) -o "$$executable"; \
	"$$executable"


.PHONY: test-blob-stream
test-blob-stream:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude $(DOCUMENT_SRCS) src/profile_writer.cpp src/blob_stream.cpp tests/blob_stream.cpp $(LDFLAGS) $(LDLIBS) -o "$$executable"; \
	"$$executable"

.PHONY: test-revisions
test-revisions:
	@set -eu; scratch=$$(mktemp -d); trap 'rm -rf "$$scratch"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude $(DOCUMENT_SRCS) src/writer.cpp src/profile_writer.cpp src/storage.cpp src/revisions.cpp src/block_manifest.cpp src/mapped_edit.cpp src/schema_catalog.cpp tests/revisions.cpp $(LDFLAGS) $(LDLIBS) -o "$$scratch/test"; \
	"$$scratch/test" "$$scratch/revisions"

.PHONY: test-compression
test-compression:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude src/compression.cpp src/transform.cpp tests/compression.cpp $(LDFLAGS) $(LDLIBS) -o "$$executable"; \
	"$$executable"

.PHONY: test-numeric
test-numeric:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude $(DOCUMENT_SRCS) src/integer.cpp src/decimal.cpp src/numeric.cpp src/schema.cpp src/semantic_delta.cpp src/writer.cpp src/profile_writer.cpp tests/numeric.cpp $(LDFLAGS) $(LDLIBS) -o "$$executable"; \
	"$$executable"
