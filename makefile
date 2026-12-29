CC = gcc
CXX = g++

# Instruction set the binary is built for:
#   native  - this computer (default)
#   avx2    - any x86-64 CPU with AVX2 (since about 2013)
#   neon    - 64 bit ARM, Apple Silicon included
#   generic - any CPU, but evaluation is several times slower
ARCH ?= native

ifeq ($(ARCH),native)
  MACROS := $(shell $(CC) -march=native -dM -E -x c /dev/null 2>/dev/null; $(CC) -dM -E -x c /dev/null 2>/dev/null)
  ifneq ($(findstring __AVX2__,$(MACROS)),)
    SIMD = -march=native -DUSE_AVX2 -DUSE_SSE41 -DUSE_SSSE3 -DUSE_SSE2 -DUSE_SSE -DIS_64BIT
  else ifneq ($(findstring __aarch64__,$(MACROS)),)
    SIMD = -DUSE_NEON -DIS_64BIT
  endif
else ifeq ($(ARCH),avx2)
  SIMD = -mavx2 -mbmi -mpopcnt -DUSE_AVX2 -DUSE_SSE41 -DUSE_SSSE3 -DUSE_SSE2 -DUSE_SSE -DIS_64BIT
else ifeq ($(ARCH),neon)
  SIMD = -DUSE_NEON -DIS_64BIT
else ifneq ($(ARCH),generic)
  $(error unknown ARCH "$(ARCH)", use native, avx2, neon or generic)
endif

OPT = -O3 -ffast-math
CFLAGS = $(OPT) $(SIMD) -Isrc -I$(BUILD)
CXXFLAGS = $(OPT) $(SIMD) -Isrc -I$(BUILD)
LDFLAGS = -lm

# compiled files go here, the two programs stay in the main folder
BUILD = build

ENGINE_SRC = $(wildcard src/engine/*.c src/sf_nnue/*.c src/tce_nnue/*.c src/book/*.c)
CLI_SRC = $(wildcard src/cli/*.cpp)
OBJ = $(patsubst src/%,$(BUILD)/%.o,$(ENGINE_SRC))
CLI_OBJ = $(patsubst src/%,$(BUILD)/%.o,$(CLI_SRC))

# "tce", the engine that chess apps talk to
TARGET = tce

# "toto", the program for people: play and analyse in the terminal
CLI = toto

TCENNUE_SRC = $(wildcard src/tce_nnue/*.c)
TCENNUE_CHECKER = $(BUILD)/check_tcennue_loader
TCENNUE_INFER_CHECKER = $(BUILD)/check_tcennue_inference
FILE ?= data/nnue_runs/baseline/tce_baseline.tcennue
VECTORS ?= tools/nnue_train/test_vectors/inference_sample.json

# "toto" uses parts of macOS and Linux that Windows does not have
ifeq ($(OS),Windows_NT)
all: $(TARGET)
else
all: $(TARGET) $(CLI)
endif

$(TARGET): $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

$(CLI): $(CLI_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^

$(CLI_OBJ): CXXFLAGS += -std=c++17 -Wall -Wextra

# -MMD tracks headers; build/flags rebuilds everything when ARCH or OPT changes
$(BUILD)/%.c.o: src/%.c $(BUILD)/flags
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/%.cpp.o: src/%.cpp $(BUILD)/flags
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/flags: FORCE
	@mkdir -p $(@D)
	@echo '$(CC) $(CXX) $(CFLAGS)' | cmp -s - $@ || echo '$(CC) $(CXX) $(CFLAGS)' > $@

# the commit of this build, for "--version". The file is written only when the commit changes
COMMIT := $(shell git describe --always --exclude "*" --dirty=", changed" 2>/dev/null || echo "unknown commit")
$(BUILD)/commit.h: FORCE
	@mkdir -p $(@D)
	@echo '#define TOTO_COMMIT "$(COMMIT)"' | cmp -s - $@ || echo '#define TOTO_COMMIT "$(COMMIT)"' > $@

$(BUILD)/engine/toto.c.o $(BUILD)/cli/main.cpp.o: $(BUILD)/commit.h

-include $(OBJ:.o=.d) $(CLI_OBJ:.o=.d)

help:
	@echo "TOTO chess engine"
	@echo ""
	@echo "  make                 build both programs: ./tce (for chess apps) and ./toto (for you)"
	@echo "  make tce             build only the engine"
	@echo "  make toto            build only the terminal program"
	@echo "  make test            build and run all tests (needs Python 3)"
	@echo "  make test-sanitize   the same tests with memory checks (slower)"
	@echo "  make clean           remove everything that make built"
	@echo "  make help            show this list"
	@echo ""
	@echo "Processor (add it to make, for example: make ARCH=avx2):"
	@echo "  ARCH=native          this computer (default)"
	@echo "  ARCH=avx2            any x86-64 processor with AVX2 (since about 2013)"
	@echo "  ARCH=neon            64 bit ARM, Apple Silicon included"
	@echo "  ARCH=generic         any processor, but several times slower"
	@echo ""
	@echo "For TOTO's own network:"
	@echo "  make check-tcennue FILE=my.tcennue"
	@echo "                       check that a network file is complete"
	@echo "  make check-tcennue-infer FILE=my.tcennue VECTORS=samples.json"
	@echo "                       compare its scores with those of the training program"
	@echo ""
	@echo "After the build, try: ./toto play"

# run automated tests
test: $(TARGET) $(CLI)
	python3 tests/test_engine.py
	python3 tests/test_toto.py
	python3 tests/test_training_tools.py

# same tests with memory and undefined behaviour checks (slower)
test-sanitize:
	$(MAKE) test OPT="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"

# compiled files were next to the sources before the move to src/, remove those too
OLD_BUILD = $(foreach folder,. nnue tce_nnue book cli,$(folder)/*.o $(folder)/*.d) .build-flags \
	tools/nnue_train/check_tcennue_loader tools/nnue_train/check_tcennue_inference

clean:
	rm -rf $(BUILD)
	rm -f $(TARGET) $(CLI) $(OLD_BUILD)
	@rmdir nnue tce_nnue book cli 2>/dev/null || true

check-tcennue: $(TCENNUE_CHECKER)
	./$(TCENNUE_CHECKER) $(FILE)

$(TCENNUE_CHECKER): tools/nnue_train/check_tcennue_loader.c $(TCENNUE_SRC)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -o $@ $^ -lm

check-tcennue-infer: $(TCENNUE_INFER_CHECKER)
	./$(TCENNUE_INFER_CHECKER) $(FILE) $(VECTORS)

$(TCENNUE_INFER_CHECKER): tools/nnue_train/check_tcennue_inference.c $(TCENNUE_SRC)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -o $@ $^ -lm

.PHONY: all help test test-sanitize clean check-tcennue check-tcennue-infer FORCE
