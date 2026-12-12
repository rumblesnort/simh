PYTHON ?= python3
ASM    := $(PYTHON) tools/mips_asm.py
SIMH   ?= ../../../BIN/ds5900

BUILD_DIR := build
REX_BIN   := $(BUILD_DIR)/kn05_rex.bin
REX_MAP   := $(BUILD_DIR)/kn05_rex.map

.PHONY: all clean test

all: $(REX_BIN)

$(REX_BIN): src/kn05_rex.S tools/mips_asm.py
	$(ASM) src/kn05_rex.S -o $@ --base 0xBFC00000 --symmap $(REX_MAP)

test: all
	$(PYTHON) tests/run_mips_tests.py --simh $(SIMH) --rex-bin $(REX_BIN)

clean:
	rm -rf $(BUILD_DIR)
