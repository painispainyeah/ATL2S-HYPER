CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -Iinclude
BUILD := build
.PHONY: all clean
all: $(BUILD)/a2fs-mkfs $(BUILD)/a2fs-inspect
$(BUILD):
	mkdir -p $(BUILD)
$(BUILD)/ondisk.o: core/ondisk.cpp include/a2fs/ondisk.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@
$(BUILD)/a2fs-mkfs: tools/a2fs-mkfs.cpp $(BUILD)/ondisk.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ -o $@
$(BUILD)/a2fs-inspect: tools/a2fs-inspect.cpp $(BUILD)/ondisk.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ -o $@
clean:
	rm -rf $(BUILD)
