# Implementation Plan: Nailing area nail plan as PDF

**Branch**: `feat/zone-nail-plan-pdf` (created from `master`) | **Date**: 2026-12-14 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/013-nailing-area-nail-plan-pdf/spec.md`

## Summary

The Nails page exports the nail plan of the nailing area on screen as a PDF: the nailing area outline, each nail as a circle with its number, a centring crosshair and registration marks, drawn at actual size on A4 or A3 sheets. The Positioning template (spec 004) gets the same numbers and crosshair.

Technical approach: the PDF is built by the core, in the existing PDF template writer (`core/src/exports/`, spec 004 research D8). One new additive C function takes the nails, their labels and an optional nailing area outline, and returns the PDF through the sink the UI already uses. The core resolves the outline from the nailing area's shape parameters and converts it to the placement frame, so no geometry is computed in the UI (constitution II). The WinUI 3 UI adds the export command to the Nails page and reuses the partial-file save of `PrintExport.cs`.

## Technical Context

**Language/Version**: C++11 for the backend (`core/`, constitution I), C# for the WinUI 3 UI (`ui/modern/windows-winui3/`).

**Primary Dependencies**: none new. The vendored zlib is used as today, by the PDF writer. The UI calls the C API through `Native.cs` (`LibraryImport`).

**Storage**: none. The plan is not stored in the project (spec 013, Key Entities). The PDF is written to the file the person chooses.

**Testing**: Catch2 tests in `core/tests/exports/` (picked up by the glob of `core/tests/CMakeLists.txt`), UI scenarios in `tests/ui/scenarios/` run by the Windows UI runner. Tests are written first (constitution IV) and are not run until the owner asks.

**Target Platform**: Windows 10 and later, WinUI 3 UI (the Nails page of the project). The core is the same C++11 code that every UI links.

**Project Type**: desktop application, backend library with a C API and a WinUI 3 front end.

**Performance Goals**: a 500-nail plan is written in under 5 s on the Windows test machine (SC-005).

**Constraints**: no logic in the UI (constitution II). The C API is additive, and `LOOMORA_ABI_VERSION` stays 1. Output is deterministic (FR-019). Labels are at most 64 bytes of UTF-8 (format rule of `layout.hpp`). The PDF standard font is ASCII only (FR-011 caption, spec edge cases).

**Scale/Scope**: 5 to 100,000 nails (spec 011, FR-012). At most 10,000 sheets per file (existing template limit). Default 500 nails.

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

| Principle | Status | How the plan meets it |
|-----------|--------|-----------------------|
| I. Single backend in C++11 | Pass | All new backend code is C++11, in the existing `core/src/exports/` and `core/src/c_api_export.cpp`. |
| II. One boundary: the C API | Pass | One new function and one input struct, both in `loomora_export.h`. Outline resolution and the frame conversion stay in the core. The UI passes arrays and the nailing area draft. The session builds the shape with the same call as the placement request, and writes the bytes. |
| III. Fallbacks per case | Pass | No platform fallback. Direct printing (with its fallback) is out of scope. |
| IV. Tests first | Pass | Test files are written before the code (see Phase 1 and quickstart). Nothing is run without an order from the owner. |
| V. Sober evidence | Pass | No image is stored. No `verify.py full` run is needed for the export. The UI button is not a new graphical component. |
| VI. Git flow | Pass | Work is on a dedicated branch, and nothing is merged without the owner's approval. |
| VII. Commits | Pass | English, Conventional Commits, 50 characters at most in the title. |
| VIII. Implementation documentation | Pass | The spec and this plan live in `specs/`. The requirements sections (§8.1, §12) are updated in the same change. |
| IX. Builds | Pass | Core builds with MSVC for Windows Modern, and with MinGW-w64 from WSL for the Legacy Windows build. The new code uses no platform API. |
| X. Host tools | Pass | No Python tool is added. Scenario files are JSON, as the existing ones. |

Gate result: no violation.

## Project Structure

### Documentation (this feature)

```text
specs/013-nailing-area-nail-plan-pdf/
├── spec.md                  # Feature specification
├── plan.md                  # This file
├── research.md              # Phase 0: decisions R1 to R8
├── data-model.md            # Phase 1: inputs, numbering rule, sheet layout
├── quickstart.md            # Phase 1: validation guide for the owner
├── contracts/
│   └── nail-template-api.md # Phase 1: the C function and the Nails page command
├── checklists/requirements.md
└── tasks.md                 # Created by /speckit-tasks, not by this plan
```

### Source Code (repository root)

```text
core/
├── include/
│   └── loomora_export.h            # + loomora_nail_template_input, loomora_export_nail_template
├── src/
│   ├── c_api_export.cpp            # + binding, and loomora_export_pdf_template delegates to it
│   ├── exports/
│   │   ├── pdf_writer.hpp/.cpp     # + Content::polygon (closed outline)
│   │   └── pdf_template.hpp/.cpp   # + labels, outline box, nailing area name, numbers, crosshair
│   ├── shape/                      # reused: loomora_shape_resolve (outline, y down)
│   └── placement/params.cpp        # reused: the y-down to placement-frame conversion
└── tests/
    ├── CMakeLists.txt              # no change: exports/test_*.cpp is picked up by the glob
    └── exports/
        ├── test_pdf_writer.cpp     # updated: numbers and crosshair change the bytes
        ├── test_exports.cpp        # updated: the template passes the PDF check with the marks
        ├── nail_plan_read.hpp      # new: shared test helper, reads the sheets
        └── test_nail_template.cpp  # new: labels, outline box, nail plan, refusals

ui/modern/windows-winui3/
├── Native.cs                       # + LibraryImport of loomora_export_nail_template
├── Session/PrintExport.cs          # + plan export, and Positioning uses the labelled call
└── Prototype/Pages/
    ├── NailsPage.xaml              # export command removed (moved to PositioningPage.xaml)
    ├── NailsPage.xaml.cs           # + enable and disable rules of the command
    └── NailsPage.Plan.cs           # new: the command handler (file choice, call, progress)

tests/ui/
├── scenarios/nails-nailing-area-plan-pdf.json  # new scenario
└── automation-ids.md                   # + the ids of the export on the Positioning page (positioning.export-plan-button, its status text, the paper combo)

docs/requirements-specification.md  # §8.1 (nail plan), §12 (export command)
```

**Structure Decision**: the feature adds to existing modules. The new files are the core test file `test_nail_template.cpp`, the shared test helper `nail_plan_read.hpp`, the UI page file `NailsPage.Plan.cs`, the UI scenario `nails-nailing-area-plan-pdf.json` and the coverage report `test-coverage.md`. The UI page file follows the split used by the other Nails page files (`NailsPage.Fills.cs`, `NailsPage.NailingArea.cs`).

## Phase 0: Research

Resolved in [research.md](research.md). No `NEEDS CLARIFICATION` marker remains. The open decision on picture-dependent nails is recorded as a risk, with the default that the plan follows.

## Phase 1: Design

- Data model: [data-model.md](data-model.md).
- Contract: [contracts/nail-template-api.md](contracts/nail-template-api.md).
- Validation guide: [quickstart.md](quickstart.md).

**Tests first** (constitution IV, to be written before any code):

1. `test_nail_template.cpp`: numbers from labels and from ids. The 64-byte label limit is checked. A nailing area outline gives a box centred on its bounding box, and the crosshair sits at the centre. A plan of 10,001 sheets is refused, and a NULL input is refused. A cancelled sink gives `LOOMORA_ERR_CANCELLED`.
2. `test_pdf_writer.cpp` and `test_exports.cpp`: the numbers and the crosshair are in the content of every sheet. The output of two runs is identical.
3. UI scenario `nails-nailing-area-plan-pdf.json`: the command is disabled with each reason, the export writes a file, a cancelled export writes nothing.

## Post-design Constitution Check

Re-checked after Phase 1: all principles still pass. The contract adds one C function and one struct. No existing signature changes. `loomora_export_pdf_template` keeps its signature and gains the numbers and the crosshair in its output (spec 013, FR-020). That output change is a documented behaviour change, not a signature break.

## Risks and open points

1. **Storage for the string playback.** The numbers of computed nails are the identifiers of their run, and the playback needs the same numbers. Computed nails are not stored today (spec 011). The playback spec must store them with these identifiers. This spec does not change storage.
2. **Number overlap.** Numbers are drawn beside each circle at a fixed size. On a dense plan, numbers can touch. This version does not move them.
3. **Output change of the Positioning template.** Its sheets gain numbers and a crosshair. Its export tests change, and the change is reported with them.
4. **Frame consistency.** The outline and the nails must share one frame (placement frame). Test T002 (n) checks the nails of the eleven shapes against their outlines. T011 step 1 checks a real placement run against the outline that the plan writes.
5. **Seed dependence.** The identifiers depend on the seed saved with the settings (spec 005, FR-013). A new seed gives new numbers, and the plan follows the report of the last run.
