# Pending Tests

This file is the practical verification queue for MuGreen2. Keep it in sync with [ROADMAP.md](ROADMAP.md): the roadmap records scope and implementation history; this file records only checks that still need to be run or re-run.

## How to use this list

- Check an item only after the relevant build/runtime/device test has actually passed.
- A commit or code review is not a test result.
- If a test fails, leave it unchecked and add a short **Observed failure** note with the document, configuration, and steps needed to reproduce it.
- Remove completed items progressively, but preserve important failures/regressions in the relevant roadmap section until fixed.
- Tests marked **retest** cover behaviour that passed earlier but may have been affected by later renderer/input refactors.
- Unless stated otherwise, these are local build/device checks; no such checks are implied by this file's creation.

## Phase 1 — Build-system reliability

- [ ] Build and run the ARMHF target. Native x86_64 and AArch64 builds were reported verified; ARMHF is the remaining architecture check.

## Phase 2 — State, persistence, and failure robustness

### Batch B — document-open and render-failure handling

- [ ] Run as a non-root user (or use `setpriv`) and verify an unreadable PDF exits with code `3`.
- [ ] Open a password-protected PDF and verify exit code `5`.
- [ ] Use a PDF with a deliberately broken middle page: verify the placeholder is shown, navigation can move past it, and reopening the document does not get stuck on that page.
- [ ] Test a dual-page spread containing one broken page and one valid page.
- [ ] Trigger a recoverable content/image error and verify both the on-screen warning marker and corresponding log entry.
- [ ] Test an empty PDF and PDFs with malformed or non-positive page dimensions; verify safe rejection/fallback without a crash.
- [ ] If a suitable sample is available, exercise the render-failing PDF/page path and verify its stable exit/recovery behaviour.
- [ ] Recheck invalid-path diagnostics in `<datadir>/mugreen2.log` separately from invalid CLI-option diagnostics.

### Batch C — SDL controller mappings

- Window-dimension CLI options were removed: they only controlled SDL window size, not PDF/page dimensions, and are not useful for the headless-style handheld target. SDL now starts using the desktop display dimensions (with a 640×480 fallback if SDL cannot query them).
- [ ] Build with the target toolchain after the Batch C changes.
- [ ] Verify a known unmapped controller is recognised when a valid mapping is supplied through `SDL_GAMECONTROLLERCONFIG`.
- [ ] Repeat the mapping test using `SDL_GAMECONTROLLERCONFIG_FILE`.

### Persistence and settings retest

- [x] Confirm global dual-page enabled/disabled, spread orientation, RTL/LTR mode, and night mode preferences save and reload correctly (user-tested).
- [ ] Recheck state saving under normal exit and forced termination after the debounce/atomic-write changes.

## Corrective rendering fix — continuous dual-page spread

- [x] Build the current renderer and run the spread regression set below.
- [x] Zoom in/out repeatedly at each reader rotation in both LTR and RTL; the content under the screen centre remains anchored.
- [x] Repeat zoom-anchor checks after panning either page to the centre, at different pan positions and near all viewport edges. The anchor remains stable until normal edge clamping takes effect; the user confirmed the page/screen edges staying aligned after that is expected.
- [x] Rotate the handheld to match each reader rotation and confirm the first page appears on the reading side at every angle.
- [x] Confirm Select+B still toggles night mode.
- [x] Verify vertical/horizontal spread-layout toggling and persistence. (The former Select+D-pad Down manual slot-swap test is obsolete: manual spread swapping was removed.)
- [x] Recheck LTR/RTL ordering, compatible spreads with differing non-stacking dimensions, adaptive unpaired stops, first/last-page cases, and dual-page toggling.


### Adaptive dual-page grouping and edge-aware navigation

- [ ] Build the adaptive spread-grouping and D-pad edge-tolerance changes.
- [ ] In horizontal layout, verify pages pair only when their rendered heights differ by no more than 2 logical pixels at the unzoomed fit scale; in vertical layout, apply the equivalent check to rendered widths.
- [ ] Verify pages 1–2, 3–4, etc. remain fixed pairing slots: an incompatible pair becomes two separate stops, and page 2 must never pair with page 3.
- [ ] Verify a later compatible fixed pair still displays together after an earlier pair is split.
- [ ] Verify unpaired pages retain the normal dual-page slot scale, including fit modes, zoom anchoring, pan bounds, page indicator, and page-turn entry.
- [ ] Verify a one-page PDF in dual-page mode is treated as one unpaired virtual spread slot and uses the same dual-page scale.
- [ ] Test navigation across paired-to-unpaired, unpaired-to-paired, and consecutive-unpaired groups using both D-pad and shoulder controls in LTR and RTL.
- [x] Verify D-pad page-turn progression at page edges in single-page mode and both spread orientations, at reader rotations 0°, 90°, 180° and 270°: Up always goes to the previous document page and Down always goes to the next in both LTR and RTL; Left/Right follow the reading direction. Ordinary panning direction remains unchanged.
- [ ] Verify a D-pad page turn is accepted within 8 logical pixels of the relevant edge, but scrolling still occurs when farther away; test all four directions and both single-page and spread stops.
- [ ] Recheck compatible pairs with different dimensions on the non-stacking axis, first/last pages, horizontal/vertical layout changes, and zooming; incompatible pairs must remain separate, and pairing must not change merely because of zoom.

## Phase 3 — Reading and navigation

### Batch A and TOC

- [ ] Build the current Phase 3/TOC changes; no build verification is recorded yet.
- [ ] With a PDF containing an outline, test TOC D-pad selection, expand/collapse, and hold-repeat at 0°, 90°, 180°, and 270° with control rotation enabled.
- [ ] Repeat TOC navigation at all four rotations with `-no-control-rotation`; D-pad directions should remain physical while the panel itself remains rotated.
- [ ] Test TOC open/close, selection, expand/collapse, and other state transitions across rotations.
- [ ] Hot-plug or disconnect the controller while TOC repeat is active; confirm repeat is cancelled cleanly.
- [ ] Confirm normal-reading hold-repeat, release behaviour, default 0.9 scroll step, `-step` override, and unpaired-final-page indicator still work after later input/render changes.

### Remaining planned Phase 3 behaviour (implementation work, not yet a test-only item)

- Synchronise the selected TOC section with the visible page and open the TOC at the current section.
- Add fit-mode cycling and a direct go-to-page/percentage workflow.
- Add zoom hold-repeat while preserving Select-hotkey detection.
- Add controller-presence/mapping feedback for both absent controllers and attached-but-unmapped joysticks.
- Keep controller press/release semantics, modifier chords, triggers/axes, and bindings consistent across reading, TOC, and help overlays.

## Phase 4 — Rendering and performance

### Current correctness/interaction backlog

- [ ] **Page-turn entry rule (latest implementation):** for a compatible paired spread, compare the rendered page centres and select the page furthest toward the top; when vertical centres tie, choose the page furthest toward the reading side (right in LTR, left in RTL). Enter at that page's top reading-side corner (top-right in LTR, top-left in RTL). Test horizontal and vertical layouts, forward/backward turns, LTR/RTL, and viewport edges. For an incompatible fixed pair, verify each page is a separate stop and uses the single-page entry path; do not expect the old mixed-size paired-spread corner behaviour.
- [ ] Confirm the partner page remains reachable by panning for compatible spreads when it initially extends outside the viewport.
- [ ] In single-page RTL, verify horizontal arrival side follows the direction of the key pressed.
- [ ] Exhaustively retest dual-page zoom anchoring across compatible horizontal/vertical spreads, different pan positions, and all edges. Include differing non-stacking dimensions where applicable; incompatible fixed pairs are now separate single-page stops. Quick verification passed earlier, but the full matrix was not completed.
- [ ] Test an odd-page document's unpaired final page in horizontal and vertical layouts, all fit modes, zoom/pan, LTR/RTL, and after page skipping.
- [ ] Verify simplified spread ordering: horizontal LTR and RTL, vertical document order in both directions, D-pad progression, shoulder navigation, page-turn entry, and reader rotations. Manual page-order override and mirroring controls were removed; do not test the removed shortcuts as features.

### UI feedback and rotation retests

- [ ] Verify the page-change indicator appears after every navigation route: D-pad turns, L1/R1, L2/R2 skips, and TOC selection. Check that slow page rendering does not consume its visible duration before the frame is presented.
- [ ] Verify action-feedback messages are replaced correctly by rapid successive actions.
- [ ] Verify action-feedback messages expire while the reader is idle without leaving stale UI.
- [ ] Recheck page indicator, TOC, and help overlay placement/readability at all reader rotations after the latest cleanup/build.

### Phase 4 cleanup/build

- [ ] Build after the Phase 4 code/documentation cleanup and latest backend/overlay fixes (removal of legacy helpers, logical-fit helper, launcher display-rotation option, page-bounds cache, and page-indicator timing).

### Performance and resource-lifecycle backlog

These are still implementation/performance-review tasks, not tests of completed features. Once implemented, add their concrete verification cases here.

- [ ] Separate content invalidation from overlay-only invalidation so overlay expiry does not rerasterise PDF pages.
- [ ] Skip empty overlay texture uploads.
- [ ] Prefer an accelerated SDL renderer with fallback; compare accelerated/vsync and software/window-surface paths on target hardware.
- [ ] Implement and measure strip/tile rendering for scrolling.
- [ ] Avoid unnecessary framebuffer recreation and exercise allocation-failure handling.
- [ ] Resolve TOC page destinations lazily and measure large-outline opening/selection.
- [ ] Pre-render bitmap font glyphs into an atlas and measure overlay redraw cost.
- [x] Cache page bounds independently of display lists (implemented on main; device performance verification pending).
- [ ] Assess a small display-list cache only if the post-fix spread benchmark still shows avoidable page-list rebuild cost.
- [ ] Profile page-turn latency with different MuPDF store sizes; evaluate a larger dual-page default.
- [ ] Expose anti-aliasing as an `-aa=` option and verify its effect.
- [ ] Make render-failure diagnostics actionable and bounded: log once per page, add timestamps and log size/rotation policy, and align README claims with actual behaviour.
- [ ] Make `-step` accept documented decimal values (or correct the documented syntax/default); verify parsing matches documentation.

### Performance regression retest

- [ ] Compare the same PDF, spread layout, zoom level, and device settings against the user's last known-good build from after the logical-renderer experiment merge. The recent adaptive spread code called `pb_device_size()` repeatedly; because that previously shared the one-entry display-list cache, geometry checks could repeatedly rebuild page display lists. A separate per-page bounds cache is now implemented to remove that work. No benchmark or device confirmation has been run yet.

## Notes on superseded checks

- The old Select+D-pad Down manual spread-slot swap test is superseded by removal of manual swapping.
- Page mirroring and Select+X/Select+Y mirror tests are superseded by removal of page mirroring.
- The current page-turn rule is reading-direction-aware: LTR enters at the top-right corner; RTL enters at the top-left corner. Do not use the older direction-independent corner wording from historical notes.
