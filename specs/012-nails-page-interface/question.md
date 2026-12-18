# Questions: spec 012 implementation

Each entry gives the question, the recommendation and the choice. A line marked `[x]` carries the owner's answer. A line marked `[ ]` has no answer: the orchestrator took the recommendation when it was needed.

- [ ] Q1 (iteration 1, T004): Section 12 of `docs/requirements-specification.md` still describes the five-step Nails wizard, and no task updates it. Should it be rewritten for the six tabs of spec 012 before the docs branch is merged? Why it matters: after the merge the requirements would contradict the Nails page, and CLAUDE.md requires the docs to change with the code.
  - A (Recommended): rewrite section 12 for the six tabs, and add an Annex B entry, in the same docs branch before the merge.
  - B: leave section 12 for a later spec and record it as a known gap.
  - C: remove the Nails text from section 12 and point to spec 012.
  - Taken: A (no answer).

- [ ] Q2 (iteration 1, T004): The postponed Nails rows of section 2.3 say "Not yet planned", while section 15 gives a phase for these UIs. Which phase should the rows show? Why it matters: CLAUDE.md says a function planned for a later phase is listed in section 2.3 with its phase.
  - A (Recommended): use the phases of section 15: Phase 3 for Linux, Apple, Android and Windows MAUI, Phase 7 for Windows legacy (Win32) and Web.
  - B: keep "Not yet planned" and change section 15 to match.
  - C: keep "Not yet planned" and add a note under section 15 that the phases are not set for the Nails page.
  - Taken: A (no answer).

- [ ] Q3 (iteration 1, T004): The CSV coordinates row added to the Windows Modern table of section 2.3 needs the same disabled entry in `Unavailable.cs`, which T007 does not list. Should T007 cover that file? Why it matters: CLAUDE.md requires every disabled function to be listed in section 2.3 and in the code.
  - A (Recommended): extend T007 to `Unavailable.cs`, with the same reason text.
  - B: leave the file out, and report the gap.
  - C: give it a separate task in iteration 3.
  - Taken: A (no answer).

- [ ] Q4 (iteration 1, T004): The Impact table of `spec.md` places the nail screen wording in section 2.2. It is in section 12. Should the Impact row be corrected? Why it matters: T004 and the reviewers would look in the wrong section.
  - A (Recommended): correct the Impact row in the progress commit at the end of iteration 1.
  - B: leave the row as it is.
  - C: correct it at the end of the whole implementation.
  - Taken: A (no answer).

- [ ] Q5 (iteration 1, T001): The spec counts the composition name in Unicode characters (256 at most). `compute.schema.json` describes the name limit as bytes, "as the other names", while its `maxLength` 256 counts characters. Which unit does the name rule use? Why it matters: T002 writes the 256 and 257 character tests, and T006 changes the check in `core/src/jobs/jobs.cpp`.
  - A (Recommended): characters, as the owner accepted in the analysis of spec 012. The `maxLength` keyword of the schema counts characters, so the schema needs no change. The description text of the schema still says bytes; it is a known mismatch for a later format change.
  - B: bytes, as the schema text says. Changes the wording of FR-023 and of the contract, and the tests of T002 for 256 and 257 characters.
  - C: characters for the check, and a schema description change in `docs/implementation`. This is a format change, and it needs its own spec.
  - Taken: A (no answer).

- [ ] Q6 (iteration 1, T001): Today a duplicate composition name is refused with the code `jobs.value`. The spec requires the code `composition.duplicate_name` for the Save message. Which code should the duplicate refusal use? Why it matters: a caller that matches `jobs.value` for duplicates would stop matching, and the existing test "compositions: a name is 1 to 256 bytes of UTF-8" in `core/tests/jobs/test_jobs.cpp` (line 1471 in the T002 report) changes.
  - A (Recommended): use `composition.duplicate_name` for the duplicate refusal, change that test to the new code, and report the change in the T006 report.
  - B: keep `jobs.value` for the duplicate refusal, and let the UI map the message from the field `name` and the reason text.
  - C: keep `jobs.value` in the core and add `composition.duplicate_name` as an extra code for the same case. Not possible with one refusal per call, so this is listed only to show that it was rejected.
  - Taken: A (no answer).

Decided without question (orchestrator):
- Field of the duplicate and empty-name refusals: `compositions.<id>.name`, as the existing refusals use (T001 answer C).
- The name rule reads the candidate text given to `loomora_jobs_validate`. The UI passes the whole compute.json, so the duplicate check covers all compositions of the project. The sentence in T006 that says "the compute.json of the editor" is corrected accordingly (T001 answer E).
- Fit key: an optional key of the placement parameters JSON, not a new member of `loomora_placement_input` (T001 answer 1). It keeps old callers working.
- Nails Size slider: writes `geometry.zoom` and the crop from the same edit, because the picture build ignores the zoom (T001 answer 3). Given to T007.
- `Unavailable.cs` gets the CSV row (Q3, option A).
- The name unit and the code of Q5 and Q6 apply to the other files too. T006 changes `core/tests/jobs/test_jobs.cpp` (the test named in Q6). T009 changes the name line of `tools/gen_field_matrix.py` (lines 188 and 189, `maxBytes` becomes characters) before it regenerates `field_matrix.json`, because the generator still declares bytes (T002 report).
- The UI passes the nailing area to placement as the `shape` member of the parameters JSON, not as a resolved polyline. `loomora_shape_resolve` is y down, the placement frame is y up (T002 report). Given to T007.
- T003 left the Nails UI scenarios and the wizard ids as the contract gives them. The nailing-area-in-use delete refusal lost its scenario, so T009 must cover it in the core tests, and the stage checks stay owner checks in `quickstart.md`.
- `tests/ui/matrix-values.json` is unchanged: its `nails.*` entries are format field names, still true under spec 012 (T003 report). Accepted.
- Delete composition shows no confirmation dialog, because the spec names none (T003 decision 4). Accepted.
- The seven regenerated files of the UI worktree (`compute-engine-*`, `open-*`, `roundtrip-matrix`) differ from HEAD only in line endings. They are not in the branch and are discarded with the worktree.

- [ ] Q7 (iteration 1, T003): Four scenarios outside T003's list still use wizard ids: `compute-path-unsaved.json` (16 references), `large-project.json` (8), `support-layouts-workshop-colour.json` (11) and `workshop-unsaved.json` (12). Who updates them? Why it matters: the runner would fail on them after iteration 2.
  - A (Recommended): T009 updates them to the ids of the contract, as part of its step 2 gap work, because T009 owns the whole suite.
  - B: a separate task in iteration 3, run by its own worktree in parallel with T009. This risks two agents on the same test folder.
  - C: delete the four scenarios and their coverage. This loses coverage of the Compute path and of the workshop, which the spec still needs.
  - Taken: A (no answer).

- [ ] Q8 (iteration 1, T003): The disabled entries of the shape and fill lists (CSV coordinates, Motif and Grid following the contours on a photograph) and their reasons cannot be tested by the runner, because dropdown entries have no automation id. How should the page expose them? Why it matters: SC-004 and FR-017 require each disabled control to show its reason.
  - A (Recommended): give each shape, fill and picture entry its own automation id, so the runner checks the disabled state and the reason text.
  - B: keep these checks as owner checks in `quickstart.md`, as T003 does now.
  - C: add runner support for finding disabled combo items by their accessible name.
  - Taken: A (no answer). T007 must set the automation ids on the items of the three lists.

- [ ] Q9 (iteration 1, T003): The page uses automation ids that the contract's section 2 does not list (the add and remove buttons of the lists, the nailing area delete, the Next and Back buttons, the stage zoom, and the refusal text). Should the contract list them? Why it matters: the contract is the reference for T007 and for the scenarios.
  - A (Recommended): add them to section 2 of `contracts/nails-page.md` in the iteration 1 progress commit, so the contract lists every id that a test uses.
  - B: keep the contract as it is, and let T003's `automation-ids.md` be the only list of the extra ids.
  - C: remove the extra ids from the tests, and check their behaviour by name only.
  - Taken: A (no answer).

- [ ] Q10 (iteration 2, T005): The circular fit writes "no picture" as luma 255, but density reads `rho = (1 - s) + s * darkness`, so a masked pixel still gets density and the outer nails are still placed there. `test_circular_fit_masks_outside_ellipse` will fail. Who makes the outside of the ellipse produce no nails? Why it matters: the spec says the pixels outside the ellipse count as no picture (research R4), and the test requires it.
  - A (Recommended): iteration 3, T009 step 4 (its owner rule: fix the failures in `core/src/placement/`) adds a no-picture plane to `Raster`, and makes `density.cpp`, `edges.cpp` and `singular.cpp` read it. The failing test drives the change.
  - B: after placement, remove the nails whose centre lies outside the ellipse. This is smaller, but the density is then wasted outside the disc and the count of nails falls.
  - C: clip the stage in the UI only. This breaks constitution II (no rule in the UI), so it is listed only to show that it was rejected.
  - Taken: A (no answer). T009 receives this in its step 4.

- [ ] Q11 (iteration 2, T005): `run_motif` and `read_motif_request` do not read the `fit` key, so a circular fit on a motif request is ignored. Should the motif path honour it? Why it matters: the crop to the support is a picture setting, and the motif fill is offered on the same page.
  - A (Recommended): yes, in iteration 3 T009 step 4, the motif path reads `fit` through the same parser, and uses the same mask.
  - B: refuse a `fit` key on a motif request with a field refusal, and let the UI disable the circular option for the motif fill.
  - C: leave it ignored and record it as a known gap.
  - Taken: A (no answer). T009 receives this in its step 4.

- [ ] Q12 (iteration 2, T005): The docs contract of spec 005 (`contracts/c-api-placement.md`, Check and Run name rules, and the new `fit` key) still describes the per-frame rule. Who updates it, and when? Why it matters: constitution VIII says the docs of the implementation live in the submodule and must agree with the code.
  - A (Recommended): a new docs task T011 in iteration 3, run in its own worktree with its own docs branch, writes only the docs submodule. It runs in parallel with T008 to T010, which do not touch the docs.
  - B: leave it for the owner, and record the gap in the final report.
  - C: update it at the end of the whole implementation.
  - Taken: A (no answer). T011 is added to `tasks.md` in the iteration 2 progress commit.

- [ ] Q13 (iteration 2, T006): `test_composition_name_is_free_after_delete_is_stored` (`core/tests/format/test_composition_name.cpp`, lines 249 to 259) expects a candidate without composition 1 to be refused while composition 1 is stored in the editor. The candidate-only rule of the spec accepts it. Which rule does the duplicate check use? Why it matters: the spec says that after a deletion is stored, the name is free, and a stored-aware check would refuse the very deletion it has to accept.
  - A (Recommended): the candidate-only rule. The UI sends the whole compute.json, so the candidate holds every composition. Change the test and its header (lines 3 to 6) to this rule, and report the change, in T009 step 4.
  - B: also compare with the stored compute.json. This needs the stored names in `ItemIds` (`core/src/jobs/jobs.hpp`) and in `ids_of` (`core/src/c_api_jobs.cpp`), which are outside T006, and it refuses the deletion described above.
  - C: keep the test and the core as they are, so the test stays red. Not advised.
  - Taken: A (no answer). T009 receives this in its step 4.

- [ ] Q14 (iteration 2, T007): `JobStage` forces the crop to Rectangular, so the stage never shows the disc that the circular fit uses. The placement does get the fit. Should the stage show the disc? Why it matters: quickstart step 3 expects the disc on the stage.
  - A (Recommended): the Nails page passes its crop fit to `JobStage`, so the stage shows the disc. This touches `JobStage.xaml.cs`, which T009 gets in its scope for this change only.
  - B: the stage keeps the rectangle, and the gap is recorded in the final report.
  - C: remove the disc step from quickstart. This removes a check the owner asked for, so it is listed only to show that it was rejected.
  - Taken: A (no answer). T009 receives this in its step 4.

- [ ] Q15 (iteration 2, T007): The stage preview copy is 600 px (`ImageEditPipeline.PreviewMaxSide`), while research R5 and contract section 3.4 set 512 px. Which size does the Nails page use? Why it matters: the benchmark of T008 measures 512 px, so the page must use the same size.
  - A (Recommended): the Nails page uses 512 px for its preview copy. Other pages keep their size.
  - B: keep 600 px, and change research R5 and contract section 3.4 to match, then re-measure the benchmark.
  - C: change `PreviewMaxSide` for every page. This changes pages outside spec 012.
  - Taken: A (no answer). T009 receives this in its step 4.

- [ ] Q16 (iteration 2, T007): The fill dropdown and the New nailing area entry show letter or plus tiles, not drawn previews. The task asked for thumbnails. Is that acceptable for this version? Why it matters: the spec asks for thumbnails in the lists, and a drawn preview of a fill needs a core preview that does not exist yet.
  - A (Recommended): accept the letter tiles for the fill dropdown and the plus tile for New nailing area in this version, and record the deviation in the final report.
  - B: draw a fill preview with the existing shape path for each fill, which needs a new core call in iteration 3.
  - C: drop the thumbnails from the fill dropdown, which goes against the spec.
  - Taken: A (no answer). Recorded as a deviation in the final report.

Decided for T009 (orchestrator, from the T007 report): `tests/ui/automation-ids.md` is updated to the ids that T007 wrote and without the removed wizard ids; the core is checked to read the `shape` member of the placement parameters for a nailing area; the text "Fill set to Outline" is checked against the native fill-check reason (it should read "needs solid shapes").

Decided for T011 (orchestrator): the three spec 005 texts that still scope the nailing area name to the frame (FR-002 and two lines of `data-model.md`) follow the project scope, in the same docs branch (T011b). Decided for the final check: the format stores the crop as `geometry.fit` (`compute.schema.json`), while the placement reads a top-level `fit` in the parameters JSON (T011 report). After the iteration 3 merge, the orchestrator checks that the Nails page writes the same value to both.

- [ ] Q17 (iteration 3, T010): The field matrix generator (`tools/gen_field_matrix.py`) predates the 2026-12-11 schema commits. It has no `compositions` block, and its `jobs.compute_nails` block describes members that `compute.schema.json` no longer has. Should T009 bring the generator fully up to date before it regenerates `field_matrix.json`? Why it matters: changing only the name unit (lines 188 and 189) fixes the two lines that no longer match T005 and T006, but leaves the stale block.
  - A (Recommended, taken): change only the unit of the two name lines, regenerate, and record the stale block as a known gap in the final report and in `test-coverage.md`. The composition name rule is still proved by `core/tests/format/test_composition_name.cpp`.
  - B: rewrite the generator's `JOBS_SCHEMA` from `compute.schema.json`, add the composition and nailing area name rows, and regenerate. This is a larger change, and it reaches outside spec 012.
  - C: stop the regeneration and leave `field_matrix.json` as it is. This leaves two lines that disagree with the rules, so it is listed only to show that it was rejected.
  - Taken: A (no answer). Sent to T009 in its step 4 (e).

- [ ] Q18 (iteration 3, T009): Two Catch2 cases of `core/tests/placement/test_c_api.cpp` (lines 508 and 956) say that a name used by a layout of another frame is refused, but they name the chosen layout, which `name_rule` skips by design. Which one changes? Why it matters: the rule must let a layout keep its own name when it is saved again.
  - A (Recommended, taken): change the test setup, so that the name comes from a different layout than the chosen one. The rule stays as the contract states it.
  - B: change `name_rule` to count the chosen layout too. This refuses every save of an edited layout, so it is rejected.
  - C: delete the two cases. Not allowed: a test is never deleted to pass.
  - Taken: A (no answer). Sent to the continuation of T009.

- [ ] Q19 (iteration 3, T009): `loomora_shape_resolve` refuses the token `free` with -21, while `data-model.md` lists it among the eleven tokens. Which one changes? Why it matters: `free` is a shape the user can pick in the Nailing area tab.
  - A (Recommended, taken): fix the resolver in `core/src/shape` so that `free` resolves, as the data model says.
  - B: remove `free` from the data model and from the page. This is a format change, and it reduces the shapes the spec promised.
  - C: leave it refused and report it. The test stays red, so it is listed only to show that it was rejected.
  - Taken: A (no answer). Sent to the continuation of T009.

- [ ] Q20 (iteration 3, T009): Several Nails UI scenarios fail on the Windows UI runner: disabled tabs have no reason text, the crop radio and the density and motif radios are not found, disabled shape and size fields are not found, and a runner error appears. Who changes what? Why it matters: SC-004 and FR-017 need the reasons, and the ids are the contract's.
  - A (Recommended, taken): the page changes to match the contract, and a scenario changes only where it contradicts the contract. Each change is reported.
  - B: mark the failing scenarios as owner checks in `quickstart.md`, and report them as not automated.
  - C: change the scenarios to the page as it is. This weakens them, so it is rejected.
  - Taken: A (no answer). Sent to the continuation of T009.

- [ ] Q21 (iteration 3, T009): The scenario `large-project` was not run (over an hour in the ui-full suite). Should it run in the final check? Why it matters: the owner asked for the whole suite to run exhaustively.
  - A (Recommended, taken): run it once in the continuation, with a time limit, and report its result as it is.
  - B: report it as not run, and let the owner decide.
  - C: skip the check. Not allowed.
  - Taken: A (no answer).

- [ ] Q22 (iteration 3, T009 continuation): `nails-name-rename-delete` fails at step 11 in every run, and `nails-fill-dropdown` fails in 2 of 4 runs. The cause is the runner: `UiTest/Peers.cs` line 204 expands the Fill ComboBox before its items exist, and WinUI throws "Value does not fall within the expected range." Where should the fix go? Why it matters: both scenarios cover FR-018 and FR-023 to FR-024, so they must pass reliably.
  - A (Recommended, taken): fix the runner. Wait, with a bounded timeout, until the combo has its items, then expand it. Then rerun both scenarios four times, and the full battery.
  - B: change the scenarios to select the fill without expanding first. This hides a runner fault rather than fixing it.
  - C: mark both scenarios as known flaky. Not allowed: the owner asked for green.
  - Taken: A (no answer).

- Decided from the T009 continuation report (orchestrator): F5 keeps the core reason "a fill needs a picture" and the page writes "needs a picture" when no picture is chosen, otherwise the native "needs solid shapes". The seven new radio ids are added to `contracts/nails-page.md` section 2 and to `tests/ui/automation-ids.md`. The build writes deliverable records into the docs submodule of the worktree (`validation/deliverables/`); they are not committed, as CLAUDE.md requires for evidence, and go with the worktree.

- [ ] Q23 (iteration 3, T009c): `nails-name-rename-delete` still fails in every run, at steps 27, 37 and 44: `expect nails.composition-list contains "<name>"` reads "" because the list has no selected item. The page clears the selection after each list refresh, and `UiTest/Peers.cs` reads only the selected item of a selection list. Which change fixes it? Why it matters: the scenario covers the rename and delete of FR-024 and the list after a save, and the check itself is right.
  - A (Recommended, taken): the runner reads the row texts of a selection list that has no selection, as it already does for plain lists. Reads with a selection keep their meaning. Then run the scenario four times, and the whole battery, to check that the other scenarios that read lists still pass.
  - B: replace the three `contains` checks with `expect_list` row checks in `nails-name-rename-delete.json`. This is equally valid, and it changes only this scenario.
  - C: keep the last saved or renamed composition selected after Back. This changes the page behaviour, which the spec does not ask for.
  - Taken: A (no answer). The owner's approval was not requested: this is test tooling, and the choice follows the recommendation, as the rules of this run say. Sent to a new continuation of T009.

- [ ] Q24 (iteration 3, T009e): `compute-opacity` fails at step 13 with and without commit 30456621, so the runner change is not its cause. The scenario and the page name (`ComputePage.xaml` line 416, commit 1060a2ad, and the scenario of c0f713bb) are both on master, so the failure predates spec 012. The TextBlock has a static accessible name, "Value not saved", so the runner reads that name instead of the message. Which fix? Why it matters: a static name on a text that changes hides the message from a screen reader too, so the page is at fault, not only the runner.
  - A (Recommended, taken): change the page: remove the static accessible name from the problem TextBlock, so its content is its name, and make the runner read the text of a TextBlock when it has no name. Then run `compute-opacity` and the whole battery.
  - B: change only the runner to read the text of a TextBlock. This hides the page defect from the tests.
  - C: record it as a known failure that predates spec 012, and leave the suite red. Not allowed: the owner asked for green.
  - Taken: A (no answer). Sent to a continuation of T009.

Known, reported without a question: the `std` check is skipped on this host (no g++). The Motif notice reads "Motif a fill needs a picture.", which must become a clear sentence, for example "Fill set to Outline. Motif needs a picture." (FR-019).
- Also from T010, recorded as a known gap, not a question: `compute.schema.json` and `tools/check_loomora.py` do not constrain `layouts.<id>.shape.shape` to the eleven tokens. The core and the UI enforce them. Format change, for the format review at the end.
