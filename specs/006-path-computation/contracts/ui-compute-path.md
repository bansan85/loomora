# Contract: Compute path page and its session (Windows Modern UI)

The page is `ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml(.cs)`, bound through a `PathComputationSession` in `Session/`, which owns the job handle and holds no application logic (constitution II, `tools/check_ui_logic.py`). The session only calls the C API, passes the name and the clock, and decodes the target picture through the system services. It depends on spec 004's `ProjectSession` (editor handle, dirty tracking, read-only state, dependents prompt); which is merged (archived in `docs/implementation/specs/004-winui3-functional-ui/`).

Other UIs (Legacy, Android, web, Linux, Apple, Windows MAUI) are out of scope: the feature is not available there and is listed as such in requirements §2.3 (task T084).

## Controls and their state

| Control (automation name) | Enabled when | Reason shown when disabled |
|---|---|---|
| Name | project editable and no run | "This project is a light copy and cannot be edited" / "A computation is running" |
| Image (picker) | project editable and no run | "A computation is running" / "This project is a light copy" |
| Support (picker, 2D only) | project editable and no run | "3D, planned" on a 3D frame; the list shows it read-only |
| Nail layout (picker) | project editable and no run | the layout's nail count is shown; "At least 2 nails" |
| Start nail (picker, default: first nail of the layout) | project editable, no run, layout chosen | "Choose a nail of the layout" |
| Spools (list `compute.spool-list`, multi-select on the prototype; exactly one is allowed) | project editable and no run | "Add a spool first" when the project has none; "Select one spool" when the selection is not exactly one |
| Picture type ("Photograph" only; "Vector" disabled) | never changed in this feature | "Vector patterns: planned" |
| Algorithm ("Greedy line search" only; LSQR and metaheuristic disabled) | never changed in this feature | "Least squares: planned", "Metaheuristic: planned" |
| Number of lines, Maximum string length (m), Error threshold (%), Transparency, String diameter (mm), Contrast, Resolution, Engine (auto, CPU; GPU disabled) | no run | the field's allowed range from `loomora_path_validate` |
| Weaving strategy (sequential only; interleaved disabled) | never changed in this feature | "Interleaved weaving: planned (several spools)" |
| **Start computation** (`compute.start-computation-button`) | `loomora_path_validate` returns 0, no run in progress in the application (FR-019), project editable | the first refusal message of `loomora_path_validate`; "A computation is already running" |
| **Stop** (`compute.stop-button`) | a run is in progress | — |
| **Save computation** (`compute.save-result-button`) | run finished or stopped with at least 1 line, project editable, a non-empty Name | "Nothing to save: no line was drawn" / "Run the computation first" / "Type a name for the result" |

The page is always visible; disabled controls keep their reason (spec 004 rule).

## Progress panel (read from `loomora_path_job_progress`)

Automation ids (new, with the spec 004 convention `compute.<control>`): `compute.progress-phase`, `compute.progress-lines`, `compute.progress-length`, `compute.progress-error`, `compute.progress-reason`, `compute.progress-level`. The preview bitmap (`compute.path-preview`, new) is refreshed from `loomora_path_job_preview` every 500 ms during a run and at the end.

Texts:
- phase: "Preparing: checking the nails" / "Drawing: 1,234 lines" / "Finished" / "Stopped".
- reason: "Line limit reached", "String limit reached", "Error threshold reached", "No line improves the picture", "Stopped by you", "No string can be drawn with these nails and parameters" (no admissible line from the start nail; nothing to save).
- level: when the job uses a lower level than requested, a notice is shown when the run starts (before the first line): "Lower resolution used: memory is limited".

## Session flows

**Start**: the session calls `loomora_path_job_create` with the request JSON, the RGBA target (decoded by the Windows imaging service), and `available_bytes` (system memory, `Services/Memory.cs`). Then a worker thread (`Task.Run`) loops `loomora_path_job_advance(job, 50, cb, user)` until phase is `finished` or the call returns `LOOMORA_ERR_CANCELLED`. The callback returns 1 when Stop was pressed; it marshals progress to the UI thread (DispatcherQueue). If `loomora_path_job_create` returns `LOOMORA_ERR_NO_MEMORY`, the page shows "Not enough memory for this computation" and nothing starts.

**Stop**: sets the flag read by the callback. The callback is called after each preparation block and after each line, so the run stops within one block or one line (SC-006).

**Save computation**: on the UI thread, the session: reads the steps (`loomora_path_job_read_steps`, all of them), the settings (`loomora_path_job_settings`), the thumbnail PNG (`loomora_path_job_thumbnail_png`: the backend draws it at 256, 128 or 64 px so that it is at most 64 KiB, and refuses the save if even 64 px is larger; the UI holds no size rule), gets the result object from `loomora_path_job_result_json` (the backend computes the length rounding; the session passes the page Name and the clock's `created_at`), and calls `loomora_editor_add_result` on the project's editor handle with the steps, the thumbnail and the settings (full profile only). The project is marked changed; the result appears in the Results list (spec 004). The job is then dropped.

**Start while a previous run is unsaved**: a confirmation "Discard the unsaved computation?"; cancel keeps it.

**Close the window or the project during a run**: a confirmation; if confirmed, Stop, then close, nothing saved (FR-015).

**Remove a frame, layout, image or spool on another page during a run**: the dependents prompt of spec 004 appears first (FR-015); on confirmation the run is stopped and nothing from it is saved. The Compute page controls are disabled during a run (FR-016), so the removal can only come from another page.

**Parameters**: read-only while a run is in progress; changed values apply to the next run (FR-016).

**One run at a time (FR-019)**: the session holds one job; while it exists, Start computation is disabled everywhere in the application.

## Automation ids (for `--ui-test`, spec 004)

Ids of the prototype page `ComputePage.xaml` (spec 004 convention `compute.<control>`): `compute.result-name-box` (Name), `compute.image-combo`, `compute.support-combo`, `compute.layout-combo`, `compute.start-nail-number`, `compute.spool-list`, `compute.lines-number`, `compute.maximum-string-length-number`, `compute.error-threshold-number`, `compute.transparency-number`, `compute.string-diameter-number`, `compute.contrast-number`, `compute.resolution-combo`, `compute.engine-combo`, `compute.start-computation-button`, `compute.stop-button`, `compute.save-result-button`, `compute.compute-progress`, `compute.status-text`. The progress and preview ids are new (see the progress panel). Scenario file: `tests/ui/scenarios/compute-path.json`; fixture project: `tests/ui/fixtures/path-reference.loomora` (task T045).

## Native calls (`Native.cs`)

Declarations only (P/Invoke) of the functions in `contracts/c-api-path.md`, plus the existing `loomora_editor_add_result`. No computation, no scoring, no residual, no rasterising and no length rounding in C# (the preview and the result object come from the backend).
