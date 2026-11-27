# Tasks: Composition tab (WinUI 3)

**Input**: `specs/007-job-composition/` (plan.md, spec.md, research.md, data-model.md, contracts/, quickstart.md)

**Branch**: `007-job-composition` (integration branch). Each iteration ends with one `--no-ff` merge into `master`.

**Tests**: included. Constitution principle IV and plan D10 require tests written first and seen to fail before the code they cover.

## Format: `- [x] Txxx [P?] [USn?] description with path`

- `[x]`: done. `[ ]`: to do. `[P]`: parallelisable. `[USn]`: user story (story phases only; here the iterations group tasks by file, so story labels are kept for traceability).

## Execution rules (all iterations)

- **8 sequential iterations**. Each iteration is split into sub-agents that run **in parallel**, each in its own worktree.
- **Sub-agent worktree**: `C:/r/loomora-007-<topic>` on branch `007-<iteration>-<topic>`, created from `007-job-composition`. The documentation repository (submodule `docs/implementation`, there is no `../loomora-docs`): `git -C docs/implementation worktree add C:/r/loomora-docs-<topic> -b 007-<topic> master`.
- **Before any build in a worktree**: initialise the `third_party` submodules, which are empty in a new worktree: `git submodule update --init third_party/zlib third_party/rapidjson third_party/catch2 third_party/clipper2 third_party/nanoflann third_party/triangle`.
- **End of each iteration**: merge the sub-agent branches into `007-job-composition` with `--no-ff`; run the iteration gate on the result; then merge `007-job-composition` into `master` with `--no-ff`. Nothing is committed directly on `master`.
- **Submodule pointer**: `docs/implementation` is not moved in the main repository without the owner's explicit agreement (constitution VI).
- **Commits**: Conventional Commits, English, title 50 characters at most, imperative mood, footer `Co-Authored-By: Claude Haiku 5.5 <noreply@anthropic.com>`.
- **Sub-agents**: Haiku (project memory rule). Final report at most 25 lines.
- **Commands**: `python tools/verify.py --only build,ctest` (one `--only` list, not two targets), `--changed`, `format-files`, `run-vectors-legacy`, `field-matrix`. No `full` and no `all` before iteration 7. WinUI build: msbuild, Release, `-p:TreatWarningsAsErrors=true`, x64 and ARM64, net8 and net10.
- **Manual checks M1 to M15** (quickstart section 5) are run by the owner, or assisted by the owner. A sub-agent does not stand in for them.

## Status at this update

- [x] T001 branch `007-job-composition` created
- [x] T002 documentation submodule initialised (its git repository is present; `../loomora-docs` is absent)
- [x] T004 WinUI baseline: x64 and ARM64, net8 and net10, 0 warnings (run on the worktree `C:/r/loomora-007-baseline`)
- [x] T005 spec, plan, contracts, quickstart and tasks committed (`57aad08`)
- [x] T012 ADR 0035 draft committed in the documentation repository, branch `007-adr-0035` (`5952253`), not merged
- [x] T059 check M1 present in `quickstart.md`
- [x] T003 backend baseline recorded in iteration 1: build PASS, ctest 4/4 (100%), Catch2 `loomora_tests` 799 test cases, 0 failures (branch `007-it1-baseline`, untouched code at `7389629`)

---

## Iteration 1: Setup and checkpoints

**Sub-agents (parallel)**:
- A `007-it1-baseline`: T003 (re-run, after the submodule initialisation above)
- B `007-it1-adr` (documentation repository): T012 (already done, branch merged at iteration end)

**Tasks**:
- [x] T001 Create branch `007-job-composition` from `master`.
- [x] T002 Initialise the documentation submodule.
- [x] T003 Backend baseline: `python tools/verify.py --only build,ctest` on the untouched branch; recorded: build PASS, ctest 4/4, 799 Catch2 test cases, 0 failures. Build directory per worktree (`C:\Users\legar\loomora-build\verify-<hash>`); the build log has 90 warnings, the first three in `third_party/triangle/triangle.c` (not analysed).
- [x] T004 WinUI baseline (4 configurations).
- [x] T005 Commit the spec, plan, contracts, quickstart and tasks (commit before any code).
- [x] T012 Draft ADR 0035 in `docs/implementation/adr/0035-compositions-compute-json.md` (proposed; owner acceptance required before the format merge, FR-034).
- [x] T059 Confirm check M1 exists in `specs/007-job-composition/quickstart.md`.

**Gate**: baseline numbers recorded (T003); ADR draft committed. Then merge into `master`.

---

## Iteration 2: Red (all failing tests in one batch)

**Sub-agents (parallel)**:
- 2a `007-it2-jobs-tests`: T006, T007, T035. Files: `core/tests/jobs/test_jobs.cpp`, `core/tests/format/test_version_skew.cpp`.
- 2b `007-it2-composition-tests`: T026, T011. Files: `core/tests/composition/test_c_api_composition.cpp` (new), `core/tests/CMakeLists.txt`, `core/include/loomora_composition.h` (new), `core/include/loomora.h`, `core/src/c_api_composition.cpp` (stub returning `LOOMORA_ERR_INTERNAL`).
- 2c `007-it2-placement-path-tests`: T042, T050. Files: `core/tests/placement/test_params.cpp`, `core/tests/path/test_c_api_path.cpp`.

**Tasks**:
- [x] T006 [P] Failing validation tests for compositions in `core/tests/jobs/test_jobs.cpp`, quoting the rules of `data-model.md`: ids as decimal strings without leading zero, at most 10 digits; `next_composition_id` greater than every id and never decreasing; name "1 to 256 bytes of UTF-8; unique in the project"; a missing reference keeps the composition with the warning `jobs.composition_incomplete`, no pruning; closed objects refuse unknown members; a non-finite value is refused with a message starting with the field name.
- [x] T007 [P] Failing compatibility test in `core/tests/format/test_version_skew.cpp`: a `compute.json` holding compositions is read and rewritten without changing the compositions (FR-033).
- [x] T035 [P] Failing geometry and adjustment tests in `core/tests/jobs/test_jobs.cpp`, quoting `data-model.md`: zoom 50 to 200; crop width and height at least 16 px and inside the picture; rotation normalised to [0, 360); fit and centring from their closed lists; adjustment ranges of ADR 0025.
- [x] T026 [P] Failing containment tests in `core/tests/composition/test_c_api_composition.cpp` (register the file in `core/tests/CMakeLists.txt`): nails inside; one nail outside refused with field `offset`; nail exactly on the border; NaN offset refused; unknown layout refused with field `layout`; layout of another frame refused; NULL editor gives `LOOMORA_ERR_INVALID`; truncated buffers.
- [x] T011 Declare `loomora_composition_fit_check` in `core/include/loomora_composition.h` (contracts/c-api.md, section 1), include it at the end of `core/include/loomora.h`, and add the stub `core/src/c_api_composition.cpp`. The tree must compile.
- [x] T042 [P] Failing placement tests in `core/tests/placement/test_params.cpp`: `composition_offset_mm` as `[x, y]`, finite, default `[0, 0]`; a non-array, a length other than 2 or a non-finite value refused with field `composition_offset_mm`; zero offset gives the same nails as before.
- [x] T050 [P] Failing path tests in `core/tests/path/test_c_api_path.cpp`: request with `composition`; disagreeing `frame`, `layout` or `image` refused with field `composition`; composition adjustments applied; composition offset shifts the nails; the result JSON carries the snapshot and is unchanged after a later composition edit.

**Gate**: `--only build,ctest` compiles; every new test fails; every existing test passes. **Recorded**: build PASS; ctest 827 cases, 799 existing pass, 28 new fail (8 composition C API, 12 jobs and format, 8 placement and path); `loomora_path` fails only on the new cases.

---

## Iteration 3: Green (backend)

**Sub-agents (parallel)**:
- 3a `007-it3-jobs`: T008, T009, T036, T010. Files: `core/src/jobs/jobs.cpp`, `core/src/jobs/jobs.hpp`, `core/src/c_api_jobs.cpp`.
- 3b `007-it3-fit`: T027, T028, T029. Files: `core/src/composition/fit.hpp`, `core/src/composition/fit.cpp` (new), `core/src/c_api_composition.cpp`.
- 3c `007-it3-placement`: T043. Files: `core/src/placement/params.cpp`, `core/src/placement/outline.cpp`, `core/src/placement/raster.cpp`.
- 3d `007-it3-path` (after 3a is merged into its branch, because the path reads the composition members validated in 3a): T051, T052, T053. Files: `core/src/path/request.hpp`, `request.cpp`, `check.hpp`, `check.cpp`, `job.cpp`.

**Tasks**:
- [x] T008 Composition members in `core/src/jobs/jobs.cpp` and `jobs.hpp`: `compositions`, `next_composition_id`, references (existence and kind), unique names, closed objects, no pruning for compositions (exception of ADR 0035 to ADR 0026). Makes T006 pass.
- [x] T009 Optional `composition` member of `compute_nails` and `compute_path` validated in `core/src/jobs/jobs.cpp` (the id must exist when present).
- [x] T036 Geometry and adjustment rules in `core/src/jobs/jobs.cpp` so that T035 passes.
- [x] T010 Pass the members through in `core/src/c_api_jobs.cpp`: `loomora_jobs_validate` and `loomora_editor_set_compute` keep them unchanged.
- [x] T027 Containment in `core/src/composition/fit.cpp`: each nail, shifted by the offset, lies inside the support outline; tolerance `nail_in_frame_tolerance_mm` of `core/src/format/limits.hpp` (0.01 mm) (FR-011).
- [x] T028 Implement `loomora_composition_fit_check` in `core/src/c_api_composition.cpp`, replacing the stub. Makes T026 pass.
- [x] T029 Measure the drag cost (quickstart step 6) at 200, 2,000 and 20,000 nails; write the threshold of D6 into `specs/007-job-composition/research.md` on the branch.
- [x] T043 Implement `composition_offset_mm` in `core/src/placement/params.cpp`; shift the outline, the exclusions and the raster mapping by minus the offset (D7). Makes T042 pass.
- [x] T051 Parse the `composition` member in `core/src/path/request.hpp` and `request.cpp`; derive `frame`, `layout`, `image` in `check.hpp` and `check.cpp`; refuse a disagreement (D8).
- [x] T052 Apply the offset to the layout nails and outline in `core/src/path/check.cpp`; apply the composition adjustments in `core/src/path/job.cpp`.
- [x] T053 Add the snapshot `{id, offset, geometry, adjustments}` to the result JSON of `core/src/path/job.cpp` (FR-030). Makes T050 pass.

**Gate passed**: `--only build,ctest` build PASS and ctest 4/4 (all cases pass, the composition cases included); threshold of D6 set to 20,000 nails (circle measurement, `research.md`). `format-files`, `run-vectors-legacy` and `field-matrix` run at the gate (see the commit message).

---

## Iteration 4: UI foundations and data access

**Sub-agents (parallel)**:
- 4a `007-it4-stage`: T013. Files: `ui/modern/windows-winui3/Prototype/ImageEditorWindow.xaml(.cs)`, `Prototype/JobStage.xaml(.cs)` (new).
- 4b `007-it4-nav`: T014, T015. Files: `Prototype/Navigation.cs`, `Prototype/ShellWindow.xaml`, `Prototype/Pages/CompositionPage.xaml(.cs)` (new stub).
- 4c `007-it4-target`: T016. File: `Prototype/ImageEditPipeline.cs`.
- 4d `007-it4-jobsentry`: T017, T041, T048, T056. Files: `Session/JobsEntry.cs`, `ui/modern/windows-winui3/Native.cs` (binding of `loomora_composition_fit_check`).
- 4e `007-it4-support`: T060. File: `Prototype/Pages/SupportsPage.xaml.cs`.

**Tasks**:
- [x] T013 Extract the job mode of `ImageEditorWindow` into `Prototype/JobStage.xaml(.cs)`, without change of behaviour; the import mode is unchanged.
- [x] T014 [P] Section "Composition" in the Computation group, between Network and Compute nails: `Prototype/Navigation.cs` and the `NavigationViewItem` (Tag `composition`) in `Prototype/ShellWindow.xaml`.
- [x] T015 [P] Page stub `Prototype/Pages/CompositionPage.xaml(.cs)` with the rail and the stage placeholders of `contracts/ui-composition.md`.
- [x] T016 Shared target builder in `Prototype/ImageEditPipeline.cs`: geometry through `loomora_image_crop_rotate`, then `loomora_image_adjust`. One function, used by Compute nails and Compute path.
- [x] T017 Composition read and write in `Session/JobsEntry.cs` through `loomora_jobs_validate` then `loomora_editor_set_compute`; the binding of `loomora_composition_fit_check` in `Native.cs`. No rule in the UI (constitution II).
- [x] T041 Composition writes in `Session/JobsEntry.cs` do not touch `images.<id>.type` or `mode` (FR-017).
- [x] T048 `compute_nails.composition` and the derived `frame`, `layout`, `image` in `Session/JobsEntry.cs`.
- [x] T056 `compute_path.composition` and the derived members in `Session/JobsEntry.cs`.
- [x] T060 [P] Default shape of a new support: `Prototype/Pages/SupportsPage.xaml.cs` line 203, `ShapeSpec("Circle", 200, 200, ...)` becomes Rectangle, 200 mm × 200 mm; the default zone (line 512) stays a circle (FR-001, FR-002).
- [x] T018 Checkpoint: `--changed` passes for the backend of iteration 3; the WinUI build of T004 still succeeds.

**Gate**: WinUI build for the four configurations, warnings as errors. Then merge into `master`.

---

## Iteration 5: Composition tab

**Sub-agents (parallel; the interface between them is `contracts/ui-composition.md`)**:
- 5a `007-it5-page`: Files: `Prototype/Pages/CompositionPage.xaml(.cs)`.
- 5b `007-it5-stage`: Files: `Prototype/JobStage.xaml.cs`.

**Tasks (5a, page)**:
- [x] T019 Support selector: lists the project supports; layout and image selectors disabled until a support is chosen; "Choose a support to start." when none (FR-005, FR-042).
- [x] T020 Layout selector: only the layouts of the chosen support, read through `Session/LayoutStore.cs` (FR-006).
- [x] T021 Image selector: enabled once a layout is chosen; "Import an image on the Images page first." when the project has none (FR-007, FR-042).
- [x] T022 Name box and "Save composition" button: name required; saved through `JobsEntry`; "Composition saved"; the backend refusal for a duplicate name shown as is (FR-018).
- [x] T023 Large preview: support outline and nails through `Prototype/NailPicture.xaml.cs` and `PlacementPreview.xaml.cs`, picture from the shared builder (FR-004).
- [x] T024 Composition list: select a composition to reopen all its values (FR-019).
- [x] T025 Rename and delete for a composition without results (FR-020).
- [x] T030 x and y number boxes: step 0.1 mm; each value checked by `loomora_composition_fit_check` before it is accepted; refusal text; a value that is not a number keeps the previous one with a message naming the field (FR-009, FR-011, FR-012).
- [x] T033 Default position x 0.0 and y 0.0 mm when a layout is chosen (FR-008); the move to the centre animates only on the choice and is skipped when Windows animation effects are off (FR-041).
- [x] T038 Adjustments panel: brightness, contrast, gamma, blur, threshold (the step turns on when moved), grayscale, invert; written to `composition.adjustments` (FR-014).
- [x] T039 Feed the geometry and the adjustments to the shared builder (T016), so the preview is the picture that Compute nails and Compute path use.
- [x] T040 Guard: composition code never calls `loomora_editor_replace_image` (FR-016).

**Tasks (5b, stage)**:
- [x] T031 Layout drag in `Prototype/JobStage.xaml.cs`: starts on a nail or on the layout outline; checked on each move up to the threshold of T029, on release above it; a refused move keeps the last valid position (FR-010, FR-011).
- [x] T032 Keyboard nudges: arrows 0.1 mm, Shift + arrow 1 mm; reached by Tab in the order of the steps (FR-038).
- [x] T034 Hover readout: nail number and pointer position in mm (`contracts/ui-composition.md`, Stage).
- [x] T037 Picture drag, crop frame drag (edges and corners, minimum 16 px), zoom 50 to 200, rotation slider and quarter-turn buttons, mirror, fit tool (circular frame saved as its bounding square), centring. Stage pixels converted to fractions of the picture on save (FR-013, FR-014, FR-015).

**Gate**: WinUI build for the four configurations. Then merge into `master`.

---

## Iteration 6: Compute nails and Compute path

**Sub-agents (parallel)**:
- 6a `007-it6-computenails`: Files: `Prototype/Pages/ComputeNailsPage.xaml(.cs)`, `Session/ProjectSession.Placement.cs`, `Session/PlacementCheck.cs`.
- 6b `007-it6-computepath`: Files: `Prototype/Pages/ComputePage.xaml(.cs)`, `Session/PathComputationSession.cs`, `Session/ResultItems.cs`, `Session/ProjectSession.ResultExports.cs`.

**Tasks (6a)**:
- [x] T044 Replace the image, support and layout selectors of Compute nails by one composition selector `computenails.composition-combo` with its summary (FR-022).
- [x] T045 Placement input built from the composition: target from the shared builder, grayscale raster at most 4096 px a side, outline, `composition_offset_mm` (FR-023).
- [x] T046 Refusal path: the refusal of `loomora_placement_validate` (field and message) shown; the layout keeps its previous nails; "Generate nails" disabled with its reason when the composition is incomplete (FR-024).
- [x] T047 Store the generated nails as the layout nails, in support-centred coordinates (D1), through `loomora_editor_replace_layout_nails`. The offset is never written into `nails.json`.
- [x] T049 Confirmation before nails used by results are replaced (FR-026), with `Session/DependentsDialog.cs`.

**Tasks (6b)**:
- [x] T054 In Compute path: remove the Edit image for this job button, the image, support and layout selectors; add the composition selector `compute.composition-combo`, its summary and the empty state with computing disabled (FR-027, FR-028).
- [x] T055 `PathComputationSession.cs`: the request carries the composition id only (FR-028).
- [x] T057 Edit or delete of a composition used by results asks for confirmation through `Session/DependentsDialog.cs` (FR-031); nothing deleted before "Delete results".
- [x] T058 [P] Check that `ResultItems.cs` and `ProjectSession.ResultExports.cs` read results that carry the snapshot member.

**Gate**: WinUI build for the four configurations. Then merge into `master`.

---

## Iteration 7: Verification

**Sub-agents (parallel)**:
- 7a `007-it7-verify`: backend checks.
- 7b `007-it7-build`: WinUI build.

**Tasks**:
- [ ] T061 `python tools/verify.py --changed` after the last series of core changes; `--only ctest` before the review.
- [ ] T062 `format-files`, `run-vectors-legacy`; `field-matrix` after any change of the format rules.
- [ ] T063 WinUI build, x64 and ARM64, net8 and net10, warnings as errors.
- [ ] T066 `python tools/verify.py full` once, for the graphical change. Screenshots are listed as candidates in the report; none committed without the owner's approval (CLAUDE.md).
- [ ] T064 Manual checks M1 to M15 (quickstart section 5), run by the owner; results recorded in the verdict notes, no screenshot.

**Gate**: backend and build green; M1 to M15 recorded by the owner. Then merge into `master`.

---

## Iteration 8: Documentation and closure

**Sub-agents (parallel)**:
- 8a `007-it8-docs` (documentation repository): T068, T069, T065.
- 8b `007-it8-main`: T067, T070.

**Tasks**:
- [ ] T068 Update `specs/002-loomora-file-format/contracts/schemas/compute.schema.json` in the documentation repository with the members of `contracts/compute-json.md` (FR-034), once the owner has accepted ADR 0035.
- [ ] T069 Amendment notes in `adr/0025-compute-parameters-extension-entry.md` (decision 7) and in the pruning decision of `adr/0026-*`; ADR 0035 status changed to accepted only by the owner.
- [ ] T065 Store the drag measurement (T029) in `validation/results/007-job-composition/` of the documentation repository; run `python tools/validate_records.py`.
- [ ] T067 Update `docs/requirements-specification.md`: §2.3 postponed entries for the Legacy and other Modern UIs (FR-036); §12 flow with the Composition tab; §9.1 composition members of `compute.json`; Annex B revision history.
- [ ] T070 Update `specs/007-job-composition/checklists/requirements.md` with the final status and the verdict references.
- [ ] T071 Report to the owner: branch, commits, what is verified and what is not. No submodule pointer move, and no archive of the spec folder to `docs/implementation/specs/007-job-composition/`, without the owner's approval (CLAUDE.md).

**Gate**: ADR 0035 accepted by the owner (FR-034) before the schema is merged into the documentation repository; then merge into `master`.

---

## Dependencies

- Iteration N+1 starts after the merge of iteration N into `master`.
- Within an iteration, sub-agents run in parallel; 3d waits for 3a (same iteration, merged into its branch first).
- Iteration 5 needs iteration 3 (fit check, jobs validation) and iteration 4 (stage, builder, JobsEntry).
- Iteration 6 needs iterations 3 and 5.

## MVP

The first usable increment is iterations 1 to 5: the Composition tab works end to end. Iteration 6 connects Compute nails and Compute path. US6 (task T060) can be part of iteration 4.

## Task summary

- Total: 71 tasks, all accounted for in the 8 iterations.
- Per iteration: 1: 7; 2: 7; 3: 11; 4: 10; 5: 16; 6: 9; 7: 5; 8: 6.
- Done so far: iterations 1 to 6 closed (T001 to T012, T026, T027 to T029, T035, T036, T042, T043, T050 to T053, T059 and the T006 to T010 group). Remaining: iterations 7 to 8.
