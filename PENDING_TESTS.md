# Pending Tests

This is the verification queue, not a test history. It contains only checks that still need to be run. **When a check passes, remove it from this file entirely.** Do not retain completed items as checked boxes or move them into an archive here.

A code review or commit is not a build/device test. Record failures only while they remain unresolved, with enough detail to reproduce them.

## Phase 1 — Build-system reliability

- [ ] Build and run the ARMHF target.

## Phase 2 — State, persistence, and failure robustness

### Document-open and render-failure handling

- [ ] As a non-root user (or with `setpriv`), verify an unreadable PDF exits with code `3`.
- [ ] Open a password-protected PDF and verify exit code `5`.
- [ ] Use a PDF with a deliberately broken middle page: verify the placeholder appears, navigation can move past it, and reopening does not get stuck on that page.
- [ ] Test a dual-page spread containing one broken page and one valid page.
- [ ] Trigger a recoverable content/image error and verify the on-screen warning marker and corresponding log entry.
- [ ] Test an empty PDF and PDFs with malformed or non-positive page dimensions; verify safe rejection/fallback without a crash.
- [ ] If a suitable sample is available, exercise the render-failing PDF/page path and verify its stable exit/recovery behaviour.
- [ ] Recheck invalid-path diagnostics in `<datadir>/ermreader.log`, separately from invalid CLI-option diagnostics.

### Persistence

- [ ] Verify state saving after normal exit and forced termination during/after the debounce and atomic-write window.
- [ ] Verify `face_buttons_rotate` defaults to `0`, is saved as `1` after a launch with `-face-button-rotation`, and is restored on the next launch; verify `-face-button-rotation=false` overrides a saved `1`, then persists `0` on exit; verify bare `-face-button-rotation` and `-face-button-rotation=true` both enable it, while invalid boolean values are rejected. Confirm older settings files without the key retain the default `0`.
- [ ] Verify Select+X toggles the cover-page offset, resets spread positioning, persists the setting across launches, and leaves normal X zoom unchanged when Select is not held.

### SDL controller mappings

- [ ] Build with the target toolchain after the controller-mapping changes.
- [ ] Verify a known unmapped controller is recognised when a valid mapping is supplied through `SDL_GAMECONTROLLERCONFIG`.
- [ ] Repeat the mapping test using `SDL_GAMECONTROLLERCONFIG_FILE`.

## Phase 3 — Reading and navigation

### Controller input consistency

- [ ] Verify X/Y short-press zoom, hold-repeat timing, and release behaviour; pressing Select cancels pending zoom without a delayed repeat.
- [ ] While X/Y is held, open the TOC or Help; verify pending zoom is cancelled and does not resume when the overlay closes.
- [ ] Verify L1/R1 are previous/next at 0° and 90°, next/previous at 180° and 270°, independent of face-button rotation; verify RTL reverses each mapping.

- [ ] Verify D-pad scrolling/navigation and Select+D-pad chords follow reader orientation at all four rotations with face-button rotation both disabled and enabled.
- [ ] Verify ABXY and Select+ABXY bindings stay physical with face-button rotation disabled and rotate with it enabled.

### Exit binding

- [ ] Verify standalone B exits the reader from normal reading but closes TOC and Help; A selects a TOC entry and does not dismiss Help; Select+B still toggles night mode while reading; Start still opens/closes the TOC; and Guide remains an optional exit control.

### Table of contents

- [ ] With a PDF containing an outline, test D-pad selection, expand/collapse, and hold-repeat at 0°, 90°, 180°, and 270° with the default control rotation disabled; D-pad directions must still follow reader orientation.
- [ ] Repeat TOC navigation at all four rotations with `-face-button-rotation`; D-pad behaviour must be identical with the option enabled or disabled.
- [ ] Test TOC open/close, selection, expand/collapse, and other state transitions across rotations.

## Phase 4 — Rendering and performance

### Headless page export

- [ ] Build with the `-export` changes and verify `db_export_image` links against `fz_save_pixmap_as_png`.
- [ ] Export a normal PDF: page 1 by default, `-export-page=N`, and `-export-size=WxH`; verify the output is a valid PNG, preserves aspect ratio, and fits within the requested box (allowing the documented one-pixel ceil rounding).
- [ ] Run export with no display (no `DISPLAY`, no KMS access, over SSH); confirm SDL is not initialised and settings/state files are not modified.
- [ ] Verify a page beyond the end exits with code 1; missing, unreadable, and password-protected PDFs exit with codes 2/3/5; a PDF with a broken target page exits with code 9.
- [ ] Verify an unwritable or non-existent output directory exits with code 12 and leaves no `.part` file; a successful export also leaves no `.part` file.
- [ ] Verify a page with recoverable content errors still exports a partial PNG.
- [ ] Time one export on the A53 device with `-cache=8` for both a small and a large PDF.
- [ ] `-page-count` prints the page count of a normal PDF and exits 0; missing, unreadable and password PDFs exit 2/3/5 with nothing on stdout; with no display it does not initialise SDL or touch settings/state.

### Page-turn positioning and adaptive spreads

- [ ] Verify the page-turn entry rule for compatible spreads in horizontal and vertical layouts, forward/backward turns, LTR/RTL, and viewport edges. Select the page with the most top-right-centred position in LTR (with the reading-side equivalent in RTL), then enter at its top reading-side corner.
- [ ] For incompatible fixed pairs, verify each page is a separate stop and uses the single-page entry path.
- [ ] Confirm the partner page remains reachable by panning when a compatible spread initially extends outside the viewport.
- [ ] In single-page RTL, verify horizontal arrival side follows the direction of the key pressed.
- [ ] Complete the dual-page zoom-anchor matrix across compatible horizontal/vertical spreads, different pan positions, and viewport edges, including differing non-stacking dimensions.
- [ ] Test an odd-page document's unpaired final page in horizontal and vertical layouts, all fit modes, zoom/pan, LTR/RTL, and after page skipping.
- [ ] Verify fixed pairing slots in both modes: default 1–2, 3–4, etc.; cover-offset 2–3, 4–5, etc. Page 1 must remain a single page in cover-offset mode. Incompatible stacking-axis dimensions must split a pair without re-pairing across slots; later compatible pairs remain paired.
- [ ] Verify unpaired pages retain the normal dual-page slot scale, including fit modes, zoom anchoring, pan bounds, page indicator, and page-turn entry.
- [ ] Verify a one-page PDF in dual-page mode uses one unpaired virtual spread slot at the normal dual-page scale.
- [ ] Test paired/unpaired transitions with D-pad and shoulder controls in LTR and RTL.
- [ ] Verify the 2-logical-pixel stacking-axis compatibility tolerance and 8-logical-pixel D-pad edge tolerance in both spread orientations and single-page mode.

### UI feedback and rotation

- [ ] Verify the page-change indicator appears after D-pad turns, L1/R1, L2/R2 skips, and TOC selection; slow rendering must not consume its visible duration before presentation.
- [ ] Verify action-feedback messages are replaced correctly by rapid successive actions.
- [ ] Verify action-feedback messages expire while idle without leaving stale UI.
- [ ] Recheck page indicator, TOC, and help overlay placement/readability at all reader rotations after the current build.

### Build and performance

- [ ] Build after the Phase 4 cleanup and latest backend/overlay changes.
- [ ] Verify the per-page bounds cache on-device and compare spread/page-turn performance with the last known-good build.
- [ ] Profile alternating between both pages of a dual-page spread and verify the two-entry display-list LRU avoids rebuilding either page until the cache is displaced; compare page-turn latency and memory use on the Cortex-A53 device.
- [ ] Verify TOC/Help selection and hold-repeat, menu navigation, panel resizing, and page-indicator/action-message expiry update only the overlay; confirm the PDF content render count and content-texture uploads remain unchanged during overlay-only updates. Verify an empty overlay causes no overlay texture upload or composition copy.
- [ ] Profile page-turn latency with different MuPDF store sizes, especially in dual-page mode.



## CBZ / comic-book archives

- [ ] Build MuPDF with the CBZ handler enabled for native, AArch64, and ARMHF; verify the application opens a valid `.cbz` archive without an additional runtime library.
- [ ] Open CBZ archives containing JPEG, PNG, and mixed image entries; verify every page renders and archive order is natural and consistent.
- [ ] Verify page count, page navigation, export, saved reading position, rotation, night mode, and single-/dual-page presentation with CBZ documents.
- [ ] Test archives with directories, non-image entries, unsupported image formats, unusual filenames, and filenames containing spaces or non-ASCII characters.
- [ ] Test empty, corrupt, truncated, and malformed CBZ archives; verify clean document-open failure without a crash.
- [ ] Test a large CBZ archive on the Cortex-A53 device; record archive size, image count, first-open latency, page-turn latency, and peak memory if measurable.

## CBR / RAR comic-book archives

- [ ] Build static libarchive, MuPDF with `archive=yes`, and ermReader for native, AArch64, and ARMHF; verify the final executable has no `libarchive.so` runtime dependency.
- [ ] Open representative RAR4 and RAR5 `.cbr` files, including stored and compressed image entries; verify all pages render and archive ordering is natural and consistent.
- [ ] Verify CBR page count, navigation, export, saved reading position, rotation, night mode, and single-/dual-page presentation.
- [ ] Test non-image entries, directories, unusual filenames, spaces, non-ASCII names, missing entries, and unsupported compression methods.
- [ ] Test empty, corrupt, truncated, malformed, encrypted, and password-protected RAR archives; verify clean failure without a crash or hang.
- [ ] Test a large CBR archive on the Cortex-A53 device; record archive size, image count, first-open latency, page-turn latency, and peak memory if measurable.

## Unicode UI text rendering (cached batch surface; pending verification)

- [ ] Build natively and for AArch64/ARMHF; confirm the MuPDF HTML handler is enabled and the cached UI text renderer links without adding SDL_ttf.
- [ ] Open a TOC with many entries; confirm the first render is acceptable and repeated frames do not trigger visible slowdowns.
- [ ] Use a document with outline titles containing accented Latin, Greek, Cyrillic, CJK, Hebrew, and Arabic text; verify glyph coverage, shaping, combining marks, and bidirectional ordering in the TOC.
- [ ] Verify help, page indicators, action messages, page warnings, and render-error messages use the selected built-in or external reading font, with MuPDF fallback for missing glyphs.
- [ ] Repeat with an external font family, a directly selected font file, and custom user CSS; verify the UI and reflowable content use consistent font selection and fallback.
- [ ] Check clipping and readability for long/mixed-script titles, narrow TOC panels, all reader rotations, and both light and night presentation; confirm text remains inside its intended UI regions.
- [ ] Measure TOC/help redraw cost on the Cortex-A53 device with a large outline; verify text is batched per surface rather than opening a separate HTML document for each label.

## EPUB / reflowable documents

- [ ] Build the EPUB branch natively and on the target toolchains; confirm the HTML/EPUB handlers and Charis SIL font are present.
- [ ] On a large EPUB, save a position near the beginning, middle, and end; reopen at the same viewport and verify the restored location is accurate after the first viewport layout.
- [ ] Repeat saved-position restoration with dual-page mode enabled, including both horizontal and vertical spread layouts; verify the restored position is not displaced by the temporary A4 pagination.
- [ ] Open an EPUB with a table of contents, then rotate the reader and toggle dual-page mode and spread orientation; verify selecting TOC entries navigates to the current reflowed page numbers and the TOC remains open/closed as it was.
- [ ] Verify TOC rebuilding after re-layout does not crash when the EPUB has no outline or an empty outline.
- [ ] Time initial opening/layout of a large EPUB on the Cortex-A53 device; record document size, chapter/page count if known, viewport dimensions, and elapsed time. Compare the initial A4 pagination plus viewport layout cost.
- [ ] Verify page-count reports the documented initial 595x842-point EPUB pagination count and that the in-reader count may differ with viewport size, rotation, or dual-page mode.
- [ ] Check embedded EPUB fonts and a custom user CSS @font-face font on the target device.
