# Implementation Plan: WinUI 3 Functional Interface

**Branch**: `feat/winui3-functional-ui` | **Date**: 2026-11-22 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/004-winui3-functional-ui/spec.md`

## Summary

Turn the WinUI 3 prototype (spec 003) into a working application on the real `.loomora` project, except the nine features the spec leaves disabled (remote server, Generate nails, Start computation, AR, Transfer, 3D supports, workshop Voice mode, Voice narration option, Language option). The constitution forbids logic in a UI (principle II), so the work splits in two:

1. **Backend (C++11, additive C API)** gets every piece of application logic the pages need and that the C API does not yet offer: outline resolution of shapes, picture adjustments on raw pixels, nail table import (CSV, TSV, JSON, SVG, DXF), nail files and path exports (PDF template, instructions, G-code, SVG, machine JSON / CSV), workshop step descriptions and the unweaving search, the workshop progress store, and the compute-parameter store. The project reader, editor, export and atomic save already exist (spec 002) and are used as they are.
2. **UI (C#, WinUI 3)** becomes thin: a `ProjectSession` that owns the editor handle and calls the C API, pages bound to it instead of `SampleData`, system services only (file pickers, picture decoding and encoding, printing, file association, clock, random bytes, window and focus).

The **test battery** is the first deliverable (principle IV): a field-matrix round-trip test in the backend, tests per new module, and an in-process `--ui-test` mode of the application that drives the real pages through their automation peers and reads the values back through the controls. Both run from `python tools/verify.py quick`.

Details of each decision: [research.md](research.md).

## Technical Context

**Language/Version**: Backend C++11 (target property, never global); UI C# on .NET 8 (Windows 10 1809 fallback) and .NET 10 (Windows 11), XAML, as in `Loomora.WinUI.csproj`. Host tools Python 3.8+ standard library.

**Primary Dependencies**: Backend: vendored zlib and RapidJSON only (ADR 0022); no new third-party code (the PDF writer is ours, over zlib). UI: Microsoft.WindowsAppSDK.WinUI and Runtime 2.6.5 (unchanged) and the .NET base library (`System.Text.Json` for item JSON). Picture decode / encode through the Windows imaging API (system service).

**Storage**: the `.loomora` file (spec 002) for project data, including the compute parameters in one extension entry `x-loomora/jobs.json`; per-user application data folder for workshop progress, settings and recent projects (never in a project file).

**Testing**: Catch2 for the backend (`core/tests/`), the independent checkers of `tools/` for files (`check_loomora.py`), and the `--ui-test` mode of the WinUI executable driven by `tools/run_ui_tests.py` (Python standard library). One result line per check, logs under the build directory.

**Target Platform**: Windows 10 1809+ and Windows 11, x64 and ARM64 (Modern UI). The backend additions build on every platform the backend already builds on (they use no OS API).

**Project Type**: Desktop application (WinUI 3) over a C++11 library with a C API.

**Performance Goals**: usual project (200 nails, 3,000 steps, 3 images) opens, saves and exports in under 3 s; the largest project (100,000 nails, 5,000,000 steps) never freezes the UI thread more than 1 s (SC-004).

**Constraints**: the UI holds no application logic (`tools/check_ui_logic.py` stays green); C API additive, `LOOMORA_ABI_VERSION` untouched (ADR 0023); no hidden global state in the backend; backend reads no clock and no random source (the UI supplies time and 16 random bytes, as spec 002 requires); streaming reads for large files; every long call takes a progress and cancel callback and runs off the UI thread.

**Scale/Scope**: 13 navigation sections (Transfer disabled), 4 windows (main, player, and the existing editor windows; AR window stays but is not reachable), 6 new backend modules, about 30 new C API functions (final count fixed by the tests), 4 contract files.

## Constitution Check

*GATE: checked before Phase 0 and again after Phase 1 design.*

| Principle | Check | Result |
|-----------|-------|--------|
| I. Backend in C++11 | All new logic is backend C++11 (target property already set); no second implementation. | PASS |
| II. One boundary: the C API | The point of the split. Every new function is a C function over caller buffers and opaque handles, no C++ type or exception in the header, additive, ABI version unchanged ([contracts/c-api-additions.md](contracts/c-api-additions.md)). The prototype's logic that lives in C# today (`ShapeOutline.cs`, the nail and workshop models, the unweaving code, `ImageEdit` maths, `PaletteMapper`) moves to the backend; what stays in C# is presentation. `check_ui_logic.py` gains no exception. | PASS (after the move) |
| III. Fallbacks per case | Two per-case fallbacks are added and declared in `docs/implementation/validation/fallbacks.json` with their platforms: WebP import (Windows 10 1809 where the system has no WebP decoder; a run-time decoder query, WebP stays enabled everywhere else) and direct printing (where no PDF handler is installed; a run-time check, "Export PDF" stays). The nine disabled features are scope, not platform limits: they are not fallbacks and are listed in requirements §2.3 and in Settings. | PASS (after T025 and T106) |
| IV. Tests first | Tasks put the field-matrix test, the per-module tests and the `--ui-test` scenarios before the code they cover; a test that cannot fail is rejected by the lossy-writer check (FR-043). Replaces the owner's exception of ADR 0024 (no tests for the prototype), which was limited to spec 003. | PASS |
| V. Sober evidence | No screenshot. Test records go in `docs/implementation/validation/results/004-winui3-functional-ui/` only when they show something new; a re-run is a line in the verdict notes. | PASS |
| VI. Git flow | Work on `feat/winui3-functional-ui`, based on the prototype branch while that one is not merged (owner decides the base); backend and UI parts as separate commits; no merge, no submodule pointer move without the owner. Docs changes (ADR) on a `docs/` branch of `../loomora-docs`. | PASS (planned) |
| VII. Commits | English, Conventional Commits, 50 characters. | PASS (planned) |
| VIII. Implementation docs | Spec stays in `specs/` while implemented, moves to `docs/implementation/specs/004-winui3-functional-ui/` at the end. One new ADR (extension entry for compute parameters, see research D3). | PASS |
| IX. Builds | Backend on the host with the MSVC presets and in WSL under `~/loomora-build/<target>`; WinUI with the pinned .NET SDK through `tools/build.py windows modern`. | PASS |
| X. Host tools | New `tools/run_ui_tests.py` uses the standard library only. | PASS |

**Gate result**: passes. The owner decided on 2026-11-22: compute parameters in the extension entry `x-loomora/jobs.json` (research D3, option A); the ADR is written first (T003).

## Project Structure

### Documentation (this feature)

```text
specs/004-winui3-functional-ui/
├── spec.md
├── plan.md                      # this file
├── research.md                  # Phase 0: decisions D1 to D12
├── data-model.md                # Phase 1: entities, jobs.json, application data
├── quickstart.md                # Phase 1: build, run, verify, manual checks
├── contracts/
│   ├── c-api-additions.md       # new backend functions by module
│   ├── ui-session.md            # page to function map, enabled / disabled controls
│   ├── ui-test-mode.md          # --ui-test scenarios, automation ids, result lines
│   └── test-battery.md          # field matrix and the list of checks
├── checklists/requirements.md
└── tasks.md                     # NOT created by /speckit-plan
```

### Source Code (repository root)

```text
core/
├── include/
│   ├── loomora_project.h        # edit: extension entry, jobs
│   ├── loomora_shape.h          # new: outline resolution
│   ├── loomora_nails.h          # new: nail table import, nail files
│   ├── loomora_image.h          # new: pixel operations, type detection
│   ├── loomora_export.h         # new: PDF, instructions, machine files
│   └── loomora_workshop.h       # new: steps, unweaving, progress store
├── src/
│   ├── shape/  nails_io/  image_ops/  exports/  workshop/  jobs/      # new modules (C++11)
│   └── c_api_*.cpp              # new thin C wrappers, one per header
└── tests/
    ├── format/test_field_matrix.cpp   # new: every field of every kind, save / reload / export
    ├── format/test_lossy_double.cpp   # new: FR-043
    ├── shape/ nails_io/ image_ops/ exports/ workshop/ jobs/            # new
    └── vectors-004.json               # new: reference vectors for the new modules

ui/modern/windows-winui3/
├── Native.cs                    # edit: P/Invoke of the new functions (declarations only)
├── Program.cs, App.xaml.cs      # edit: file activation, --ui-test
├── Session/                     # new: ProjectSession, AppData, Settings, Recents, FileAssociation
├── Services/                    # new: Pictures (decode / encode), Printing, Pickers, Clock
├── UiTest/                      # new: automation-peer driver, scenario runner, result lines
├── Prototype/                   # edit: pages bound to the session; SampleData, ShapeOutline,
│   │                            #   WorkshopModel, WorkshopUnweave logic removed (moved to backend)
│   └── Pages/                   # edit: each page; Network, ComputeNails, Compute, Positioning
│                                #   (AR group), Transfer get their disabled state
└── Loomora.WinUI.csproj         # packages unchanged; one conditional define (LOOMORA_UI_TEST_DOUBLE, T101)

tools/
├── run_ui_tests.py              # new: runs the executable in --ui-test mode, one line per check
├── gen_shape_vectors.py, gen_image_vectors.py, gen_workshop_vectors.py   # new: independent expected values
├── pdf_check.py, gen_large_project.py, gen_ui_scenarios.py              # new: PDF structure checker, large file, scenario generator
tests/ui/                    # new: scenarios, automation-ids.md, matrix-values.json
├── verify.py                    # edit: steps "field matrix" (ctest) and "ui test windows modern"
└── gen_field_matrix.py          # new: independent expected-content generator for the matrix
```

**Structure Decision**: the backend gains one module per concern behind one header each (small, separately testable, additive); the UI gains `Session/`, `Services/` and `UiTest/` beside the existing pages. The `Prototype/` folder name stays to limit the diff; renaming it is a later cosmetic change.

## Delivery order

1. **Tests and fixtures**: field matrix generator and test, lossy double, reference vectors, `--ui-test` skeleton with one scenario (fails until the session exists).
2. **Backend, project side**: extension entry and jobs store; shape resolution; picture operations; nail table import.
3. **Backend, output side**: nail files, instructions, PDF, machine files; workshop steps, unweaving, progress store.
4. **UI session**: open, validate, save, save as, export, dirty tracking, recents, file association, settings.
5. **UI pages**, in the order Project, Images, Supports, Nail layouts, Spools, Compute pages and Network, Path export and Nail positioning, Workshop, Settings; the nine disabled features last, with their scenarios.
6. **Verification and records**: `verify.py quick`, verdict notes, spec archive (after the owner's approval).

Each step is a branch-level commit group sized for one agent task (under about 250,000 tokens), as the project's rule requires.

## Complexity Tracking

No constitution violation. Two things are large and are flagged for the owner:

| Item | Why needed | Simpler alternative rejected because |
|---|---|---|
| About 6 new backend modules and 30 C functions | Principle II keeps logic out of the UI, and the other UIs must reach functional parity later (§2.2.1) with the same code | Writing the logic in C# is faster now but would be rewritten for each UI and breaks `check_ui_logic.py` and principle II |
| Own PDF writer | The template must be a tiled vector PDF on every platform, with no dependency and C++11 | A PDF library would add a third-party dependency to the backend (ADR 0022 limits it to zlib and RapidJSON); the system PDF API is Windows-only |
