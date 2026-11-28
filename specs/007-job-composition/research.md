# Research: Composition tab (spec 007)

Each decision lists what was chosen, why, and what was rejected. No open clarification remains; the one open measurement is D6 (drag cost at large layouts), resolved by quickstart step 6 before tasks.

## D1. Offset of a layout on its support

- **Decision**: layout nails stay stored relative to the support centre, as today (no convention change). The composition offset (x, y, mm) is applied rigidly: when the nails are drawn, when a path is computed, and when containment is checked. Compute nails samples the picture and the outline shifted by minus the offset, so the nails it generates match the image under their final position.
- **Why**: one layout can serve several compositions with different offsets; the §9.1 convention ("origin at the centre of the support") stays true for every file; FR-023 ("computed at the composition's position") is met by sampling, not by storing shifted nails.
- **Rejected**: storing nails at their final position (breaks reuse: one layout, two offsets); a new origin for each layout (changes the convention of the whole file).
- **Consequence**: moving a layout after its nails were generated moves the pattern rigidly; the image is not sampled again. The person regenerates to follow the picture at the new position. Stated in the UI copy.

## D2. Where the compositions are stored

- **Decision**: in `compute.json`, as a top-level `compositions` object keyed by decimal id (same style as `layouts` and `images`), plus `next_composition_id` (never reused, as `next_id` in ADR 0030; at most 4294967296 (2^32): 32 and 64-bit compatible, the highest value usable on 32-bit platforms). `compute_nails.composition` and `compute_path.composition` hold an id. No manifest change, no version bump.
- **Why**: `compute.json` already holds the compute parameters that exist without any result (ADR 0029). The precedent of ADR 0033 (members added without a version bump) applies.
- **Rejected**: a second official entry `compositions.json` (a second entry for the same parameters, plus a manifest change); one archive folder per composition (no size or sharing reason).

## D3. Fit and centring are stored

- **Decision**: the fit (rectangular or circular) and the centring (on the subject, on the frame, manual) are members of the composition. This amends ADR 0025 rule 7, which kept the fit in the preview only.
- **Why**: FR-003 and FR-019 require the composition to reopen with the same values; the fit is part of what is drawn and of the cut.
- **Rejected**: keeping them in the UI only (lost on reopen).

## D4. A composition pointing to a missing item is kept

- **Decision**: a composition whose support, layout or image is missing is kept and reported with a warning; its state is derived at validation (incomplete), not stored. This is an exception to the pruning rule of ADR 0026, recorded in ADR 0035.
- **Why**: FR-035 and the edge cases of the spec; pruning would delete the user's work without a question.
- **Rejected**: pruning with a warning (silent loss).

## D5. Pixels: geometry and adjustments in the backend

- **Decision**: the target of a composition is built from the imported picture by the existing `loomora_image_crop_rotate` (geometry) and `loomora_image_adjust` (adjustments), through one builder in `ImageEditPipeline.cs`. Compute nails (the grayscale raster, at most 4096 px a side) and Compute path (the target raster) use that same builder. The path job reads the adjustments of `compositions.<id>` when the request names a composition; a request without one keeps the current behaviour (`images.<id>.adjustments`).
- **Why**: one rule, one place (constitution II); the operations already exist in the backend.
- **Rejected**: a second builder for Compute nails (two targets that can differ); moving the adjustments only into the UI (the path job would not see them).
- **Note**: the position and the crop are stored as fractions of the picture, not as stage pixels (see data-model.md). The conversion from stage pixels is presentation only.

## D6. Containment check and drag cost

- **Decision**: a new backend function `loomora_composition_fit_check` decides whether every nail of the layout, shifted by the offset, lies inside the support outline (centre of the nail and its radius, with the same tolerance as the format's nails-within-frame rule). The Composition tab calls it on each pointer move while the layout has at most 20,000 nails, and on release above that. The threshold is the one measured below.
- **Why**: FR-010 and FR-011 need the refusal during the move; the rule stays in the backend.
- **Rejected**: a point-in-polygon test in C# (a second rule); checking only on release (the refusal would appear too late for the move).
- **Measurement (T029, quickstart step 6)**: one call of `loomora_composition_fit_check` on a 200 mm square support, a layout of 1 mm nails on a grid inside the support (every call scans the whole layout and returns 0), Release build of the backend (clang, -O3), Windows 11 host. Median over the calls of each run, two runs:

  | Nails | Calls per run | Median per call | Mean per call | Share of a 16 ms frame |
  |---|---|---|---|---|
  | 200 | 2,000 | 0.010 ms | 0.011 ms | 0.07 % |
  | 2,000 | 1,000 | 0.102 ms | 0.103 ms | 0.6 % |
  | 20,000 | 300 | 1.017 ms | 1.04 ms | 6 % |

  The two runs agree within 1 %. The three counts fit comfortably in one frame.

  **Circular support (the case that matters: the default circle is a polygon of 192 points, `core/src/shape/shape.cpp`)**: the same measurement on a 200 mm circle, median of 5 calls, zero offset:

  | Nails | Median per call | Min to max | Share of a 16 ms frame |
  |---|---|---|---|
  | 200 | 0.017 ms | 0.017 to 0.017 ms | 0.1 % |
  | 2,000 | 0.126 ms | 0.126 to 0.134 ms | 0.8 % |
  | 20,000 | 1.209 ms | 1.205 to 1.242 ms | 7.6 % |
  | 100,000 (format maximum) | 7.08 ms | 6.21 to 13.4 ms | 44 % |

  The threshold is **20,000 nails**: the largest count whose circular median stays under 4 ms (a quarter of a frame, margin for slower machines). At 100,000 nails the check is above that margin, so above 20,000 the check runs on release only. The check is not the limit of the drag: the frame time of the stage during a real 10-second drag is not measured here (it needs the Composition tab, T031). The measurement programs are throwaway and not committed. The result record of the documentation repository (T065) is still to be written.

## D7. Offset in the placement input

- **Decision**: the placement parameters (`params_json`) get an optional `composition_offset_mm` (`[x, y]`, default `[0, 0]`). The backend shifts the outline, the exclusions and the mapping of the raster by minus the offset. The UI does not shift the pixels itself. The mapping of the raster is confirmed against `core/src/placement/raster.cpp` in tasks.
- **Why**: the placement input struct (`loomora_placement_input`) is not changed, so the ABI stays 1; the offset is a parameter, not a copy of the geometry.
- **Rejected**: a new field in the struct (ABI risk); the UI translating the outline (a rule in the UI).

## D8. Path request

- **Decision**: the request of `loomora_path_job_create` and `loomora_path_validate` gets a `composition` member. When it is given, the backend takes the frame, the layout, the image, the offset and the adjustments from it; the nails of the layout are shifted by the offset when the project is checked. When both `composition` and `frame`/`layout`/`image` are given and disagree, the request is refused with field `composition`.
- **Why**: the job cannot be computed from a composition unless the backend reads it (FR-028).
- **Rejected**: the UI sending the three ids and the offset itself (the backend would not check that they agree).

## D9. UI: one stage, not a copy

- **Decision**: the stage and its controls (drag, crop frame and corners, rulers, zoom, rotation, fit tool) of the job mode of `ImageEditorWindow` move to a shared control `JobStage`, used by the Composition tab. `ImageEditorWindow` keeps the import mode. The nails are drawn by the existing `NailPicture` and `PlacementPreview` components. The support default (FR-001) is one line in `SupportsPage.xaml.cs`.
- **Why**: FR-013 asks for the same controls as the Compute path editor, and copying them would create two stages that drift apart.
- **Rejected**: a copy of the job mode in the new page.

## D10. Order of work and evidence

- **Decision**: backend tests first (jobs, composition, placement, path, format compatibility), written and seen to fail; then the backend; then the manual UI checks of quickstart, written before the UI code; then the UI. The UI is a new graphical component, so `python tools/verify.py full` is run once, with its screenshots listed as candidates, not committed. The drag measurement (D6) is stored as a result record, since it is new evidence.
- **Why**: constitution IV and V; ADR 0024 does not cover this spec, which adds logic.
- **Rejected**: UI code first and tests after (principle IV).
