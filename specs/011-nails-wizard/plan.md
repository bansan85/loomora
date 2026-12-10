# Implementation Plan: Nails wizard (zones, compositions and fills)

**Branch**: `feat/nails-wizard` (worktree `../loomora-nails-wizard`, created at implementation time) | **Date**: 2026-12-10 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/011-nails-wizard/spec.md`, and ADR 0044 (`docs/implementation/adr/0044-nail-sets-zone-and-composition.md`).

## Summary

One Nails page with a five-step wizard replaces the Nail layouts, Composition and Compute nails pages. The rules of ADR 0044 decide where nails live:

- A zone-only fill (outline, grid, file import) stores its nails in the layout (the zone). Every composition that uses the zone shares them, shifted by the zone offset.
- A picture-dependent fill (along the contour of the picture, density, motif, grid following the contours) is computed from its composition when needed. The project file stores only its settings. Same inputs and seed give the same nails (ADR 0034).

The technical approach keeps the backend rules in the C++ core (principle II) and the page in WinUI 3. The core gains a composition-aware check of the fill settings and of the storage rule. The UI computes picture-dependent nails with the existing placement run, and passes them to Compute path as it does today. The file format keeps version 1.0. Files written before this change are not converted (ADR 0044).

## Technical Context

**Language/Version**: C++11 for the backend (`core/`, constitution I). C# (.NET, WinUI 3) for the Modern UI on Windows. Python 3.8+ for the host tools (constitution X).

**Primary Dependencies**: no new dependency. The motif fill uses the Motif placement of spec 010 (its engine, its LEMON exact pairing and its tokens). That dependency is still in progress (see Assumptions).

**Storage**: the `.loomora` project file (zip of JSON entries): `layouts` entries with `nails.json` (zone-only nails), `compositions` and `compute_nails` in `compute.json`. Schemas in `docs/implementation/specs/002-loomora-file-format/contracts/schemas/` (submodule).

**Testing**: Catch2 and `ctest` for `core/`, `run_vectors.py` for the placement vectors, `tools/check_loomora.py` for the file schema, `tools/gen_field_matrix.py` for the field matrix, `tools/gen_ui_scenarios.py` and `tools/run_ui_tests.py` for the UI scenarios. Tests are written first and are run only when the owner orders it (constitution IV).

**Target Platform**: Windows 11 x64 for the Modern UI (WinUI 3, Visual Studio build). The core builds on every target that already builds it (WSL for Linux and Windows cross-compile, constitution IX).

**Project Type**: desktop application (WinUI 3) on a C++ library with a C API.

**Performance Goals**: no hard target yet. The recomputation time of a picture-dependent fill is measured on the reference project before release (spec assumption). The measurement is recorded in the verdict notes, not stored as evidence.

**Constraints**: determinism (ADR 0034, same inputs and seed, same nails to the millimetre). C API ABI unchanged (constitution II, `LOOMORA_ABI_VERSION` not bumped). No fallback needed (constitution III).

**Scale/Scope**: up to 100,000 nails per fill (spec FR-012). Zones and compositions per project: the existing limits of the format (`limits.cpp`).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | Note |
|---|---|---|
| I. Single backend in C++11 | Pass | Core changes stay in C++11. No UI logic in the core, no UI standard leaks into the backend. |
| II. One boundary: the C API | Pass | The storage rules are enforced in the core (`jobs/`, `format/`). The UI reads the results through the existing run and fit functions. No new C API function is planned. If one is needed, it is additive and listed in `contracts/`. |
| III. Fallbacks per case | Pass | No platform fallback is planned. |
| IV. Tests first | Pass, to apply | Tests listed in the Structure section are written before the code, and not run until the owner orders it. |
| V. Sober evidence | Pass | No screenshot is stored. The recomputation measurement goes in the verdict notes. |
| VI. Git flow | Pass, to apply | Branch `feat/nails-wizard`, worktree `../loomora-nails-wizard`. Merge only after owner validation. |
| VII. Commits | Pass, to apply | English, Conventional Commits, 50 characters at most in the title. |
| VIII. Implementation documentation | Pass | ADR 0044 is in `docs/implementation/adr/`. The schemas of spec 002 are in the submodule, changed on a docs branch. This spec stays in `specs/011-nails-wizard/`. |
| IX. Builds | Pass, to apply | Core builds in WSL under `$HOME`. The Modern UI builds with Visual Studio on Windows. |
| X. Host tools | Pass, to apply | Any tool change stays in Python 3.8+ standard library. |

**Gate result**: pass. One dependency is open and blocks the motif fill only (Assumptions): the Motif placement of spec 010 is not validated yet (ADR 0042 pending).

## Project Structure

### Documentation (this feature)

```text
specs/011-nails-wizard/
├── spec.md              # Feature specification (done)
├── plan.md              # This file
├── research.md          # Phase 0 decisions
├── data-model.md        # Phase 1: zone, composition, fill settings
├── quickstart.md        # Phase 1: validation runbook (not run)
├── contracts/
│   ├── nails-format.md  # Format rules per fill, the schemas that change
│   └── nails-page.md    # Wizard steps, availability, automation ids
├── checklists/requirements.md
└── tasks.md             # Created by /speckit-tasks, not by this command
```

### Source Code (repository root)

```text
core/src/format/model/layout.hpp, layout.cpp   # zone entry: stored nails are zone-only (ADR 0044 point 2)
core/src/format/codec/nails_codec.cpp          # nails.json read and write (unchanged format, new rules on use)
core/src/format/validate/                      # rules of compute_nails and layouts (dependent fill needs its composition)
core/src/jobs/jobs.cpp                         # compute_nails checks: composition for picture-dependent fills, no nail list
core/src/c_api_placement.cpp                   # run and report: unchanged API, rule of storage documented
core/src/path/ (request, job)                  # unchanged: Compute path receives the nails from the UI (as today)

ui/modern/windows-winui3/Prototype/Pages/
├── NailsPage.xaml, NailsPage.xaml.cs          # NEW: list and wizard (five steps)
├── NailsPage.Stage.cs                         # NEW: stage (support, picture, zone, nails)
├── NailsPage.Fills.cs                         # NEW: fill availability by picture type, parameters
├── LayoutsPage.*, CompositionPage*.cs, ComputeNailsPage.*   # REMOVED
├── JobStage.xaml.cs                           # stage drawing reused where it fits
ui/modern/windows-winui3/Prototype/Navigation.cs, ShellWindow.xaml   # one Nails entry in Computation
ui/modern/windows-winui3/Session/
├── LayoutStore.cs                             # zone-only nails written; picture-dependent not written
├── PlacementRun.cs, ProjectSession.Placement.cs  # run of a fill for a composition, result not stored when dependent
├── CompositionFit.cs, JobsEntry.cs            # fit check and job request, as today

tests/ui/scenarios/                            # nails-*.json replace layouts-*, composition-*, compute-nails-*
tests/ui/automation-ids.md                     # nails.* ids replace layouts.*, composition.*, computenails.*
tools/gen_ui_scenarios.py, tools/check_ui_logic.py

core/tests/format/                             # zone-only storage, dependent fill without nail list, refusals
core/tests/jobs/test_jobs.cpp                  # compute_nails composition rule, pruning of picture-dependent jobs
core/tests/placement/                          # zone-only and picture-dependent runs, determinism (same seed)
core/tests/path/test_c_api_path.cpp            # Compute path takes the nails it is given
tools/gen_field_matrix.py, core/tests/format/field_matrix.json
tools/check_loomora.py

docs/implementation/specs/002-loomora-file-format/contracts/schemas/layout.schema.json, compute.schema.json  # submodule, docs branch
docs/requirements-specification.md             # §2.2 wording of the nail screens
```

**Structure Decision**: the rules live in `core/` and the page in `ui/modern/windows-winui3/Prototype/`. The three removed pages are replaced in one branch, after the core rules are merged first (see `research.md`, R7). The test files listed above are written first (constitution IV).

## Complexity Tracking

> Fill ONLY if Constitution Check has violations that must be justified

No violation. The open dependency on spec 010 is a scheduling constraint, not a principle violation.
