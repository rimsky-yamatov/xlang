CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -O2 -g
SRC_DIR := src
BUILD_DIR := build-self
SRCS := $(wildcard $(SRC_DIR)/*.c)
OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(SRCS))
BIN := x

ROOT := $(abspath .)
RUNTIME_DIR := $(ROOT)/runtime
TOOLCHAIN_DIR := $(ROOT)/toolchain
TCC_SRC := $(ROOT)/third_party/tinycc
TCC_BUILD := $(ROOT)/build/tcc
TCC_BIN := $(TOOLCHAIN_DIR)/tcc/bin/tcc

.PHONY: all toolchain clean distclean install windows test dist

# `make` builds the X driver AND the bundled TinyCC (from the submodule).
all: toolchain $(BIN)


$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -MMD -MP -DX_DEFAULT_RUNTIME_DIR=\"$(RUNTIME_DIR)\" \
	  -DX_DEFAULT_TOOLCHAIN_DIR=\"$(TOOLCHAIN_DIR)\" -I$(SRC_DIR) -c $< -o $@

-include $(OBJS:.o=.d)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $(BIN) $(OBJS)

# Bundled TinyCC: out-of-tree build so the submodule checkout stays clean.
toolchain: $(TCC_BIN)

$(TCC_BIN):
	@test -f $(TCC_SRC)/configure || { echo "TinyCC submodule is missing: run 'git submodule update --init'"; exit 1; }
	mkdir -p $(TCC_BUILD)
	cd $(TCC_BUILD) && $(TCC_SRC)/configure --prefix=$(TOOLCHAIN_DIR)/tcc --cc=$(CC) && $(MAKE) && $(MAKE) install

test: all
	./$(BIN) test

# Self-contained distribution: x + runtime + bundled TinyCC (relocatable).
dist: all
	rm -rf dist/xlang
	mkdir -p dist/xlang/toolchain
	cp $(BIN) README.md dist/xlang/
	cp -r runtime examples dist/xlang/
	cp -r $(TOOLCHAIN_DIR)/tcc dist/xlang/toolchain/
	cd dist && rm -f xlang-*.zip && zip -qr xlang-$$(uname -s | tr A-Z a-z)-$$(uname -m).zip xlang
	@echo "Built dist/xlang-$$(uname -s | tr A-Z a-z)-$$(uname -m).zip"

# Cross-compiles x.exe from Linux/macOS using MinGW-w64.
windows:
	mkdir -p build-win
	x86_64-w64-mingw32-gcc -std=c11 -O2 -Wall -I$(SRC_DIR) $(SRC_DIR)/*.c -o x.exe
	@echo "Built x.exe - for the bundled TinyCC run build.bat (or win32/build-tcc.bat in third_party/tinycc)."

clean:
	rm -rf $(BUILD_DIR) build-win $(BIN) x.exe

distclean: clean
	rm -rf build toolchain

install: all
	install -d $(DESTDIR)/usr/local/bin
	install -m755 $(BIN) $(DESTDIR)/usr/local/bin/x
	install -d $(DESTDIR)/usr/local/share/xlang
	cp -r runtime $(DESTDIR)/usr/local/share/xlang/
	cp -r toolchain $(DESTDIR)/usr/local/share/xlang/
