# Implementation Plan: Nails page interface (six tabs, dropdowns, picture edits)

**Branch**: `feat/nails-page-interface` | **Date**: 2026-12-12 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/012-nails-page-interface/spec.md`, with the clarifications of 2026-12-12.

## Summary

The Nails page of the WinUI 3 UI moves from the five-step wizard of spec 011 to six tabs: Source, Zone, Picture, Fill, Options and Generate. Source, Zone and Fill use dropdowns with thumbnails. The Picture tab takes the picture controls of the old Composition page, with the circular crop and the centring back. Storage, availability and refusal rules stay in the core.

Three additions reach the core. None changes the C API version, and no new function is added:

1. the circular fit of a picture is applied by the placement (research R4).
2. a composition name and a zone name must each be unique in the project. The composition check is the refusal `composition.duplicate_name` of `loomora_jobs_validate`, the check the UI runs before it stores compute.json (research R6). The zone check is the existing `computed_name` refusal, widened to the project.
3. the adjustments run on a preview copy during a drag (research R5). This needs no core change, only the preview size.

## Technical Context

**Language/Version**: C++11 for the core (`libloomora`, constitution I). C# on .NET 8 and .NET 10 for the WinUI 3 UI (`net8.0-windows10.0.19041.0` and `net10.0-windows10.0.19041.0`).

**Primary Dependencies**: Microsoft.WindowsAppSDK.WinUI 2.6.5 (`SelectorBar`, `ComboBox`, `Slider`, `NumberBox`, `Expander`, `InfoBar`). RapidJSON in the core. The C API headers `core/include/loomora_*.h`.

**Storage**: the `.loomora` file, format 1.0, with the schemas of spec 002 (`compute.schema.json`, `frame.schema.json`). No schema change is planned (research R1, R7).

**Testing**: Catch2 and `ctest` for the core. UI scenarios in `tests/ui/scenarios/`, run by `tools/verify.py`. Tests are written first, and no test is run until the owner orders it (constitution IV).

**Target Platform**: Windows 10 build 19041 and later, Modern UI. Other UIs are out of scope (spec FR-025).

**Project Type**: desktop application (Modern UI) over the C API library.

**Performance Goals**: a slider step redraws the stage in at most 100 ms on a preview of at most 512 pixels on the longer side (research R5). The full-size run of Generate nails keeps the budget of spec 005. The benchmark `loomora_bench_nails_preview` (tasks T002 and T008) measures the core part of this goal in iteration 3.

**Constraints**: the UI holds no logic (constitution II). The C API changes are additive, and the ABI version stays the same. The backend stays in C++11. A picture for the placement is at most 4096 pixels on a side (`core/include/loomora_placement.h`).

**Scale/Scope**: a project holds several supports, zones and compositions. A zone or a composition holds up to 100,000 nails (spec 011). Twelve zone shapes.

## Constitution Check

*GATE: checked before Phase 0 and again after Phase 1.*

| Principle | Status | Note |
|---|---|---|
| I. Single backend in C++11 | Pass | The core changes (fit input, name rule) are written in C++11 with the target property. |
| II. One boundary: the C API | Pass with a design rule | The circular mask and the name rule are core logic (research R4, R6). The UI sends the picture as edited, the fit value and the name. It computes no mask. |
| III. Fallbacks per case | Pass | No fallback is needed (research R8). `validation/fallbacks.json` is unchanged. |
| IV. Tests first | Pass | Test tasks come first in `tasks.md`. No test is run in this phase. |
| V. Sober evidence | Pass | No evidence is stored by this plan. |
| VI. Git flow | Pass | The work goes on `feat/nails-page-interface` in a worktree. The docs branch merges under constitution VI 1.1.0 (CLAUDE.md agreement). The main branch merges only after the owner's approval. |
| VII. Commits | Pass | Conventional Commits in English, at implementation. |
| VIII. Implementation documentation | Pass | Research, data model, contracts and quickstart stay in `specs/012-nails-page-interface/`. The superseded spec 011 contract stays in the docs submodule as history. |
| IX. Builds | Pass | The Windows Modern UI is built with Visual Studio. The core is built as before. |
| X. Host tools | Pass | No change to the Python tools, except the UI scenario generator (`tools/gen_ui_scenarios.py`). |

**Gate result**: no violation. No entry is needed in Complexity Tracking.

**Post-design check**: the contract (`contracts/nails-page.md`) keeps the UI free of logic. The additions to the core are additive (section 3 of the contract).

## Project Structure

### Documentation (this feature)

```text
specs/012-nails-page-interface/
├── spec.md               # Feature specification (with clarifications)
├── plan.md               # This file
├── research.md           # Phase 0 output
├── data-model.md         # Phase 1 output
├── quickstart.md         # Phase 1 output (manual validation guide)
├── contracts/
│   └── nails-page.md     # UI contract and core calls
├── checklists/
│   └── requirements.md   # Spec quality checklist
└── tasks.md              # Phase 2 output (/speckit-tasks, not created here)
```

### Source code (repository root)

```text
core/
├── include/
│   ├── loomora_placement.h     # additive input key: fit (circular, rectangular)
│   └── loomora_project.h       # loomora_jobs_validate: refusal composition.duplicate_name
├── src/
│   ├── placement/              # outside-disc pixels count as no picture when fit is circular
│   ├── c_api_placement.cpp     # reads the fit key
│   ├── c_api_jobs.cpp          # loomora_jobs_validate: reads the composition name
│   └── jobs/jobs.cpp           # project-wide composition name check (loomora_jobs_validate)
└── tests/
    ├── placement/              # circular fit, rectangular fit, absent key, zone name project-wide (tests first)
    ├── format/                 # composition name refused by loomora_jobs_validate (tests first)
    ├── shape/                  # round trip of the twelve zone shape tokens
    └── bench_nails_preview.cpp # 512 px preview benchmark (run in iteration 3)

ui/modern/windows-winui3/
├── Prototype/Pages/
│   ├── NailsPage.xaml          # six tabs, SelectorBar, ComboBox dropdowns, picture controls
│   ├── NailsPage.Source.cs     # Source tab: support, zone, image
│   ├── NailsPage.Zone.cs       # Zone tab: shape, size, offset
│   ├── NailsPage.Picture.cs    # Picture tab: position, orientation, crop, centring, adjustments
│   ├── NailsPage.Fills.cs      # Fill tab and its sub-options (existing file)
│   ├── NailsPage.Stage.cs      # stage, preview copy during a drag
│   └── NailsPage.xaml.cs       # tabs, state, Generate, Save, Rename, Delete
└── Session/
    ├── NailsSession.cs         # composition state, dirty flag, reached tabs
    └── PlacementRun.cs         # passes the fit and the name to the core

tests/ui/
├── automation-ids.md           # ids of section 2 of the contract
└── scenarios/nails-*.json      # one scenario per tab and dropdown (replaces nails-wizard-steps.json)

tools/
└── gen_ui_scenarios.py         # generates the new scenarios
```

**Structure Decision**: the page is one XAML page, split into partial classes by tab, as the prototype already splits the Nails page. The core keeps every rule. The UI tests are generated from the contract, so a tab and its scenario are changed together.

## Phase 0: Research

See [research.md](research.md). Decisions R1 to R8 are final. R9 lists three checks. Task T001 runs them, with the check of R6 and the location of `loomora_jobs_validate`, before any code is written:

1. the place in `c_api_placement.cpp` where the fit enters the placement.
2. the disabled look of `SelectorBarItem` in WinUI 2.6.5.
3. the meaning of `geometry.zoom` in the schema, which the Size control uses.

## Phase 1: Design and contracts

- [data-model.md](data-model.md): zone, composition, image, fill settings, state transitions and validation.
- [contracts/nails-page.md](contracts/nails-page.md): the six tabs, the controls with their automation ids, the core call of each control, and the two additive core changes.
- [quickstart.md](quickstart.md): the seven user stories as a manual run, for the owner.

## Owner decisions (2026-12-12)

1. **Disc edge in contours** (research R4): accepted. A mesh with contours on a circular crop may place nails along the disc edge.
2. **Name scope** (research R6): aligned. Zone names and composition names are each unique in the project. The zone rule changes in `c_api_placement.cpp`, and its test is updated in the same change.
3. **Composition check** (2026-12-12): located in `loomora_jobs_validate`, which the UI already calls before it stores compute.json. No new C function.
4. **Constitution VI** amended to 1.1.0 (2026-12-12): the docs branch merge follows the CLAUDE.md agreement.
5. **Preview benchmark** (2026-12-12): measured in iteration 3 by `loomora_bench_nails_preview`.

## Complexity Tracking

No violation. The table is not needed.
