#!/bin/sh
# Build a static libarchive for AArch64, ARMHF, or the native host.
set -eu
LIBARCHIVE_VER=${LIBARCHIVE_VER:-3.8.11}
ARCH=${ARCH:-aarch64}
case "$ARCH" in
 native)
  # A native build must never inherit a cross-compiler from the environment.
  unset CROSS_COMPILE
  PROCESSOR=$(uname -m)
  EXPECTED_FORMAT=
  ;;
 aarch64|armhf)
  if [ -z "${CROSS_COMPILE:-}" ]; then
   case "$ARCH" in
    aarch64)
     CROSS_COMPILE=/opt/gcc-arm-10.3-2021.07-x86_64-aarch64-none-linux-gnu/bin/aarch64-none-linux-gnu-
     if ! command -v "${CROSS_COMPILE}gcc" >/dev/null 2>&1; then
      if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
       CROSS_COMPILE=aarch64-linux-gnu-
      else
       echo "AArch64 compiler not found: install the /opt toolchain or aarch64-linux-gnu-gcc." >&2
       exit 1
      fi
     fi
     ;;
    armhf) CROSS_COMPILE=arm-linux-gnueabihf- ;;
   esac
  fi
  case "$ARCH" in
   aarch64) PROCESSOR=aarch64; EXPECTED_FORMAT=${EXPECTED_FORMAT:-aarch64} ;;
   armhf) PROCESSOR=arm; EXPECTED_FORMAT=${EXPECTED_FORMAT:-elf32-littlearm} ;;
  esac
  ;;
 *) echo "Unsupported ARCH=$ARCH (choose aarch64, armhf, or native)." >&2; exit 1 ;;
esac
CC_BASE="${CROSS_COMPILE:-}gcc"
AR="${CROSS_COMPILE:-}ar"
RANLIB="${CROSS_COMPILE:-}ranlib"
OBJDUMP="${CROSS_COMPILE:-}objdump"
resolve_tool() {
 tool_path=$(command -v "$1") || {
  echo "Required tool not found: $1" >&2
  exit 1
 }
 case "$tool_path" in
  /*) ;;
  *) tool_path=$(cd "$(dirname "$tool_path")" && pwd)/$(basename "$tool_path") ;;
 esac
 printf '%s\n' "$tool_path"
}
# CMake treats a relative CMAKE_AR path as relative to its build directory.
# Resolve every tool explicitly, including prefixes supplied by the environment.
CC_BASE=$(resolve_tool "$CC_BASE")
AR=$(resolve_tool "$AR")
RANLIB=$(resolve_tool "$RANLIB")
OBJDUMP=$(resolve_tool "$OBJDUMP")
if [ "${SYSROOT+x}" != x ]; then
 SYSROOT=$("$CC_BASE" -print-sysroot 2>/dev/null || true)
 if [ "$SYSROOT" = "/" ]; then SYSROOT=; fi
fi
SYSROOT=${SYSROOT-}
LIBARCHIVE_PREFIX=${LIBARCHIVE_PREFIX:-$PWD/libarchive/$ARCH}
WORK=${WORK:-$PWD/libarchive-build}
CLEAN=${CLEAN:-1}
case "$ARCH" in
 aarch64) ARCHFLAGS=${ARCHFLAGS:--mcpu=cortex-a53+crc -mtune=cortex-a53} ;;
 armhf) ARCHFLAGS=${ARCHFLAGS:--march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard} ;;
 native) ARCHFLAGS=${ARCHFLAGS-} ;;
esac
case "$LIBARCHIVE_PREFIX" in
 "$SYSROOT"|"$SYSROOT"/usr|"$SYSROOT"/usr/)
  if [ "${ALLOW_SYSROOT_PREFIX:-0}" != 1 ]; then echo "LIBARCHIVE_PREFIX is inside the sysroot; use a separate prefix." >&2; exit 1; fi ;;
esac
if ! command -v cmake >/dev/null 2>&1; then
 echo "CMake 3.17 or newer is required to build libarchive." >&2
 exit 1
fi
CMAKE_VERSION=$(cmake --version | sed -n '1s/[^0-9.]*\([0-9][0-9.]*\).*/\1/p')
CMAKE_MAJOR=$(printf '%s' "$CMAKE_VERSION" | cut -d. -f1)
CMAKE_MINOR=$(printf '%s' "$CMAKE_VERSION" | cut -d. -f2)
if [ "$CMAKE_MAJOR" -lt 3 ] || { [ "$CMAKE_MAJOR" -eq 3 ] && [ "$CMAKE_MINOR" -lt 17 ]; }; then
 echo "CMake 3.17 or newer is required (found $CMAKE_VERSION)." >&2
 exit 1
fi
mkdir -p "$WORK"
WORK=$(cd "$WORK" && pwd)
cd "$WORK"
ARCHIVE="libarchive-$LIBARCHIVE_VER.tar.xz"
if [ ! -d "libarchive-$LIBARCHIVE_VER" ]; then
 [ -f "$ARCHIVE" ] || curl -fLO "https://www.libarchive.org/downloads/$ARCHIVE"
 case "$LIBARCHIVE_VER" in
  3.8.11) DEFAULT_LIBARCHIVE_SHA256=a3dc0872b1b39da34dc18ef1b944f0f11ffd37425d70ae04be679279f1cf43d2 ;;
  *) DEFAULT_LIBARCHIVE_SHA256= ;;
 esac
 LIBARCHIVE_SHA256=${LIBARCHIVE_SHA256:-$DEFAULT_LIBARCHIVE_SHA256}
 if [ -z "$LIBARCHIVE_SHA256" ]; then
  echo "No SHA-256 is configured for libarchive $LIBARCHIVE_VER; set LIBARCHIVE_SHA256." >&2
  exit 1
 fi
 if command -v sha256sum >/dev/null 2>&1; then
  if ! printf '%s  %s\n' "$LIBARCHIVE_SHA256" "$ARCHIVE" | sha256sum -c -; then
   echo "Removing the invalid libarchive archive; it will be downloaded again next time." >&2
   rm -f "$ARCHIVE"
   exit 1
  fi
 elif command -v shasum >/dev/null 2>&1; then
  if ! printf '%s  %s\n' "$LIBARCHIVE_SHA256" "$ARCHIVE" | shasum -a 256 -c -; then
   echo "Removing the invalid libarchive archive; it will be downloaded again next time." >&2
   rm -f "$ARCHIVE"
   exit 1
  fi
 else
  echo "sha256sum or shasum is required to verify the libarchive archive." >&2
  exit 1
 fi
 tar xf "$ARCHIVE"
fi
SOURCE_DIR="$WORK/libarchive-$LIBARCHIVE_VER"
BUILD_DIR="$WORK/build-$ARCH"
[ "$CLEAN" = 1 ] && rm -rf "$BUILD_DIR"
set -- \
 -DCMAKE_BUILD_TYPE=Release \
 "-DCMAKE_INSTALL_PREFIX=$LIBARCHIVE_PREFIX" \
 -DCMAKE_INSTALL_LIBDIR=lib \
 "-DCMAKE_C_COMPILER=$CC_BASE" \
 "-DCMAKE_AR=$AR" \
 "-DCMAKE_RANLIB=$RANLIB" \
 "-DCMAKE_C_FLAGS=-O2 -ffunction-sections -fdata-sections $ARCHFLAGS" \
 -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
 -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
 -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
 -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
 -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY \
 -DBUILD_SHARED_LIBS=OFF \
 -DENABLE_INSTALL=ON \
 -DENABLE_TEST=OFF \
 -DENABLE_TAR=OFF \
 -DENABLE_CPIO=OFF \
 -DENABLE_CAT=OFF \
 -DENABLE_UNZIP=OFF \
 -DENABLE_ACL=OFF \
 -DENABLE_XATTR=OFF \
 -DENABLE_ICONV=OFF \
 -DENABLE_OPENSSL=OFF \
 -DENABLE_NETTLE=OFF \
 -DENABLE_MBEDTLS=OFF \
 -DENABLE_MD=OFF \
 -DENABLE_LIBB2=OFF \
 -DENABLE_LZ4=OFF \
 -DENABLE_LZO=OFF \
 -DENABLE_LZMA=OFF \
 -DENABLE_ZSTD=OFF \
 -DENABLE_ZLIB=OFF \
 -DENABLE_BZip2=OFF \
 -DENABLE_LIBXML2=OFF \
 -DENABLE_BSDXML=OFF \
 -DENABLE_EXPAT=OFF \
 -DENABLE_PCREPOSIX=OFF \
 -DENABLE_PCRE2POSIX=OFF
if [ "$ARCH" != native ]; then
 set -- "$@" -DCMAKE_SYSTEM_NAME=Linux "-DCMAKE_SYSTEM_PROCESSOR=$PROCESSOR"
fi
if [ -n "$SYSROOT" ]; then
 set -- "$@" "-DCMAKE_SYSROOT=$SYSROOT" "-DCMAKE_FIND_ROOT_PATH=$SYSROOT"
fi
cmake -S "$SOURCE_DIR" -B "$BUILD_DIR" "$@"
cmake --build "$BUILD_DIR" --parallel "$(nproc)"
cmake --install "$BUILD_DIR"
if [ ! -f "$LIBARCHIVE_PREFIX/include/archive.h" ] || [ ! -f "$LIBARCHIVE_PREFIX/lib/libarchive.a" ]; then
 echo "libarchive installation is incomplete under $LIBARCHIVE_PREFIX." >&2
 exit 1
fi
if [ -n "$EXPECTED_FORMAT" ]; then
 BAD=$("$OBJDUMP" -a "$LIBARCHIVE_PREFIX/lib/libarchive.a" 2>/dev/null | grep "file format" | grep -vc "$EXPECTED_FORMAT" || true)
 if [ "$BAD" != 0 ]; then echo "ERROR: libarchive.a has $BAD objects not matching $EXPECTED_FORMAT." >&2; exit 1; fi
fi
echo "libarchive $LIBARCHIVE_VER ($ARCH) installed to $LIBARCHIVE_PREFIX"
