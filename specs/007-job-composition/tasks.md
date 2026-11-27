# Tasks: Composition tab (WinUI 3)

**Input**: `specs/007-job-composition/` (plan.md, spec.md, research.md, data-model.md, contracts/, quickstart.md)

**Tests**: included. Constitution principle IV and plan D10 require tests written first and seen to fail before the code they cover. The manual checks M1 to M15 of `quickstart.md` are the UI tests.

**Organization**: by user story (spec priorities). Foundational work blocks all stories.

**Branch**: `007-job-composition`. No commit on `master`. No merge without the owner's approval (CLAUDE.md).

## Format: `- [ ] [TaskID] [P?] [Story?] Description with file path`

- **[P]**: different files, no dependency on an unfinished task
- **[Story]**: US1 to US6, only in user story phases

---

## Phase 1: Setup

**Purpose**: branch, baselines, documentation access.

- [ ] T001 Create the branch from `master` with `git switch -c 007-job-composition`; nothing committed on `master`.
- [ ] T002 Initialise the docs submodule for the ADR and the schema: `git -c protocol.file.allow=always submodule update --init docs/implementation` (the build does not need it).
- [ ] T003 [P] Baseline backend on the untouched branch: `python tools/verify.py build ctest`; record the result in the verdict notes as the reference.
- [ ] T004 [P] Baseline UI on the untouched branch: build `ui/modern/windows-winui3/Loomora.WinUI.csproj` for `net8.0-windows10.0.19041.0` and `net10.0-windows10.0.19041.0`, x64 and ARM64, warnings as errors.
- [ ] T005 Commit the spec, plan, contracts and quickstart on the branch when the owner asks; the checks M1 to M15 must exist in a commit before any code commit (principle IV).

**Checkpoint**: baselines recorded; the checks exist before the code.

---

## Phase 2: Foundational (blocks all user stories)

**Purpose**: storage in `compute.json`, the C API header, the shared stage and the shared target builder, the navigation section, the ADR gate.

- [ ] T006 [P] Write the failing validation tests in `core/tests/jobs/test_jobs.cpp` for compositions, quoting the rules of `data-model.md`: "Every id is a decimal string without leading zero, at most 10 digits"; "`next_composition_id` is greater than every id in `compositions`; it never decreases on save."; "Required; 1 to 256 bytes of UTF-8; unique in the project"; "A reference to a missing item keeps the composition and adds a warning (code `jobs.composition_incomplete`); no pruning"; closed objects refuse unknown members; a value not finite is refused with a message starting with the field name.
- [ ] T007 [P] Write the failing compatibility test in `core/tests/format/test_version_skew.cpp`: a `compute.json` holding compositions is read and rewritten by the format reader and writer without changing the compositions (FR-033, §9.1 minor rule).
- [ ] T008 Implement the composition members in `core/src/jobs/jobs.cpp` and `core/src/jobs/jobs.hpp`: `compositions`, `next_composition_id`, references (existence and kind), unique names, closed objects, and the rule that compositions are never pruned (ADR 0035 exception to ADR 0026). Makes T006 pass.
- [ ] T009 Add the optional `composition` member to `compute_nails` and `compute_path` validation in `core/src/jobs/jobs.cpp`: the id must exist when present; the derived `frame`, `layout`, `image` are not checked here.
- [ ] T010 Pass the members through in `core/src/c_api_jobs.cpp`: `loomora_jobs_validate` and `loomora_editor_set_compute` keep `compositions`, `next_composition_id` and the `composition` members unchanged.
- [ ] T011 Create `core/include/loomora_composition.h` with the declaration of `loomora_composition_fit_check` (contracts/c-api.md, section 1), include it at the end of `core/include/loomora.h`, and add a stub in `core/src/c_api_composition.cpp` returning `LOOMORA_ERR_INTERNAL` until US2.
- [ ] T012 Draft ADR 0035 in `docs/implementation/adr/0035-compositions-compute-json.md` (submodule), status proposed, covering: stored fit and centring (amends ADR 0025 rule 7), no pruning of compositions (exception to ADR 0026), result snapshot. The owner's acceptance is required before any merge (FR-034).
- [ ] T013 [P] Extract the job mode of `ui/modern/windows-winui3/Prototype/ImageEditorWindow.xaml(.cs)` into `ui/modern/windows-winui3/Prototype/JobStage.xaml(.cs)` without change of behaviour; the import mode of the window is unchanged.
- [ ] T014 [P] Add the section "Composition" in the Computation group between Network and Compute nails: `ui/modern/windows-winui3/Prototype/Navigation.cs` and the `NavigationViewItem` (Tag `composition`) in `ui/modern/windows-winui3/Prototype/ShellWindow.xaml`.
- [ ] T015 [P] Create the page stub `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml(.cs)` with the rail and the stage placeholders of `contracts/ui-composition.md`.
- [ ] T016 Create the shared target builder in `ui/modern/windows-winui3/Prototype/ImageEditPipeline.cs`: geometry through `loomora_image_crop_rotate`, then adjustments through `loomora_image_adjust`. One function, used later by Compute nails and Compute path (D5).
- [ ] T017 [P] Add the composition read and write in `ui/modern/windows-winui3/Session/JobsEntry.cs`: add, replace and remove compositions through `loomora_jobs_validate` then `loomora_editor_set_compute`. The UI holds no rule (constitution II).
- [ ] T018 Checkpoint: `python tools/verify.py --changed` passes for T006 to T010; the WinUI build of T004 still succeeds.

**Checkpoint**: foundation ready; the user stories can start.

---

## Phase 3: User Story 1 - Compose and save a job (Priority: P1)

**Goal**: choose a support, a layout and an image, save a named composition, reopen it.

**Independent Test**: from an empty list, choose a support, a layout and an image, save "Test"; reopen the project; the values are the same (checks M2 and M10).

- [ ] T019 [US1] Support selector in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: lists the supports of the project; layout and image selectors disabled until a support is chosen; "Choose a support to start." when none (FR-005, FR-042).
- [ ] T020 [US1] Layout selector in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: only the layouts of the chosen support, read through `ui/modern/windows-winui3/Session/LayoutStore.cs` (FR-006).
- [ ] T021 [US1] Image selector in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: enabled once a layout is chosen; "Import an image on the Images page first." when the project has none (FR-007, FR-042).
- [ ] T022 [US1] Name box and "Save composition" button in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: name required; saved through `JobsEntry` (T017); "Composition saved" on success; the backend refusal text for a duplicate name is shown as is (FR-018).
- [ ] T023 [US1] Large preview in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: support outline, nails of the layout through `ui/modern/windows-winui3/Prototype/NailPicture.xaml.cs` and `PlacementPreview.xaml.cs`, picture from the shared builder (T016) (FR-004).
- [ ] T024 [US1] Composition list in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: select a composition to reopen all its values (FR-019).
- [ ] T025 [US1] Rename and delete in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs` for a composition without results (FR-020). The confirmation with results is T057.

**Checkpoint**: a composition can be created, saved, reopened, renamed and deleted.

---

## Phase 4: User Story 2 - Position the nail layout (Priority: P1)

**Goal**: default centre, x and y fields, mouse drag, refusal of a layout that leaves its support, keyboard nudges.

**Independent Test**: on a 200 mm support, type x 20 and y −10; drag with the mouse; drag a nail outside; the move is refused (checks M3 to M7).

- [ ] T026 [P] [US2] Write the failing tests in `core/tests/composition/test_c_api_composition.cpp` (new; register it in `core/tests/CMakeLists.txt`): nails inside; one nail outside refused with field `offset` and message "offset: nail <id> would leave the support"; a nail exactly on the border; NaN offset refused; unknown layout refused with field `layout`; layout of another frame refused; NULL editor returns `LOOMORA_ERR_INVALID`; truncated buffers.
- [ ] T027 [US2] Implement `core/src/composition/fit.hpp` and `core/src/composition/fit.cpp`: each nail, shifted by the offset, lies inside the support outline; the tolerance is `nail_in_frame_tolerance_mm` of `core/src/format/limits.hpp` (0.01 mm) (FR-011).
- [ ] T028 [US2] Implement `loomora_composition_fit_check` in `core/src/c_api_composition.cpp`, replacing the stub of T011. Makes T026 pass.
- [ ] T029 [US2] Measure the drag cost of `loomora_composition_fit_check` (quickstart step 6) at 200, 2,000 and 20,000 nails; fix the threshold of D6 in `specs/007-job-composition/research.md` before T031.
- [ ] T030 [US2] x and y number boxes in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: step 0.1 mm; each value is checked by `loomora_composition_fit_check` before it is accepted; refusal text; a value that is not a number keeps the previous one with a message naming the field (FR-009, FR-011, FR-012).
- [ ] T031 [US2] Layout drag in `ui/modern/windows-winui3/Prototype/JobStage.xaml.cs`: starts on a nail or on the layout outline; checked on each move up to the threshold of T029, on release above it; a refused move keeps the last valid position; the x and y fields show the same value (FR-010, FR-011).
- [ ] T032 [US2] Keyboard nudges in `ui/modern/windows-winui3/Prototype/JobStage.xaml.cs`: arrows move 0.1 mm, Shift + arrow 1 mm; the stage is reached by Tab in the order of the steps (FR-038).
- [ ] T033 [US2] Default position x 0.0 and y 0.0 mm when a layout is chosen (FR-008) in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`; the move to the centre animates only on the choice and is skipped when Windows animation effects are off (FR-041).
- [ ] T034 [US2] Hover readout in `ui/modern/windows-winui3/Prototype/JobStage.xaml.cs`: nail number and pointer position in mm, as in `contracts/ui-composition.md` (Stage).

**Checkpoint**: the layout can be placed by fields, mouse and keyboard; an out-of-support move is refused.

---

## Phase 5: User Story 3 - Edit the image and its adjustments (Priority: P1)

**Goal**: picture drag, crop, zoom, rotation, mirror, fit, centring and adjustments in the Composition tab; the imported image never changes.

**Independent Test**: zoom 150 %, rotate 90°, move 30 px, crop 200 × 120 px, brightness 10; save; reopen; the source file is byte-identical (checks M8 and M9).

- [ ] T035 [P] [US3] Write the failing tests in `core/tests/jobs/test_jobs.cpp` for geometry and adjustments, quoting `data-model.md`: "50 to 200 (the range of the editor)" for zoom; "`width` and `height` at least 16 px of the source picture (FR-013, minimum size); inside the picture" for crop; "Finite; normalised to [0, 360) when saved." for rotation; "Closed list (D3)." for fit and centring; the adjustment ranges of ADR 0025 quoted in `data-model.md` (brightness −100 to 100, contrast −100 to 100, gamma 0.1 to 3, blur 0 to 10, threshold integer 0 to 255 present only while the step is on, grayscale and invert booleans, invert_mode `auto` or `manual`).
- [ ] T036 [US3] Implement the geometry and adjustment rules in `core/src/jobs/jobs.cpp` so that T035 passes.
- [ ] T037 [US3] Picture drag, crop frame drag (edges and corners, minimum 16 px), zoom slider 50 to 200, rotation slider and quarter-turn buttons, mirror, fit tool (a circular frame drawn as a circle, saved as its bounding square), centring: in `ui/modern/windows-winui3/Prototype/JobStage.xaml.cs` and `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs` (FR-013, FR-014, FR-015). Stage pixels are converted to fractions of the picture on save (data-model: pan and crop as fractions); this is presentation only.
- [ ] T038 [US3] Adjustments panel in `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`: brightness, contrast, gamma, blur, threshold (the step turns on when moved), grayscale, invert; written to `composition.adjustments` (FR-014).
- [ ] T039 [US3] Feed the geometry and the adjustments from `CompositionPage.xaml.cs` to the shared builder (T016), so the preview is the picture that Compute nails and Compute path will use.
- [ ] T040 [US3] Guard: composition code never calls `loomora_editor_replace_image` (search `ui/modern/windows-winui3/Session/` and `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml.cs`; the result goes in the verdict notes). The imported file stays byte-identical (FR-016; check M8).
- [ ] T041 [US3] Keep the picture type per image: composition writes in `ui/modern/windows-winui3/Session/JobsEntry.cs` do not touch `images.<id>.type` or `mode` (FR-017; check M9).

**Checkpoint**: the image is edited in the tab with the same controls as the Compute path window; the imported picture is unchanged.

---

## Phase 6: User Story 4 - Compute nails from a composition (Priority: P2)

**Goal**: Compute nails takes a composition; its nails are placed on its support at its offset, with its image.

**Independent Test**: composition with a 200-nail layout, offset 10 mm; Generate nails with the edge placement; every nail lies inside the support; the layout holds the generated nails (check M11).

- [ ] T042 [P] [US4] Write the failing tests in `core/tests/placement/test_params.cpp` (or a new file in `core/tests/placement/`): `composition_offset_mm` as `[x, y]`, finite, default `[0, 0]`; a non-array, a length other than 2, or a non-finite value refused with field `composition_offset_mm`; a zero offset gives the same nails as before (regression with the existing vectors).
- [ ] T043 [US4] Implement `composition_offset_mm` in `core/src/placement/params.cpp`; shift the outline and the exclusions in `core/src/placement/outline.cpp` and the raster mapping in `core/src/placement/raster.cpp` by minus the offset (D7). Makes T042 pass.
- [ ] T044 [US4] Replace the image, support and layout selectors of `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml(.cs)` by one composition selector `computenails.composition-combo` with its summary line (FR-022; `contracts/ui-composition.md`).
- [ ] T045 [US4] In `ui/modern/windows-winui3/Session/ProjectSession.Placement.cs`, build the placement input from the composition: target from the shared builder (T016), grayscale raster at most 4096 px a side, outline, `composition_offset_mm` (FR-023).
- [ ] T046 [US4] Refusal path in `ui/modern/windows-winui3/Session/PlacementCheck.cs` and `ComputeNailsPage.xaml.cs`: show the refusal of `loomora_placement_validate` (field and message); the layout keeps its previous nails; "Generate nails" disabled with its reason when the composition is incomplete (FR-024; edge cases).
- [ ] T047 [US4] Store the generated nails as the layout nails, in support-centred coordinates (D1), through `loomora_editor_replace_layout_nails` (`ui/modern/windows-winui3/Session/ProjectSession.Placement.cs`). The offset is never written into `nails.json`.
- [ ] T048 [US4] Write `compute_nails.composition` and the derived `frame`, `layout`, `image` in `ui/modern/windows-winui3/Session/JobsEntry.cs` (data-model: Compute nails parameters).
- [ ] T049 [US4] Confirmation before nails used by results are replaced (FR-026), reusing `ui/modern/windows-winui3/Session/DependentsDialog.cs`.

**Checkpoint**: Compute nails works from a composition; a refused run changes nothing.

---

## Phase 7: User Story 5 - Choose a composition in Compute path (Priority: P2)

**Goal**: Compute path selects one composition; the job uses its values; results keep a snapshot.

**Independent Test**: two compositions; select the second in Compute path; the summary shows its values; the result uses them; editing the composition later asks for confirmation (checks M12 and M13).

- [ ] T050 [P] [US5] Write the failing tests in `core/tests/path/test_c_api_path.cpp`: a request with `composition`; disagreeing `frame`, `layout` or `image` refused with field `composition`; the composition adjustments applied, not `images.<id>.adjustments`; the composition offset shifts the nails; the result JSON carries the snapshot and is unchanged after a later composition edit.
- [ ] T051 [US5] Parse the `composition` member in `core/src/path/request.hpp` and `core/src/path/request.cpp`; derive `frame`, `layout`, `image` in `core/src/path/check.hpp` and `core/src/path/check.cpp`; refuse a disagreement (D8).
- [ ] T052 [US5] Apply the composition offset to the layout nails and outline in `core/src/path/check.cpp`, and the composition adjustments in `core/src/path/job.cpp` (`adjustments_of`).
- [ ] T053 [US5] Add the snapshot `{id, offset, geometry, adjustments}` to the result JSON built in `core/src/path/job.cpp` (`loomora_path_job_result_json`) (FR-030, data-model: Result).
- [ ] T054 [US5] In `ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml(.cs)`: remove the Edit image for this job button (`compute.edit-image-for-this-job-button`), and the image, support and layout selectors; add the composition selector `compute.composition-combo`, its summary and the empty state with computing disabled (FR-027, FR-028).
- [ ] T055 [US5] In `ui/modern/windows-winui3/Session/PathComputationSession.cs`, the request carries the composition id only (FR-028).
- [ ] T056 [US5] In `ui/modern/windows-winui3/Session/JobsEntry.cs`: `compute_path.composition` and the derived members (data-model).
- [ ] T057 [US5] Edit or delete of a composition used by results asks for confirmation through `ui/modern/windows-winui3/Session/DependentsDialog.cs` (the dialog of T049); nothing is deleted before "Delete results" (FR-031).
- [ ] T058 [P] [US5] Check that `ui/modern/windows-winui3/Session/ResultItems.cs` and `ProjectSession.ResultExports.cs` read results that carry the snapshot member.

**Checkpoint**: Compute path works from a composition; results are protected from later edits.

---

## Phase 8: User Story 6 - Default shape of a new support (Priority: P2)

**Goal**: a new support is a rectangle, 200 mm × 200 mm.

**Independent Test**: add a support on a new project: Rectangle, 200 mm × 200 mm; an existing circular support stays a circle (check M1).

- [ ] T059 [US6] Confirm check M1 is written in `specs/007-job-composition/quickstart.md` before the change.
- [ ] T060 [P] [US6] Change the default shape in `ui/modern/windows-winui3/Prototype/Pages/SupportsPage.xaml.cs` (line 203) from `new ShapeSpec("Circle", 200, 200, ...)` to Rectangle, 200 mm × 200 mm; the default zone (line 512) stays a circle (FR-001, FR-002).

---

## Phase 9: Polish and cross-cutting

**Purpose**: verification, documentation, records, hand-over.

- [ ] T061 Run `python tools/verify.py --changed` after each series of core changes, and `python tools/verify.py ctest` before the review.
- [ ] T062 Run `python tools/verify.py format-files` and `python tools/verify.py run-vectors-legacy`; run `python tools/verify.py field-matrix` after any change of the format rules.
- [ ] T063 WinUI build for x64 and ARM64, net8 and net10, warnings as errors (quickstart step 4).
- [ ] T064 Run the manual checks M1 to M15 (quickstart section 5); record the results in the verdict notes (no screenshot).
- [ ] T065 Store the drag measurement (T029) as a result record in `docs/implementation/validation/results/007-job-composition/` (submodule); run `python tools/validate_records.py`.
- [ ] T066 Run `python tools/verify.py full` once, for the graphical change; list the screenshots as candidates in the report, commit none without the owner's approval (CLAUDE.md, screenshots).
- [ ] T067 Update `docs/requirements-specification.md`: §2.3 postponed entries for the Legacy and the other Modern UIs (FR-036); §12 flow with the Composition tab; §9.1 composition members of `compute.json`; Annex B revision history.
- [ ] T068 [P] Update `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json` (submodule) with the members of `contracts/compute-json.md` (FR-034), after the owner accepts ADR 0035 (T012).
- [ ] T069 Amendment notes in `docs/implementation/adr/0025-compute-parameters-extension-entry.md` (rule 7) and `docs/implementation/adr/0026-*` (pruning exception), and the owner's acceptance of ADR 0035 (T012) before any merge.
- [ ] T070 Update `specs/007-job-composition/checklists/requirements.md` with the final status and the verdict references.
- [ ] T071 Report to the owner: branch, commits, what is verified and what is not. No merge, no submodule pointer move, and no archive of the spec folder to `docs/implementation/specs/007-job-composition/` without the owner's approval (CLAUDE.md, "When the implementation of a spec is finished").

---

## Dependencies & Execution Order

### Phase dependencies

- **Setup (Phase 1)**: no dependency.
- **Foundational (Phase 2)**: depends on Setup; blocks all user stories.
- **US1 (P1)**: after Foundational. Needed by US2, US3, US4, US5.
- **US2 (P1)**: after US1 (the layout is chosen in the tab). Needed by US4 (the offset).
- **US3 (P1)**: after US1 (a composition exists) and T016 (the shared builder).
- **US4 (P2)**: after US2 (offset), US3 (adjustments and geometry) and T016.
- **US5 (P2)**: after US3 (geometry and adjustments) and T008/T009. Independent of US4.
- **US6 (P2)**: independent of every story; may run at any time after Setup.
- **Polish**: after the stories it verifies.

### Within each story

- Tests (T026, T035, T042, T050) are written and seen to fail before the code they cover.
- Backend before the UI that calls it.
- Shared dialog: T049 (US4) creates the use; T057 (US5) reuses it.

### Parallel opportunities

- Setup: T003 and T004 in parallel.
- Foundational: T006, T007 (tests); T013, T014, T015, T017 (different files).
- US2: T026 (tests) in parallel with T027.
- US3: T035 (tests) with T037 (UI) once T036 is ready in another file.
- US4: T042 (tests) with T044 (UI).
- US5: T050 (tests) with T054 (UI) once T051 is ready.
- US6: T060 can run at any time.

---

## Implementation Strategy

### MVP scope

The first usable increment is **Setup + Foundational + US1 + US2 + US3**: all three P1 stories, which make the tab work end to end. US1 alone creates compositions, but they cannot be placed or edited, so it is not shippable. US6 (one line) can ship with it.

### Incremental delivery

1. Setup and Foundational: the storage is validated; the tab page exists.
2. US1 to US3: the Composition tab is complete.
3. US4 and US5: Compute nails and Compute path use the composition.
4. US6 and Polish: default shape, verification, documentation, hand-over.

---

## Task summary

- Total tasks: 71
- Setup: 5 (T001 to T005)
- Foundational: 13 (T006 to T018)
- US1: 7 (T019 to T025)
- US2: 9 (T026 to T034)
- US3: 7 (T035 to T041)
- US4: 8 (T042 to T049)
- US5: 9 (T050 to T058)
- US6: 2 (T059 to T060)
- Polish: 11 (T061 to T071)
- Parallel tasks marked [P]: 15
