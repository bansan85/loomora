# Tasks: Nails wizard (zones, compositions and fills)

**Input**: `specs/011-nails-wizard/` (spec.md, plan.md, research.md, data-model.md, contracts/, quickstart.md) and ADR 0044 (`docs/implementation/adr/0044-nail-sets-zone-and-composition.md`)

**Prerequisites**: plan.md (required), spec.md (required), research.md, data-model.md, contracts/

**Execution**: each task of an iteration is run by a sub-agent in its own worktree and branch, created from `master` at the start of the iteration (branch `feat/nails-wizard-<task id in lower case>`, for example `feat/nails-wizard-t002`). The tasks of one iteration run in parallel. T001 is run by the current agent in the worktree `../loomora-nails-wizard`, branch `feat/nails-wizard`. No task asks the user to validate a document.

**Merges (owner authorisation, 2026-12-10)**: the owner authorises the merges of this spec without further validation. At the end of each iteration, the agent merges every branch of that iteration into `master` with `--no-ff`: first the docs branches into the docs repository `master` (then the docs submodule pointer of the main repository moves to that merge commit), then the code branches into the main repository `master`. Then the agent removes each merged worktree, its submodules and its branches. The owner also authorises in advance the removal of the worktrees and of their branches, once they are merged. The removal follows the project procedure: first deinitialise and remove the submodules of the worktree (`git submodule deinit -f --all`, then their working folders and `.git/worktrees/<name>/modules`), check that no unmerged or unpushed work remains, then `git worktree remove` without `--force`. Branches are deleted only when merged.

**Tests**: written first, inside the task that implements the behaviour (constitution IV). Tests are not run in iterations 1 and 2. They run only in iteration 3, as ordered by the owner.

## Iterations

Each iteration runs after the previous one is complete. Tasks inside one iteration run in parallel: no two of them edit the same file, and no task of an iteration needs the output of another task of the same iteration. Where a dependency existed, the dependent steps are grouped into one task.

| Iteration | Tasks | Mode | Runs tests |
|---|---|---|---|
| 1 | T001 | sequential (one task) | no |
| 2 | T002 to T010 | parallel (nine tasks) | no |
| 3 (last) | T011, T012 | parallel (two tasks, disjoint scopes) | yes, exhaustive |

No validation or test-run task is placed before iteration 3, so none blocks an implementation task.

## Fixed names (used by several tasks in iteration 2)

These names are the contract between parallel tasks. A task uses them exactly as written. If a task must change one, it does so only in its own file and the change is reported in its final report.

### A. Fill tokens

The fill is the pair (placement token, contours flag). `data-model.md` lists `grid` as a placement token. The code has no such token: the grid fill is `mesh` with `contours` false (ADR 0033 point 6). Use the pair below everywhere.

| Fill (UI) | Placement token | `mesh.contours` | Dependent on the picture |
|---|---|---|---|
| `outline` | `outline` | not applicable | no |
| `grid` | `mesh` | `false` (or absent for a photograph) | no |
| `edge` | `edge` | not applicable | yes |
| `density` | `density` | not applicable | yes |
| `motif` | `motif` (spec 010) | not applicable | yes |
| `mesh` (grid following the contours) | `mesh` | `true` | yes |

For `mesh`, an absent `contours` member means `true` for a solid shape and `false` for a photograph (ADR 0033 point 6).

### B. Picture kinds and allowed fills (`core/src/placement/fill_rules.hpp`, created by T002)

```text
enum class PictureKind { kPhotograph, kSolidShapes, kNone };
enum class FillKind { kOutline, kGrid, kEdge, kDensity, kMotif, kMeshContours };
bool fill_allowed(PictureKind picture, FillKind fill);        // table of contracts/nails-format.md section 2
bool fill_is_dependent(FillKind fill);                        // kEdge, kDensity, kMotif, kMeshContours
const char *fill_refusal_reason(PictureKind picture, FillKind fill);   // "a fill needs a picture" or
                                                                       // "the picture is not solid shapes"
```

### C. Session interface (`ui/modern/windows-winui3/Session/NailsSession.cs`, created by T007)

```csharp
namespace Loomora.WinUI.Session;

internal sealed record ZoneSummary(int Id, string Name, int FrameId, double OffsetXmm, double OffsetYmm, int UseCount);
internal sealed record CompositionSummary(int Id, string Name, int FrameId, int LayoutId, int? ImageId, string Fill, bool Dependent);
internal sealed record FillAvailability(string Fill, bool Allowed, string Reason, bool Dependent);
internal sealed record FillRunResult(bool Succeeded, string Report, IReadOnlyList<LoomoraNail> Nails, bool Stored);
internal sealed record SaveResult(bool Succeeded, string Message);

internal sealed class NailsSession
{
    IReadOnlyList<ZoneSummary> ZonesOf(int frameId);
    IReadOnlyList<CompositionSummary> CompositionsOf(int frameId);
    // pictureType: "photograph", "solid_shapes" or "none"; one entry per fill of section A, in the order of section A
    IReadOnlyList<FillAvailability> FillsFor(string pictureType);
    // Dependent fill: Nails are kept in memory, Stored is false. Zone-only fill: nails are stored in the zone, Stored is true.
    Task<FillRunResult> RunFillAsync(CompositionDraft draft, CancellationToken ct);
    Task<SaveResult> SaveZoneAsync(ZoneDraft draft, CancellationToken ct);
    Task<SaveResult> SaveCompositionAsync(CompositionDraft draft, CancellationToken ct);
    Task<SaveResult> DeleteZoneAsync(int layoutId, CancellationToken ct);   // refused while a composition uses it
}

internal sealed record ZoneDraft(int? Id, int FrameId, string Name, string Shape, double WidthMm, double HeightMm,
                                 double OffsetXmm, double OffsetYmm, double MinDistanceMm);
internal sealed record CompositionDraft(int? Id, int FrameId, int LayoutId, int? ImageId, double OffsetXmm, double OffsetYmm,
                                        string Fill, string DensityMethod, string MotifPattern, double GridSpacingMm,
                                        int Count, double DiameterMm, double MinDistanceMm, double Brightness);
```

`LoomoraNail` is the struct of `ui/modern/windows-winui3/Native.cs` (line 147) that `LayoutReadNails` fills. `Shape` takes `"rectangle"`, `"circle"` or `"file"`.

### D. Automation ids (`tests/ui/automation-ids.md`, used by the page in T008 and the scenarios in T009)

All ids of the Nails page start with `nails.`. The old prefixes `layouts.`, `composition.` and `computenails.` are removed.

| Element | Id |
|---|---|
| navigation item | `shell.nav-nails` |
| add button | `nails.add-button` |
| list of compositions | `nails.composition-list` |
| list of zones | `nails.zone-list` |
| step button 1 to 5 | `nails.step-1` to `nails.step-5` |
| back, next | `nails.back-button`, `nails.next-button` |
| support option | `nails.support-option-a`, `nails.support-option-b` |
| zone option | `nails.zone-option-<zone id>`, `nails.zone-option-new` |
| picture option | `nails.picture-option-photograph`, `nails.picture-option-solid`, `nails.picture-option-none` |
| zone shape option | `nails.shape-option-rectangle`, `nails.shape-option-circle`, `nails.shape-option-file` |
| zone width, height | `nails.zone-width-number`, `nails.zone-height-number` |
| zone offset | `nails.zone-offset-x-number`, `nails.zone-offset-y-number` |
| brightness | `nails.brightness-slider` |
| fill option | `nails.fill-option-outline`, `nails.fill-option-grid`, `nails.fill-option-edge`, `nails.fill-option-density`, `nails.fill-option-motif`, `nails.fill-option-mesh` |
| density method option | `nails.density-option-blue`, `nails.density-option-voronoi`, `nails.density-option-poisson` |
| motif pattern option | `nails.motif-option-hatching`, `nails.motif-option-triangulation` |
| grid spacing | `nails.grid-spacing-number` |
| count, diameter, minimum distance | `nails.count-number`, `nails.diameter-number`, `nails.min-distance-number` |
| generate, save | `nails.generate-button`, `nails.save-button` |
| storage note, summary, zone note | `nails.storage-text`, `nails.summary-text`, `nails.zone-note-text` |
| refusal reason, run report | `nails.refusal-text`, `nails.report-text` |

### E. Refusal codes (created by T002, read by T005 and T009)

| Code | Condition |
|---|---|
| `jobs.composition_required` | a dependent fill has no composition |
| `jobs.nails_not_allowed` | a `nails` member is present on a dependent fill |
| `jobs.fill_not_allowed` | the fill is not allowed for the picture kind (section B) |
| `jobs.zone_in_use` | a zone is deleted while a composition uses it |

---

## Iteration 1: setup (sequential)

- [X] T001 Create the worktree and the feature state in `../loomora-nails-wizard`. Report: `motif: present` (`core/src/c_api_placement.cpp` contains the motif method). Steps, in this order:
  1. From the main checkout, run `git worktree add ../loomora-nails-wizard -b feat/nails-wizard master`.
  2. In the worktree, run `git -c protocol.file.allow=always submodule update --init docs/implementation`.
  3. Copy `specs/011-nails-wizard/` from the main checkout into the worktree at the same path. Do not commit.
  4. Copy `docs/implementation/adr/0044-nail-sets-zone-and-composition.md` and the index line of ADR 0044 from `docs/implementation/adr/README.md` into the worktree's submodule at the same paths. Do not commit.
  5. Create the branch `docs/nails-wizard` in the worktree's `docs/implementation` submodule. Do not commit.
  6. Check that the Motif placement of spec 010 exists in the worktree: `grep -n "motif" core/src/c_api_placement.cpp`. Write the result in the report of T001: `motif: present` or `motif: absent`. Tasks T008 and T009 read this result.

  Files: worktree root, `docs/implementation/` (submodule), `specs/011-nails-wizard/`.

## Iteration 2: implementation (parallel)

Every task of this iteration is `[P]`: it edits only the files it names. Each task writes its tests first, in the files it names, then the code. No task runs a build or a test.

- [X] T002 [P] [US1] [US2] [US3] [US4] Implement the fill rules and the storage checks of the composition. Test files first: create `core/tests/placement/test_fill_rules.cpp` (table of section B, all cases of contracts/nails-format.md section 2) and add cases to `core/tests/jobs/test_jobs.cpp` for the four codes of section E. Then code: create `core/src/placement/fill_rules.hpp` and `core/src/placement/fill_rules.cpp` (interface of section B). In `core/src/jobs/jobs.cpp`, function `check_compute_nails`: refuse a dependent fill without `composition` (`jobs.composition_required`), refuse a `nails` member on a dependent fill (`jobs.nails_not_allowed`), refuse a fill the picture kind does not allow (`jobs.fill_not_allowed`, reason from `fill_refusal_reason`). In the layout delete path of `core/src/format/project_editor.cpp` and `core/src/c_api_project_edit.cpp` (whichever deletes a layout), refuse the deletion while a composition of `compute.json` uses the layout (`jobs.zone_in_use`). Keep C++11 (constitution I). Do not change the C API signatures (constitution II). `core/CMakeLists.txt` needs no edit: `placement/*.cpp` is globbed.

- [X] T003 [P] [US1] [US2] Test the shared zone and the determinism of the picture-dependent nails. Create `core/tests/composition/test_shared_zone_offset.cpp`: two compositions that share one zone with offsets, check that the nails of each equal the zone nails shifted by its offset (ADR 0035 point 4). Create `core/tests/placement/test_fill_determinism.cpp`: the same picture, settings and seed give identical nails on two runs; a picture whose pixels differ gives different nails for `density`. Write the tests first. Change code only if a test shows that the existing code does not do this: then fix it in `core/src/composition/fit.cpp` or `core/src/placement/density.cpp`, the file the test points to. Do not run the tests.

- [ ] T004 [P] [US1] [US2] Update the format schemas and the file checker for ADR 0044. Test first: create `tools/test_check_loomora_nails.py` with one case per row of `contracts/nails-format.md` section 1 (dependent fill without composition, dependent fill with a `nails` member, zone-only fill with a composition is accepted, mesh with contours on a photograph is refused). Then change `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json`: `composition` required for placements `edge`, `density`, `motif` and `mesh` with `contours` true; `nails` not allowed for those placements. Change `docs/implementation/specs/002-loomora-file-format/contracts/schemas/layout.schema.json`: the `nails` member is documented as zone-only. Then change `tools/check_loomora.py` so that it applies the same rules. Do not regenerate `core/tests/format/field_matrix.json` here (iteration 3).

- [ ] T005 [P] [US4] Test the refusals of values that the Nails page shows. Create `core/tests/placement/test_nails_refusals.cpp`: a count of 4 is refused with the range 5 to 100,000; a minimum distance of 0 is refused; a zone with no nail inside the shape gives the reason "no nail of the layout lies in the shape"; a motif step outside 1 to 100 mm is refused with the reason of spec 010 (skip the motif case when `motif: absent` in T001). Write the tests first. Change code only where the reason text is missing: in `core/src/placement/params.cpp`, the function that refuses the value.

- [ ] T006 [P] [US5] Test that Compute path uses the nails it is given. Add cases to `core/tests/path/test_c_api_path.cpp` (already registered by glob): a path job built from a nail list uses exactly that list, and a nail list that differs in one nail gives a different job. Write the tests first. No code change expected: the path request takes its nails from the caller (plan R1). If a test fails, fix the path request reader in `core/src/path/request.cpp` and report it.

- [ ] T007 [P] [US1] [US2] [US5] Implement the session layer of the Nails page. Create `ui/modern/windows-winui3/Session/NailsSession.cs` with the exact names of section C. Each method calls the existing native functions through `PlacementRun.cs`, `LayoutStore.cs`, `CompositionFit.cs`, `JobsEntry.cs` and `ProjectSession.Placement.cs`. In `LayoutStore.cs`: write nails only for a zone-only fill. In `PlacementRun.cs`: return the nails of a dependent fill in memory with `Stored` false. In `JobsEntry.cs`: a Compute path request takes the in-memory nails of a dependent composition. Keep every existing public signature of these files, because `PositioningPage`, `WorkshopPage`, `PrintExport.cs` and `PlacementCheck.cs` call them. No new test file (UI tests are scenarios, task T009). Do not change the C API.

- [ ] T008 [P] [US1] [US2] [US3] [US4] Build the Nails page and remove the three old pages. Create `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml`, `NailsPage.xaml.cs`, `NailsPage.Stage.cs` (stage, reusing `Prototype/JobStage.xaml.cs`) and `NailsPage.Fills.cs` (fill list from `FillsFor`, parameters of the chosen fill). Use the automation ids of section D exactly. The page holds no rule of placement: availability, refusals and storage come from `NailsSession` (contracts/nails-page.md). The motif fill is enabled only when T001 reported `motif: present`; otherwise it is disabled with the reason "needs the Motif placement of spec 010". In `Prototype/Navigation.cs`, keep one section with tag `nails` in the Computation part, and remove the sections `layouts`, `composition` and `computenails`. In `Prototype/ShellWindow.xaml`, keep one `NavigationViewItem` with id `shell.nav-nails`. Delete `Prototype/Pages/LayoutsPage.xaml`, `LayoutsPage.xaml.cs`, `CompositionPage.xaml`, `CompositionPage.xaml.cs`, `CompositionPage.Geometry.cs`, `CompositionPage.List.cs`, `CompositionPage.Position.cs`, `ComputeNailsPage.xaml`, `ComputeNailsPage.xaml.cs`. Delete `Prototype/Pages/CompositionStage.cs` and `Prototype/FieldRules.cs` only if no remaining file references them (check with grep, and report the result). No test file: the scenarios are task T009.

- [ ] T009 [P] [US1] [US2] [US3] [US4] Rewrite the UI scenarios for the Nails page. Delete the scenarios that test the removed pages: every file of `tests/ui/scenarios/` whose name starts with `layouts-`, `composition-`, `compute-nails-`, and the nails scenarios `nails-outline-200.json`, `nails-refused-values.json`, `nails-report-texts.json`. Create `tests/ui/scenarios/nails-zone-shared.json` (US1 acceptance 1 and 2), `nails-density-recomputed.json` (US2 acceptance 1 and 3), `nails-fill-availability.json` (US3, the four acceptance scenarios), `nails-refusals.json` (US4), `nails-compute-path-source.json` (US5). Each scenario uses only the ids of section D. Update `tests/ui/automation-ids.md` to the ids of section D, and `tools/gen_ui_scenarios.py` to generate the new scenarios and not the removed ones. Remove the references to removed ids in `tests/ui/matrix-values.json` if present. Write the scenarios first (they are the tests). The motif scenario is generated only when T001 reported `motif: present`.

- [ ] T010 [P] Update the documents that describe the nail screens. In `docs/requirements-specification.md` (main repository), replace the wording of §2.2 about the nail layouts, the composition and the compute nails by the Nails page of spec 011, and state the fills by their UI names of section A. In the worktree's `docs/implementation` submodule, add to `specs/005-nail-generation/contracts/ui-generate-nails.md` and to `specs/007-job-composition/contracts/ui-composition.md` a first line "Superseded by spec 011 (ADR 0044) for the nail pages." Do not commit. Do not remove the files.

## Iteration 3: validation (last, parallel, exhaustive)

Both tasks run after every task of iteration 2 is complete. Their file scopes do not overlap. Each one runs the complete tests of its scope, and fixes a failure only inside its scope. A failure outside the scope is written in the final report with its exact message, and the task does not wait for it.

- [ ] T011 [US1] [US2] [US3] [US4] [US5] Exhaustive run of the core and tools tests, and iterative fix. Scope of the fixes: `core/src/`, `core/tests/`, `tools/`, `docs/implementation/specs/` (schemas). Steps:
  1. Coverage check of the core and tools requirements: FR-007, FR-008, FR-009, FR-010, FR-011, FR-012, FR-013, FR-014, FR-015, FR-016, FR-017, FR-018, FR-019, FR-020, FR-021 of `spec.md`. For each one, name the test that covers it. For each FR without a test, add the test to `core/tests/` or `tools/test_*.py`, run it with the rest, and report it.
  2. Regenerate `core/tests/format/field_matrix.json` with `python tools/gen_field_matrix.py`.
  3. Run the complete battery: `python tools/verify.py all`. Then `ctest` in the build directory (all test executables: `loomora_tests`, `loomora_format_selftest`, `loomora_selftest`), `python tools/run_vectors.py`, `python tools/check_loomora.py` on the fixtures, and `python -m unittest discover -s tools -p "test_*.py"`.
  4. For each failure in scope, fix the code and run the failing test again. Repeat until every test of the scope passes. Report each fix with its file.
  5. Write the outcome of each command in the final report, with the exact failing message for any failure left.

- [ ] T012 [US1] [US2] [US3] [US4] [US5] Exhaustive run of the UI tests, and iterative fix. Scope of the fixes: `ui/modern/windows-winui3/`, `tests/ui/`, `tools/gen_ui_scenarios.py`. Steps:
  1. Coverage check of the UI requirements: FR-001 to FR-006, FR-013 (display), FR-014 (save display), FR-019 (refusal display), FR-022 of `spec.md`. For each one, name the scenario that covers it. Add a scenario in `tests/ui/scenarios/nails-*.json` for each FR without one, and report it.
  2. Run `python tools/gen_ui_scenarios.py --check`. Fix the generator or the scenarios until it passes.
  3. Build the Modern UI with Visual Studio (`ui/modern/windows-winui3`), run `python tools/verify.py ui-project` and `python tools/verify.py ui-logic`.
  4. Run every UI scenario: `python tools/run_ui_tests.py` with no argument (all scenarios), not only the nails ones.
  5. For each failure in scope, fix the page, the session or the scenario and run the failing scenario again. Repeat until every scenario passes. Report each fix with its file.
  6. Write the outcome of each command in the final report, with the exact failing message for any failure left.

---

## Dependencies & Execution Order

- Iteration 1 (T001) runs first. It is the only sequential step.
- Iteration 2 (T002 to T010) starts after T001. The tasks run in parallel. Their file scopes are disjoint; the fixed names of sections A to E are the only shared interface.
- Iteration 3 (T011, T012) starts after every task of iteration 2 is complete. The two tasks run in parallel, on disjoint scopes.
- Motif tasks (T005 part, T008 motif button, T009 motif scenario) depend on the state reported by T001. They are skipped and reported when `motif: absent`. They do not block other tasks.

## Parallel example: iteration 2

```text
Run together after T001:
  T002 core fill rules and storage checks        (core/src/placement, core/src/jobs, core/src/format)
  T003 shared zone and determinism tests          (core/tests/composition, core/tests/placement)
  T004 schemas and file checker                   (docs submodule schemas, tools/check_loomora.py)
  T005 refusal tests                              (core/tests/placement/test_nails_refusals.cpp, core/src/placement/params.cpp)
  T006 path nails source tests                    (core/tests/path/test_c_api_path.cpp)
  T007 session layer                              (ui/.../Session)
  T008 Nails page and removal of old pages        (ui/.../Prototype)
  T009 UI scenarios and automation ids            (tests/ui, tools/gen_ui_scenarios.py)
  T010 documents                                  (docs/requirements-specification.md, submodule contracts 005 and 007)
```

## Implementation Strategy

- MVP: the core rules of T002 and the shared zone of T003 (User Story 1 and 2 at the core level). The page (T008) is not needed to show that zone-only nails are shared and dependent nails are not stored.
- Full delivery: all nine tasks of iteration 2, then the two validation tasks of iteration 3.
- No task waits for a test run. Failures found in iteration 3 are fixed in that iteration, or reported in its final report when outside its scope.

## Notes

- A task that writes a test does not run it (constitution IV).
- Old files: no task converts them and no task checks that they still open (owner decision, ADR 0044 point 6).
- Motif: its contract belongs to spec 010. These tasks only use it (research R8).
