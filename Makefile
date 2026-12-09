# Build ermReader for AArch64, 32-bit ARM hard-float, or the native host.
ARCH ?= aarch64

ifeq ($(ARCH),aarch64)
ifeq ($(origin CROSS_COMPILE),undefined)
ifneq ($(wildcard /opt/gcc-arm-10.3-2021.07-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-gcc),)
CROSS_COMPILE := /opt/gcc-arm-10.3-2021.07-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-
else
CROSS_COMPILE := aarch64-linux-gnu-
endif
endif
ARCHFLAGS ?= -mcpu=cortex-a53+crc -mtune=cortex-a53
else ifeq ($(ARCH),armhf)
CROSS_COMPILE ?= arm-linux-gnueabihf-
ARCHFLAGS ?= -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard
else ifeq ($(ARCH),native)
# Native builds must use the host toolchain, even if CROSS_COMPILE is
# inherited from the environment or supplied by a shared build setup.
override CROSS_COMPILE :=
ARCHFLAGS ?=
else
$(error Unsupported ARCH '$(ARCH)' (choose aarch64, armhf, or native))
endif

MUPDF ?= mupdf/$(ARCH)
LIBARCHIVE ?= libarchive/$(ARCH)
PREFIX ?= /usr/local
VERSION ?= $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)
SDL2_PREFIX ?= sdl2/$(ARCH)
ifeq ($(origin SDL2_CONFIG),undefined)
ifneq ($(wildcard $(SDL2_PREFIX)/bin/sdl2-config),)
SDL2_CONFIG := $(SDL2_PREFIX)/bin/sdl2-config
else ifeq ($(ARCH),native)
SDL2_CONFIG := sdl2-config
else
$(error SDL2 config not found at $(SDL2_PREFIX)/bin/sdl2-config; build it with ARCH=$(ARCH) ./build-sdl2.sh or set SDL2_CONFIG explicitly)
endif
endif

CC := $(CROSS_COMPILE)gcc
NOSTRIP ?= 0
ifeq ($(NOSTRIP),1)
STRIP_CMD := true
else
STRIP_CMD := $(CROSS_COMPILE)strip
endif
# Let the selected compiler report its own sysroot. GCC prints "/" for a
# native compiler with no separate sysroot; treat that as an empty value.
SYSROOT ?= $(shell $(CC) -print-sysroot 2>/dev/null | sed 's@^/$$@@')
SYSROOT_FLAG := $(if $(strip $(SYSROOT)),--sysroot=$(SYSROOT),)
SYSROOT_LIBDIR := $(if $(strip $(SYSROOT)),-L$(SYSROOT)/usr/lib,)
SDL2_CFLAGS ?= $(shell $(SDL2_CONFIG) --cflags)
SDL2_LIBS ?= $(shell $(SDL2_CONFIG) --libs)
CFLAGS := -O2 -Wall -DERMREADER_VERSION='"$(VERSION)"' $(ARCHFLAGS) -flto -ffunction-sections -fdata-sections -D_REENTRANT -I. -I$(MUPDF)/include -I$(LIBARCHIVE)/include $(SDL2_CFLAGS)
LDFLAGS := $(ARCHFLAGS) -flto -Wl,--gc-sections -L$(MUPDF)/lib -L$(LIBARCHIVE)/lib $(SYSROOT_LIBDIR)
LIBS := -lmupdf -lmupdf-third $(SDL2_LIBS) -larchive -lstdc++ -lm
OBJS := main.o ermreader.o sdl.o document_backend.o font_catalog.o

all: ermreader

ermreader: $(OBJS)
	$(CC) $(SYSROOT_FLAG) $(LDFLAGS) $^ $(LIBS) -o $@
	$(STRIP_CMD) $@

main.o: main.c ermreader.h document_backend.h

font_catalog.o: font_catalog.c font_catalog.h
	$(CC) $(SYSROOT_FLAG) $(CFLAGS) -c $< -o $@

%.o: %.c ermreader.h document_backend.h
	$(CC) $(SYSROOT_FLAG) $(CFLAGS) -c $< -o $@

install: ermreader
	install -d "$(DESTDIR)$(PREFIX)/bin"
	install -m 755 ermreader "$(DESTDIR)$(PREFIX)/bin/ermreader"

clean:
	rm -f ermreader $(OBJS)

.PHONY: all install clean
