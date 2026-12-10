#!/bin/sh
# Build a trimmed static MuPDF for AArch64, ARMHF, or the native host.
set -eu
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
MUPDF_VER=${MUPDF_VER:-1.28.7}
if [ "$MUPDF_VER" != "1.28.7" ]; then
 echo "ermReader's per-document EPUB styling requires MuPDF 1.28.7; got $MUPDF_VER." >&2
 exit 1
fi
ARCH=${ARCH:-aarch64}
case "$ARCH" in
 native)
  # A native build must never inherit a cross-compiler from the environment.
  unset CROSS_COMPILE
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
  ;;
 *) echo "Unsupported ARCH=$ARCH (choose aarch64, armhf, or native)." >&2; exit 1 ;;
esac
resolve_tool() {
 TOOL_PATH=$(command -v "$1") || {
  echo "Required tool not found: $1" >&2
  exit 1
 }
 printf '%s\n' "$TOOL_PATH"
}
CC_BASE=$(resolve_tool "${CROSS_COMPILE:-}gcc")
if [ "${SYSROOT+x}" != x ]; then
 SYSROOT=$("$CC_BASE" -print-sysroot 2>/dev/null || true)
 if [ "$SYSROOT" = "/" ]; then SYSROOT=; fi
fi
SYSROOT=${SYSROOT-}
MUPDF_PREFIX=${MUPDF_PREFIX:-$PWD/mupdf/$ARCH}
LIBARCHIVE_PREFIX=${LIBARCHIVE_PREFIX:-$PWD/libarchive/$ARCH}
WORK=${WORK:-$PWD/mupdf-build}
CLEAN=${CLEAN:-1}
BUILD_OUT=build/release-archive
case "$ARCH" in
 aarch64) ARCHFLAGS=${ARCHFLAGS:--mcpu=cortex-a53+crc -mtune=cortex-a53}; EXPECTED_FORMAT=${EXPECTED_FORMAT:-aarch64} ;;
 armhf) ARCHFLAGS=${ARCHFLAGS:--march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard}; EXPECTED_FORMAT=${EXPECTED_FORMAT:-elf32-littlearm} ;;
 native) ARCHFLAGS=${ARCHFLAGS-}; EXPECTED_FORMAT= ;;
esac
if [ ! -f "$LIBARCHIVE_PREFIX/include/archive.h" ] || [ ! -f "$LIBARCHIVE_PREFIX/lib/libarchive.a" ]; then
 echo "libarchive for ARCH=$ARCH not found under $LIBARCHIVE_PREFIX; run ARCH=$ARCH ./build-libarchive.sh first." >&2
 exit 1
fi
case "$MUPDF_PREFIX" in
 "$SYSROOT"|"$SYSROOT"/usr|"$SYSROOT"/usr/)
  if [ "${ALLOW_SYSROOT_PREFIX:-0}" != 1 ]; then echo "MUPDF_PREFIX is inside the sysroot; use a separate prefix." >&2; exit 1; fi ;;
esac
SYSROOT_FLAG=
if [ -n "$SYSROOT" ]; then SYSROOT_FLAG="--sysroot=$SYSROOT"; fi
CC="$CC_BASE $SYSROOT_FLAG"
CXX="$(resolve_tool "${CROSS_COMPILE:-}g++") $SYSROOT_FLAG"
AR=$(resolve_tool "${CROSS_COMPILE:-}ar")
RANLIB=$(resolve_tool "${CROSS_COMPILE:-}ranlib")
LD=$(resolve_tool "${CROSS_COMPILE:-}ld")
OBJCOPY=$(resolve_tool "${CROSS_COMPILE:-}objcopy")
OBJDUMP=$(resolve_tool "${CROSS_COMPILE:-}objdump")
mkdir -p "$WORK"; cd "$WORK"
if [ ! -d "mupdf-$MUPDF_VER-source" ]; then
 ARCHIVE="mupdf-$MUPDF_VER-source.tar.gz"
 [ -f "$ARCHIVE" ] || curl -fLO "https://mupdf.com/downloads/archive/$ARCHIVE"
 case "$MUPDF_VER" in
  1.28.7) DEFAULT_MUPDF_SHA256=4052527c5064dc15033f8c2d842665afd409be520c9f52945ef703e5dec9d3ea ;;
  *) DEFAULT_MUPDF_SHA256= ;;
 esac
 MUPDF_SHA256=${MUPDF_SHA256:-$DEFAULT_MUPDF_SHA256}
 if [ -z "$MUPDF_SHA256" ]; then
  echo "No SHA-256 is configured for MuPDF $MUPDF_VER; set MUPDF_SHA256." >&2
  exit 1
 fi
 if command -v sha256sum >/dev/null 2>&1; then
  if ! printf '%s  %s\\n' "$MUPDF_SHA256" "$ARCHIVE" | sha256sum -c -; then
   echo "Removing the invalid MuPDF archive; it will be downloaded again next time." >&2
   rm -f "$ARCHIVE"
   exit 1
  fi
 elif command -v shasum >/dev/null 2>&1; then
  if ! printf '%s  %s\\n' "$MUPDF_SHA256" "$ARCHIVE" | shasum -a 256 -c -; then
   echo "Removing the invalid MuPDF archive; it will be downloaded again next time." >&2
   rm -f "$ARCHIVE"
   exit 1
  fi
 else
  echo "sha256sum or shasum is required to verify the MuPDF archive." >&2
  exit 1
 fi
 tar xzf "$ARCHIVE"
fi
cd "mupdf-$MUPDF_VER-source"
case "$MUPDF_VER" in
  1.28.7)
  PATCH_FILE="$SCRIPT_DIR/patches/mupdf-$MUPDF_VER-libarchive-formats.patch"
  if grep -q 'archive_read_support_format_all(arch->archive)' source/fitz/unlibarchive.c; then
   patch --batch --forward -p1 < "$PATCH_FILE"
  elif grep -q 'archive_read_support_format_zip(arch->archive)' source/fitz/unlibarchive.c &&
       grep -q 'archive_read_support_format_rar(arch->archive)' source/fitz/unlibarchive.c &&
       grep -q 'archive_read_support_format_rar5(arch->archive)' source/fitz/unlibarchive.c &&
       ! grep -q 'archive_read_support_format_all(arch->archive)' source/fitz/unlibarchive.c; then
   echo "MuPDF libarchive format limitation already applied."
  else
   echo "Cannot safely apply the ermReader libarchive format patch to this MuPDF source tree." >&2
   exit 1
  fi
  ;;
 *)
  echo "Unsupported MuPDF version for ermReader." >&2; exit 1
  ;;
esac
FEATURES="-DHAVE_LIBARCHIVE -DFZ_ENABLE_XPS=0 -DFZ_ENABLE_SVG=1 -DFZ_ENABLE_CBZ=1 -DFZ_ENABLE_IMG=1 -DFZ_ENABLE_HTML=1 -DFZ_ENABLE_EPUB=1 -DFZ_ENABLE_JS=0 -DFZ_ENABLE_ICC=0 -DFZ_ENABLE_OCR_OUTPUT=0 -DFZ_ENABLE_ODT_OUTPUT=0 -DFZ_ENABLE_DOCX_OUTPUT=0"
FONTS="-DTOFU -DTOFU_CJK -DTOFU_EMOJI -DTOFU_HISTORIC -DTOFU_SYMBOL"
OPT="-O2 -ffunction-sections -fdata-sections $ARCHFLAGS"
[ "$CLEAN" = 1 ] && rm -rf "$BUILD_OUT"
make -j"$(nproc)" build=release OS=Linux CC="$CC" CXX="$CXX" AR="$AR" RANLIB="$RANLIB" LD="$LD" OBJCOPY="$OBJCOPY" HAVE_X11=no HAVE_GLUT=no HAVE_CURL=no HAVE_LIBCRYPTO=no USE_SYSTEM_LIBS=no archive=yes USE_SYSTEM_LIBARCHIVE=yes SYS_LIBARCHIVE_CFLAGS="-I$LIBARCHIVE_PREFIX/include" SYS_LIBARCHIVE_LIBS="-L$LIBARCHIVE_PREFIX/lib -larchive" XCFLAGS="$OPT $FEATURES $FONTS" libs
if [ ! -f "$BUILD_OUT/libmupdf.a" ] || [ ! -f "$BUILD_OUT/libmupdf-third.a" ]; then
 echo "MuPDF archive-enabled build outputs not found under $BUILD_OUT." >&2
 exit 1
fi
if [ -n "$EXPECTED_FORMAT" ]; then
 BAD=$("$OBJDUMP" -a "$BUILD_OUT/libmupdf.a" 2>/dev/null | grep "file format" | grep -vc "$EXPECTED_FORMAT" || true)
 if [ "$BAD" != 0 ]; then echo "ERROR: libmupdf.a has $BAD objects not matching $EXPECTED_FORMAT." >&2; exit 1; fi
fi
mkdir -p "$MUPDF_PREFIX/include" "$MUPDF_PREFIX/lib"
cp -r include/mupdf "$MUPDF_PREFIX/include/"
cp "$BUILD_OUT/libmupdf.a" "$BUILD_OUT/libmupdf-third.a" "$MUPDF_PREFIX/lib/"
echo "MuPDF $MUPDF_VER ($ARCH) installed to $MUPDF_PREFIX"
