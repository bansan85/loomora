# Implementation Plan: Nails at the singular points of the picture

**Branch**: `008-singular-point-nails` (merged into master at 13315aa) | **Date**: 2026-11-28 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/008-singular-point-nails/spec.md`

## Summary

The placement "Along the singular points of the image" (renamed from "Along the strong edges of the image", owner decision 4B) stops placing nails along the outline. It finds the singular points of the picture and puts one nail on each, keeping those inside the layout (outline included, exclusion zones excluded). For Solid shapes, the singular points are the sharp corners of the shape outlines (strength `-dot`, larger = sharper turn) and the curvature extrema of their smooth parts (bumps, rounded tips), found on the flat-colour mask with integer turn tests; an extremum next to a corner is dropped. Sharp corners rank above curvature extrema; within each class, the strength is `-dot` (larger = sharper turn). When there are fewer singular points than requested nails, the missing nails are spread along the outline of the shape, on its part inside the layout, by the outline rule (equal arc length, layout minimum distance), for Solid shapes and Photographs. For a Photograph, that outline comes from the picture converted to black and white at `edge.black_white_threshold` (default: the Otsu value computed by the core). For a Photograph, they are the corners of the chosen edge map, found with a Harris-type response on the picture's gradients. The zones of each placement are no longer chosen on the page: they follow the placement (spec FR-012), so the stored `targets` member goes. The detection is integer-only, so the same inputs always give the same nails. New work items: the Otsu default function in the core (additive C API) and the threshold control in every UI (the WinUI 3 page is the only one today).

## Technical Context

**Language/Version**: C++11 for the backend (`core/`, `CXX_STANDARD 11` as a target property). The Compute nails page is XAML / C# in the WinUI 3 prototype.

**Primary Dependencies**: none new. RapidJSON, already used by the job reader, for the job file.

**Storage**: the `.loomora` project file, the `compute_nails` member (JSON), with one new member `edge.black_white_threshold`. No new file.

**Testing**: Catch2 tests in `core/tests/placement/` and `core/tests/jobs/`; the generators `tools/gen_placement_vectors.py`, `tools/gen_field_matrix.py`, `tools/gen_ui_scenarios.py`; `python tools/verify.py --changed` once the owner orders the tests to run.

**Target Platform**: the core on every platform through the C API. The WinUI 3 Compute nails page is the only UI with these controls today (`ui/modern/windows-winui3/`).

**Project Type**: library (core) with one new placement module, plus the page of one UI.

**Performance Goals**: none set in the spec. The quickstart records the run time of one placement on a reference picture; no gate.

**Constraints**: integer arithmetic only in the detection (no floating point), as in `edges.cpp` and ADR 0034 (integer micrometres): the output is deterministic (spec FR-008, SC-005). No seed.

**Scale/Scope**: the picture is the adjusted luminance raster of the placement. Nail counts 5 to 100,000 (existing limits).

## Constitution Check

*GATE: passed before Phase 0 and re-checked after Phase 1.*

- **I. Single backend in C++11**: PASS. The new module is C++11 in `core/src/placement/`, no library added.
- **II. One boundary: the C API**: PASS. `LOOMORA_ABI_VERSION` stays 1 and `loomora.h` is unchanged. The `targets` member leaves the job JSON; readers accept an old file that still holds it and ignore the member. One additive function (the Otsu default, T017d) goes into `loomora_placement.h`; no ABI bump.
- **III. Fallbacks per case**: PASS. No fallback: the behaviour is the same on every platform.
- **IV. Tests first**: PLAN. The tests listed in `quickstart.md` (`core/tests/placement/test_singular.cpp` first) are written before the code. They are not run until the owner orders it.
- **V. Sober evidence**: PASS. No image is stored. The results of the run go in the verdict notes.
- **VI. Git flow**: PLAN. Branch `008-singular-point-nails` is created when implementation starts; merge at the end of each iteration, owner instruction 2026-11-28 (no gate).
- **VII. Commits**: PLAN. English, Conventional Commits, titles of 50 characters at most.
- **VIII. Implementation documentation**: PLAN. An ADR in `docs/implementation/adr/` (submodule, to be checked out) supersedes ADR 0028, point 1 (the `targets` member) and records the `edge.black_white_threshold` member. The JSON schema `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json` loses `targets` and gains `edge.black_white_threshold` in the same submodule change.
- **IX. Builds**: PASS. Core built as today (WSL under `$HOME` for Linux, MinGW-w64 for Windows Legacy, Visual Studio for the WinUI 3 page).
- **X. Host tools**: PASS. Generators stay Python 3.8+ with the standard library.

No violation: Complexity Tracking is empty.

## Project Structure

### Documentation (this feature)

```text
specs/008-singular-point-nails/
├── spec.md
├── plan.md              # This file
├── research.md          # Phase 0: detection method and zone rules
├── data-model.md        # Phase 1: singular point, zones per placement, compute_nails change
├── quickstart.md        # Phase 1: validation scenarios (run when ordered)
├── contracts/
│   └── compute-json.md  # Phase 1: compute_nails: targets removed, edge.black_white_threshold added
├── checklists/
│   └── requirements.md
└── tasks.md             # NOT created by /speckit-plan
```

### Source Code (repository root)

```text
core/src/placement/
├── singular.hpp / singular.cpp   NEW: singular points of a picture (Solid shapes: sharp corners and curvature extrema; Photograph: corners), ranked; the outline fill (FR-007a) reuses `place_on_contour` and `allocate_by_length` of outline.hpp; the Photograph fill outline comes from the threshold (R10)
├── placement.cpp                 method_of: edge method replaced by singular; reason no_singular; mesh keeps contour nodes
├── outline.cpp                   place_edge (equal mass along the outline) removed; place_outline unchanged
├── params.cpp / params.hpp       zones derived from the placement; the targets member is no longer read
└── edges.cpp                     unchanged: its edge map is the input of the Photograph detection
core/src/jobs/jobs.cpp            check_targets removed; complete_compute_nails writes no targets
core/tests/placement/test_singular.cpp   NEW, written first
core/tests/placement/test_edges.cpp      SC-007 test (equal mass) replaced by the singular-point tests
core/tests/placement/test_params.cpp, test_mesh*.cpp, test_outline.cpp, test_vectors_005_sections.cpp   updated
core/tests/jobs/test_jobs.cpp            targets ignored, never written
core/tests/format/field_matrix.json      regenerated by tools/gen_field_matrix.py
tools/gen_placement_vectors.py, gen_field_matrix.py, gen_ui_scenarios.py, check_loomora.py   no targets member
tests/ui/automation-ids.md, tests/ui/scenarios/*.json   three checkboxes removed; label "In a structured mesh"; label "Along the singular points of the image" renamed
ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml (+ .cs)   checkboxes removed; threshold number box (Photograph only); label renamed
ui/modern/windows-winui3/Session/JobsEntry.cs                            targets default removed
core/include/loomora_placement.h                                       additive Otsu default function (T017d; no ABI bump)
```

**Structure Decision**: one new placement module in the existing core layout; the other changes are removals (the `targets` member, the equal-mass method, three checkboxes) and additions to the mesh zone rule; the UI adds the threshold number box and the label rename. The UI change is limited to the WinUI 3 page because it is the only UI with this page today.

## Complexity Tracking

> Empty: no Constitution Check violation.
