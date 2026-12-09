# Third-party components

## MuPDF 1.24.11

- Project: https://mupdf.com/
- Source: https://github.com/ArtifexSoftware/mupdf
- License: GNU Affero General Public License version 3 (AGPL-3.0), or commercial licensing from Artifex.
- `build-mupdf.sh` downloads the 1.24.11 source release, verifies its pinned SHA-256 checksum, and builds static libraries.
- The install location is controlled by `MUPDF_PREFIX` (default: `mupdf/<architecture>/`).

## libarchive 3.8.11

- Project: https://www.libarchive.org/
- Source: https://github.com/libarchive/libarchive
- License: BSD 2-Clause License.
- `build-libarchive.sh` downloads the 3.8.11 source release and verifies its pinned SHA-256 checksum before extraction.
- Libarchive is built as a static library for the selected target and installed under `libarchive/<architecture>/` by default. Unrelated archive utilities and optional compression/crypto dependencies are disabled; the RAR readers needed for CBR are part of libarchive itself. The application links the static library, so no libarchive shared object is required at runtime.

## Charis SIL

- Project: https://software.sil.org/charis/
- Font license: SIL Open Font License, version 1.1 (OFL-1.1).
- MuPDF 1.24.11 includes Charis SIL as its built-in default font for EPUB/HTML content unless the SIL fonts are disabled. ermReader retains this font in its MuPDF build.
- The OFL permits use, embedding, modification and redistribution subject to its conditions; retain the font copyright and license notice with redistributed font software. See the official Charis project at https://software.sil.org/charis/ and its developer licensing notes at https://software.sil.org/charis/developer/.

## SDL2

- Project: https://www.libsdl.org/
- Source: https://github.com/libsdl-org/SDL
- License: zlib License.
- `build-sdl2.sh` downloads the SDL2 2.30.8 source release and verifies its pinned SHA-256 checksum before extraction.
- SDL2 is built as a shared library (`--enable-shared --disable-static`) and installed under `sdl2/<architecture>/` by default. The install location is controlled by `SDL2_PREFIX`. ermReader links dynamically using `sdl2-config --libs` and requires the target runtime's `libSDL2-2.0.so.0`.
- AArch64 and ARMHF builds explicitly enable KMSDRM and EGL/OpenGL ES 2, and disable X11, Wayland, Vulkan and audio backends. They require the matching target sysroot to provide DRM, GBM, EGL and GLES development headers and libraries. These platform libraries are not bundled into SDL2 or the application; they must be present on the target device.
- The native build retains SDL2 host-detected video backends for desktop development.

Consult the upstream projects for their complete license texts and notices.
