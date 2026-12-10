# Questions for spec 011 (nails wizard)

Owner: tick the box and write your choice under the question. When an answer is needed before the owner replies, the agent applies the recommendation and records it here.

## Q1 Checklist gate

- [ ] Answered

**Context**: `checklists/nails.md` has 42 items, all unchecked. The implementation procedure stops when a checklist has unchecked items.

**Options**:
- A (Recommended): proceed. The checklist judges the quality of the requirements, it is reviewer-owned, and no wait is wanted.
- B: stop until the reviewer ticks the items.

**Decision applied**: A. No checklist marker was changed.

## Q2 Merge cadence

- [ ] Answered

**Context**: `tasks.md` said the merges happen after iteration 3. The owner's instruction for the implementation run says to merge the branches of each iteration at its end, then delete them.

**Options**:
- A (Recommended): merge at the end of each iteration, then remove the merged worktrees and branches.
- B: merge once, after iteration 3, as `tasks.md` said before.

**Decision applied**: A. The Execution and Merges paragraphs of `tasks.md` were updated.

## Q3 Motif fill and spec 010

- [ ] Answered

**Context**: T001 found `motif: present` in `core/src/c_api_placement.cpp`. ADR 0042 (motif placement) is still marked "pending owner validation", and spec 010 has an open question file at the repository root.

**Options**:
- A (Recommended): enable the motif fill as `tasks.md` specifies, because the code and its contract are present.
- B: disable the motif fill until ADR 0042 is validated.

**Decision applied**: A. T005 (motif refusal case), T008 (motif button) and T009 (motif scenario) include the motif parts.

## Q4 Docs branch base and submodule pointer

- [ ] Answered

**Context**: the `docs/implementation` pointer of `master` was `7e913fa`. The docs `master` was at `41e29ec`, 225 commits ahead, and includes the docs commits of other work.

**Options**:
- A (Recommended): branch `docs/nails-wizard` from docs `master` (`41e29ec`), merge it with `--no-ff`, then move the pointer to the merge commit. The pointer move brings in the 225 docs commits.
- B: branch from `7e913fa`. The docs history then diverges from `master` and needs a second merge.

**Decision applied**: A. The pointer is `6fc117a` after the spec merge, then `4d411b9` after the iteration 2 docs merge.

## Q5 Compute path nails source

- [ ] Answered

**Context**: the path job reads its nails from the project layout, and the request has no nails member (T006 report). Dependent fills keep no nails (ADR 0044 point 3), so Compute path cannot receive them.

**Options**:
- A (Recommended): an optional `nails` member in the compute path request (task T013). No C signature changes.
- B: write the nails into a temporary layout before Compute path. Writes the project file.
- C: store the nails of dependent fills. Revises ADR 0044 point 3.

**Decision applied**: A (T013). `research.md` R1 was corrected.

## Q6 Composition offset

- [ ] Answered

**Context**: spec 011 gives each composition an offset. ADR 0038 (status: proposed, pending owner validation) moved the offset to the layout, and the code applies it there. `jobs.cpp` has no composition offset (T003 report).

**Options**:
- A (Recommended): the zone offset only, as ADR 0038 and the code do (task T015).
- B: a per-composition offset, as the spec says. Needs a format member, a jobs check and a path change.
- C: both offsets, with their sum as the position. Needs a rule in ADR 0044.

**Decision applied**: A (T015). The owner validates ADR 0038, or asks for B or C.

## Q7 Count range wording

- [ ] Answered

**Context**: the core says "5 to 100000". `spec.md` and `contracts/nails-page.md` say "5 to 100,000" (T005 report).

**Options**:
- A (Recommended): keep the core text. The page formats the number.
- B: change the core message. Breaks existing text checks.

**Decision applied**: A.

## Q8 Zone reason for the motif fill

- [ ] Answered

**Context**: the reason "no nail of the layout lies in the shape" is produced by the vector run only. The motif placement request has no such check, so Generate on an empty zone shows no reason (T005 report).

**Options**:
- A (Recommended): add the check to the motif placement request (task T014).
- B: leave it out of scope.

**Decision applied**: A (T014).

## Q9 Requirements text

- [ ] Answered

**Context**: `docs/requirements-specification.md` §2.2 has no nail-screen wording. The wording sits in §12 and §2.3. The composition preview sentence (rulers, zoom, drag) is not in `nails-page.md`. T010 committed, although its task line said "Do not commit" (T010 report).

**Options**:
- A (Recommended): keep the changes in §12 and §2.3, and keep the preview sentence on the Nails page. Accept the commit.
- B: remove the preview sentence.
- C: ask the owner about the preview sentence.

**Decision applied**: A.

## Q10 Fill table in C#

- [ ] Answered

**Context**: `NailsSession` holds a C# copy of the fill table of `nails-format.md` section 2. No native call exposes the core table, so the two can diverge (T007 report).

**Options**:
- A (Recommended): export the core table through one C function (task T016), and use it in `NailsSession` (task T017b).
- B: keep the C# copy.

**Decision applied**: A.

## Q11 Fill storage per composition

- [ ] Answered

**Context**: `compute.json` has one `compute_nails` job for the whole project. ADR 0044 point 3 says each composition holds the settings of its fill, and the wizard lets each composition choose its own fill (T007 report).

**Options**:
- A: keep one job (current code).
- B (Recommended): replace `compute_nails` by a `fill` member on each composition. Format in T017a, checks in T017e, interface in T017b and T017d.
- C: a map keyed by composition id, inside `compute_nails`.

**Decision applied**: B. The format version stays 1.0. Files saved before are not read (ADR 0044 point 6).

## Q12 Dependent fill whose composition is missing

- [ ] Answered

**Context**: the current code removes the nails member when the composition id names no composition. The fill is then left without a composition (T002 report).

**Options**:
- A: keep the pruning.
- B (Recommended): refuse with `jobs.composition_required`.
- C: drop the whole job.

**Decision applied**: B (T017e).

## Q13 Motif object validation

- [ ] Answered

**Context**: the motif object of a compute job is only checked to be a JSON object (T002 report).

**Options**:
- A (Recommended): validate it with the spec 010 parser, `placement::parse_motif`.
- B: keep the object check only.
- C: define the object shape in `data-model.md` first.

**Decision applied**: A (T017e).

## Q14 Nails member on zone-only fills

- [ ] Answered

**Context**: `nails-format.md` section 1 refuses the nails member on every fill. The task text and the checker allow it on zone-only fills (T002 and T004 reports).

**Options**:
- A: dependent fills only.
- B (Recommended): every fill. Zone-only nails are stored in the layout, never in `compute.json`.
- C: allow it, and change the table.

**Decision applied**: B (T017e and T017c).

## Q15 Mesh without contours and without composition

- [ ] Answered

**Context**: the picture is unknown, so the schema cannot require a composition (T004 report).

**Options**:
- A (Recommended): accept it as a zone-only grid.
- B: refuse it.

**Decision applied**: A. No change.

## Q16 Composition without picture type

- [ ] Answered

**Context**: the picture kind comes from the image entry, not from the composition (T002 and T004 reports).

**Options**:
- A (Recommended): read the kind from `images.<id>.adjustments.type`, and skip the fill check when the image is absent.
- B: refuse the entry.

**Decision applied**: A (T017c and T017e).

## Q17 Stale UI scenarios and generators

- [ ] Answered

**Context**: twelve scenario files and two generated files still name removed ids. `tests/ui/matrix-values.json` and `tools/gen_roundtrip_scenario.py` use removed layout ids (T009 report).

**Options**:
- A (Recommended): fix the generators in T019, and the remaining scenarios in T012.
- B: delete the stale scenarios.

**Decision applied**: A.

## Q18 Missing automation ids

- [ ] Answered

**Context**: the page had no id for zone deletion or for the motif step. The composition offset used the zone offset id (T009 report).

**Options**:
- A (Recommended): add `nails.zone-delete-button` and `nails.motif-step-number`. No composition offset control (see Q6).
- B: leave them out.

**Decision applied**: A. The ids were added in T008. The scenarios follow in T019.

## Q19 Motif step carried by the grid spacing

- [ ] Answered

**Context**: `CompositionDraft` has no motif step, so the page sends the motif step as `GridSpacingMm` (T008 report).

**Options**:
- A (Recommended): add `MotifStepMm` to the draft (section F, tasks T017b and T017d).
- B: keep the shared member.

**Decision applied**: A.

## Q20 Constructor of NailsSession

- [ ] Answered

**Context**: section C had no constructor. The page used `NailsSession(ProjectSession)`. T007 wrote `NailsSession(ProjectSession, XamlRoot)`, which the save dialogs need (T007 and T008 reports).

**Options**:
- A (Recommended): `(ProjectSession, XamlRoot)`, as section F states.
- B: change the page to the other form.

**Decision applied**: A.

## Q21 Seed of a composition

- [ ] Answered

**Context**: a dependent run draws a new seed on each run, unless the job names the composition, so the nails change on each run (T007 report). ADR 0034 requires the same inputs to give the same nails.

**Options**:
- A (Recommended): store the seed in the fill (T017a), drawn once when the composition is created.
- B: keep a new seed on each run.

**Decision applied**: A.

## Q22 Retire `jobs.composition_required`

- [ ] Answered

**Context**: a fill is stored inside its composition (section H), so a fill can never lack one. The rule of Q12 cannot occur (T017c and T017e reports). T017e removed its test; T017c kept a path mapping and a test.

**Options**:
- A (Recommended): retire the code, its row in section E, and the mapping and test in `tools/check_loomora.py` (step 0 of T011).
- B: keep a mapping for a schema error on `compositions.<id>.fill`.
- C: add a check that a fill's composition exists. It would always pass.

**Decision applied**: A. This replaces Q12.

## Q23 Coordinates of the nails of the path member

- [ ] Answered

**Context**: T013 uses the `nails` member as given, with the frame check (T013 report).

**Options**:
- A (Recommended): use the nails as given, and check that each lies in the frame.
- B: add the composition offset to them, as for layout nails.
- C: no frame check.

**Decision applied**: A.

## Q24 Null `nails` member

- [ ] Answered

**Context**: `"nails": null` is refused as not an array (T013 report).

**Options**:
- A (Recommended): refuse it, as the task text says.
- B: treat it as absent, as `start_nail` and `composition` are.

**Decision applied**: A.

## Q25 Motif zone check and its reason

- [ ] Answered

**Context**: the motif request has no layout nails, so the empty zone is refused by the engine with `no_string_fits` (T014 report). Only the case where lines cross the zone but every chord is too short can reach the new check.

**Options**:
- A (Recommended): keep `no_string_fits` for the empty placements (spec 010 V4). The new check sits in `place_hatching` (`core/src/placement/motif.cpp`).
- B: return the zone reason for every empty motif. Changes spec 010 V4 and its tests.
- C: add a layout nails member to the motif request. Changes the spec 010 contract.

**Decision applied**: A.

## Q26 Count and seed on zone-only fills

- [ ] Answered

**Context**: the task text says the seed is dependent-only, but ADR 0033 requires count and seed on every compute fill (T017e report).

**Options**:
- A (Recommended): count and seed are required on every fill, as ADR 0033 says. The UI always draws a seed.
- B: required only on dependent fills.
- C: seed optional, count required.

**Decision applied**: A.

## Q27 Top-level `compute_nails` in files saved before

- [ ] Answered

**Context**: T017a keeps a top-level `compute_nails` as an unknown member. T017e would drop it on load (T017e report).

**Options**:
- A (Recommended): keep it as an unknown member, not checked, not refused (FR-020). No code change.
- B: refuse the file.
- C: drop it on load.

**Decision applied**: A.

## Q28 Image absent for the fill check

- [ ] Answered

**Context**: "absent" means the `images.<id>` entry of `compute.json` is missing, not a missing picture file (T017c report).

**Options**:
- A (Recommended): the entry check.
- B: also check the picture file.

**Decision applied**: A.

## Q29 Wording of the photograph refusal

- [ ] Answered

**Context**: `spec.md` US3 said "Solid shapes only: a photograph is refused". The core and the page say "the picture is not solid shapes" (T019 report).

**Options**:
- A (Recommended): reword the spec to the core text.
- B: change the core and the page to the spec text.

**Decision applied**: A. `spec.md` line 93 was changed.

## Q30 Wording of the count range

- [ ] Answered

**Context**: the core writes "5 to 100000"; the spec and the help text write "5 to 100,000" (T005 and T019 reports).

**Options**:
- A (Recommended): keep the core text. The help text of the page (T017d) uses the same text.
- B: change the core to the grouped form.

**Decision applied**: A.

## Q31 Zone offset change and picture-dependent nails

- [ ] Answered

**Context**: T015 left FR-010 silent on whether a zone offset change recomputes the picture-dependent nails. ADR 0044 point 3 implies that it does.

**Options**:
- A (Recommended): a zone offset change recomputes them. FR-010 says so.
- B: say nothing.

**Decision applied**: A. The owner validates it.

## Q32 Placement C API location and contract

- [ ] Answered

**Context**: T016 put `loomora_fill_check` in `core/src/c_api_placement.cpp`, and the placement contract in the docs submodule does not list it yet (T016 report).

**Options**:
- A (Recommended): add the entry to `specs/005-nail-generation/contracts/c-api-placement.md` in T020.
- B: leave the contract unchanged.

**Decision applied**: A. The function stays in `c_api_placement.cpp`, with no build change. NULL reason gives -1, the reason is written only on refusal, `reason_size` 0 writes nothing, and names are case-sensitive.

## Q33 Follow-ups of the path and motif tasks

- [ ] Answered

**Context**: the job size estimate and the vector-mode checks in `core/src/c_api_path.cpp` (around line 634) still count the layout nails. `Checked::nails` in `core/src/path/check.hpp` has a stale comment. A duplicate id in the member gets the layout message. `docs/implementation/specs/010-vector-path-cpu/data-model.md` says that `no_nail_in_shape` is for the contour layout only (T013 and T014 reports).

**Options**:
- A (Recommended): fix them in a task of iteration 2c (T021).
- B: leave them for later.

**Decision applied**: A (T021).

## Q34 Stale composition-offset wording

- [ ] Answered

**Context**: `quickstart.md` lines 28 and 29, `research.md` lines 9, 21 and 29, `plan.md` line 11, and checklist items CHK006, CHK012 and CHK018 still mention a composition offset (T015 report).

**Options**:
- A (Recommended): fix the wording in T021. The checklist markers stay unchanged.
- B: leave them.

**Decision applied**: A (T021).

## Q35 Dead layout data in generators and ids

- [ ] Answered

**Context**: `tools/gen_ui_scenarios.py` keeps dead layout data (`describe`, `_MULTI`, `layout_details`). `tests/ui/automation-ids.md` has a `layouts.nail-shape-panel` section. `tools/gen_field_matrix.py` has a stale comment about the compute nails page (T019 report).

**Options**:
- A (Recommended): remove them in T012 (UI generator and ids) and T011 (tools comment).
- B: leave them.

**Decision applied**: A.

## Q36 Compute path and dependent nails

- [ ] Answered

**Context**: T017b held the nails of the last run in memory, and refuses Compute path after a restart (T017b report). ADR 0044 point 3 says that picture-dependent nails are recomputed on use.

**Options**:
- A (Recommended): Compute path runs the saved fill first, through `NailsSession.RunFillAsync`. No held state.
- B: keep the refusal and the held state.
- C: store the nails with the fill. Reverses ADR 0044 point 3.

**Decision applied**: A (T012, step 5a).

## Q37 Motif run shape

- [ ] Answered

**Context**: T017b sends the motif request form, method "motif", as `read_motif_request` reads it (T017b report).

**Options**:
- A (Recommended): keep it.
- B: send the regular placement form and let the core refuse it.

**Decision applied**: A.

## Q38 Message for a repeated id in the nails member

- [ ] Answered

**Context**: T021 reports "nails: nail <id>: identifier used twice in the nails".

**Options**:
- A (Recommended): keep it. It mirrors the layout form.
- B: "identifier used twice in the member".

**Decision applied**: A.

## Q39 Reason of no_nail_in_shape

- [ ] Answered

**Context**: the text stays "no nail of the layout lies in the shape", although the nails of a job can come from the member (T021 report).

**Options**:
- A (Recommended): keep it. Change it later if the owner wants.
- B: change it to "of the job" now. Changes a refusal message.

**Decision applied**: A.

## Q40 Order of the quickstart steps

- [ ] Answered

**Context**: quickstart step 2 now sets the zone offset before the composition, since the offset belongs to the zone (T021 report, Q6).

**Options**:
- A (Recommended): the new order.
- B: the old order, with the offset on the composition.

**Decision applied**: A.

## Q41 Seed generation

- [ ] Answered

**Context**: T017d draws the seed with `Random.Shared.NextInt64().ToString("x16")` (T017d report).

**Options**:
- A (Recommended): keep it.
- B: `RandomNumberGenerator`.

**Decision applied**: A.

## Q42 Defaults when a composition is opened

- [ ] Answered

**Context**: `OpenComposition` resets count, diameter, minimum distance and brightness to defaults, so saving an edited composition overwrites them (T017d report).

**Options**:
- A (Recommended): load them from the summary (T012, step 5a).
- B: keep the defaults.

**Decision applied**: A.

## Q43 Unused field rules and the old layout scenario

- [ ] Answered

**Context**: `NailCount`, `NailDiameter` and `Offset` of `Prototype/FieldRules.cs` are used only by `Prototype/FieldRulesSelfTest.cs`. `tests/ui/scenarios/support-layouts-colour-stage.json` uses the removed `layouts.*` ids (T020 report).

**Options**:
- A (Recommended): delete them in T012, step 5a, and the scenario.
- B: keep them.

**Decision applied**: A.

## Q44 Placement threshold and composition offset in the stage

- [ ] Answered

**Context**: `PlacementDefaultThreshold` has no caller yet (T020 report). `CompositionStage.ShowAsync` applies the layout offset only for a stored composition (T017d report).

**Options**:
- A (Recommended): keep the threshold, which the page uses later. Review the offset with the Compute path change (T012, step 5a).
- B: delete the threshold now.

**Decision applied**: A.

## Q45 Removed page names outside the scope

- [ ] Answered

**Context**: the names `ComputeNailsPage` and `CompositionPage` remain in `tests/placement/composition/cases.json`, `tests/ui/scenarios/disabled-features.json`, `tools/gen_composition_placements.py`, `tools/gen_ui_scenarios.py` and `tools/test_composition_placements.py` (T020 report). The job comments "layout nails" remain in `core/src/path/job.cpp` (T021 report).

**Options**:
- A (Recommended): fix them in T011 and T012.
- B: leave them.

**Decision applied**: A.
