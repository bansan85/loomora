# Implementation Plan: Composition tab (WinUI 3)

**Branch**: `007-job-composition` (not created; no commit) | **Date**: 2026-11-27 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/007-job-composition/spec.md` (owner decisions of 2026-11-27 recorded there)

## Summary

A new **Composition** tab (WinUI 3 only) combines a support, a nail layout, its position on the support, an image with its geometry and adjustments, and saves the result as a named **composition**. Compute nails and Compute path take a composition as input. The format gains an additive addition in `compute.json`: `compositions`, `next_composition_id`, and a `composition` member in `compute_nails` and `compute_path`. No version bump.

Technical approach, from research.md:
- Rules stay in the backend (constitution II): the containment check (FR-011, FR-024), the validation of compositions (`core/src/jobs`), the adjustments and geometry pixels (`loomora_image_*`), the offset applied to the path and placement inputs.
- The layout nails keep their current convention (relative to the support centre). The composition offset is applied rigidly when the nails are shown, when a path is computed, and when a placement is checked.
- ADR 0035 (proposed) records the three exceptions to the accepted ADRs: the fit and centring stored (amends ADR 0025 rule 7), and the composition kept rather than pruned when it points to a missing item (exception to ADR 0026).

## Technical Context

**Language/Version**: Backend C++11 (`core/`, `CXX_STANDARD 11` as a target property). UI C# on .NET 8 (`net8.0-windows10.0.19041.0`) and .NET 10 (`net10.0-windows10.0.19041.0`), WinUI 3 (`Microsoft.WindowsAppSDK.WinUI` 2.6.5), `RuntimeIdentifiers` win-x64 and win-arm64.

**Primary Dependencies**: The Loomora C API (`core/include/loomora*.h`, loaded by `Session/`), `System.Text.Json.Nodes` (already used by `Session/JobsEntry.cs`). No new dependency.

**Storage**: The `.loomora` project file. The only changed entry is `compute.json` (official, ADR 0029). No new file, no new manifest kind.

**Testing**: Backend: the core test executables run by `ctest` (`core/tests/jobs`, `core/tests/path`, `core/tests/placement`, `core/tests/format`, plus a new `core/tests/composition`), the vector runner `run_vectors.py`, `field-matrix`. UI: no automated test in the WinUI project (ADR 0024 limits its deviation to spec 003). Spec 007 adds logic (C API calls, persistence), so principle IV applies: the backend tests and the manual checks are written and seen to fail before the code. The existing `UiTest` scenario runner may host UI scenarios.

**Target Platform**: Windows 10 19041 and later, x64 and ARM64 (WinUI 3). Built with Visual Studio (constitution IX, Windows Modern). The backend built with the Windows toolchain used by the WinUI host.

**Project Type**: Desktop application (WinUI 3 Modern UI) over a native C++ library (`libloomora`, `loomora.dll`).

**Performance Goals**: The preview follows the pointer during a drag without visible lag at 200 nails. The threshold for larger layouts is not in the spec; it is measured (quickstart step 6) and decided before tasks. Placement and path keep the limits of §5.3 and spec 006.

**Constraints**:
- C API additive; `LOOMORA_ABI_VERSION` stays 1 (ADR 0023). The placement input struct is not changed: the offset goes through the JSON parameters.
- Format additive: optional members, no version bump, unknown members kept on rewrite (§9.1, ADR 0029).
- No logic in the UI (constitution II): the UI maps pixels to millimetres and calls the backend for every rule.
- WinUI 3 only (FR-036). The other UIs are not touched.

**Scale/Scope**: One new page, one shared stage extracted from the job mode of `ImageEditorWindow`, three pages changed (Compute nails, Compute path, Supports default), one new C header, extensions of the jobs, placement and path modules, one ADR, one schema update in the submodule.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | How the plan meets it |
|---|---|---|
| I. Single backend in C++11 | PASS | Every new backend line is C++11; `CXX_STANDARD 11` stays a target property. |
| II. One boundary: the C API | PASS, with a rule | The containment check, the composition validation and the pixel geometry are backend functions. The UI only maps pixels to millimetres. A drag never computes a rule itself. |
| III. Fallbacks per case | PASS | No fallback planned. Any later one is declared in `fallbacks.json`. |
| IV. Tests first | GATE: ordered in tasks | Backend tests and manual UI checks (quickstart) are written and seen to fail before the code. |
| V. Sober evidence | PASS | No screenshot added; evidence stored only for a new behaviour, after the owner's approval. |
| VI. Git flow | PASS | Branch `007-job-composition`; no merge, no docs submodule pointer move without the owner's approval. |
| VII. Commits | PASS | English, Conventional Commits, 50 characters at most. |
| VIII. Implementation documentation | ACTION | ADR 0035 and the schema update go to the `docs/implementation` submodule, with the owner's approval. The spec folder moves to the submodule when the implementation is finished. |
| IX. Builds | PASS | WinUI built with Visual Studio; backend built with the Windows toolchain. No Linux build involved. |
| X. Host tools | PASS | Python 3.8+ standard library only, if a tool is added. |

**Exceptions (each needs an ADR, not a violation)**:
- Stored fit and centring of a composition: an amendment of ADR 0025 rule 7 (ADR 0035).
- A composition that points to a missing item is kept and marked incomplete, not pruned: an exception to ADR 0026 (ADR 0035).

**Result**: no unjustified violation. Gate IV is satisfied by ordering the tasks (tests first).

## Project Structure

### Documentation (this feature)

```text
specs/007-job-composition/
├── spec.md              # Feature specification (owner decisions recorded)
├── plan.md              # This file
├── research.md          # Phase 0: decisions D1 to D10
├── data-model.md        # Phase 1: composition, its members and its rules
├── quickstart.md        # Phase 1: validation scenarios (backend, checks, manual UI)
├── contracts/
│   ├── compute-json.md  # the compositions members of compute.json
│   ├── c-api.md         # the additive C API and the JSON parameters
│   └── ui-composition.md # the Composition tab: sections, states, copy, keyboard
├── checklists/requirements.md
└── tasks.md             # /speckit-tasks output (not created here)
```

### Source Code (repository root)

```text
core/
├── include/
│   ├── loomora_composition.h          NEW  containment check (included at the end of loomora.h)
│   └── loomora_path.h                       request member "composition" (documented)
├── src/
│   ├── jobs/jobs.cpp, jobs.hpp               validate compositions, next_composition_id, refs, no pruning for them
│   ├── c_api_jobs*.cpp                       loomora_jobs_validate passes the new members through
│   ├── c_api_composition.cpp            NEW  loomora_composition_fit_check
│   ├── composition/fit.cpp, fit.hpp     NEW  nails + offset inside the support outline
│   ├── placement/params.cpp                  params_json "composition_offset_mm", outline and raster shifted
│   └── path/request.hpp, check.hpp/.cpp,
│       job.hpp/.cpp                          "composition" member: frame, layout, image, offset, adjustments
└── tests/
    ├── jobs/test_jobs.cpp                    NEW cases: compositions, next id, refs, incomplete state
    ├── composition/test_c_api_composition.cpp NEW  fit check, boundary cases, offset
    ├── placement/                            NEW case: offset shifts the raster and outline
    ├── path/test_c_api_path.cpp              NEW case: composition request, offset, adjustments
    └── format/test_version_skew.cpp          NEW case: a reader without compositions keeps them

ui/modern/windows-winui3/
├── Prototype/
│   ├── Pages/CompositionPage.xaml(.cs)  NEW  the Composition tab
│   ├── JobStage.xaml(.cs)               NEW  stage and controls extracted from ImageEditorWindow (job mode)
│   ├── ImageEditorWindow.xaml(.cs)           job mode removed; import mode unchanged
│   ├── Navigation.cs, ShellWindow.xaml       section "Composition" between Network and Compute nails
│   ├── ImageEditPipeline.cs                  one target builder for Compute nails and Compute path
│   ├── Pages/ComputeNailsPage.xaml(.cs)      composition selector replaces image, support, layout
│   ├── Pages/ComputePage.xaml(.cs)           composition selector; Edit image button removed
│   └── Pages/SupportsPage.xaml.cs            line 203: default shape Rectangle
└── Session/
    ├── JobsEntry.cs                          compositions read and write, derived frame/layout/image
    ├── PathComputationSession.cs             request carries the composition
    └── ProjectSession.Placement.cs           placement input from the composition

docs/implementation/ (submodule, after owner approval)
├── adr/0035-compositions-compute-json.md     NEW (accepted by the owner)
├── adr/0025..., 0026...                      amendment notes
└── specs/002-loomora-file-format/contracts/schemas/compute.schema.json   compositions members

docs/requirements-specification.md            §2.3 postponed entries for the other UIs; §12 flow; §9.1 compute.json note
```

**Structure Decision**: extend the existing modules (`jobs`, `placement`, `path`, `c_api_*`) rather than add a module, except `composition/fit` (one rule, one place) and the shared `JobStage` control (one stage for the import and composition views, instead of a copy). The WinUI `Prototype/` folder stays flat, as the existing pages.

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
|-----------|------------|-------------------------------------|
| None unjustified | | |
| Exception to ADR 0025 rule 7 (fit and centring stored) | Spec FR-013, FR-019: the fit is part of the composition | Keeping it in the UI loses it on reopen, which FR-003 forbids |
| Exception to ADR 0026 pruning (compositions kept) | Spec FR-035: an incomplete composition is kept and shown | Pruning deletes user work silently |
