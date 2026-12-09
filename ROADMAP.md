# ermReader Roadmap

This file describes work that is still ahead. Completed features and implementation history do not belong here; user-facing behaviour and build instructions belong in the [README](README.md). Outstanding verification is tracked separately in [PENDING_TESTS.md](PENDING_TESTS.md). Keep useful implementation notes and design constraints here while a task remains unfinished. Remove roadmap items when they are completed or no longer planned.

## Phase 1 — Build-system reliability

- Verify the ARMHF build and runtime on a suitable target.

## Phase 2 — State, persistence, and failure robustness

### Document-open and render-failure hardening

- Finish runtime verification of unreadable and password-protected PDFs, broken pages/spreads, recoverable content errors, malformed/empty documents, and render-failure recovery. See [PENDING_TESTS.md](PENDING_TESTS.md).
- Preserve the distinction between document-open failures and page-render failures: classify missing, unreadable, invalid/unsupported, password-protected, and other backend/I/O errors; keep process exit codes stable and documented.
- A page render failure should leave navigation usable and show a placeholder/error indication for the affected page rather than taking down the reader.
- Verify state durability when the process is forcibly terminated during the debounce/atomic-write window.
- Keep periodic debounced saves non-durable to avoid blocking the main thread on slow SD cards: retain write-to-temporary-file plus rename, but do not `fsync` the file and directory on every periodic save. Perform the durability `fsync` on exit or document close instead. Preserve the atomic replacement behaviour while distinguishing it from guaranteed persistence after sudden power loss.
- Consider removing stale atomic-writer temporary files (for example, `*.tmp.XXXXXX` left between `mkstemp` and `rename`) at startup if crash testing shows this is worthwhile.
- Avoid adding legacy settings/state migration without a concrete compatibility requirement.

### SDL controller mapping

- Verify custom SDL GameController mappings through both `SDL_GAMECONTROLLERCONFIG` and `SDL_GAMECONTROLLERCONFIG_FILE` on the target.
- Keep controller detection/mapping feedback work with the controller-interface tasks in Phase 3.

## Phase 3 — Reading and navigation

### TOC and navigation workflows

- Synchronise the selected TOC entry with the currently visible page, and open the TOC at the current section rather than always selecting the first entry. Useful starting points: `BuildTOC` currently resets selection to the first entry, and `OpenTOCPanel` does not currently use `page_cur`. Account for nested entries and the active page's containing section.
- Add fit-mode cycling (width, height, page) and a direct go-to-page or percentage workflow. The current single fit action is limited; direct navigation would be more useful than repeatedly skipping by a fixed percentage in long documents.
- Add controller-driven fit-mode cycling (width, height, page) while preserving the current zoom-reset behaviour.
- Add zoom hold-repeat while preserving Select-modifier detection. X/Y zoom actions currently occur on release; implement a repeat delay/rate while held without mistaking a Select+button chord for a zoom press.
- Add on-screen feedback that distinguishes no attached controller from an attached joystick without an SDL GameController mapping. Current controller diagnostics are emitted to stderr from `ErmReader_SDL_Main`; controller detection is local there, so the renderer cannot currently show a status message. Also, `SDL_IsGameController` can be false for a physically attached plain joystick.
- Keep controller press/release semantics, modifier chords, triggers/axes, and bindings consistent across reading, TOC, and help overlays. Avoid changing a binding in one context without considering the others.
- Review whether a keyboard fallback or analog-stick panning is worthwhile; both remain optional and unscheduled.

## Phase 4 — Rendering and performance

### Correctness and interaction

- Verify the current page-turn entry rule across compatible spreads, incompatible fixed pairs, LTR/RTL, both spread orientations, and viewport edges. See [PENDING_TESTS.md](PENDING_TESTS.md).
- For a compatible destination spread, choose the page whose rendered centre is furthest toward the top; when vertical centres tie, choose the page furthest toward the reading side (right in LTR, left in RTL). Enter at that page's reading-side top corner. Keep this rule consistent with the spread's actual rendered geometry rather than assuming equal-sized pages.
- Adaptive spread pairing is based on the original consecutive page slots (1–2, 3–4, etc.); do not shift pages across slots to find a better match. For horizontal spreads compare rendered heights; for vertical spreads compare rendered widths. A small tolerance (currently intended to be at most 2 logical pixels at unzoomed fit scale) avoids rejecting pairs due to rounding. Zoom must not change which pages are paired.
- If a fixed pair is incompatible on its stacking axis, treat both pages as separate navigation stops and fit each as one slot of the virtual spread so its apparent scale remains consistent with dual-page reading. Compatible pairs may differ on the non-stacking axis; the full spread remains scrollable, even if the partner initially extends beyond the viewport.
- Keep the same pairing decision authoritative for spread navigation, page indicators, zoom anchoring, rendering, error recovery, and page-turn positioning. Keep D-pad edge tolerance (currently intended around 8 logical pixels) separate from the page-pair compatibility tolerance.
- Revisit page-turn entry points so navigation can continue from where the previous page/spread was exited rather than always using a fixed corner. Coordinate this with continuous scrolling, including bottom-entry behaviour.
- In single-page RTL, horizontal arrival should follow the direction of the key pressed, not simply the reading-order side.

### Rendering invalidation and overlay work

- Separate PDF-content invalidation from overlay-only invalidation. Page-indicator and action-message updates should redraw the UI and present the cached content framebuffer rather than rerasterising PDF pages.
- Make the invalidation split testable: TOC and help hold-repeat ticks, page-indicator appearance and expiry, and action-message expiry must not trigger a PDF content render. Instrument or count content renders during these interactions when validating the change.
- When the overlay is empty, skip the entire overlay path: do not clear its surface/texture, upload it, or issue the second `RenderCopyEx`. An upload-only skip still leaves avoidable per-frame work.
- Avoid redundant full-frame memory passes. The background `SDL_FillRect` is overwritten by the white clear in `db_render` wherever a page covers the viewport; fill only uncovered margins/background regions. Do not clear the overlay every frame when it has no visible content.
- Night mode currently adds a full-frame invert pass. Profile its cost and investigate integrating the effect into an existing render/composition pass or otherwise avoiding an additional full-frame memory traversal, without changing its visual result.
- Prefer an accelerated SDL renderer when available, retain a reliable fallback, and compare accelerated/vsync and software/window-surface paths on target hardware. Log the selected renderer and make fallback behaviour explicit; software rendering may be substantially slower on constrained devices.
- Avoid unnecessary framebuffer recreation. Compare the parity of reader rotation and display rotation when deciding whether dimensions actually change; a 0°→180° change does not require a differently sized framebuffer. Handle allocation failure without leaving a null framebuffer that later resize/render paths dereference; return the appropriate resize failure or retain the previous valid framebuffer.
- Resolve TOC page destinations lazily to reduce the cost of opening large outlines. `db_outline_load` currently resolves every item's page destination up front; retain the destination URI and resolve it when the user selects the entry.
- Consider a pre-rendered bitmap-font glyph atlas if overlay redraw profiling justifies it. This is lower priority while overlays are only redrawn on change, but a full TOC redraw can still issue many individual `SDL_FillRect` operations.

- Profile page-turn latency with different MuPDF store sizes; evaluate a larger default for dual-page reading.

### Geometry and cache strategy

- The per-page bounds cache is implemented: `db_page_size()` and `db_device_size()` go through `ensure_bounds()` only and no longer build or evict a display-list entry merely to answer geometry queries. Keep bounds caching distinct from display-list caching. Remaining work is target-device verification; see [PENDING_TESTS.md](PENDING_TESTS.md).
- Prioritise a bounded multi-page display-list LRU cache. The current effectively one-page display-list cache can repeatedly rebuild a page when alternating between the two pages of a spread; the bounds cache removes geometry queries as a source of churn, making display-list reuse the next likely performance improvement. Size the LRU with handheld memory limits in mind and validate it with profiling on real spread workloads.
- Compare performance against the last known-good build using the same PDF, spread layout, zoom level, and device settings.
- Expose anti-aliasing as an `-aa=` option and verify its effect.
- Make render-failure diagnostics actionable and bounded: log once per page, add timestamps and a log-size/rotation policy, and keep README claims aligned with actual behaviour.
- Make `-step` accept documented decimal values, or revise the documented syntax/default to match the parser.

## Phase 5 — Reader features

### Scrolling and page geometry

- Add continuous vertical and horizontal scrolling in single-page and dual-page layouts. Coordinate page-turn entry behaviour with the continuous-scroll model so moving between pages/spreads preserves a sensible reading position.
- Treat the Phase 4 geometry/cache and rendering work as prerequisites for smooth continuous scrolling on slower devices: cached page bounds, reusable display lists, strip/tile rendering, and a content framebuffer that survives overlay-only updates. Without these, scrolling risks repeatedly loading pages and rerasterising the entire viewport on Cortex-A53-class hardware.
- Implement strip/tile rendering so scrolling can reuse rasterised content instead of rerendering the full viewport. A strip or tile larger than the viewport (for example, around 1.5 screen-heights for vertical movement) can be blitted as the viewport advances, with new regions rendered as needed.
- Add automatic page/content crop using MuPDF's `fz_new_bbox_device` during backend page setup. Feed the cropped bounds into the same geometry used by fitting, scrolling, and spread calculations.
- Use a stable crop strategy per document (for example, a union of bounds sampled across pages) rather than independently changing the crop on every page; per-page crop changes can make the layout jump while navigating.

### Formats and document preferences

- Consider persisting dual-page mode and spread orientation per document rather than only globally.

### Reading tools and presentation

- Improve night mode so photographs are not simply colour-inverted; investigate luminance-preserving alternatives and optional brightness, contrast, or sepia controls. Check the available MuPDF 1.24 APIs before committing to a backend-specific implementation.
- Add controller-driven text search using the existing backend search support (`db_search`), including a usable text-entry workflow and hit highlighting.
- Prioritise Unicode text rendering before the other Phase 5 reading-tool work so non-ASCII TOC entries and labels display correctly. The current bitmap font is ASCII-oriented and substitutes unsupported characters; accented text is therefore degraded. Options include inexpensive transliteration in the UTF-8 drawing path, embedding a compact `stb_truetype` font, or using SDL_ttf, with binary-size implications considered for handheld targets.
- Add a user-adjustable EPUB font size. The current MuPDF reflow layout uses a fixed 12 pt em; expose a controller-friendly size adjustment and persist the preference. Re-layout should preserve reading progress using the saved proportional position.

## Phase 6 — Maintenance and code quality

- Revisit module boundaries after the controller-input/navigation interfaces stabilise.
- Consolidate controller help and derive help text from the actual bindings where practical, so displayed controls cannot drift from runtime mappings.
- Remove avoidable duplication and clarify responsibilities within `sdl.c`; consider separating input, TOC, text, and rendering code once interfaces are stable.
- Keep licensing and third-party notices accurate as dependencies and features change.

## Global review follow-ups

### Fonts and EPUB/reflowable documents

- Verify that a selected external font family actually loads in a real EPUB through the generated `@font-face` rules using `file://` URLs. If MuPDF's HTML resource resolver does not support those absolute file URLs, integrate the catalogue through `fz_install_load_system_font_funcs` instead. Confirm CJK and Arabic glyph coverage on target builds.
- Avoid laying out reflowable documents twice at open: `db_open` currently performs an A4 layout for page counting, then the viewport layout immediately replaces it. Pass the target dimensions into open or defer the initial layout until the viewport is known.
- Avoid rebuilding and fully resolving the TOC on every EPUB relayout. Preserve the selected and expanded entries across rotation, resize, and spread changes; resolve outline destinations lazily when selected.
- Improve reflowable-position restoration beyond proportional page-count mapping: persist a chapter/section identity and the fractional position within that chapter where the format exposes a stable location.
- Verify that MuPDF 1.24.11, with the current build flags, registers a plain-text handler and can open representative UTF-8 `.txt` files.

### Build, release, and dependency tracking

- Verify and correct the checksum format strings in `build-mupdf.sh`: the current `printf` format may emit a literal backslash-n, breaking `sha256sum -c` on a fresh extraction.
- Add generated Makefile header dependencies with `-MMD -MP`, include the generated dependency files, and remove them in `clean`.
- Disable `FZ_ENABLE_SVG` in the MuPDF build unless SVG becomes an intentionally supported input format.
- Expand `THIRD_PARTY.md` to cover the actual `mupdf-third` bundled components (including FreeType, HarfBuzz, libjpeg, zlib, OpenJPEG, and JBIG2) and the URW Base-35 fonts. Confirm the exact notice/credit obligations for binary distributions.
- For each release, identify the exact MuPDF source commit and all local patches used to build the distributed binaries; verify that the corresponding source is made available under the applicable AGPL terms.

### Documentation and behaviour verification

- Clean up remaining rename artefacts in the README: the “installed Mudocument files” wording, the obsolete single-PDF-per-invocation statement, and the unrelated font/compiler topics combined in the Build section.
- Update the remaining generic “PDF reader” window title and the launcher usage placeholder from `<PDF file>` to document-neutral wording.
- Remove or correct the stale backend source comment that still says the code has not been compiled on the target.
- Verify whether L1/R1 page-turn direction is intentionally rotated at 90°/180° independently of `controls_rotate`. Document the intended distinction, or make shoulder behaviour follow the same setting as D-pad and face-button mappings.
- Add a native-build `tests/smoke.sh` with generated PDF, CBZ, EPUB, TXT, corrupt-document, and password-protected-PDF fixtures. Exercise `-page-count`, `-export`, output validation, and documented exit codes in CI and release checks.

### Backend and UI hardening

- Bound outline traversal depth in `walk()` so malformed or unusually deep outlines cannot exhaust the C stack.
- Validate both hexadecimal digits with `isxdigit` before decoding percent escapes in `uri_to_path`.
- Escape quotes and backslashes in external font-family names before interpolating them into generated CSS.
- Follow symlinked font files safely during catalogue scanning, or report that they are deliberately unsupported instead of silently ignoring them.
- Make `CollectVisible` preserve the original allocation when `realloc` fails and propagate allocation failure rather than losing the array.
- Reuse the loaded `fz_page` between bounds lookup and display-list construction so a page is not loaded twice, particularly for CBZ/CBR archives.
