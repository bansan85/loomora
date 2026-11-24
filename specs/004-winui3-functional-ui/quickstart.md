# Quickstart: validating the WinUI 3 Functional Interface

Run from the repository root on a Windows host with Visual Studio, the .NET SDK pinned in `ui/modern/windows-winui3/global.json` and Python 3.8+. The submodule is needed for the archived spec 002 schemas: `git -c protocol.file.allow=always submodule update --init docs/implementation`. WSL builds go under `~/loomora-build/<target>`, never `/tmp`.

## 1. Backend

```text
python tools/build.py            # host backend and tests (see tools/build.py --help for presets)
ctest --test-dir build/host-msvc -C Release -R "field_matrix|jobs|shape|image_ops|nails_io|exports|workshop|header|capi"
```

Expected: every check passes; `field_matrix.lossy_double` passes only because the lossy writer makes the matrix fail (FR-043, SC-009).

## 2. File checks

```text
python tools/check_loomora.py <file.loomora>      # independent reader, on the matrix output and on exports
python tools/gen_field_matrix.py --check <dir>     # expected content versus the files the tests wrote
```

Expected: no error on any produced file; the matrix comparison reports 0 lost, altered or reordered fields (SC-001).

## 3. UI test set (needs an interactive Windows desktop)

```text
python tools/build.py windows modern
python tools/run_ui_tests.py                       # all scenarios; or: --scenario roundtrip-matrix
```

Expected: one line per check, `summary: N checks, N passed, 0 failed`; on a headless host the run is reported as skipped with its reason, not as passed.

## 4. The standard verification

```text
python tools/verify.py quick
```

Expected: one line per check, including `field matrix` (the Catch2 tests carrying the tags of the regex of step 1, `gen_field_matrix.py --check-values` and `--check-schemas`), `ui double` (`check_ui_double.py`: the default build holds no test double) and one `ui test windows modern <scenario>` line for each of `a11y-names`, `usual-project-timing` and `roundtrip-matrix` (about 3 minutes); a failing UI line names the failing steps and the item kind and field of the FAIL lines; `check_ui_logic` still passes (no logic in the UI). On a headless host the UI lines are `SKIP` with their reason, never a pass. `verify.py full` is not needed (no new graphical component).

```text
python tools/verify.py ui-full
```

`ui-full` runs only the long scenarios, on a Windows host with an interactive desktop: `large-project` (`--timeout 1800`) and `lossy-double` (it first builds the test-double build with `python tools/build.py windows modern --ui-test-double`, then runs with `--double-exe build/windows-modern-testdouble/net10-x64/Loomora.WinUI.exe`); it takes over an hour. Run `python tools/build.py windows modern` first.

## 5. Manual checks (not covered by the scenarios)

1. Create a project, import a picture, choose a support, add nails by hand and by a CSV file, add three spools, save, close the application, double-click the `.loomora` file: the application opens it with everything in place (User Story 1, FR-014).
2. Open a reference project with results; open the workshop, go to a late step, close the application, reopen: it resumes; the file's modification time did not change (User Story 5).
3. Print the PDF template to a real printer and to "Microsoft Print to PDF" (research D7); a machine with no PDF handler shows the message.
4. Visit Network, Compute nails, Compute path, Nail positioning, Transfer, Supports (3D), Workshop (Voice mode) and Settings (Voice, Language): the nine features are disabled with their reason, by keyboard; Settings lists them (User Story 6). A manual Narrator pass is not required in this feature.
5. High contrast, dark theme (contrast ratios by eye or with a contrast checker), 500 epx window and the largest text size on the Project, Nail layouts and Workshop pages: controls reachable and readable (SC-008).
6. Open the 100,000-nail / 5,000,000-step project from `large-project`: the window stays responsive while it opens and saves (SC-004).
7. SC-005 by hand: someone who has not seen the application creates a project with an image, a support, a layout and a spool, saves, closes, reopens, in under 10 minutes.

## Acceptance map

| Spec item | Check |
|---|---|
| SC-001, FR-007, FR-038 | step 1 `field_matrix.roundtrip`, `field_matrix.export`; step 3 `roundtrip-matrix` |
| SC-002, FR-003 | `field_matrix.reference_files`, `field_matrix.invalid_corpus`; `open-valid`, `open-invalid` |
| SC-003, FR-006 | `field_matrix.export`; `export-profiles` |
| SC-004 | `field_matrix.thresholds`; `large-project`; manual 6 |
| SC-006, FR-004, FR-025 | `field_matrix.use_mode_readonly`; `workshop-progress` |
| SC-007, FR-031 to FR-034 | `disabled-features`, `fallbacks` |
| SC-004 usual size | `usual-project-timing` |
| SC-008, FR-035, FR-036 | `a11y-names`; manual 5 |
| SC-009, FR-043 | `field_matrix.lossy_double` |
| SC-010, FR-042 | `verify.py quick` summary |
