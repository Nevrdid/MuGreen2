# MuGreen2 Roadmap

This file describes work that is still ahead. Completed features and implementation history do not belong here; user-facing behaviour and build instructions belong in the [README](README.md). Outstanding verification is tracked separately in [PENDING_TESTS.md](PENDING_TESTS.md). Remove roadmap items when they are completed or no longer planned.

## Phase 1 — Build-system reliability

- Verify the ARMHF build and runtime on a suitable target.

## Phase 2 — State, persistence, and failure robustness

### Document-open and render-failure hardening

- Finish runtime verification of unreadable and password-protected PDFs, broken pages/spreads, recoverable content errors, malformed/empty documents, and render-failure recovery. See [PENDING_TESTS.md](PENDING_TESTS.md).
- Verify state durability when the process is forcibly terminated during the debounce/atomic-write window.
- Consider removing stale atomic-writer temporary files at startup if crash testing shows this is worthwhile.

### SDL controller mapping

- Verify custom SDL GameController mappings through both `SDL_GAMECONTROLLERCONFIG` and `SDL_GAMECONTROLLERCONFIG_FILE` on the target.
- Keep controller detection/mapping feedback work with the controller-interface tasks in Phase 3.

## Phase 3 — Reading and navigation

- Synchronise the selected TOC entry with the currently visible page, and open the TOC at the current section rather than always selecting the first entry.
- Add fit-mode cycling and a direct go-to-page or percentage workflow.
- Add zoom hold-repeat while preserving Select-modifier detection.
- Add on-screen feedback that distinguishes no attached controller from an attached joystick without an SDL GameController mapping.
- Keep controller press/release semantics, modifier chords, triggers/axes, and bindings consistent across reading, TOC, and help overlays.
- Review whether a keyboard fallback or analog-stick panning is worthwhile; both remain optional and unscheduled.

## Phase 4 — Rendering and performance

### Correctness and interaction

- Verify the current page-turn entry rule across compatible spreads, incompatible fixed pairs, LTR/RTL, both spread orientations, and viewport edges. See [PENDING_TESTS.md](PENDING_TESTS.md).
- Revisit page-turn entry points so navigation can continue from where the previous page/spread was exited rather than always using a fixed corner. Coordinate this with continuous scrolling, including bottom-entry behaviour.
- Complete the remaining zoom-anchor, unpaired-page, adaptive-pairing, and edge-tolerance verification.

### Rendering performance and resource lifecycle

- Separate PDF-content invalidation from overlay-only invalidation. Page-indicator and action-message updates should redraw the UI and present the cached content framebuffer rather than rerasterising PDF pages.
- Skip overlay texture uploads when the overlay contains no visible content.
- Prefer an accelerated SDL renderer when available, retain a reliable fallback, and compare accelerated/vsync and software/window-surface paths on target hardware.
- Implement strip/tile rendering so scrolling can reuse rasterised content instead of rerendering the full viewport.
- Avoid unnecessary framebuffer recreation and handle allocation failure without leaving a null framebuffer in later resize paths.
- Resolve TOC page destinations lazily to reduce the cost of opening large outlines.
- Consider a pre-rendered bitmap-font glyph atlas if overlay redraw profiling justifies it.
- Profile page-turn latency with different MuPDF store sizes; evaluate a larger default for dual-page reading.
- Expose anti-aliasing as an `-aa=` option and verify its effect.
- Make render-failure diagnostics actionable and bounded: log once per page, add timestamps and a log-size/rotation policy, and keep README claims aligned with actual behaviour.
- Make `-step` accept documented decimal values, or revise the documented syntax/default to match the parser.

### Performance verification

- Verify the per-page bounds cache on target hardware. Consider a small multi-page display-list cache only if profiling still shows avoidable rebuilds when alternating spread pages.
- Compare performance against the last known-good build using the same PDF, spread layout, zoom level, and device settings.

## Phase 5 — Reader features

- Add continuous vertical and horizontal scrolling in single-page and dual-page layouts. Coordinate page-turn entry behaviour with the continuous-scroll model.
- Add automatic page/content crop using MuPDF's bounding-box device; use a stable per-document crop strategy to avoid layout jumps between pages.
- Consider CBZ and image-document support; EPUB can remain optional because of its font/binary-size implications.
- Add a configurable cover-page offset for facing-page layouts.
- Consider persisting dual-page mode and spread orientation per document rather than only globally.
- Improve night mode so photographs are not simply colour-inverted; investigate luminance-preserving alternatives and optional brightness, contrast, or sepia controls.
- Add controller-driven text search using the existing backend search support, including hit highlighting.
- Add Unicode text rendering so non-ASCII TOC entries and labels display correctly.

## Phase 6 — Maintenance and code quality

- Revisit module boundaries after the controller-input/navigation interfaces stabilise.
- Consolidate controller help and derive help text from the actual bindings where practical.
- Remove avoidable duplication and clarify responsibilities within `sdl.c`; consider separating input, TOC, text, and rendering code.
- Keep licensing and third-party notices accurate as dependencies and features change.
