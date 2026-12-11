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
| 2 | T002 to T010 | parallel (nine tasks), done | no |
| 2b | T013, T014, T015, T016, T017a, T017c, T017e, T019 | parallel (eight tasks, disjoint scopes), done | no |
| 2c | T017b, T017d, T020, T021 | parallel (four tasks, disjoint scopes), done | no |
| 3 | T011, T012 | parallel (two tasks, disjoint scopes), done | yes, exhaustive (validation) |
| 4 | T022, T024, T025 | parallel (three tasks, disjoint scopes), done | no |
| 5 | T026, T027, T028 | parallel (three tasks, disjoint scopes), done | no |

Iterations 2b and 2c were added after iteration 2, following the reports of its tasks (`question.md`, Q5 to Q35). Iteration 2b starts after the merge of iteration 2, and iteration 2c after the merge of 2b.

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
| `jobs.composition_required` | retired (Q22): a fill is stored in its composition, so it cannot lack one |
| `jobs.nails_not_allowed` | a `nails` member is present on a dependent fill |
| `jobs.fill_not_allowed` | the fill is not allowed for the picture kind (section B) |
| `jobs.zone_in_use` | a zone is deleted while a composition uses it |

---

### F. Session interface v2 (`NailsSession.cs`, changed by T017b, used by T017d)

Replaces the constructor and the records of section C. The other members of section C stay.

```csharp
internal sealed class NailsSession
{
    public NailsSession(ProjectSession session, XamlRoot xamlRoot);   // replaces the constructor of section C
}

// OffsetXmm and OffsetYmm are removed: the offset belongs to the zone (ADR 0038).
// MotifStepMm is the motif step in millimetres, 1 to 100 (spec 010). GridSpacingMm is used by the grid only.
// Seed is 16 lower-case hexadecimal digits (ADR 0034). The page draws it once, when a composition is created.
internal sealed record CompositionDraft(int? Id, int FrameId, int LayoutId, int? ImageId, string Fill, string DensityMethod,
                                        string MotifPattern, double GridSpacingMm, double MotifStepMm, int Count,
                                        double DiameterMm, double MinDistanceMm, double Brightness, string Seed);

internal sealed record CompositionSummary(int Id, string Name, int FrameId, int LayoutId, int? ImageId, string Fill, bool Dependent,
                                          int Count, double DiameterMm, double MinDistanceMm, double Brightness, string Seed);
```

`FillsFor` takes its availability from section G, not from a C# table.

### G. Native fill check (C function created by T016, declared in `Native.cs` by T016)

```c
int loomora_fill_check(const char *picture_type, const char *fill, char *reason, size_t reason_size);
```

- `picture_type`: `photograph`, `solid_shapes` or `none`. `fill`: the UI names of section A (`outline`, `grid`, `edge`, `density`, `motif`, `mesh`).
- Returns 1 when the fill is allowed, 0 when it is refused. On refusal the reason text is written to `reason`, NUL-terminated and truncated to `reason_size`. Returns -1 for a NULL argument or an unknown name.
- The rule is the one of `fill_allowed` (section B). `mesh` is the grid following the contours, so it is refused on a photograph.

### H. Storage of the fills (`compute.json`, format in T017a, checks in T017e)

- The member `compute_nails` is removed from `compute.json`.
- Each entry of `compositions` gets a member `fill`: an object holding the members that `compute_nails` had, except `frame`, `layout`, `image`, `composition` and `computed_name`. `fill.seed` is required for a dependent fill.
- The refusal codes keep their names (section E). Their field path is `compositions.<id>.fill` for the three fill codes and `compositions.<id>` for `jobs.zone_in_use`.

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

- [X] T004 [P] [US1] [US2] Update the format schemas and the file checker for ADR 0044. Test first: create `tools/test_check_loomora_nails.py` with one case per row of `contracts/nails-format.md` section 1 (dependent fill without composition, dependent fill with a `nails` member, zone-only fill with a composition is accepted, mesh with contours on a photograph is refused). Then change `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json`: `composition` required for placements `edge`, `density`, `motif` and `mesh` with `contours` true; `nails` not allowed for those placements. Change `docs/implementation/specs/002-loomora-file-format/contracts/schemas/layout.schema.json`: the `nails` member is documented as zone-only. Then change `tools/check_loomora.py` so that it applies the same rules. Do not regenerate `core/tests/format/field_matrix.json` here (iteration 3).

- [X] T005 [P] [US4] Test the refusals of values that the Nails page shows. Create `core/tests/placement/test_nails_refusals.cpp`: a count of 4 is refused with the range 5 to 100,000; a minimum distance of 0 is refused; a zone with no nail inside the shape gives the reason "no nail of the layout lies in the shape"; a motif step outside 1 to 100 mm is refused with the reason of spec 010 (skip the motif case when `motif: absent` in T001). Write the tests first. Change code only where the reason text is missing: in `core/src/placement/params.cpp`, the function that refuses the value.

- [X] T006 [P] [US5] Test that Compute path uses the nails it is given. Add cases to `core/tests/path/test_c_api_path.cpp` (already registered by glob): a path job built from a nail list uses exactly that list, and a nail list that differs in one nail gives a different job. Write the tests first. No code change expected: the path request takes its nails from the caller (plan R1). If a test fails, fix the path request reader in `core/src/path/request.cpp` and report it.

- [X] T007 [P] [US1] [US2] [US5] Implement the session layer of the Nails page. Create `ui/modern/windows-winui3/Session/NailsSession.cs` with the exact names of section C. Each method calls the existing native functions through `PlacementRun.cs`, `LayoutStore.cs`, `CompositionFit.cs`, `JobsEntry.cs` and `ProjectSession.Placement.cs`. In `LayoutStore.cs`: write nails only for a zone-only fill. In `PlacementRun.cs`: return the nails of a dependent fill in memory with `Stored` false. In `JobsEntry.cs`: a Compute path request takes the in-memory nails of a dependent composition. Keep every existing public signature of these files, because `PositioningPage`, `WorkshopPage`, `PrintExport.cs` and `PlacementCheck.cs` call them. No new test file (UI tests are scenarios, task T009). Do not change the C API.

- [X] T008 [P] [US1] [US2] [US3] [US4] Build the Nails page and remove the three old pages. Create `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml`, `NailsPage.xaml.cs`, `NailsPage.Stage.cs` (stage, reusing `Prototype/JobStage.xaml.cs`) and `NailsPage.Fills.cs` (fill list from `FillsFor`, parameters of the chosen fill). Use the automation ids of section D exactly. The page holds no rule of placement: availability, refusals and storage come from `NailsSession` (contracts/nails-page.md). The motif fill is enabled only when T001 reported `motif: present`; otherwise it is disabled with the reason "needs the Motif placement of spec 010". In `Prototype/Navigation.cs`, keep one section with tag `nails` in the Computation part, and remove the sections `layouts`, `composition` and `computenails`. In `Prototype/ShellWindow.xaml`, keep one `NavigationViewItem` with id `shell.nav-nails`. Delete `Prototype/Pages/LayoutsPage.xaml`, `LayoutsPage.xaml.cs`, `CompositionPage.xaml`, `CompositionPage.xaml.cs`, `CompositionPage.Geometry.cs`, `CompositionPage.List.cs`, `CompositionPage.Position.cs`, `ComputeNailsPage.xaml`, `ComputeNailsPage.xaml.cs`. Delete `Prototype/Pages/CompositionStage.cs` and `Prototype/FieldRules.cs` only if no remaining file references them (check with grep, and report the result). No test file: the scenarios are task T009.

- [X] T009 [P] [US1] [US2] [US3] [US4] Rewrite the UI scenarios for the Nails page. Delete the scenarios that test the removed pages: every file of `tests/ui/scenarios/` whose name starts with `layouts-`, `composition-`, `compute-nails-`, and the nails scenarios `nails-outline-200.json`, `nails-refused-values.json`, `nails-report-texts.json`. Create `tests/ui/scenarios/nails-zone-shared.json` (US1 acceptance 1 and 2), `nails-density-recomputed.json` (US2 acceptance 1 and 3), `nails-fill-availability.json` (US3, the four acceptance scenarios), `nails-refusals.json` (US4), `nails-compute-path-source.json` (US5). Each scenario uses only the ids of section D. Update `tests/ui/automation-ids.md` to the ids of section D, and `tools/gen_ui_scenarios.py` to generate the new scenarios and not the removed ones. Remove the references to removed ids in `tests/ui/matrix-values.json` if present. Write the scenarios first (they are the tests). The motif scenario is generated only when T001 reported `motif: present`.

- [X] T010 [P] Update the documents that describe the nail screens. In `docs/requirements-specification.md` (main repository), replace the wording of §2.2 about the nail layouts, the composition and the compute nails by the Nails page of spec 011, and state the fills by their UI names of section A. In the worktree's `docs/implementation` submodule, add to `specs/005-nail-generation/contracts/ui-generate-nails.md` and to `specs/007-job-composition/contracts/ui-composition.md` a first line "Superseded by spec 011 (ADR 0044) for the nail pages." Do not commit. Do not remove the files.

## Iteration 2b: fixes from the reports of iteration 2 (parallel)

Every task of this iteration follows the rules of iteration 2: its own worktree and branch from `master`, its own submodule clone, English only, Conventional Commits, its line ticked. Each task writes its tests first and does not run them. The decisions behind each task are in `question.md`.

- [X] T013 [P] [US5] Add the optional `nails` member to the compute path request. Test first: create `core/tests/path/test_path_nails_member.cpp`. A request with a `nails` array gives a path job that uses exactly those nails. A request without it uses the layout nails, as now. A `nails` member that is not an array is refused with the code the request reader already uses for a malformed member. Code: read the member in `core/src/path/request.cpp`. In `core/src/path/check.cpp`, around line 213 (`project.load_nails`), use the member when it is present. Each nail has the object form of the layout `nails` entries (ADR 0033). Contract: add the member to the path request contract of spec 006 in the docs submodule, on the branch `docs/nails-wizard-t013`. No C signature changes.

- [X] T014 [P] [US4] Refuse the motif fill when no nail of the layout lies in the zone. Test first: create `core/tests/placement/test_motif_zone_nails.cpp`. A motif request on a zone with no nail inside the shape is refused with the reason "no nail of the layout lies in the shape" (the text of `core/src/path/job.cpp`, line 1349). A zone with a nail inside is accepted. Code: in `core/src/c_api_placement.cpp`, the motif request checks the zone before it runs. If the text must be shared, put one constant in a header that both modules include, and keep the vector run behaviour.

- [X] T015 [P] [US1] [US2] Use the zone offset only (ADR 0038). Documents in the main worktree: `specs/011-nails-wizard/spec.md` (remove the composition offset from US1 acceptance 2, SC-003, FR-010 and the Key Entities), `data-model.md` (the composition row) and `contracts/nails-format.md` and `contracts/nails-page.md` (no composition offset). ADR 0044 in the docs submodule, on the branch `docs/nails-wizard-t015`: point 2 says that shared zone nails are shifted by the zone offset of ADR 0038. Test: rewrite `core/tests/composition/test_shared_zone_offset.cpp`. Two compositions on one zone share the zone nails shifted by the zone offset. A zone offset beyond the tolerance is refused by the fit check. No code change.

- [X] T016 [P] [US1] [US3] Export the fill table through one C function (section G). Test first: create `core/tests/placement/test_c_api_fill.cpp`. `outline` is allowed on any picture. `mesh` is refused on a photograph, with its reason text. A NULL argument gives -1. A reason longer than `reason_size` is truncated and NUL-terminated. Code: create the function in `core/src/c_api_fill.cpp` (or in the placement C API file, and report which), declare it in the public C API header, and add the `[DllImport]` declaration in `ui/modern/windows-winui3/Native.cs`. Use `fill_allowed` and `fill_refusal_reason` of `core/src/placement/fill_rules.hpp`. Constitution II: additive only.

- [X] T017a [P] [US1] [US2] Store the fills per composition in the format (section H). Test first: create `core/tests/format/test_compute_fill.cpp`. A composition with a `fill` member reads its members. A `compute_nails` member is handled as the format reader handles other removed members (report which). Documents: change `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json` (remove `compute_nails`, add `fill` to the `compositions` entries, section H) on the branch `docs/nails-wizard-t017a`. Code: change `core/src/format/` only where the codec or the editor reads `compute_nails` (grep for it). Do not change `core/src/jobs/` (task T017e).

- [X] T017c [P] [US1] Align the file checker with section H and with Q14 and Q16. Files: `tools/check_loomora.py` and `tools/test_check_loomora_nails.py`. Update the cases to the field path `compositions.<id>.fill`. Rules: a `nails` member on any fill is refused with `jobs.nails_not_allowed`. A dependent fill without composition is refused with `jobs.composition_required`. A fill the picture kind does not allow is refused with `jobs.fill_not_allowed`, the picture kind coming from `images.<id>.adjustments.type`; the fill check is skipped when the image is absent. No other change.

- [X] T017e [P] [US1] [US2] Check the per-composition fills in the core (section H). Test first: update `core/tests/jobs/test_jobs.cpp`. Cover the four codes of section E for a `fill`. A dependent fill whose composition id names no composition is refused with `jobs.composition_required` (Q12). A `nails` member on any fill is refused (Q14). A motif object is validated with `placement::parse_motif` (Q13), so an out-of-range step is refused with `jobs.value`. A composition without `fill` is incomplete (ADR 0035, existing behaviour). Code: in `core/src/jobs/jobs.cpp` and `jobs.hpp`, replace `check_compute_nails` by a check of each composition fill, with the field path `compositions.<id>.fill`. Do not change the codec (task T017a). In `core/src/c_api_project_edit.cpp`, the `jobs.zone_in_use` check reads the compositions, not `compute_nails`.

- [X] T019 [P] [US1] [US2] [US3] [US4] Fix the generators and the UI ids of the Nails page (Q17, Q18). Files: `tools/gen_field_matrix.py` and `tools/gen_roundtrip_scenario.py` (remove the removed layout ids; the layout fields are blocked in `tests/ui/matrix-values.json`), `tests/ui/matrix-values.json` (regenerate with `python tools/gen_field_matrix.py`; do not regenerate `core/tests/format/field_matrix.json`), `tests/ui/automation-ids.md` (add `nails.zone-delete-button` and `nails.motif-step-number`), `tools/gen_ui_scenarios.py` and the scenarios `tests/ui/scenarios/nails-zone-shared.json` (the zone offset is set when the zone is created, not on a composition), `nails-refusals.json` (delete a zone with `nails.zone-delete-button`; the motif step with `nails.motif-step-number`) and `nails-fill-availability.json`. Also `tools/verify.py` line 1131: map `ComputeNailsPage` to `NailsPage`. Generate the scenario files with `tools/gen_ui_scenarios.py`. A generator run is not a test run.

## Iteration 2c: interface and cleanup (parallel, after iteration 2b)

- [X] T017b [P] [US1] [US2] [US5] Use the fill check, the per-composition fills and the nails of Compute path in the session. Files: `ui/modern/windows-winui3/Session/NailsSession.cs` and `ui/modern/windows-winui3/Session/JobsEntry.cs`. Implement section F: the constructor, `CompositionDraft` without offsets and with `MotifStepMm` and `Seed`, `CompositionSummary` with the new fields. `FillsFor` calls `loomora_fill_check` (section G), and the C# copy of the fill table is deleted. Saving a composition writes its `fill` (section H) with the seed of the draft. A Compute path request for a dependent composition sends the run nails in the `nails` member of T013. A motif composition writes its motif object in its `fill`. The declarations in `Native.cs` come from T016. Tests: none, the scenarios are in T012. No build.

- [X] T017d [P] [US1] [US2] [US3] [US4] Adapt the Nails page to section F. Files: `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml`, `NailsPage.xaml.cs`, `NailsPage.Stage.cs`, `NailsPage.Fills.cs` and `Prototype/Pages/CompositionStage.cs`. The page creates `NailsSession(session, XamlRoot)`, sends `MotifStepMm` from the motif step box (`nails.motif-step-number`) instead of `GridSpacingMm`, draws the seed of a new composition (16 hex digits), and sends no offset. Keep the automation ids of section D and the two ids added in T008. The count help text states the range as 5 to 100000, as the core does (Q30). Tests: none.

- [X] T020 [P] Clean up what the removed pages left. Files: `ui/modern/windows-winui3/Prototype/Pages/LayoutStage.xaml` and `LayoutStage.xaml.cs` (delete them only when `grep` finds no reference, and report the result), the comments that name the removed pages in `Native.cs` (around line 584) and in `Prototype/JobStage.xaml.cs` (lines 366 and 1306), and the members of `Prototype/FieldRules.cs` that no file uses (`NailCount`, `NailDiameter`, `Offset`). Remove a member only when `grep` finds no reference, and report each grep. Also add the entry of `loomora_fill_check` (section G) to `specs/005-nail-generation/contracts/c-api-placement.md` in the docs submodule, on the branch `docs/nails-wizard-t020` (Q32). Tests: none.

- [X] T021 [P] [US4] [US5] Finish the follow-ups of iteration 2b (Q33, Q34). Test first: create `core/tests/path/test_path_size_nails.cpp`. The size estimate of a path job with the `nails` member counts the member nails, not the layout nails. Code: in `core/src/c_api_path.cpp` (around line 634, `reader.load_nails`) and in the vector-mode checks, use the member when it is present. In `core/src/path/check.hpp`, replace the stale comment of `Checked::nails` (it says "the nails of the layout"). A duplicate id in the member gets its own message, not the layout message "identifier used twice in the layout": test it in `core/tests/path/test_path_nails_member.cpp`. No C signature change. Docs: in `docs/implementation/specs/010-vector-path-cpu/data-model.md`, correct the statement that `no_nail_in_shape` is for the contour layout only (docs branch `docs/nails-wizard-t021`). Wording only, in `specs/011-nails-wizard/quickstart.md` (lines 28 and 29), `research.md` (lines 9, 21 and 29), `plan.md` (line 11) and `checklists/nails.md` (items CHK006, CHK012 and CHK018): never change a checkbox. Tests: written, not run.

## Iteration 3: validation (last, parallel, exhaustive)

Both tasks run after every task of iteration 2c is complete. Their file scopes do not overlap. Each one runs the complete tests of its scope, and fixes a failure only inside its scope. A failure outside the scope is written in the final report with its exact message, and the task does not wait for it.

- [X] T011 [US1] [US2] [US3] [US4] [US5] Exhaustive run of the core and tools tests, and iterative fix. Scope of the fixes: `core/src/`, `core/tests/`, `tools/`, `docs/implementation/specs/` (schemas). Steps:
  0. Remove the mapping of `jobs.composition_required` (retired, section E, Q22) from `tools/check_loomora.py` and its test in `tools/test_check_loomora_nails.py`. Remove the stale comment about the compute nails page in `tools/gen_field_matrix.py`. In `core/src/path/job.cpp`, replace "layout nails" by "the nails of the job" in the comments around lines 1343 and 1366. Replace the names `ComputeNailsPage` and `CompositionPage` by the Nails page in `tests/placement/composition/cases.json` (line 682), `tools/gen_composition_placements.py` and `tools/test_composition_placements.py` (line 62) (Q45).
  1. Coverage check of the core and tools requirements: FR-007, FR-008, FR-009, FR-010, FR-011, FR-012, FR-013, FR-014, FR-015, FR-016, FR-017, FR-018, FR-019, FR-020, FR-021 of `spec.md`. For each one, name the test that covers it. For each FR without a test, add the test to `core/tests/` or `tools/test_*.py`, run it with the rest, and report it.
  2. Regenerate `core/tests/format/field_matrix.json` with `python tools/gen_field_matrix.py`.
  3. Run the complete battery: `python tools/verify.py all`. Then `ctest` in the build directory (all test executables: `loomora_tests`, `loomora_format_selftest`, `loomora_selftest`), `python tools/run_vectors.py`, `python tools/check_loomora.py` on the fixtures, and `python -m unittest discover -s tools -p "test_*.py"`.
  4. For each failure in scope, fix the code and run the failing test again. Repeat until every test of the scope passes. Report each fix with its file.
  5. Write the outcome of each command in the final report, with the exact failing message for any failure left.

- [X] T012 [US1] [US2] [US3] [US4] [US5] Exhaustive run of the UI tests, and iterative fix. Scope of the fixes: `ui/modern/windows-winui3/`, `tests/ui/`, `tools/gen_ui_scenarios.py`. Steps:
  1. Coverage check of the UI requirements: FR-001 to FR-006, FR-013 (display), FR-014 (save display), FR-019 (refusal display), FR-022 of `spec.md`. For each one, name the scenario that covers it. Add a scenario in `tests/ui/scenarios/nails-*.json` for each FR without one, and report it. Also fix or delete the scenarios that still name removed ids (T009 report): `3d-preserved`, `a11y-names`, `compute-path-unsaved`, `compute-quality-no-contrast`, `dependents`, `disabled-features`, `large-project`, `shape-label`, `support-layouts-colour-stage`, `support-layouts-workshop-colour`, `workshop-unsaved`, and the generated `open-valid.json` and `roundtrip-matrix.json` (the generator was fixed in T019). Delete `support-layouts-colour-stage.json` (Q43). Replace the names `ComputeNailsPage` and `CompositionPage` in `tests/ui/scenarios/disabled-features.json` (line 15) and in `tools/gen_ui_scenarios.py` (lines 134 and 148) (Q45).
  2. Remove the dead layout data of `tools/gen_ui_scenarios.py` (`describe`, `_MULTI`, `layout_details`) and the `layouts.nail-shape-panel` section of `tests/ui/automation-ids.md` (Q35). Run `python tools/gen_ui_scenarios.py --check`. Fix the generator or the scenarios until it passes.
  3. Build the Modern UI with Visual Studio (`ui/modern/windows-winui3`), run `python tools/verify.py ui-project` and `python tools/verify.py ui-logic`.
  4. Run every UI scenario: `python tools/run_ui_tests.py` with no argument (all scenarios), not only the nails ones.
  5. For each failure in scope, fix the page, the session or the scenario and run the failing scenario again. Repeat until every scenario passes. Report each fix with its file.
  5a. Corrections of iteration 2c (Q36, Q42, Q43, Q44). (1) For a dependent composition, Compute path runs the saved fill through `NailsSession.RunFillAsync` before its request, because ADR 0044 point 3 requires recomputation on use. Remove the held nails of `NailsSession.cs` (the static state set by `RunFillAsync` and read by `JobsEntry`), and fix the comments of `PlacementRun.cs` (lines 15 and 223) that name the compute_nails block. (2) `OpenComposition` loads count, diameter, minimum distance and brightness from `CompositionSummary`. (3) Review `CompositionStage.ShowAsync`, which applies the layout offset only for a stored composition, with the Compute path change. (4) Remove `NailCount`, `NailDiameter` and `Offset` from `Prototype/FieldRules.cs`, and their five lines in `Prototype/FieldRulesSelfTest.cs`. (5) Check that `NailsPage.Fills.cs` and `NailsPage.xaml.cs` build against section F.
  6. Write the outcome of each command in the final report, with the exact failing message for any failure left.

---

## Iterations 4 and 5: fixes found by the validation (done)

These tasks ran after iteration 3, from the reports of its runs. Each task has its own branch, merged into `master` on its own. The decisions are in `question.md`.

- [X] T022 [US2] [US3] Accept a zone-only grid nail with no picture. The core refused it, but the grid needs no picture (section B). Code: `core/src/placement/params.hpp`, `params.cpp`, `core/src/placement/mesh.cpp`. Tests: `core/tests/placement/`.
- [X] T024 [US4] Name the compositions that use a zone when its deletion is refused. Code: `loomora_editor_remove_item_report` in `core/src/c_api_project_edit.cpp` and `core/include/loomora_project.h`, using `jobs::compositions_using_layout`. UI: `ui/modern/windows-winui3/Native.cs`.
- [X] T025 [US4] Draw the vector hatching thumbnail on a contour layout without an internal error. Code: `core/src/c_api_path.cpp`, `core/src/path/`.
- [X] T026 [US5] Make the exports checker read the `definitions` of the schemas and the kind byte of `sequence.bin`. Code: `tools/check_loomora.py`, `tools/check_exports_content.py`, `tools/test_check_loomora_sequence.py`.
- [X] T027 [US5] Make the selftest of `tools/check_loomora.py` pass: no `type` in composition adjustments, `seed` required on a dependent fill. Code: `tools/`, and the docs submodule (`layout.schema.json`, `compute.schema.json`, `project-format.md` section 5.1).
- [X] T028 [US5] Accept the ids of added nails in `add_result`, in the validator and in the workshop reader. Code: `core/src/format/project_editor.cpp`, `core/src/format/validate/validator.cpp`, `core/src/c_api_workshop.cpp`.

---

## Dependencies & Execution Order

- Iteration 1 (T001) runs first. It is the only sequential step.
- Iteration 2 (T002 to T010) starts after T001. The tasks run in parallel. Their file scopes are disjoint; the fixed names of sections A to E are the only shared interface.
- Iteration 2b (T013, T014, T015, T016, T017a, T017c, T017e, T019) starts after the merge of iteration 2. Its tasks run in parallel, on disjoint scopes.
- Iteration 2c (T017b, T017d, T020, T021) starts after the merge of iteration 2b. It uses the interfaces of sections F, G and H.
- Iteration 3 (T011, T012) starts after the merge of iteration 2c. The two tasks run in parallel, on disjoint scopes.
- Iterations 4 and 5 (T022 to T028) run after iteration 3. Each branch is merged into `master` on its own.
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
- Spec 010 follow-ups, not implemented in this spec (owner decision in spec 010): (1) an added nail index can equal the id of a layout nail, and the format cannot tell them apart; the workshop gives the layout priority. (2) `core/src/exports/machine.cpp` looks up nails by id in the layout (lines 192 to 332), so an export of a result with added nails fails. (3) `tools/gen_roundtrip_scenario.py --check` raises UnicodeEncodeError on a cp1252 console; `PYTHONUTF8=1` avoids it.
