# make sim    build the desktop simulator, build/sim
# make fake   build a device to test tools/cyd.py with, build/fake_device
# make test   build and run every tests/test_*.cpp, with the address and undefined behavior sanitizers
# make firmware   build the ESP32 firmware (needs PlatformIO)

JOBS ?= $(or $(FCTL_SANDBOX_CPUS),$(shell nproc))
CXX ?= g++
# Floats are for start(): the ESP32 has no doubles in hardware, so mixing them in is a warning.
CXXFLAGS := -std=c++17 -Isrc -Wall -Wextra -Wshadow -Wdouble-promotion -Werror -MMD -MP
SIM_FLAGS := $(CXXFLAGS) -O2
TEST_FLAGS := $(CXXFLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all

PORTABLE := $(wildcard $(addprefix src/,$(addsuffix /*.cpp,core effects ui schedule assets net))) sim/clock.cpp
PORTABLE_OBJS := $(patsubst %.cpp,build/fast/%.o,$(PORTABLE))
SIM_OBJS := $(PORTABLE_OBJS) build/fast/sim/main.o build/fast/sim/png.o
FAKE_OBJS := $(PORTABLE_OBJS) build/fast/sim/fake_device.o
TEST_OBJS := $(patsubst %.cpp,build/checked/%.o,$(PORTABLE))
TESTS := $(patsubst tests/%.cpp,build/%,$(wildcard tests/test_*.cpp))

.PHONY: all sim fake test run-tests firmware clean
all: sim fake test

sim:
	@$(MAKE) --no-print-directory -j$(JOBS) build/sim
fake:
	@$(MAKE) --no-print-directory -j$(JOBS) build/fake_device
test:
	@$(MAKE) --no-print-directory -j$(JOBS) --output-sync=target --keep-going run-tests
run-tests: $(addsuffix .passed,$(TESTS))
firmware:
	pio run
clean:
	rm -rf build

build/sim: $(SIM_OBJS)
	@$(CXX) $(SIM_FLAGS) $^ -o $@

build/fake_device: $(FAKE_OBJS)
	@$(CXX) $(SIM_FLAGS) $^ -o $@

build/fast/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	@echo "compile $<"
	@$(CXX) $(SIM_FLAGS) -c $< -o $@

build/checked/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	@echo "compile $<"
	@$(CXX) $(TEST_FLAGS) -c $< -o $@

# The archive is made anew, so that it never keeps an object whose source is gone.
build/checked/portable.a: $(TEST_OBJS)
	@rm -f $@
	@ar rcs $@ $^

build/test_%: build/checked/tests/test_%.o build/checked/portable.a
	@$(CXX) $(TEST_FLAGS) $^ -o $@

# Tests run from the top of the repository, each time: they may read files that make doesn't know of.
.PHONY: $(addsuffix .passed,$(TESTS))
$(addsuffix .passed,$(TESTS)): %.passed: %
	@$< && echo "passed: $(notdir $<)" || { echo "FAILED: $(notdir $<)"; exit 1; }

.SECONDARY:
-include $(SIM_OBJS:.o=.d) $(FAKE_OBJS:.o=.d) $(TEST_OBJS:.o=.d) $(patsubst tests/%.cpp,build/checked/tests/%.d,$(wildcard tests/test_*.cpp))
