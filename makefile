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
CFLAGS = $(OPT) $(SIMD) -I.
CXXFLAGS = $(OPT) $(SIMD) -I.
LDFLAGS = -lm

SRC = toto.c nnue_eval.c nnue/nnue.cpp nnue/misc.cpp tce_nnue/tce_nnue.c tce_nnue/tce_nnue_loader.c tce_nnue/tce_nnue_network.c tce_nnue/tce_nnue_accumulator.c tce_nnue/tce_nnue_features.c
OBJ = $(SRC:.c=.o)
OBJ := $(OBJ:.cpp=.o)

TARGET = tce

# "toto", the program for people: play and analyse in the terminal
CLI = toto
CLI_OBJ = cli/main.o cli/commands.o cli/chess.o cli/engine.o cli/images.o cli/terminal.o cli/tui.o
TCENNUE_CHECKER = tools/nnue_train/check_tcennue_loader
TCENNUE_INFER_CHECKER = tools/nnue_train/check_tcennue_inference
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

# -MMD tracks headers; .build-flags rebuilds everything when ARCH or OPT changes
%.o: %.c .build-flags
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

%.o: %.cpp .build-flags
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

.build-flags: FORCE
	@echo '$(CC) $(CXX) $(CFLAGS)' | cmp -s - $@ || echo '$(CC) $(CXX) $(CFLAGS)' > $@

-include $(OBJ:.o=.d) $(CLI_OBJ:.o=.d)

# run automated tests
test: $(TARGET) $(CLI)
	python3 tests/test_engine.py
	python3 tests/test_toto.py
	python3 tests/test_training_tools.py

# same tests with memory and undefined behaviour checks (slower)
test-sanitize:
	$(MAKE) test OPT="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"

clean:
	rm -f $(OBJ) $(OBJ:.o=.d) $(CLI_OBJ) $(CLI_OBJ:.o=.d) .build-flags $(TARGET) $(CLI) $(TCENNUE_CHECKER) $(TCENNUE_INFER_CHECKER)

check-tcennue: $(TCENNUE_CHECKER)
	./$(TCENNUE_CHECKER) $(FILE)

$(TCENNUE_CHECKER): tools/nnue_train/check_tcennue_loader.c tce_nnue/tce_nnue.c tce_nnue/tce_nnue_loader.c
	$(CC) $(CFLAGS) -o $@ $^

check-tcennue-infer: $(TCENNUE_INFER_CHECKER)
	./$(TCENNUE_INFER_CHECKER) $(FILE) $(VECTORS)

$(TCENNUE_INFER_CHECKER): tools/nnue_train/check_tcennue_inference.c tce_nnue/tce_nnue.c tce_nnue/tce_nnue_loader.c tce_nnue/tce_nnue_network.c tce_nnue/tce_nnue_accumulator.c tce_nnue/tce_nnue_features.c
	$(CC) $(CFLAGS) -o $@ $^ -lm

.PHONY: all test test-sanitize clean check-tcennue check-tcennue-infer FORCE
