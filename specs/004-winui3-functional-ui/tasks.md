# Tasks: WinUI 3 Functional Interface

**Input**: Design documents from `/specs/004-winui3-functional-ui/`

**Prerequisites**: plan.md, spec.md, research.md, data-model.md, contracts/ (c-api-additions, ui-session, ui-test-mode, test-battery), quickstart.md

**Tests**: REQUIRED by the spec (FR-038 to FR-043) and by constitution principle IV. In every phase the test tasks come first and must fail before the code they cover exists.

**Organization**: grouped by user story. The test battery (US8) starts in Phase 2 (harness, matrix, lossy double) and is completed in its own phase once the pages exist.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: US1 save and reload, US2 open and validate, US3 export, US4 prepare the inputs, US5 use results, US6 disabled features, US7 settings and recents, US8 test battery

## Rules for every task (project conventions, repeated because agents read the task, not the docs)

- Everything written (code, comments, docs, commit messages) is **English**. Commits: Conventional Commits prefix, title at most 50 characters, imperative, ending with the attribution line the session gives. Never commit on `master`; never merge, never move the `docs/implementation` pointer without the owner's approval.
- Work on `feat/winui3-functional-ui` (base chosen by the owner); an agent works in its own worktree `../loomora-<topic>` and its own build directory; builds in WSL go under `~/loomora-build/<target>`, never `/tmp`.
- Backend code is **C++11** (`CXX_STANDARD 11` as a target property), no new third-party code (zlib and RapidJSON only). C API additive, `LOOMORA_ABI_VERSION` unchanged, no C++ type or exception in a header. The library reads no clock and no random source.
- The UI holds **no application logic**: it calls the C API through `ProjectSession` and uses system services only. `python tools/check_ui_logic.py` must stay green.
- Verification of a branch: `python tools/verify.py quick`. No screenshot is taken or committed.
- One delegated task is at most about 250k tokens of work: split larger ones.
- Owner decisions of 2026-11-22 (recorded in the spec): the 3D support choice and every action on a 3D frame, the workshop Voice mode and the Voice option are **visible and disabled** (not implemented); a 3D frame in a file is kept intact and listed read-only; the manual Narrator pass is not required (accessible names stay); compute parameters go in `x-loomora/jobs.json` (option A).

## Path Conventions

Backend `core/` (headers `core/include/`, modules `core/src/<module>/`, tests `core/tests/<module>/`); UI `ui/modern/windows-winui3/` (sessions `Session/`, services `Services/`, UI test mode `UiTest/`, pages `Prototype/Pages/`); tools `tools/`; docs `docs/implementation/` (submodule, separate branch).

---

## Phase 1: Setup

**Purpose**: skeletons so that tests can be written and built before the code.

- [X] T001 Before creating the branch, agree with the owner what happens to the uncommitted prototype work (`ImageEditorWindow.xaml`, `ImageEditorWindow.xaml.cs`, `StageCanvas.cs` on `feat/winui3-prototype-rework`): commit it on that branch or carry it; never lose it and never commit it on `master`
- [X] T002 Create the branch `feat/winui3-functional-ui` in the main repository from the base the owner chose (see T001) and commit `specs/004-winui3-functional-ui/` there; the docs branch `docs/spec-004-winui3-functional-ui` in `../loomora-docs` is for the ADR, the verdict notes and `fallbacks.json` only (the spec folder stays in the main repository until it is archived)
- [X] T003 Write the ADR for the storage of compute parameters (research D3: option A, the extension entry `x-loomora/jobs.json`, no format change; alternative B, format 1.1, rejected) in `../loomora-docs/adr/` on the docs branch and list it in `adr/README.md`; this is the decision gate for T015 and T016; the ADR states that ADR 0024 (no tests for the prototype, branch `docs/adr-0024-winui3-no-tests`) applies to spec 003 only, and that this feature has tests
- [X] T004 [P] Add to `core/CMakeLists.txt` a glob (with `CONFIGURE_DEPENDS`) for `src/shape/*.cpp`, `src/nails_io/*.cpp`, `src/image_ops/*.cpp`, `src/exports/*.cpp`, `src/workshop/*.cpp`, `src/jobs/*.cpp` and `src/c_api_{shape,nails,image,export,workshop}*.cpp`, as the `src/format/` glob does; keep the C++11 target property
- [X] T005 [P] Create empty `core/include/loomora_shape.h`, `loomora_nails.h`, `loomora_image.h`, `loomora_export.h`, `loomora_workshop.h` with the include guard, `extern "C"` block, `LOOMORA_API` macro include and a one-line comment each; include them from `core/include/loomora.h`'s umbrella only if the existing headers do the same
- [X] T006 [P] Create test folders with a placeholder-free CMake registration in `core/tests/CMakeLists.txt` for `core/tests/shape/`, `nails_io/`, `image_ops/`, `exports/`, `workshop/`, `jobs/` (one `test_<module>.cpp` each, added by the story tasks) and for `core/tests/format/test_field_matrix.cpp` and `test_lossy_double.cpp`
- [X] T007 [P] Create the `tools/run_ui_tests.py` skeleton (Python 3.8+, standard library only, `argparse`, exit statuses 0 / 1 / 2, one result line per check as in contracts/ui-test-mode.md); `tools/gen_field_matrix.py` is written by T009
- [X] T008 [P] Create the independent generators and checkers as empty scripts with a `--help` and exit status 2 until filled by the tasks that use them: `tools/gen_shape_vectors.py` (T048), `tools/gen_image_vectors.py` (T049), `tools/gen_workshop_vectors.py` (T068), `tools/pdf_check.py` (T069), `tools/gen_large_project.py` (T098), `tools/gen_ui_scenarios.py` (T035); Python 3.8+, standard library only; and the folder `tests/ui/` with `scenarios/`

**Checkpoint**: the tree builds with empty modules; no behaviour yet.

---

## Phase 2: Foundational (blocks every story)

**Purpose**: the field matrix and its lossy double (tests first), the editor additions every story needs, and the UI session skeleton.

### Tests first

- [X] T009 Write `tools/gen_field_matrix.py`: from the schemas in `docs/implementation/specs/002-loomora-file-format/contracts/schemas/` generate the matrix of `data-model.md` ("Field matrix": typical, smallest and largest allowed, empty or absent when optional; text with a combining character, an emoji outside the Basic Multilingual Plane, leading and trailing spaces, the longest allowed length) as a JSON description of a project plus the expected content per file entry; `--check <file-or-dir>` compares a produced `.loomora` with the expected content using only the standard library (zipfile, json, hashlib); a new schema field with no matrix value makes the generator fail
- [X] T010 [P] Write `core/tests/format/test_field_matrix.cpp` (Catch2) tests `field_matrix.roundtrip`, `field_matrix.export` (full, light, all results, one result, a subset), `field_matrix.edit_reload` (change one field of each kind; untouched entries keep their compressed bytes and SHA-256), `field_matrix.resave_stable`, `field_matrix.ids_never_reused`, `field_matrix.unknown_kept`, `field_matrix.exif_stripped`: build the project from the matrix JSON through the editor, save, reload with the reader, compare field by field; a failure names `kind.field`; also cover a 3D case (`field_matrix.3d`): a 3D frame with a mesh, a 3D layout with the 3D nail fields (`z`, `axis`, `length`, `side`, `face`) and a result that uses them survive reload, the edit of another item and every export (full, light, subset) unchanged
- [X] T011 [P] Write `core/tests/format/test_lossy_double.cpp` (`field_matrix.lossy_double`, FR-043): run the matrix comparison against a test double that, one field at a time, drops, truncates, reorders or rewrites that field (a wrapper around the reader's JSON output); assert the comparison fails each time and names that `kind.field`; the double lives in the test only
- [X] T012 [P] Write `core/tests/format/test_field_matrix_files.cpp` tests `field_matrix.reference_files`, `field_matrix.invalid_corpus`, `field_matrix.use_mode_readonly` (file bytes and modification time unchanged after open, read all, export), `field_matrix.determinism`, `field_matrix.atomic_save` (failure at write, flush, replace and cancel: previous file complete, no temporary file left), `field_matrix.thresholds` (at and above each warning threshold: opens with a warning; a decompression bomb refused), using `core/tests/refgen.cpp` outputs and `tools/gen_invalid_corpus.py`; add `field_matrix.save_then_edit` (open, edit, save, edit again, save again: the second save uses the content of the first, as `test_save_stale_source.cpp` does for the source)
- [X] T013 [P] Write `core/tests/jobs/test_jobs.cpp` (`jobs.*`) for `loomora_editor_set_extension` and `loomora_jobs_validate`: set / replace / remove an `x-loomora/jobs.json` entry; a name not starting `x-` refused with `LOOMORA_ERR_INVALID`; round trip through save and reload; absent from a light export, present in a full export; dangling ids pruned with a warning; out-of-range number refused with `LOOMORA_ERR_INVALID_ITEM` naming the field; setting it removes no result (use `loomora_editor_dependents`)
- [X] T014 [P] Write `core/tests/format/test_items_json.cpp` for `loomora_editor_items_json`: every kind returns the items in display order as one JSON array equal to the per-item `loomora_project_item_json` results; capacity-too-small row returns the length needed

### Backend editor additions

- [X] T015 Declare in `core/include/loomora_project.h` and implement in `core/src/c_api_project_extension.cpp` and `core/src/format/project_editor.cpp` `loomora_editor_set_extension(e, name, data, len)` (name must match `x-<namespace>/<path>`, validated like any entry name; NULL data removes; kept and copied on rewrite; dropped from light exports) so T013 passes
- [X] T016 [P] Implement `core/src/jobs/jobs.cpp` and `core/src/c_api_jobs.cpp`: `loomora_jobs_validate(json, editor, &report)` with the ranges of data-model.md (finite numbers; `network.mode` only `"local"`; `engine` in `auto|cpu|gpu`; `strategy` in `sequential|interleaved`; ids must exist else pruned with a warning); returns normalised JSON as a variable-size result; unknown members kept
- [X] T017 [P] Implement `loomora_editor_items_json` in `core/src/c_api_project_edit.cpp` (JSON array in display order, variable-size result)
- [X] T018 Add every new exported name to `core/loomora.exp`, `core/loomora.map` and the Windows export list the build uses (check `core/CMakeLists.txt` for the `.def`), then run `python tools/check_std.py` and the C header tests (`core/tests/format/header_c89.c`, `header_cpp98.cpp`) extended with the new headers

### UI foundations

- [X] T019 [P] Extend `ui/modern/windows-winui3/Native.cs` with `LibraryImport` declarations (declarations and UTF-8 conversion only) for the editor (`loomora_editor_create`, `_open_path`, `_close`, `_add_*`, `_replace_*`, `_remove_item`, `_dependents`, `_set_order`, `_set_title`, `_set_extension`, `_items_json`, `_save_path`), `loomora_project_export_path`, `loomora_validate_path`, the report accessors and the reader range functions that are not yet declared
- [X] T020 [P] Create `ui/modern/windows-winui3/Services/Clock.cs` (UTC `YYYY-MM-DDTHH:MM:SSZ`) and `Services/RandomBytes.cs` (16 bytes from the OS random source), the only places that read time and randomness
- [X] T021 [P] Create `ui/modern/windows-winui3/Services/Pickers.cs` helpers for open, save, folder pickers with the window handle (extend the existing `Prototype/Pickers.cs`; move it, keep behaviour)
- [X] T022 [P] Create `ui/modern/windows-winui3/Session/AppData.cs`: per-user folder (a private folder when `--ui-test` gives a work directory), atomic write (temp file then replace) of JSON files, corrupt or missing file returns the default
- [X] T023 Create `ui/modern/windows-winui3/Session/ProjectSession.cs`: state machine of data-model.md "Session" (`NoProject`, `Open(readOnly|editable)`, `Dirty`, `Saving`, `Closing`), owns the reader and editor handles, the item lists, the dirty flag, a `Changed` event; every long call runs on a worker thread with the progress and cancel callback and posts to the UI thread; a refused or failed operation leaves the previous state untouched
- [X] T024 [P] Create `ui/modern/windows-winui3/Session/Unavailable.cs`: the one table of the nine disabled features (`network.remote`, `nails.generate`, `compute.start`, `positioning.ar`, `transfer`, `support.3d`, `workshop.voice-mode`, `settings.voice`, `settings.language`) with their location and reason text from contracts/ui-session.md
- [X] T025 Declare the two run-time fallbacks of research D16 in `../loomora-docs/validation/fallbacks.json` (docs branch) with every field `tools/validate_records.py` requires: `webp-import` (`macro` `LOOMORA_FEATURE_WEBP_IMPORT`, `min_compiler` "not a compiler feature: looked up at run time, any compiler", `description`, `reason`: no WebP decoder in the imaging API, as on Windows 10 1809 without the extension, only the WebP choice is disabled) and `print-direct` (`macro` `LOOMORA_FEATURE_PRINT_DIRECT`, same `min_compiler` wording, `reason`: no PDF handler installed, only "Print" is disabled); `platform_ids` is `[]` for both, as for `dotnet8-windows10` (no Windows 10 1809 platform exists in `validation/platforms/`, and the project's proof scope is one OS per Modern UI); keep `python tools/validate_records.py` green
- [X] T026 Create the in-process test runner skeleton `ui/modern/windows-winui3/UiTest/ScenarioRunner.cs`, `Peers.cs` (find by `AutomationProperties.AutomationId`; invoke, value, toggle, selection peers), `ResultLines.cs` (PASS / FAIL / SKIP / summary lines of contracts/ui-test-mode.md) and the `--ui-test <scenario.json> [--workdir] [--report]` argument in `Program.cs`; exit status 2 with a SKIP line when there is no interactive desktop
- [X] T027 Make `tools/run_ui_tests.py` run the executable (`build/windows-modern/net10-x64/Loomora.WinUI.exe`) for each scenario in `tests/ui/scenarios/` (create the folder), print the lines, return the worst status, write logs under the build directory
- [X] T028 Add automation ids (`<page>.<control>`) to every control of every existing page and an accessible name where missing, in `ui/modern/windows-winui3/Prototype/Pages/*.xaml` and `Prototype/ShellWindow.xaml` (ids are the contract of the UI tests; list them in `tests/ui/automation-ids.md`)

**Checkpoint**: backend tests T010 to T014 compile and fail only on the missing behaviour; the extension entry and jobs validation pass; the UI builds with the session skeleton and `--ui-test` runs an empty scenario.

---

## Phase 3: User Story 1 - Save a project and get exactly the same project back (P1)

**Goal**: new, save, save as, close and quit keep the project and prompt on unsaved changes; the file round trips every field.

**Independent test**: backend `field_matrix.*` pass; scenario `unsaved` and the Project-page part of `roundtrip-matrix` pass.

### Tests first

- [X] T029 [P] [US1] Write `tests/ui/scenarios/unsaved.json` (prompts on New, Open, Close and quit; Cancel keeps the project; Discard drops; Save saves) and `tests/ui/scenarios/atomic-save.json` (save to a locked target fails with a message; the previous file is complete and still opens); the `unsaved` scenario also closes the application while a save is running (the close waits or the person cancels; the previous file stays complete, no temporary file left); `atomic-save` also does edit, save, edit, save (reader refreshed after each save)
- [X] T030 [P] [US1] Write the Project-page part of `tests/ui/scenarios/roundtrip-matrix.json`: title with every text variant of the matrix typed in `project.title`, Save as, `restart`, Open, `expect` the title; `expect_file` with `check: "matrix:project"`

### Implementation

- [X] T031 [US1] Implement in `Session/ProjectSession.cs` New (id from `RandomBytes`, time from `Clock`), Save, Save as (`loomora_editor_save_path`, atomic, `modified_at` from `Clock`, warnings from the report shown after success) and Close; title edit through `loomora_editor_set_title`; the dirty flag set by every editor call that succeeds; after a successful save the reader handle is reopened on the new file so that later reads and edits see the saved content
- [X] T032 [US1] Implement the unsaved-changes prompt (Save, Discard, Cancel) in `Session/ProjectSession.cs` and `Prototype/ProjectState.cs` replacement `Session/UnsavedPrompt.cs`, wired to New, Open, Close, the window close event and the quit path of `Prototype/ShellWindow.xaml.cs`
- [X] T033 [US1] Bind `Prototype/Pages/ProjectPage.xaml(.cs)` to the session: title, New, Save, Save as (profile and result choices are US3), Ctrl+N / Ctrl+S accelerators in `ShellWindow.xaml.cs`; remove the "not connected" notices from these controls; Save disabled when there is nothing to save or the project is read-only (reason in the help text)
- [X] T034 [US1] Show save failures and warnings as a message with the reason, what stayed unchanged and the next step (`Prototype/Notice.cs`), announced politely; a failed save leaves the session `Dirty`; the same message pattern (reason, what stayed unchanged, next step, announced politely) is used for every error of open, validate, export, picture import, nail table import, print and workshop file (FR-037), through one helper in `Prototype/Notice.cs`

**Checkpoint**: US1 scenarios and backend round-trip tests pass; a saved project reopens identical.

---

## Phase 4: User Story 2 - Open any valid `.loomora` file, refuse a bad one with a clear report (P1)

**Goal**: open, validate, light read-only, system activation, large files without freezing.

**Independent test**: `open-valid`, `open-invalid`, `light-readonly` scenarios; `field_matrix.reference_files`, `field_matrix.invalid_corpus`.

### Tests first

- [X] T035 [P] [US2] Write `tests/ui/scenarios/open-valid.json` (each `loomora_refgen` reference and each `valid-*` corpus file opens; each page lists the expected items and fields) and `open-invalid.json` (each invalid corpus file refused with the expected issue code in the report; the current project unchanged), generated from `tools/gen_invalid_corpus.py` and `core/tests/refgen.cpp` outputs by a helper `tools/gen_ui_scenarios.py`
- [X] T036 [P] [US2] Write `tests/ui/scenarios/open-errors.json`: a read-only file (opens, but Save is offered as Save as), a missing file, a file locked by another process, a path on a missing drive; each shows a message with the reason, what stayed unchanged and the next step, and the session is unchanged
- [X] T037 [P] [US2] Write `tests/ui/scenarios/light-readonly.json` (one block of steps per page; a block whose page is not bound yet is marked `pending` and reported as SKIP naming the task that binds it: T067, T078, T085 to T087; no pending block remains at the end of US6): a light project opens; every editing control and Save are disabled with the reason "This project is a light copy and cannot be edited"; the workshop and exports stay enabled; also covers the project title, the Compute pages, the Network choice and the result rename and delete (FR-005)
- [X] T038 [P] [US2] Write `tests/ui/scenarios/validate-file.json` (menu "Validate a file": a report for a valid, a warning-only and an invalid file; the current project is not replaced) and `file-activation.json` (second launch with a path and a drop open it in the running instance)

### Implementation

- [X] T039 [US2] Implement Open in `Session/ProjectSession.cs`: `loomora_project_open_path` on a worker thread, progress and Cancel in a dialog, the report (warnings on success, errors on failure) shown in `Prototype/Pages/ProjectPage.xaml` (existing report area), `loomora_editor_open_path` created lazily for a full project on the first edit; a light project sets read-only with the reason
- [X] T040 [US2] Implement "Validate a file" in `Session/ProjectSession.cs` with `loomora_validate_path` and show the report without opening the file; add the command to `Prototype/Pages/ProjectPage.xaml`
- [X] T041 [US2] Make editing controls honour read-only: add a `ReadOnlyReason` binding to `Prototype/Pages/*.xaml(.cs)` so every editing control is disabled with the reason as help text (done page by page in the story that owns the page; this task adds the shared behaviour in `Session/ReadOnly.cs`; each page applies it in the task that binds it: T033 (Project title), T067 (inputs), T078 (result rename and delete), T085 to T087 (Network and Compute pages))
- [X] T042 [P] [US2] Implement system activation: command-line path and second-launch redirection in `Program.cs` and `App.xaml.cs` (Windows App SDK single-instance), file drop on `Prototype/ShellWindow.xaml`
- [X] T043 [P] [US2] Implement `Session/FileAssociation.cs` (register and check `.loomora`, MIME `application/vnd.loomora+zip`, per-user `HKCU\Software\Classes`, open command with `"%1"`) and a "Register .loomora files" command in `Prototype/Pages/SettingsPage.xaml(.cs)` that says whether the files are registered (never silent, research D6)
- [X] T044 [US2] Large projects: lists read nails and steps in blocks through the reader range functions and are virtualised (`ListView` with an incremental source in `Session/BlockSource.cs`); never copy 5,000,000 steps into managed memory; progress shown for open and save

**Checkpoint**: valid files open with all content, invalid ones are refused with their issues; light is read-only.

---

## Phase 5: User Story 3 - Export full or light, all or some results (P1)

**Goal**: export profiles and result subsets, exact and validated.

**Independent test**: `field_matrix.export`, scenario `export-profiles`.

### Tests first

- [X] T045 [P] [US3] Write `tests/ui/scenarios/export-profiles.json`: full and light × all results, one result, a subset; each export `expect_file` with `check: "validate"` and `matrix:<name>`; the project id is kept; a light file has no source or target images, no `settings.json`, no extension entries; same options twice give equal decompressed content

### Implementation

- [x] T046 [US3] Implement Export in `Session/ProjectSession.cs` with `loomora_project_export_path` (profile, `result_ids`, `modified_at` from `Clock`, worker thread, progress, Cancel); a full export from a light project is refused with the backend message
- [X] T047 [US3] Bind the Save as / Export options of `Prototype/Pages/ProjectPage.xaml(.cs)` (profile radio, "All results" / "Selected results" with the real result list, destination picker) to `ExportAsync`; show the validation warnings after success

**Checkpoint**: every export combination validates and holds the expected items.

---

## Phase 6: User Story 4 - Prepare the inputs: images, supports, nail layouts, spools (P1)

**Goal**: the four input pages work on the real project; edits keep dependents rules; compute parameters are stored.

**Independent test**: for each page, perform each action, save, reopen, compare (`roundtrip-matrix`, `dependents`), plus backend module tests.

### Tests first

- [X] T048 [P] [US4] Write `core/tests/shape/test_shape.cpp` (`shape.*`): each of the 11 shapes resolves to a closed, finite polyline whose area and bounding box match independent values computed in `tools/gen_shape_vectors.py`; parameter ranges refused with the field name; `loomora_shape_frame_json` output is accepted by `loomora_editor_add_frame` and survives a round trip
- [X] T049 [P] [US4] Write `core/tests/image_ops/test_image_ops.cpp` (`image_ops.*`): each operation (brightness, contrast, gamma, blur, grayscale, threshold, inversion, crop with circular and rectangular mask, rotate, flip) against reference pixels from `tools/gen_image_vectors.py`; deterministic output; thumbnail within 256 × 256 px; type detection and suggested mode on fixed pictures; include a picture with EXIF orientation 6 (rotated): the decoded buffer handed to the backend is upright (see T058)
- [X] T050 [P] [US4] Write `core/tests/nails_io/test_nails_import.cpp` (`nails_io.*` import): valid CSV, TSV, JSON, SVG and DXF files; each kind of error (missing column, non-number, non-finite, duplicate id, outside the frame) reported with its line number and **no nail returned**; empty file; 100,000-row file; non-ASCII labels
- [X] T051 [P] [US4] Write `tests/ui/scenarios/roundtrip-matrix.json` parts for Images, Supports, Nail layouts and Spools: each field of the matrix set through the controls, Save, `restart`, Open, `expect` each control; `expect_file` with `matrix:<kind>`; the Images part imports a picture with EXIF orientation and expects the shown and stored picture upright and no metadata in the file
- [X] T052 [P] [US4] Write `tests/ui/scenarios/3d-preserved.json` (see contracts/ui-test-mode.md): a project with a 3D frame, its mesh, a 3D layout and a result opens, the frame, layout and result are listed read-only "3D, planned", the 3D support choice is disabled with its reason, the result is not offered to the workshop or the exports, and Save and export carry them unchanged (`expect_file` against the independent checker); the results list, the nail positioning page and the path export page do not offer the 3D result
- [ ] T053 [P] [US4] Write `tests/ui/scenarios/dependents.json`: change and remove a frame, layout, image and spool used by results; the dialog lists the dependent results; Cancel changes nothing; confirm deletes them; a change of a name, a label or an `available_length_mm` removes nothing (the table "Which changes count" of `docs/implementation/specs/002-loomora-file-format/data-model.md`)

### Backend implementation

- [X] T054 [P] [US4] Implement `core/src/shape/` and `core/src/c_api_shape.cpp` and `core/include/loomora_shape.h` (`loomora_shape_resolve`, `_validate`, `_frame_json`) in C++11; port the geometry of `ui/modern/windows-winui3/Prototype/ShapeOutline.cs` and `SupportZones.cs` and remove their logic from C# in T066
- [X] T055 [P] [US4] Implement `core/src/image_ops/`, `core/src/c_api_image.cpp` and `core/include/loomora_image.h` (`loomora_image_adjust`, `_crop_rotate`, `_thumbnail`, `_detect`) on caller RGBA8 buffers, deterministic, no allocation beyond the caller's output buffer plus one scratch buffer for blur
- [X] T056 [P] [US4] Implement `core/src/nails_io/` import side, `core/src/c_api_nails.cpp` and `core/include/loomora_nails.h` (`loomora_nails_import`, `loomora_nails_validate`): CSV, TSV, JSON, SVG and DXF parsers, line-numbered issues, all-or-nothing result
- [X] T057 [US4] Add the new functions to `core/loomora.exp`, `core/loomora.map`, the Windows export list, the headers C89 / C++98 tests, and declarations to `ui/modern/windows-winui3/Native.cs`

### UI implementation

- [X] T058 [P] [US4] Create `ui/modern/windows-winui3/Services/Pictures.cs`: decode PNG, JPEG, WebP to RGBA8 and encode PNG with the Windows imaging API, keep the original bytes as source; refuse an unreadable file with a message; apply the EXIF orientation when decoding so the buffer is upright and the stored target and thumbnail are upright; query the imaging API for a WebP decoder and, where there is none (Windows 10 1809), disable only the WebP choice with its reason (fallback `webp-import`, T025); for the `fallbacks` scenario the test-double build (T101) reads the switch `LOOMORA_TEST_NO_WEBP=1` and behaves as if no decoder existed
- [x] T059 [US4] Implement the dependents confirmation in `Session/ProjectSession.cs` (`loomora_editor_dependents` before every change or removal; dialog lists the results; `confirm_dependents` passed only after confirmation) and use it in T060 to T065 in place of `ProjectState.ConfirmDependentResultsAsync` (this task comes first so that T060 to T065 can call it)
- [X] T060 [US4] Bind `Prototype/Pages/ImagesPage.xaml(.cs)`: import through `Pictures` and `loomora_editor_add_image` (source bytes, PNG target, 256 px PNG thumbnail from `loomora_image_thumbnail`), list and remove images, detected type and suggested mode through `loomora_image_detect` (accept or change), type and mode saved in `jobs.json`
- [X] T061 [US4] Bind `Prototype/ImageEditorWindow.xaml(.cs)` and `Prototype/ImageEdit.cs`: crop (circular, rectangular), rotate, flip and the adjustments (brightness, contrast, gamma, blur, grayscale, threshold, inversion) through `loomora_image_crop_rotate` and `loomora_image_adjust`, preview from the returned buffer, processed target stored with `loomora_editor_replace_image`, adjustments saved in `jobs.json`; keep `ImageEdit` as view state only
- [X] T062 [US4] Bind `Prototype/Pages/SupportsPage.xaml(.cs)` and `ShapeConfigPanel.xaml(.cs)`: shapes and parameters through `loomora_shape_*`, `add_frame` / `replace_item`, exclusion zones add / remove / order (`loomora_editor_set_order`), outline preview from the resolved polyline; 3D choice stays labelled "planned" and disabled with its reason; a 3D frame (from an opened file) is listed read-only with the label "3D, planned", with no edit, preview or export action; the 3D support choice is a disabled control with its reason (`support.3d`)
- [X] T063 [US4] Bind `Prototype/Pages/LayoutsPage.xaml(.cs)` and `NailPicture.xaml(.cs)`: number, minimum distance and diameter (in `jobs.json` `layouts`), add, move, relabel, remove and list nails in blocks (`replace_layout_nails`, `layout_set_label`); layouts of a 3D frame are listed read-only
- [X] T064 [US4] Nail table import in `Prototype/Pages/LayoutsPage.xaml(.cs)`: pick a CSV, TSV, JSON, SVG or DXF file, import through `loomora_nails_import` and `loomora_nails_validate`; an error shows the line and its reason and imports nothing
- [x] T065 [US4] Bind `Prototype/Pages/SpoolsPage.xaml(.cs)` and `PaletteMapper.cs`: add, edit, reorder, remove spools, palettes CMYK, grayscale, custom up to 12 colours; every colour keeps a text name; weaving strategy saved in `jobs.json`
- [X] T066 [US4] Remove the logic that moved to the backend: `ShapeOutline.cs`, the geometry parts of `SupportZones.cs`, the image maths of `ImageEdit.cs`; keep presentation only; run `python tools/check_ui_logic.py`
- [X] T067 [US4] Make the Images, Supports, Nail layouts and Spools pages read-only for a light project through `Session/ReadOnly.cs` (T041): every editing control disabled with the reason as help text

**Checkpoint**: the four pages edit the real project; changes survive save and reopen; dependents are confirmed.

---

## Phase 7: User Story 5 - Use loaded results: workshop, instructions, machine files, nail files (P1)

**Goal**: everything that works on a result works on a loaded one, without recomputing; progress outside the file.

**Independent test**: `workshop-progress`, `exports-content` scenarios; `workshop.*`, `exports.*`, `nails_io.*` export tests; `field_matrix.use_mode_readonly`.

### Tests first

- [X] T068 [P] [US5] Write `core/tests/workshop/test_workshop.cpp` (`workshop.*`): `loomora_workshop_describe` for every step of the reference results in the three winding conventions (relative to travel, dial, technical CW / CCW) against expected lines from `tools/gen_workshop_vectors.py`; unweaving on known positions and on impossible input; progress store: save, load, atomic replace, corrupt file, wrong project or result id, bookmarks; the `loomora_progress_save` call takes `updated_at` from the caller (the backend reads no clock), and a test checks that the stored value is the one passed
- [X] T069 [P] [US5] Write `core/tests/exports/test_exports.cpp` (`exports.*`): the text and CSV list, G-code, structured SVG, machine JSON and CSV rebuilt from the stored sequence equal that sequence step by step (nail ids, labels, spool, rotation, type, levels); the PDF template checked by a small independent parser `tools/pdf_check.py` (page count, tile size, overlap, registration marks, scale); streaming to a sink on a 5,000,000-step result stays within a bounded memory
- [X] T070 [P] [US5] Write `core/tests/nails_io/test_nails_export.cpp`: each export format (CSV, JSON, DXF, SVG, drilling G-code with feed rate) re-imports to the same nails
- [x] T071 [P] [US5] Write `tests/ui/scenarios/workshop-progress.json` (step to 1,200, `restart`, resume at 1,200; the project file bytes and modification time unchanged; the progress file is in the private application data folder, not next to the project; "I am lost" finds a known position) and `exports-content.json` (each export file `expect_file` against the result); a second window on the same project and result writes progress atomically (last writer wins, no partial file)

### Backend implementation

- [X] T072 [P] [US5] Implement `core/src/workshop/` (step description, unweaving search, progress store with atomic file) with `core/src/c_api_workshop.cpp` and `core/include/loomora_workshop.h`; port the logic of `Prototype/WorkshopModel.cs` and `WorkshopUnweave.cs`
- [X] T073 [P] [US5] Implement the PDF template in `core/src/exports/pdf_writer.cpp`, `pdf_template.cpp` (PDF 1.4 over vendored zlib, deterministic; scale, tiling A4 / A3, overlap, registration marks) with `core/src/c_api_export.cpp` and `core/include/loomora_export.h` (`loomora_export_pdf_template`), streaming through the caller's sink with progress and cancel
- [X] T074 [US5] After T073, implement the instructions in `core/src/exports/instructions.cpp` (text and CSV list, illustrated data sheet with the safety margin as a PDF using `pdf_writer.cpp`) with `loomora_export_instructions` in `core/src/c_api_export.cpp`
- [X] T075 [US5] After T074, implement the machine files in `core/src/exports/machine.cpp` (weaving G-code, structured SVG, machine JSON, machine CSV rebuilt from the stored sequence without loss) with `loomora_export_machine` in `core/src/c_api_export.cpp`
- [X] T076 [P] [US5] Implement the export side of `core/src/nails_io/` (CSV, JSON, DXF, SVG, drilling G-code)
- [X] T077 [US5] Add the functions to `core/loomora.exp`, `core/loomora.map`, the Windows export list, the header tests and `Native.cs`

### UI implementation

- [X] T078 [US5] Bind the results list (Project and Workshop pages): list, rename (`replace_item`), delete after confirmation (`remove_item`), thumbnail and facts from the item JSON; a result is used as stored; rename and delete honour the read-only state (T041); a result that depends on a 3D frame is listed read-only, marked "3D, planned", and not offered to the workshop or the exports
- [X] T079 [US5] Bind `Prototype/Pages/WorkshopPage.xaml(.cs)`, `Prototype/WorkshopDialogs.cs` and the player window to `loomora_workshop_describe`: manual and automatic modes, pace, repeat, previous, next, visual pulse for every audio cue; the **Voice** mode stays visible and disabled with its reason (`workshop.voice-mode`); results that depend on a 3D frame are not offered
- [X] T080 [US5] Progress and bookmarks in the workshop: `loomora_progress_load` at open and `loomora_progress_save` after each step (folder `progress/` of `AppData`, `updated_at` from `Clock`), bookmarks, and the "I am lost" wizard through `loomora_workshop_unweave`; opening a project in use mode writes nothing next to it
- [X] T081 [P] [US5] Bind `Prototype/Pages/PositioningPage.xaml(.cs)` (outside the AR group): PDF template options and nail files through `loomora_export_pdf_template` and `loomora_nails_export` with a save picker; direct printing in `Services/Printing.cs` (PDF to a temporary file under AppData, `printto` verb on the chosen printer; message and "Export PDF" offered when no handler exists, research D7); the Print command checks for a PDF handler and, where there is none, is disabled with its reason (fallback `print-direct`, T025) while "Export PDF" stays; for the `fallbacks` scenario the test-double build (T101) reads the switch `LOOMORA_TEST_NO_PDF_HANDLER=1` and behaves as if no handler existed; results that depend on a 3D frame are not offered
- [X] T082 [P] [US5] Bind `Prototype/Pages/PathExportPage.xaml(.cs)`: text and CSV list, illustrated sheet with the safety margin, weaving G-code, structured SVG, machine JSON, machine CSV through `loomora_export_instructions` and `loomora_export_machine`, progress and Cancel; results that depend on a 3D frame are not offered
- [X] T083 [US5] Remove `Prototype/SampleData.cs` and the workshop logic of `WorkshopModel.cs` / `WorkshopUnweave.cs` once no page uses them; run `python tools/check_ui_logic.py`

**Checkpoint**: a loaded result can be woven, exported and printed; progress persists; the project file is untouched.

---

## Phase 8: User Story 6 - See clearly what is not available (P1)

**Goal**: the nine unconnected features (remote server, Generate nails, Start computation, AR, Transfer, 3D, Voice mode, Voice option) are visible, disabled, explained, unreachable.

**Independent test**: scenario `disabled-features`.

### Tests first

- [X] T084 [P] [US6] Write `tests/ui/scenarios/disabled-features.json`: for `network.remote`, `nails.generate`, `compute.start`, `positioning.ar` (every control of the group, including marker sheet export and Start placement session), `transfer` (navigation item), `support.3d`, `workshop.voice-mode` and `settings.voice` and `settings.language`: `expect_disabled` with the reason; an `invoke` is refused; Network shows "This device" selected and saved; Compute parameters stay editable and are saved in the project; Settings lists the nine with their reasons; add `tests/ui/scenarios/fallbacks.json` (runs on the test-double build of T101, which reads `LOOMORA_TEST_NO_WEBP=1` and `LOOMORA_TEST_NO_PDF_HANDLER=1`: only that control is disabled, with the reason)

### Implementation

- [X] T085 [P] [US6] Network: in `Prototype/Pages/NetworkPage.xaml(.cs)` select "This device" (saved in `jobs.json` `network`), disable "A remote server", the address, Connect, Disconnect and Encryption, with the reason as help text and accessible name, from `Session/Unavailable.cs`; honours the read-only state (T041)
- [X] T086 [P] [US6] Compute nails: in `Prototype/Pages/ComputeNailsPage.xaml(.cs)` disable **Generate nails** with its reason; every parameter (support, layout, placement, image, edge detector, thresholds, density method and percent, mesh) stays editable, validated by `loomora_jobs_validate` and saved in `jobs.json`; honours the read-only state (T041)
- [ ] T087 [P] [US6] Compute path: in `Prototype/Pages/ComputePage.xaml(.cs)` disable **Start computation** (and Stop and Save computation) with the reason; mode, fill pattern, nail count, line count, transparency, string diameter, contrast, resolution, engine, strategy stay editable and saved; the split-screen editor and previews show the real images and layout; honours the read-only state (T041)
  - [ ] open: the page is bound (items, parameters, validation, disabled Start, Stop and Save result, read-only), but the values saved in `compute_path` do not survive the restart until the `jobs` module of the backend accepts the members of ADR 0026 (`mode` photo or vector, `algorithm`, `max_length_m`, `error_threshold_pct`, `start_nail`, no `nail_count`; branch `feat/winui3-functional-ui-core-jobs`): the current module refuses them, so `disabled-features` fails 5 checks after the restart (steps 112 to 117: Solid shapes, lines, interleaved, resolution, engine)
- [X] T088 [P] [US6] Nail positioning: disable the whole Augmented reality group in `Prototype/Pages/PositioningPage.xaml(.cs)` (marker sheet export and Start placement session included); make the AR session window (`Prototype/ArSessionWindow.xaml(.cs)`) unreachable (edits the same page as T081: do it after T081)
- [x] T089 [US6] Transfer: in `Prototype/ShellWindow.xaml(.cs)` and `Prototype/Navigation.cs` keep the item visible, mark it unavailable, make it unselectable (keyboard and automation) and give it the reason as help text; the page `Prototype/Pages/TransferPage.xaml` is not navigated to
- [X] T090 [US6] List the nine disabled features with their reasons in Settings > "Features not available here" from `Session/Unavailable.cs` (`Prototype/Pages/SettingsPage.xaml(.cs)`), one source for every place; the Voice and Language options of Settings are shown disabled and not stored

**Checkpoint**: the nine features cannot be triggered by mouse, keyboard or assistive technology, and are explained in place.

---

## Phase 9: User Story 7 - Settings and recent projects persist (P2)

**Independent test**: scenario `settings`.

- [X] T091 [P] [US7] Write `tests/ui/scenarios/settings.json`: change theme, winding convention, pace beep and visual pulse (the Voice option is disabled and not stored); `restart`; each is applied before the first window is shown; no setting appears in any project file; open two projects, check the recent list; select a missing recent project and get the message with "Remove from list"
- [X] T092 [US7] Implement `Session/Settings.cs` and `Session/Recents.cs` over `AppData` (`settings.json` of data-model.md: `theme`, `winding`, `pace_beep`, `visual_pulse`, `recent` of at most 10 `{path, title, opened_at}`); defaults when missing or corrupt
- [X] T093 [US7] Bind `Prototype/Pages/SettingsPage.xaml(.cs)` and apply the theme to every open window at start and on change (`Prototype/ShellWindow.xaml.cs`); pass the winding convention to `loomora_workshop_describe`; the Language option is shown disabled with its reason (English only) and is not stored
- [X] T094 [US7] Show the recent projects on `Prototype/Pages/ProjectPage.xaml(.cs)`; a missing file shows the message and offers removal

**Checkpoint**: settings and recents survive a restart and never enter a project file.

---

## Phase 10: User Story 8 - Trust the format: the test battery (P1)

**Goal**: one command proves, per kind and per field, that what is saved is what is loaded, in the backend and through the UI.

**Independent test**: `python tools/verify.py quick` shows `field matrix` and `ui test windows modern`; the lossy double fails each field.

- [X] T095 [US8] Complete `tests/ui/scenarios/roundtrip-matrix.json` for Project, Images, Supports, Nail layouts and Spools: every field of the matrix typed through the controls, saved, restarted, reopened and read back; the matrix generator (T009) and this scenario share one values file `tests/ui/matrix-values.json` generated by `tools/gen_field_matrix.py` closed by the owner on 2026-11-24: the Compute nails, Compute path and Network parts are not covered (the Compute pages are being implemented, Network has no field outside jobs.json); the rest is covered
  - [X] the values file `tests/ui/matrix-values.json` is generated by `python tools/gen_field_matrix.py --write-values` (`--check-values` fails on a stale file or on a matrix field with no UI rule) and the scenario is generated from it by `tools/gen_roundtrip_scenario.py` (called by `tools/gen_ui_scenarios.py`)
  - [X] Project (title, every text variant), Images (name variants), Supports (names, heart and star outlines), Nail layouts (names, read back nail count and support) and Spools (names, diameter and length where no result depends on them): typed, saved, restart, reopened, read back, `expect_file`; 512 checks, 508 passed, 4 failed on the Windows modern build
  - [ ] open, the 4 failing checks (the application differs from the independent matrix): the heart and star outlines of a support (`frame.outline.params`, `frame.outline.polyline`), the optional `domain` of a spool that Save adds, the source JPEG of an imported picture that is stored 32 x 16 px without its orientation instead of upright, and (T096) the thumbnail and settings members that Rename drops from a result
  - [ ] open: the fields no control reaches are listed with their reason in the `fields` and `*.skipped` members of the values file (colour, opacity, material and domain of a spool; background and exclusions of a support; position, label and 3D fields of a nail; colour mode and shape of an image; the largest and empty values the controls refuse; every field of `x-loomora/jobs.json`, left out until the owner decides the token values)
- [X] T096 [US8] Complete `tests/ui/scenarios/roundtrip-matrix.json` for Compute nails, Compute path, Network, results (rename, delete) and Settings the same way, using the same values file closed by the owner on 2026-11-24: the Compute nails, Compute path and Network parts are not covered (the Compute pages are being implemented, Network has no field outside jobs.json); the rest is covered
  - [X] results (rename, delete through the menu of a result row) and Settings (every token of every setting, three rounds with a restart) from the values file
  - [ ] blocked: Compute nails and Compute path (ADR 0025 amendment, T083, T086, T087) and Network (its only project field is `network.mode` of `x-loomora/jobs.json`: jobs token values wait for an owner decision)
- [X] T097 [P] [US8] Write `tests/ui/scenarios/a11y-names.json`: every working control has an automation id and an accessible name; status changes (progress, errors, saved, refused) raise live-region events; Tab order follows reading order on the Project, Nail layouts and Workshop pages
- [X] T098 [P] [US8] Write `tests/ui/scenarios/large-project.json` with a generated 100,000-nail / 5,000,000-step project (`core/tests/refgen.cpp` option or `tools/gen_large_project.py`): open, browse, save; a heartbeat timer in `UiTest/ScenarioRunner.cs` fails the check if the UI thread is blocked for more than 1 second (SC-004)
- [X] T099 [P] [US8] Write `tests/ui/scenarios/usual-project-timing.json` with a generated usual project (200 nails, 3,000 steps, 3 images): open, save and export are each timed by the runner and must be under 3 s on the reference test bench of requirements §15.1.2 (SC-004)
- [X] T100 [P] [US8] Add a lossy double to the UI battery: `UiTest` option `--lossy <kind.field>` that makes `ProjectSession` drop that field on save (test build only, `#if LOOMORA_UI_TEST_DOUBLE`, switched on by the MSBuild property `-p:LoomoraUiTestDouble=true`), and a scenario `lossy-double.json` asserting `roundtrip-matrix` fails and names the field, for every field (FR-043, SC-009)
- [X] T101 [US8] Add the test-double build option to `tools/build.py windows modern` (flag `--ui-test-double`, a separate output folder `build/windows-modern-testdouble/`) and to `ui/modern/windows-winui3/Loomora.WinUI.csproj` (define `LOOMORA_UI_TEST_DOUBLE` only when the property is set); the default and published builds never contain the double (checked by `tools/verify.py`)
- [x] T102 [US8] Wire the battery into `tools/verify.py`: a step `field matrix` (ctest regex of `quickstart.md`, plus `tools/gen_field_matrix.py --check`) and a step `ui test windows modern` (`tools/run_ui_tests.py`, skipped with its reason on a headless host, never counted as a pass); one line per check; a failing line names the item kind and the field (done: `verify.py quick` runs `field matrix` (Catch2 tags of the quickstart regex, `--check-values`, `--check-schemas`), `ui double` (`check_ui_double.py`) and one `ui test windows modern <scenario>` line each for `a11y-names`, `usual-project-timing`, `roundtrip-matrix`; the new mode `verify.py ui-full` runs `large-project` and `lossy-double` (builds the test double first))
- [X] T103 [US8] Run both sets on x64 and, where hardware is available, ARM64 (files written on one architecture must open on the other: the reference files of `field_matrix.reference_files`) and write the verdict notes (a line per run, not stored evidence, unless something new) in `docs/implementation/validation/results/004-winui3-functional-ui/` on the docs branch x64 done on 2026-11-24 (verdict in docs/implementation/validation/results/004-winui3-functional-ui/phase10-verdict.md); ARM64 not run, no ARM64 host available

**Checkpoint**: `verify.py quick` is green, and removing any one field from the writer or reader turns it red with that field named.

---

## Phase 11: Polish & cross-cutting

- [ ] T104 [P] Check keyboard-only use, high contrast, dark theme, 500 epx width and the largest text size on the Project, Nail layouts and Workshop pages (manual item 5 of `quickstart.md`); the contrast ratios of requirements §12.1 are checked by eye or with a contrast checker; a Narrator pass is not required (owner, 2026-11-22); fix findings in the page XAML
- [ ] T105 [P] Check FR-030: no "Not connected in this prototype" notice, no `SampleData`, no "Sample data, not your project" label remains on a working page (`grep` in `ui/modern/windows-winui3/`); update the page descriptions that say "prototype"
- [X] T106 [P] Update `docs/requirements-specification.md` (main repo): §9.1 gains the `x-loomora/jobs.json` extension entry (option A, decided on 2026-11-22), §2.3 lists the nine features not available in the Windows Modern UI (remote server, Generate nails, Start computation, AR, Transfer, 3D supports, Voice mode, Voice option) and the two run-time fallbacks (WebP import on Windows 10 1809, direct printing without a PDF handler), §2.2.1 notes the backend modules the UIs share
- [ ] T107 Check that the ADR of T003 still matches what was implemented (entry name, content, light exclusion, pruning of dangling ids) and amend it on the docs branch if not
- [ ] T108 Run `python tools/verify.py quick` and `python tools/check_ui_logic.py`; run `python tools/verify.py full` only if a graphical component was added (not expected); report the branch, commits, what was verified and what was not, and **wait for the owner's approval** before any merge
- [ ] T109 After approval only: archive the spec (docs branch adds `specs/004-winui3-functional-ui/` to `docs/implementation/specs/`, then a main-repo commit removes it from `specs/` and fixes references), per `CLAUDE.md`

---

## Requirement coverage map

| Requirement | Tasks |
|---|---|
| FR-001 | T031, T039, T046 |
| FR-002 | T012, T029, T031 |
| FR-003 | T035, T039 |
| FR-004 | T012, T071, T080 |
| FR-005 | T033, T037, T041, T067, T078, T085 to T087 |
| FR-006 | T045, T046, T047 |
| FR-007 | T010, T030, T051, T095, T096 |
| FR-008, FR-009, FR-010 | T010, T051 |
| FR-011 | T029, T032 |
| FR-012 | T039, T044, T098 |
| FR-013 | T010, T052, T062, T063, T078, T079 |
| FR-014 | T038, T042, T043 |
| FR-015 | T038, T040 |
| FR-016 | T069, T078 |
| FR-017 | T053, T059 |
| FR-018 | T049, T055, T058, T060, T061 |
| FR-019 | T048, T054, T062 |
| FR-020 | T050, T056, T063, T064 |
| FR-021 | T065 |
| FR-022 | T086, T087 |
| FR-023 | T078 |
| FR-024, FR-025 | T068, T071, T072, T079, T080 |
| FR-026 | T069, T070, T073, T076, T081 |
| FR-027 | T069, T074, T075, T082 |
| FR-028, FR-029 | T091 to T094 |
| FR-030 | T033, T083, T105 |
| FR-031, FR-032, FR-033 | T024, T084 to T090 |
| FR-034 | T025, T058, T081, T084 |
| FR-035 | T028, T097 |
| FR-036 | T104 |
| FR-037 | T034, T036 |
| FR-038, FR-039, FR-041 | T010, T012, T071 |
| FR-040 | T026 to T028, T095, T096 |
| FR-042 | T102 |
| FR-043 | T011, T100 |
| SC-001 | T010, T095, T096 |
| SC-002, SC-003 | T012, T035, T045 |
| SC-004 | T098, T099 |
| SC-005 | quickstart manual item 7 |
| SC-006 | T012, T071 |
| SC-007 | T084 |
| SC-008 | T097, T104 (contrast by eye, accepted) |
| SC-009, SC-010 | T011, T100, T102 |

---

## Dependencies & Execution Order

- Phase 1 → Phase 2 (blocks all stories). Within Phase 2: T009 → T010..T014 (tests) → T015..T018 (editor additions) in parallel with T019..T028 (UI foundations); T023 needs T019, T020, T022; T026 needs T023; T027 needs T026.
- US1 (Phase 3) needs Phase 2. US2 needs US1's session. US3 needs US2's open (to have a project to export) and the matrix. US4 needs US1 and US2; its backend tasks (T048..T057) can start right after Phase 2, in parallel with US1 to US3. US5 needs US2 (open) and US4 only for the results list shape; its backend tasks (T068..T077) can start after Phase 2. US6 needs US4 for `jobs.json` saving (T063 / T065 not required; T016 and T015 suffice). US7 needs Phase 2 only. US8 needs every other story for the completed scenarios; its harness is already in Phase 2.
- T001 (prototype work) then T002 (branches) then T003 (ADR, option A) come before any code; T015 and T016 wait for T003. T025 (fallbacks) comes before T058 and T081. T088 follows T081; T101 follows T100; T073, T074 and T075 run in this order (they share `core/src/c_api_export.cpp` and `pdf_writer.cpp`); T059 comes before T060.
- Within a story: tests → backend → `Native.cs` declarations → UI binding → removal of the C# logic.
- Parallel agents each use their own worktree and build directory (never share `build/`).

### Parallel opportunities

- Phase 2: T010..T014 together; T016 with T017; T019..T022 and T024 together.
- After Phase 2: backend modules shape (T054), image_ops (T055), nails import (T056), workshop (T072), exports (T073), nails export (T076) are independent files; the UI session stories US1 to US3 proceed in parallel with them.
- US6 tasks T085..T088 touch different pages: parallel.

### Parallel example: backend modules after Phase 2

```text
Agent A (worktree ../loomora-shape):    T048 then T054
Agent B (worktree ../loomora-image):    T049 then T055
Agent C (worktree ../loomora-nails):    T050, T070 then T056, T076
Agent D (worktree ../loomora-workshop): T068 then T072
Agent E (worktree ../loomora-exports):  T069 then T073
```

Then one agent does T057 and T077 (export lists, `Native.cs`) after merging the owner-approved branches.

## Implementation Strategy

- **MVP**: Phases 1, 2, 3 and 4 plus the backend round-trip tests: a person can create, save, open and validate real projects, and the battery already proves the file. Demonstrate before going on.
- **Increment 2**: US3 (export), US4 (inputs), then US5 (results). Each is a mergeable branch group after the owner's approval.
- **Increment 3**: US6 and US8 completion, then US7 and Polish.
- Tests first in every phase; a test that passes before its code exists is a bug in the test.
- The owner approves each merge; a sub-agent's report is not an approval.
