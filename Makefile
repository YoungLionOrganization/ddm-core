CXXFLAGS ?= -O2 -Wall -Wextra -Wconversion

.PHONY: test
test:
	@set -eu; executable=$$(mktemp); trap 'rm -f "$$executable"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude src/binary.cpp tests/binary.cpp $(LDFLAGS) -o "$$executable"; \
	"$$executable"
	@set -eu; scratch=$$(mktemp -d); trap 'rm -rf "$$scratch"' EXIT; \
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -Iinclude src/binary.cpp src/document.cpp tests/document.cpp $(LDFLAGS) -o "$$scratch/test"; \
	"$$scratch/test" "$$scratch/standard.ddm"
