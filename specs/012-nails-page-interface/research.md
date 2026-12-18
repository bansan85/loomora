# Research: Nails page interface (spec 012)

Phase 0 output. Each decision was checked against the code of the core and of the WinUI 3 UI, or against the file schemas of spec 002. No open NEEDS CLARIFICATION remains.

## R1: Nailing area shapes are the eleven kinds of the core

**Decision**: the nailing area shape list is the list of `shape::Kind` in `core/src/shape/shape.hpp`: circle, ellipse, rectangle, square, regular polygon, heart, drop, star, clover (token ``), crescent and free (the CSV coordinates). The nailing area geometry comes from `loomora_shape_resolve`. No new geometry is written.

**Rationale**: the core already resolves all eleven kinds. Spec FR-009 needs no new geometry, only tests that cover each kind.

**Storage**: `write_params` (`core/src/shape/shape.cpp`) writes the kind token in the field `shape`. The file also keeps the outline type (`type`), which has only seven values in `frame.schema.json`: square is stored as rectangle, drop, clover and crescent as polygon, and free as svg. The Nailing area dropdown needs the kind, so it reads the `shape` token and not the `type`. The `params` object of the schema accepts the token, so no schema change is needed.

**Alternatives considered**: a new schema enum with eleven values (rejected: a format change with no gain, since the token already travels in `params`).

## R2: Step bar is the native SelectorBar

**Decision**: the three tabs use `SelectorBar` with one `SelectorBarItem` per tab. A tab is disabled until it is reached.

**Rationale**: the WinUI package `Microsoft.WindowsAppSDK.WinUI` 2.6.5 lists `SelectorBar` in its `LiftedWinRTClassRegistrations.xml`. The control matches the Fluent look of the approved design, and it gives keyboard and screen reader support.

**Alternatives considered**: a row of buttons, as in the current prototype (rejected: no native selected state, and the design asks for a Fluent look).

## R3: Dropdowns with thumbnails are ComboBox with an item template

**Decision**: the Source (Support, Image), Nailing area (nailing area and its shapes) and Fill dropdowns are `ComboBox` controls with an `ItemTemplate` that shows the thumbnail and the name. The project already uses `ComboBox` (`ComputePage.xaml`, `ImagesPage.xaml`, `JobStage.xaml`).

**Thumbnails**:
- A shape thumbnail is a `Path` built from the polyline that `loomora_shape_resolve` returns. It is vector, so it needs no file.
- A picture thumbnail is `loomora_image_thumbnail` with a maximum side of 64 pixels, cached per image.
- The New nailing area thumbnail is a dashed frame with a plus sign, drawn in XAML.

**Alternatives considered**: custom flyouts with grids of buttons (rejected: more code to keep accessible, and the native control already handles keyboard and selection).

## R4: The circular crop is applied in the core

**Status**: withdrawn. The crop to the support is not in the product.

**Decision**: when the fit of a composition is Circular, the core treats the picture outside the ellipse inscribed in the crop as no picture. The UI sends the picture as edited, with the fit value. The UI computes no mask.

**Rationale**:
- Constitution II says the UIs hold no logic. A pixel mask is logic.
- The format already stores the fit: `geometry.fit` in `compute.schema.json`.
- The image operations already define the mask: `LOOMORA_IMAGE_MASK_CIRCLE` in `core/include/loomora_image.h`, which makes the pixels outside the ellipse transparent.
- The placement reads a luminance raster (`gray`) that has no alpha channel (`core/include/loomora_placement.h`). So the fit must reach the placement as an input, and the placement must set the pixels outside the ellipse to no picture before it computes density, edges or contours.

**Verification before implementation**: the placement input does not read a fit today (checked in `c_api_placement.cpp`). The change is an additive input key, so the C API version stays the same.

**Owner decision**: a mesh with contours on a circular crop can place nails along the edge of the disc, because the edge is a contour. The owner accepts this (2026-12-12).

**Alternatives considered**: pass the alpha channel to the placement (rejected: a new C API input with no other user), or mask in the UI (rejected by constitution II).

## R5: Continuous redraw uses a preview copy

**Decision** (answer 4 of the clarification, option B): every slider updates the stage during the drag. The adjustments run on a preview copy of the picture whose longer side is at most 512 pixels. The full-size result is computed only for Generate. The copy is made by `loomora_image_thumbnail` with a max side of 512 (contract §3.3).

**Performance goal**: a slider step redraws the stage in at most 100 ms on the preview size. The goal comes from the need for about ten redraws per second to feel continuous. The measurement runs in iteration 3 (T008 in tasks.md), as the owner ordered it.

**Rationale**: the picture can be up to 4096 pixels on a side for the placement, and `loomora_image_adjust` costs in proportion to the pixel count (blur adds a separable pass). A full-size redraw on each step would miss the goal.

**Alternatives considered**: full-size live redraw (rejected: it misses the goal on large pictures), redraw on release (rejected by answer 4).

## R6: Composition names are unique in the project

**Decision** (answer 5 of the clarification, option A): the save that Generate runs (FR-023) refuses a name that another composition of the project already uses. The refusal is made in the core, by `loomora_jobs_validate` (the check the UI runs before it stores compute.json), with a new additive refusal code `composition.duplicate_name`.

**Existing rule**: `core/src/c_api_placement.cpp` (line 176) refuses a duplicate layout name, but only within the same frame. Layouts are the nailing areas of this spec. The composition rule is new.

**Owner decision (2026-12-12)**: the nailing area rule is aligned on the composition rule. A nailing area name is unique in the project. The check at line 176 drops the frame condition, and the refusal keeps the code of the layout rule. Tests written first assert the project scope, and task T002 changes the existing test of the per-frame rule before any code, and reports the change.

**Impact**: a nailing area name used on one support is refused on another support of the project. Files that already hold the same nailing area name on two supports are not covered by this plan. Whether the read path checks names today is checked by task T001 (`research-checks.md`).

## R7: Fields of the design without a use in the UI keep their default

**Decision**: the `adjustments.invert_mode` member of `compute.schema.json` has no control in the design. It keeps its default value, and the UI writes the default. Gamma and threshold are stored and applied in the core, as the other adjustments are.

## R8: No fallback is needed

**Decision**: the feature uses `SelectorBar`, `ComboBox`, `Slider`, `NumberBox`, `Expander` and `InfoBar`, all present in the WinUI 3 package 2.6.5 and in the Windows 10 19041 target. No entry is added to `validation/fallbacks.json`.

## R9: Items checked before implementation

These checks are part of the first tasks, not open questions:
1. Read the `SelectorBarItem` disabled state in the WinUI 2.6.5 generic styles, to confirm the disabled tab look.
2. Confirm the schema name `geometry.zoom` is the Size control (percent) before mapping (see data-model.md).
