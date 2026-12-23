# Research: Fixed nails, anchored nails and the String tab (spec 014)

Phase 0 output. Each decision was checked against the core, the WinUI 3 UI, the tools and the format documents of spec 002. File and line references are those of commit `a4b66b91`. No NEEDS CLARIFICATION remains. R16 lists the checks that the tasks needing them run before their code. R17 and R18 come from the analysis of 2026-12-22.

## R1: The path job places the anchored nails

**Decision**: a path request that names a String whose nails are anchored makes the core place them inside the path job, during its prepare phase, before the admissibility table. The job builds the placement input itself from `images.<id>.anchored`, the frame outline and the raster of its own target. It then uses the placed nails as the job's nails. The UI sends the request and the target, as it does today.

**Rationale**:

- Constitution II and spec FR-031. Today the UI assembles the placement parameters and runs the fill again before each path job (`NailsSession.WithRunNailsAsync`, `ui/modern/windows-winui3/Session/NailsSession.cs:335-348`, called from `ComputePage.xaml.cs:951` and `:1009`). The UI also builds the luminance raster (`ImageEditPipeline.LuminanceAsync`, `Prototype/ImageEditPipeline.cs:141-169`). Each future UI would repeat that logic.
- The job already receives the target cropped and turned by the UI (`loomora_path_job_create`, `core/include/loomora_path.h:50-53`, built by `ImageEditPipeline.BuildTargetAsync`, `PathComputationSession.cs:592-599`). It already applies the image adjustments and cuts the window of the frame (`luma_of_target`, `core/src/path/job.cpp:237-261`). The placement raster is that window, rows top first and reduced to at most 4096 pixels on the longer side (`kMaxRasterSide`, `core/src/placement/limits.hpp:19`). The nails and the path therefore read the same pixels.
- One call gives one progress and one cancellation. The time to the first string (SC-009) is measured on one job.

**Detail**: the placement runs in the first `loomora_path_job_advance` calls of phase 0 (prepare), before the table (`job.cpp:1440-1454`). Its outline is the frame outline with the exclusion polygons of the frame (`exclusions` of `frame.json`), as the UI passes them to the placement today (`PlacementRun.cs:16-19`, `ExclusionsOf`). The progress callback reports the placed nails over the maximum during that step. The new additive function `loomora_path_job_nail_count` returns the number of nails of the job once that step ends, so the Run sub-tab can show the count placed (spec FR-025). The phase values of `loomora_path.h:22` do not change. A stop during the placement ends the job with phase 3 (stopped) and no nail.

**Alternatives considered**:

- Keep the UI orchestration (rejected: logic in the UI, repeated per UI).
- A separate C function that the UI calls before the job, then passes the nails in the request `nails` member (rejected: two calls, two progress sources, and the UI must carry 100,000 nails back and forth).

## R2: The maximum number of nails is the placement count

**Decision**: the anchored `max_nails` is passed as the placement `count`. No placement engine changes for the cap.

**Rationale**: every fill already treats `count` as a cap and can place fewer, with a report of requested, placed and reason (`core/src/placement/placement.cpp:724-727`, reasons at `placement.hpp:30-39`). Edge stops after a fill pass that places nothing (`placement.cpp:483-547`). Density stops after 50 failures in a row (`density.cpp:58`). The mesh widens its spacing until the nodes fit (`mesh.cpp:515-518`). The motif fill places its whole pattern and is refused when it exceeds the maximum (`c_api_placement.cpp:679-681`). That refusal keeps FR-028 ("never exceeds the maximum"), so it stays.

**Range**: 5 to 100,000, the placement limits (`limits.hpp:15-16`). Spec FR-015 uses the same range.

## R3: Too few anchored nails reuses the path check

**Decision**: the path check already refuses fewer than 2 nails (`core/src/path/check.cpp:226-227`, "at least 2 nails are needed"). For an anchored String the refusal keeps its code, takes the field `string`, and its message names the image and the number of nails placed (spec FR-030).

## R4: The path request names a String

**Decision**: the request member `string` replaces `composition` (`core/src/path/request.cpp:349-355`). `resolve_composition` (`check.cpp:120-152`) becomes `resolve_string`. A String with fixed nails gives the frame, the layout and the layout offset, as a composition does today (`check.cpp:197-235`). A String with anchored nails gives the frame and the image, and no layout. The minimum step and the nail cap, read today from `layouts.<id>` (`check.cpp:96-104`, `c_api_path.cpp:335-342`), come from `images.<id>.anchored` for an anchored String. The explicit `nails` member stays for the tests and for a request without a String (`request.cpp:363-366`).

**Breaking change**: a request with `composition` is refused as an unknown member. The final report lists it.

## R5: compute.json holds Strings, each with its own parameters

**Decision** (owner decision of 2026-12-22 for the parameters):

- `compositions` and `next_composition_id` become `strings` and `next_string_id`. A String holds `name`, `frame`, `layout` (only with fixed nails), `image`, `placement`, `spools` and `compute`.
- `compute` holds the members of today's `compute_path` (`check_compute_path`, `core/src/jobs/jobs.cpp:358-406`) without `frame`, `layout`, `image`, `composition` and `spools`, and with `result_name`. The top-level `compute_path` is removed.
- `images.<id>` keeps its `adjustments` (tones, filters, `type`, `mode`, `jobs.cpp:326-349`) and gains `geometry` (rotation and flips) and the optional `anchored` rules.
- `layouts.<id>` does not change (`jobs.cpp:927-946`).
- `next_string_id` is capped at 2^32, the limit the code applies to `next_composition_id` today (`jobs.cpp:435-445`). The schema says 2^64-1 today (`compute.schema.json:121-125`). The new schema states 2^32, so code and schema agree.
- No code reads, converts or reports the old members (`compositions`, `next_composition_id`, `compute_path`). They fall under the existing rule for unknown top-level members. The owner does not need files saved before this change (2026-12-22, no backward compatibility).

**Rationale**: per-String parameters and the absence of compatibility code follow the owner's decisions.

**Tools**: `tools/check_loomora.py` reads the schema and maps its errors (`check_loomora.py:47-52`, `:384-387`, `:1341-1354`). The field matrix generator holds its own copy of the compute.json members (`JOBS_SCHEMA`, `tools/gen_field_matrix.py:206-307`), with `compute_path` and `images`. Both change with the schema, and `core/tests/format/field_matrix.json` is regenerated.

**Alternatives considered**: keeping `compute_path` as the last-used values (rejected by the owner), dropping the old members with a warning (rejected: compatibility code the owner does not want).

## R6: The String placement keeps today's zoom, pan and crop

**Decision**: `strings.<id>.placement` holds `zoom`, `pan` and `crop`, the members and rules of `compositions.<id>.geometry` today (`jobs.cpp:448-496`). Rotation and flips move to `images.<id>.geometry` with their rules. The stage converts its millimetre position and its size in percent to these members, as `CompositionStage.ToStored` does today (`Prototype/CompositionStage.cs`). The UI shows the position in millimetres from the centre of the support and the size in percent (spec FR-022).

**Rationale**: ADR 0035 point 5 stores the pan and the crop as fractions of the image. The stage conversion and its tests exist. Storing millimetres would need a second conversion in the core with no gain for the user.

## R7: The exclusive rule lives in the core, in three places

**Decision**:

1. **Validation.** `jobs::validate` refuses a String whose frame has at least one layout while its image has `anchored` rules, with the code `string.nail_source_conflict` and a message naming the String, the support and the image. A String whose source is missing (a frame with layouts and no `layout` named, or a frame with none and an image with no rules) is kept with the warning `jobs.string_incomplete`, as an incomplete composition is today (`jobs.cpp:606-609`).
2. **Layout add.** `loomora_editor_add_layout` (`core/include/loomora_project.h:205`) refuses a layout on a frame that a String uses with an image that has anchored rules. The code is `jobs.fixed_nails_blocked`, and the message names those Strings. The editor holds the compute.json bytes (`ProjectEditor::set_compute`, `core/src/format/project_editor.cpp:889-906`), so the check needs no new input.
3. **Query.** A new additive function, `loomora_jobs_nail_sources`, returns for each frame whether it has fixed nails and the Strings that block a new layout, and for each image whether it has anchored rules and the Strings that block new rules. The UI reads it to disable the dropdown entries and the fills with their reasons (spec FR-007, FR-014a, FR-020). The contract is in [contracts/c-api.md](contracts/c-api.md).

**Rationale**: the refusal of FR-037 needs the validation. The edit of FR-007 must be refused before the layout exists. The UI must show the reasons before an action, as the fill table of the core does today (`NailsSession.FillsFor`).

## R8: A result stores its String and, for anchored nails, its nails

**Decision**:

- `result.json` gains `string`, the snapshot of the String it was computed with: id, name, placement, the image geometry and adjustments, and the anchored rules when used. The path job already builds a composition snapshot (`job.cpp:193-222`, `:1744-1748`). It is renamed and kept in the model, the reader and the writer.
- A result of an anchored run gains `nails`, a reference to a new entry `results/<id>/nails.json` in the form of a layout `nails.json` (spec 002 §4.3). `layout` becomes optional: a result has exactly one of `layout` and `nails`.
- `ProjectEditor::add_result` checks the step nail ids against the result nails when present (`project_editor.cpp:470-493`).
- The Workshop (`core/src/c_api_workshop.cpp:58-66`), the machine export (`core/src/exports/machine.cpp:37-42`), the instructions (`core/src/exports/instructions.cpp:156`, `:333-334`) and the Nail positioning source (`Session/PrintExport.cs:37`) read the result nails when present, else the layout nails as today.

**Found during research** (pre-existing, fixed by this change): `loomora_editor_add_result` parses the job JSON into `model::Result`, which has no `composition` member, so the snapshot of ADR 0035 point 6 never reaches `result.json` (`core/src/format/model/result.hpp:59-78`, `item_json.cpp:320-373`). A result of an image-dependent composition records only its layout, so the Workshop and the exports read the layout nails, which are not the nails of the run (`ComputePage.xaml.cs:422-433` says so).

**Alternatives considered**: nails inline in `result.json` (rejected: up to 100,000 nails in one JSON line, and the layout `nails.json` reader and writer already exist), a binary entry (rejected: a new format for a list the text form already covers).

## R9: Deleting a support, a layout or an image deletes its Strings

**Decision**:

- `ProjectEditor::dependents` (`project_editor.cpp:678-718`) adds the Strings that use the item: the Strings of a frame, the Strings that name a layout, the Strings of an image. A new kind `LOOMORA_KIND_STRING` (6) names them in `loomora_editor_dependents`. The names come from compute.json.
- `remove_item` (`project_editor.cpp:1215-1248`) removes those Strings from compute.json in the same call, with the layouts and results it already removes.
- `require_layouts_unused` and the refusal `jobs.nailing_area_in_use` (`core/src/c_api_project_edit.cpp:42-86`) are deleted. FR-044 replaces them.
- The WinUI `DependentsDialog` (`Session/DependentsDialog.cs:53-105`) shows one confirmation with every linked item: fixed nail sets, Strings and results. The support editor drops its first "Remove support?" dialog (`SupportsPage.xaml.cs:576`), so one dialog lists everything (spec FR-043).

**Tests changed**: `core/tests/format/test_nailing_area_delete_report.cpp` asserts the old refusal. It is rewritten for the cascade, and the final report lists it.

## R10: The UI keeps one page per tab, split into partial classes by sub-tab

**Decision**:

- New `StringPage` (`Prototype/Pages/StringPage.*`): the list, the Data sub-tab (from `NailsPage.Source.cs`, `NailsPage.Stage.cs`, the Position and size group of `NailsPage.Image.cs`), the Parameters sub-tab (the `ParamsPanel` of `ComputePage.xaml:243`) and the Run sub-tab (the run controls, progress, preview and gauge of `ComputePage.xaml:125-235`). `NailsPage.*` and `ComputePage.*` are deleted.
- `SupportsPage` gains a sub-tab bar. Shape holds today's editor. New partial `SupportsPage.FixedNails.cs` takes the nailing area, the Outline and Grid fills, the options and Generate from `NailsPage.NailingArea.cs` and `NailsPage.Fills.cs`.
- `ImagesPage` gains a sub-tab bar. Source holds today's editor. New partials `ImagesPage.Customisation.cs` (the Orientation, Tone and Filters groups of `NailsPage.Image.cs`) and `ImagesPage.Anchored.cs` (the four anchored fills and their options). `+` opens the editor on Anchored nails (`ImagesPage.xaml.cs:223-242`).
- The sub-tab bars use `SelectorBar`, as the Nails page does (`NailsPage.xaml:107-118`, research R2 of spec 012). A sub-tab change inside an editor saves nothing. A navigation tab change saves the editor (`IEditorTab`, `Prototype/Navigation.cs:12-23`). `StringPage` implements `IEditorTab`, which the Nails page did not.
- Navigation: the `nails` and `compute` sections (`Navigation.cs:111-112`, `ShellWindow.xaml:58-61`) become one `string` section. The first-run flow opens `string` after the first spool, and `FirstRunObject.Composition` is deleted (`Navigation.cs:26-57`, `NailsPage.Fills.cs:308`).
- Session: `JobsEntry` reads Strings. `NailsSession` keeps the fixed nail set calls and loses the composition and run calls. `PathComputationSession` sends `string`. `WithRunNailsAsync` and `ImageEditPipeline.LuminanceAsync` lose their last callers and are deleted.
- The String list shows the introduction of the Compute path page with `overview-strings.svg` (`ComputePage.xaml:34-38`). `overview-nails.svg` loses its page. Its readers in the WinUI project file, `ExplodedView.cs` and requirements §12 are removed.

## R11: SC-009 is measured by a host benchmark

**Decision**: a new benchmark target, `loomora_bench_string_anchored`, registered like the other benchmarks (`core/tests/CMakeLists.txt:245-300`, excluded from `all` and from ctest). It creates a path job for an anchored String with a maximum of 10,000 nails and measures the time from `loomora_path_job_create` to the first `advance` after which `loomora_path_job_step_count` is above 0 (`c_api_path.cpp:904-932`). Inputs: a 2048 by 2048 solid-shapes image with Edge, and a 2048 by 2048 photograph with Density, on a circular support of 400 mm. The threshold is 2 seconds on the Windows 10 x64 machine of the reference test bench (requirements §15.1.2). It runs only when the owner orders it.

**Scope of the measure**: the benchmark measures the path job only. The core check and the target build that the UI runs before the job are outside it (spec SC-009). The validation task runs the benchmark on the host, which gives an indication. The SC-009 verdict needs a run on the bench machine, ordered by the owner.

**Risk**: the time includes the admissibility table of the prepare phase, which grows with the square of the nail count and does not depend on the anchored placement. If the table alone exceeds 2 seconds at 10,000 nails, SC-009 cannot hold without a change to the table build. The first benchmark run tells. The owner then decides between a faster table and a different threshold.

## R12: ABI and breaking changes

**Decision**: `LOOMORA_ABI_VERSION` stays 1 (`core/include/loomora.h:15`). The new functions (`loomora_jobs_nail_sources`, `loomora_result_nail_count`, `loomora_result_read_nails`), the new kind constant and the new result members are additive. These JSON contracts break, as the spec accepts: the compute.json members of R5, the request member of R4, and the refusal `jobs.nailing_area_in_use`, which disappears. The final report lists them.

## R13: Documents changed in the same work

- New ADR 0046 in `docs/implementation/adr/`: compositions become Strings with their parameters, anchored rules move to the image, exclusive nail sources, results store the nails of an anchored run, and deletion cascades to Strings. It amends ADR 0035 (points 1, 3 and 6), ADR 0044 (points 1, 3 and 5) and ADR 0029 (the single `compute_path`).
- Spec 002 in the docs submodule: `contracts/project-format.md` §4.5 and §4.7, `data-model.md` (the dependency table, lines 111-133), `contracts/c-api-project.md` (dependents), `contracts/schemas/compute.schema.json` and `result.schema.json`. The path request contract `contracts/c-api-path.md` of spec 006 for `string`.
- `docs/requirements-specification.md` §2.2, §2.3, §9.1 and §12.
- A note at the top of spec 012 (`specs/012-nails-page-interface/spec.md`) and of the archived spec 011 points to this spec.
- `tests/ui/automation-ids.md`: the Nails and Compute path sections become String, and the Supports and Images sections gain their sub-tabs.

## R14: No fallback is needed

**Decision**: the UI uses `SelectorBar`, `ComboBox`, `Slider`, `NumberBox`, `Expander` and `ContentDialog`, all used by the prototype today. No entry is added to `validation/fallbacks.json`.

## R15: Issues found outside the scope

Reported, not fixed by this plan:

1. The Workshop and the machine export ignore the layout offset `x_mm`, `y_mm` (`c_api_workshop.cpp:58-66`, `machine.cpp:37-42`), while the path check adds it (`check.cpp:228-235`). A fixed nail set with an offset may show its nails shifted in the Workshop.
2. The header `core/include/loomora_project.h:292-296` still describes `set_extension` and the pruning of `compute_nails`, which the code no longer does.

## R16: Checks run before any code

Each check is done at the start of the task that needs it (named below) and noted in its commit message. None blocks another task:

1. The job's frame window (`job.cpp`, `frame_window`) covers the same millimetre box as the placement input `width_mm` and `height_mm`, so a nail and its pixel agree.
2. The return value of the progress callback stops a path job during the placement step, as it does for the table.
3. Whether `ui/assets/exploded-view/gen_overview.py` has another reader of `overview-nails.svg` before the file is deleted.

A fourth check (who makes the fill seed) was settled during the analysis: the UI makes it (`JobsEntry.NewSeed`, `ui/modern/windows-winui3/Session/JobsEntry.cs:367`), so the anchored seed is made the same way.

## R17: The core gives the default lines and length of a String

**Decision**: a new additive function, `loomora_jobs_string_defaults`, returns the maximum string length and the number of lines that a String takes when it holds none of them (ADR 0028 point 4, spec FR-024). Today the UI computes them (`ComputePage.ShowLengthDefaultsAsync`, `ComputePage.xaml.cs:448-470`, and `CompositionStage.DefaultLineCount`, `Prototype/Pages/CompositionStage.cs:155-166`). The rule is unchanged for fixed nails. For anchored nails, the side is the smaller side of the bounding box of the support outline. The contract is in [contracts/c-api.md](contracts/c-api.md) section 7.1.

**Rationale**: constitution II and spec FR-031. Each future UI would repeat the rule, as for the placement (R1).

**Alternatives considered**: keep the computation in the UI and add the anchored case there (rejected: logic in the UI). Let the path job fill missing members (rejected: the Parameters sub-tab must show the values before Start).

## R18: The core resets an anchored fill that a new image type forbids

**Decision**: a new additive function, `loomora_jobs_set_image_type`, sets the type of an image in the compute.json text. When the anchored placement is not allowed by the new type, it sets the placement to `edge` with the Edge defaults and keeps `max_nails`, `seed`, `min_distance_mm` and `nail_diameter_mm`. A warning `jobs.fill_reset` names the image and the previous placement (spec FR-016). Today the UI applies a similar rule for compositions (`NailsPage.Source.cs:237`, "Fill set to Outline"). The contract is in [contracts/c-api.md](contracts/c-api.md) section 7.2.

**Rationale**: constitution II and spec FR-031. `loomora_jobs_validate` keeps refusing a forbidden fill (spec FR-037), so a file is never repaired silently. The reset applies only to the edit the person makes.

**Edge defaults**: today they exist only in the UI (`ComputeNailsParams.Default`, `ui/modern/windows-winui3/Session/JobsEntry.cs:97`: detector `canny`, thresholds 50 and 150, no black and white threshold), and the validation requires every Edge member (`jobs.cpp:177`). The core gets the same values for the reset, and the UI keeps its copy for the fill a person picks (spec FR-015). The self-test `StringsSelfTest` compares the Edge object of a reset with `ComputeNailsParams.Default`, so a change on one side fails until the other follows.

**Alternatives considered**: reset inside `loomora_jobs_validate` (rejected: it would repair invalid files, against FR-037). Keep the reset in the UI (rejected: logic in the UI).
