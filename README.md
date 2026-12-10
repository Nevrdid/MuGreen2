# ermReader

A lightweight, controller-driven document reader based on the Green reader, using **MuPDF** for PDF, EPUB, TXT, CBZ, and CBR rendering and **SDL2** for display and game-controller input through SDL's GameController API.

This is a single-document reader for Linux devices. The build supports AArch64, 32-bit ARM hard-float, and native host targets.

## Features

- Opens one document per invocation (PDF, EPUB, TXT, CBZ, or CBR).
- MuPDF-backed PDF, EPUB, TXT, CBZ, and CBR rendering.
- SDL2 display and controller input.
- Document table of contents (when present in the document).
- Controller-oriented navigation, zoom, rotation, dual-page view, and night mode.
- Remembers reader state between launches.
- Optional right-to-left page navigation for manga and other right-to-left documents.

### Controller layout

![Bindings](ermReader_Bindings.png)

| Input | Action |
| --- | --- |
| D-pad | Scroll / navigate the table of contents |
| A | Fit page to width / select TOC entry |
| Select + Left | Rotate clockwise |
| Select + Right | Rotate anti-clockwise |
| X / Y | Zoom in / zoom out |
| L1 / R1 | Previous / next page | (TOC: narrow / widen; Help: widen / narrow, 10% steps, bounded to 20–100%)
| L2 / R2 | Jump -10 / +10 pages (optional) |
| Start | Open the centered main menu (Options / Help / Exit) |
| Select | Open / close the table of contents; hold as a modifier |
| B | Exit reader; close the main menu / panel (Options returns to menu) |
| Guide | Exit (optional) |
| Select + B | Toggle night mode |
| Select + X | Toggle cover-page offset (page 1 alone, then 2–3, 4–5, etc.) |
| Select + L1 | Toggle dual-page mode |
| Select + R1 | Toggle right-to-left manga reading |

Holding a D-pad direction repeats navigation after a 300 ms initial delay, then every 100 ms. Normal reading scrolls by 90% of the viewport by default, leaving a 10% overlap; use `-step=<fraction>` to override this. After reader-rotation mapping, Up turns to the previous document page and Down to the next at a page/spread edge, regardless of reading direction; Left/Right page progression follows LTR/RTL reading direction. Panning direction is unchanged. After the visible page or spread changes, a small page-number overlay appears for about 1.2 seconds. The TOC panel, page indicator and help panel follow the document's reader rotation.

Some controls are optional and depend on the controller exposing the corresponding SDL input.

The selected layout determines which physical button position receives each action:

| Physical position | Nintendo layout | Xbox layout (default) |
| --- | --- | --- |
| East | A — fit page / select TOC; Select+A has no extra action | B — Select+B toggles night mode |
| South | B — Select+B toggles night mode | A — fit page / select TOC; Select+A has no extra action |
| North | X — zoom in | Y — zoom out |
| West | Y — zoom out | X — zoom in |


### Custom SDL2 controller mappings

ermReader uses SDL2's GameController API. If SDL2 does not recognise a controller, or its default button/axis layout is unsuitable, you can provide additional SDL GameController database mappings through either of these environment variables:

- `SDL_GAMECONTROLLERCONFIG`: one or more mapping entries, separated by newlines.
- `SDL_GAMECONTROLLERCONFIG_FILE`: path to a text file containing mapping entries, one per line.

Set the variable in the environment **before launching ermReader**, because SDL reads these hints during `SDL_Init(SDL_INIT_GAMECONTROLLER)`.

For example, to load a mapping database from a file:

```sh
SDL_GAMECONTROLLERCONFIG_FILE=/path/to/gamecontrollerdb.txt ./ermReader /path/to/document.pdf
```

A mapping entry follows SDL's GameController database format: controller GUID, controller name, then comma-separated logical button/axis bindings (for example, `a:b0` or `leftx:a0`). Use a mapping generated for the exact controller and connection mode; GUIDs and physical input indices can differ between USB and Bluetooth modes. The SDL mapping database and SDL's `controllermap` utility are useful references when creating entries.

These variables supply mappings to SDL; they do not change ermReader's own button assignments. The reader still requires a device recognised by SDL as a GameController. Controller-presence and missing-mapping on-screen feedback are tracked separately in Phase 3.

## Differences from the original Green

ermReader is a focused adaptation of Florian Tobias Schandinat's [Green](https://github.com/schandinat/green), not a from-scratch replacement. It keeps the Green reader's SDL-based application structure while changing the PDF engine and tailoring the reading workflow.

| Area | Original Green | ermReader |
| --- | --- | --- |
| PDF engine | libpoppler | MuPDF, through the shared `document_backend` wrapper |
| Documents | Multiple documents could be opened and switched between in one process | One document is opened per invocation |
| Input | SDL frontends with keyboard-oriented navigation | SDL2 GameController input with controller hot-plug support |
| Navigation | Page scrolling, page stepping, direct page entry and text search | Page scrolling and shoulder-button page stepping, plus navigation through the PDF's document outline / table of contents |
| Display | Single-page viewing, fit modes and zoom | Fit and zoom, rotation, optional dual-page view and night mode |
| Reading state | Configuration and display schemes | Per-document reading position and view state are saved, alongside global night-mode and reading-direction preferences |

### What this means in practice

- MuPDF replaces libpoppler as the PDF parsing and rendering engine.
- The reader is deliberately single-document: launch `ermReader` again for another document rather than switching between several open documents. PDF, EPUB, TXT, CBZ, and CBR documents are supported. EPUB and TXT files use MuPDF's reflowable HTML layout; CBZ and CBR archives expose their images as ordinary fixed-layout pages. CBR uses MuPDF's comic-book handler with libarchive as its RAR archive reader. All five formats use the reader's existing page navigation, rotation, night mode, and dual-page presentation.
- Input is handled through SDL2's GameController API. ermReader currently uses a controller-first interface; keyboard navigation is not implemented.
- The document outline is exposed as an on-screen, navigable table of contents when the document provides one.
- The view can be rotated, shown in dual-page mode, and switched to night mode. In dual-page mode, both pages form one continuous spread for scrolling and zooming; zoom is anchored at the current viewport centre. Horizontal stacking is the default and remains horizontal from the user's viewing orientation at all reader rotations; hold Select and press D-pad Up to toggle vertical stacking. Select+B remains the night-mode shortcut. Per-document position and view settings are restored on a later launch.
- Green's multi-document switching, interactive text-search workflow, direct page-entry workflow and legacy configuration/scheme system are not implemented in ermReader. Window size, fullscreen mode and MuPDF cache size can be set with command-line options.

The original Green-derived files retain Florian Tobias Schandinat's copyright and GPL-3.0 notices. MuPDF is integrated as the rendering backend; see the licensing notes below and the `LICENSE` file for the terms applying to the combined application.

## Build

The build scripts support `ARCH=aarch64`, `ARCH=armhf`, and `ARCH=native`. The bundled MuPDF build enables CBZ, CBR, HTML (including its TXT handler), and EPUB support. Plain-text files are converted by MuPDF into reflowable HTML and use the same pagination and font layout as EPUB. CBZ uses MuPDF's built-in comic-book handler; CBR uses the same handler with libarchive. Libarchive is built as a static library for the selected target and linked into ermReader, so CBR support adds no separate runtime library dependency. MuPDF's HTML layout defaults are Charis SIL for `serif`, Helvetica for `sans-serif`, and Courier for `monospace`. Charis SIL is the bundled SIL International typeface; Helvetica and Courier are Base-14 compatibility names backed by the corresponding URW Nimbus Sans and Nimbus Mono PS faces. EPUB-embedded fonts remain available when no reading-font override is selected. Use `-font=<name>` to select a built-in alias (`serif`, `sans-serif`, `monospace`), its family name (`Charis SIL`, `Helvetica`, `Courier`), a discovered external family name, or a TTF/OTF file path. External families are discovered from font metadata in the font library. The selected family is applied to EPUB and TXT text while MuPDF retains its glyph fallback handling.

List all available built-in and discovered fonts with `ermReader -list-fonts`. For example:

```sh
./ermReader -font=serif /path/to/book.epub
./ermReader -font=sans-serif /path/to/book.txt
./ermReader -font="Atkinson Hyperlegible" /path/to/book.epub
./ermReader -font=/mnt/SDCARD/Fonts/AtkinsonHyperlegible-Regular.ttf /path/to/book.epub
```

`ERMREADER_USER_CSS` remains available for additional HTML/EPUB styling and custom `@font-face` rules. It is loaded when the MuPDF context is initialized and refreshed when the selected reading font changes; the combined stylesheet is applied to the active reflowable document during layout.

Install the matching compiler and, for cross-builds, a target sysroot containing the platform development files required by SDL2. AArch64/ARMHF builds require libdrm, libgbm, EGL and GLES2 headers and libraries for KMSDRM/OpenGL ES 2. If `SYSROOT` is not supplied, the build scripts ask the selected compiler for its sysroot with `-print-sysroot`; a compiler with no separate sysroot is supported.

1. Build SDL2 for the target architecture:

   ```sh
   ARCH=aarch64 ./build-sdl2.sh
   ```

   SDL2 is built as a shared library and installed under `sdl2/aarch64/`, `sdl2/armhf/`, or `sdl2/native/`, keeping each architecture separate. The Makefile uses `sdl2-config --libs` and dynamically links against `libSDL2-2.0.so.0`. The target must provide a compatible SDL2 runtime library. For a native build, use `ARCH=native ./build-sdl2.sh`; this explicitly ignores an inherited `CROSS_COMPILE`. The script builds from the SDL2 2.30.8 release by default; set `SDL2_VER` to select another release. The default release has a pinned SHA-256; other versions require an explicit `SDL2_SHA256`. Cross-builds fail if KMSDRM, EGL or GLES2 support is not detected.

2. Build static libarchive for CBR/RAR support:

   ```sh
   ARCH=aarch64 ./build-libarchive.sh
   ```

   The script builds libarchive 3.8.11 with the selected target compiler and installs `libarchive.a` and its headers under `libarchive/aarch64/`, `libarchive/armhf/`, or `libarchive/native/`. The build disables unrelated archive utilities and optional compression/crypto dependencies; RAR decoding is provided by libarchive itself. The resulting library is linked statically, so it does not need to be deployed separately. CMake 3.17 or newer is required. Set `LIBARCHIVE_PREFIX` to override the install location. The MuPDF build also uses `pkg-config` to discover the target libarchive installation; install the `pkg-config` package and ensure `PKG_CONFIG_PATH` includes the target's `lib/pkgconfig` directory (for example, `libarchive/aarch64/lib/pkgconfig` for an AArch64 build).

3. Build the trimmed static MuPDF libraries:

   ```sh
   ARCH=aarch64 ./build-mupdf.sh
   ```

   For 32-bit hard-float ARM, use `ARCH=armhf` with a suitable hard-float compiler prefix, such as `arm-linux-gnueabihf-`. The script selects an ARMHF compiler prefix by default for this target. For a native build, run `ARCH=native ./build-mupdf.sh`; it uses the host compiler without a sysroot. Build libarchive first for the same architecture: `build-mupdf.sh` enables MuPDF's `archive=yes` integration and explicitly supplies the matching target headers and static library. The MuPDF 1.28.7 integration is patched to register only ZIP, RAR, and RAR5 archive formats instead of every format supported by libarchive; its generic decompression-filter support is retained. MuPDF 1.28.7 is required for per-document EPUB stylesheet changes, which let live font-family changes invalidate EPUB chapter caches without reopening the document. The build script pins this version.

   By default, the installed headers and libraries are kept separately in `mupdf/aarch64/`, `mupdf/armhf/`, and `mupdf/native/`. Building one architecture therefore won't overwrite another architecture's installed MuPDF files. Set `MUPDF_PREFIX` to override the MuPDF install location. `PREFIX` is reserved for the application install target in the Makefile.

4. Build ermReader against the matching MuPDF, libarchive, and SDL2 development files:

   ```sh
   make ARCH=aarch64 MUPDF=mupdf/aarch64 LIBARCHIVE=libarchive/aarch64 SDL2_CONFIG="$PWD/sdl2/aarch64/bin/sdl2-config"
   ```

   For native builds, use `make ARCH=native MUPDF=mupdf/native LIBARCHIVE=libarchive/native SDL2_CONFIG="$PWD/sdl2/native/bin/sdl2-config"`. The Makefile forces the host compiler for `ARCH=native`. Keep `ARCH`, `CROSS_COMPILE`, and `SYSROOT` consistent between cross-builds. The compiler's reported sysroot is used automatically unless `SYSROOT` is explicitly set. The Makefile selects `mupdf/$(ARCH)` automatically; you can override this with `MUPDF=/path/to/mupdf`.

**Runtime compatibility matters:** SDL2 2.x uses the `libSDL2-2.0.so.0` SONAME, but that alone does not guarantee that an application built against a newer SDL2 can run with an older one; newer SDL APIs may be missing from the older runtime. For each handheld target, build ermReader against the SDL2 headers and library version that the target actually provides (from its sysroot / SDK), and point `SDL2_CONFIG` at that matching `sdl2-config`. Alternatively, if you use the SDL2 built by `build-sdl2.sh`, deploy that exact shared SDL2 runtime alongside the application or install it on the device. Do not assume the device's preinstalled SDL2 is interchangeable without checking its version. The SDL2 build script defaults to 2.30.8; set `SDL2_VER` to match the target's SDL2 release when building a replacement.

5. Install the executable (optional):

   ```sh
   make install PREFIX=/usr/local
   ```

   Set `DESTDIR` to stage installation into a package root. To keep debug symbols, use `make NOSTRIP=1`; the default build strips the executable.

6. Run it with one document:

   ```sh
   ./ermReader /path/to/book.cbr
   ```

The build embeds `git describe --tags --always --dirty` in the executable. When building from a source archive without Git metadata, the version is reported as `unknown`; override it with `make VERSION=...`.

## Command-line options

Exactly one document path is required. PDF, EPUB, TXT, CBZ, and CBR files are supported. Options may be placed before or after the path:

| Option | Description |
| --- | --- |
| `-fit=none\|width\|height\|page` | Initial fit mode (default: `width`) |
| `-step=<fraction>` | Scroll step as a fraction of the viewport (default: `0.9`, leaving 10% overlap) |
| `-zoomstep=<fraction>` | Zoom increment above 1 (default: `1/5`, i.e. 20%) |
| `-face-button-rotation[=true\|false]` | Rotate face-button actions with the reader (default: `false`; bare `-face-button-rotation` means `true`). D-pad and L1/R1 always follow reader orientation |
| `-fullscreen` | Start fullscreen |
| `-no-fullscreen` | Start windowed |
| `-cache=<MB>` | MuPDF store size in MiB (1–1024; default: `32`) |
| `-font=<name\|file>` | Reading font: built-in alias (`serif`, `sans-serif`, `monospace`), built-in family name (`Charis SIL`, `Helvetica`, `Courier`), discovered external family name, or TTF/OTF file path; applies to EPUB and TXT |
| `-font-dir=<directory>` | Recursively scan this directory for external TTF/OTF fonts (overrides `ERMREADER_FONT_DIR`) |
| `-list-fonts` | List built-in fonts and discovered external families; does not require a document |
| `-export=<file.png>` | Render one page to a PNG and exit. Needs no display; reading state and settings are untouched |
| `-export-page=<N>` | Page to export, 1-based (default: `1`; requires `-export`) |
| `-export-size=<W>x<H>` | Fit the page inside this box (default: `320x320`; 16–4096 per side; requires `-export`) |
| `-page-count` | Print the number of pages and exit. Needs no display |
| `-help` / `-h` | Show command-line help |
| `-version` / `-v` | Show version and license |

For EPUB, `-page-count` reports the count from MuPDF's initial 595×842-point layout. The in-reader count can differ because reflowable pagination depends on the viewport, reader rotation, and dual-page layout.

For example: `ermReader -fullscreen -fit=page -cache=64 manual.pdf`.

### Exit codes

ermReader uses stable non-zero exit codes so launchers can distinguish common failures:

| Code | Meaning |
| ---: | --- |
| 0 | Success / normal exit |
| 1 | Invalid command-line options or document argument count |
| 2 | Document file not found |
| 3 | Document file is not readable |
| 4 | Not a regular file, or the file is not a supported/valid document |
| 5 | Document requires a password |
| 6 | Other document-opening failure (I/O, memory, or MuPDF initialisation) |
| 7 | SDL initialisation failure |
| 8 | SDL window, renderer, or initial framebuffer setup failure |
| 9 | Initial PDF page rendering failure |
| 10 | SDL event-wait failure |
| 11 | Framebuffer resize failure |
| 12 | Export image could not be written |

Document-opening failures print a diagnostic to standard error and append a message to `<datadir>/ermreader.log` when the application data directory is writable. A page that fails after the reader has displayed a valid frame is replaced with an on-screen error placeholder; navigation remains available. Render failures and recoverable content warnings are also appended to the same log file. If the first frame cannot be rendered, the reader exits with code 9 and advances the saved position past the failed page where possible.

## Startup orientation

Use `-rotation=0|90|180|270` to set the initial reader rotation. The resulting
rotation is saved in that document's reading state when the reader exits.
Use `-display-rotation=0|90|180|270` to rotate the complete presented frame for
the physical display mounting; this is independent of PDF rotation and controller
navigation. Use `-rtl` or `-ltr` to set the initial reading direction; that
choice is saved in the global settings when the reader exits. These options
override the corresponding restored values for the current launch and their
effective values are persisted on exit.

A sample shell launcher is provided at `examples/launch-ermreader.sh`.

All dependency build scripts verify pinned SHA-256 checksums before extracting their default source releases: MuPDF 1.28.7, SDL2 2.30.8, and libarchive 3.8.11. The MuPDF build script currently requires 1.28.7 because the reader uses its per-document styling API. Network access is required for the first download. Checksum verification is performed when the archive is extracted; if the corresponding source directory already exists, the script reuses it without re-verifying the extracted tree. Remove that directory to force a fresh, verified extraction.

## Saved settings and document state

Global preferences (night mode, right-to-left reading, dual-page mode, spread orientation, cover-page offset, controller face-button layout, optional face-button rotation, and TOC/Help panel widths) are stored in `<datadir>/settings`. The in-reader Options panel (Start → Options) exposes these reader settings alongside page rotation and fit mode; use Up/Down to select a setting, Left/Right or A to change it, and B/Start to return to the main menu. Spread orientation and cover-page offset are available only while dual-page mode is enabled. TOC and Help panel widths default to 60% and change in 10-percentage-point steps, bounded to 20–100%. In the TOC, L1 narrows and R1 widens the panel; in Help, L1 widens and R1 narrows it. Each panel width is saved immediately and independently. Face-button rotation defaults to off. `-face-button-rotation` (or `-face-button-rotation=true`) enables it; `-face-button-rotation=false` disables it. A bare `-face-button-rotation` means `true`. This setting affects ABXY bindings only: D-pad directions always follow reader orientation, and L1/R1 reverse at 180° and 270° (also reversed for RTL). A supplied value overrides the saved preference for that launch, and the effective value is saved on exit. Per-document reading state is stored in `<datadir>/documents/`.

Set `ERMREADER_FONT_DIR` to choose an external font library without a command-line option. `-font-dir=<directory>` takes precedence over that environment variable.

The external font directory is selected in this order: `-font-dir=<directory>`, `ERMREADER_FONT_DIR`, then `<data directory>/fonts/`. The default directory is created automatically. ermReader scans it recursively for readable `.ttf` and `.otf` files and groups them by the family name stored in font metadata. Use the family name printed by `-list-fonts`; folder and file names are not used as family identifiers.

The data directory is selected in this order:

1. `ERMREADER_DATA_DIR`, when set (relative paths are resolved against the current working directory).
2. `$XDG_DATA_HOME/ermreader`, when `XDG_DATA_HOME` is an absolute path.
3. `$HOME/.local/share/ermreader`, when `HOME` is an absolute path.
4. `.ermreader-data/` beside the running executable, as a last resort.

The selected directory is created with user-only permissions where possible. If no writable location is available, ermReader prints one warning to stderr and continues without saving settings or document state. For launchers and read-only system installations, set `ERMREADER_DATA_DIR` to a writable per-user or per-device directory.

Document paths are canonicalised with `realpath()` before being converted to file URIs, so equivalent paths (including paths containing `.` or `..`) share the same state. If canonicalisation fails, an absolute-path fallback is used. URI-reserved characters, percent signs, spaces, and non-ASCII bytes are percent-encoded. Each document state file stores its URI to guard against hash collisions. Document identity is based on the canonical filesystem path: renaming or moving a PDF, or accessing the same file through a different mount point, starts with fresh state.

State files are strictly parsed and invalid values are ignored; restored zoom is bounded to a fine-scale range of 0.05–20.0, and negative scroll offsets are reset before the display bounds are applied. State writes use a private temporary file, fsync, and atomic rename. While reading, changes are saved after a 750 ms idle period, as well as when the document closes or the application exits. Global settings use the same atomic-write procedure.

## Licensing

ermReader is distributed under the **GNU Affero General Public License, version 3 only (AGPL-3.0-only)**. See [LICENSE](LICENSE). The Green-derived portions retain their original GPL-3.0 notices and copyright attribution; ermReader modifications are identified in the relevant source headers.

The project is derived from Green, which originally carried its own GPL-3.0 notices. Those original copyright and license notices are retained in the source files. MuPDF is also available under the AGPL; see [MuPDF](https://mupdf.com/) and the upstream [Artifex MuPDF repository](https://github.com/ArtifexSoftware/mupdf).

See [THIRD_PARTY.md](THIRD_PARTY.md) for third-party component and licensing details.

## Acknowledgements

See [THANKS.md](THANKS.md) for the upstream projects and contributors.
