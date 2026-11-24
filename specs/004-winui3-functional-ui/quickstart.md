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
python tools/verify.py --list
python tools/verify.py quick
python tools/verify.py <check-name>
python tools/verify.py --changed [--base <ref>]
```

`--list` prints every check by name and where it runs. Each check prints one line (PASS, FAIL or SKIP, with its time) and can be run alone by its name, for example `python tools/verify.py field-matrix` or `python tools/verify.py ui-test-roundtrip-matrix`; `--only <name>[,<name>]` limits a mode to some checks. A run ends with `<mode>: N passed, N failed, N skipped in T s`.

`quick` (the default) is a global sanity check of a few seconds up to about one minute, not an exhaustive test: `build` (core, incremental), `format-files`, `run-vectors-legacy`, `ui-project`, `ui-logic` and `field-matrix` (`gen_field_matrix.py --check-values` and `--check-schemas`). It drives no desktop and runs no long Catch2 or vector suite.

`--changed` reads `git diff --name-only` against the merge base with `feat/winui3-functional-ui` (`--base <ref>` to change it), maps each path to the checks that cover it with the table `CHANGE_MAP` of `tools/verify.py`, prints the mapped paths with their checks and the paths it did not map, and runs only those checks. A path with no check runs nothing and is reported, never counted as a pass. For example `ui/modern/windows-winui3/Prototype/Pages/SettingsPage.xaml.cs` maps to `build-windows-modern`, `ui-logic`, `ui-test-usual-project-timing` and the scenario that uses the most controls of that page; `tests/ui/scenarios/<name>.json` maps to `ui-test-<name>`; `tools/gen_field_matrix.py` maps to `field-matrix`. `--changed --list` prints this mapping and runs nothing.

The UI steps that need the regular executable (`ui-test-<scenario>` except `ui-test-lossy-double`, and `run-vectors-modern`) are preceded by ONE build: when `build/windows-modern/net10-x64/Loomora.WinUI.exe` does not exist, the mode first runs `python tools/build.py windows modern` and prints it as its own line `build windows modern` (time and exit code). If that build fails, each of those UI steps prints `FAIL` with the build error, never `SKIP`. On a headless host the UI lines are `SKIP` with their reason, never a pass. A failing UI line names the failing steps and the item kind and field of the FAIL lines. UI runs are one at a time.

```text
python tools/verify.py all
```

`all` (only when the owner asks for it) is `quick` plus: `ctest` (the whole backend), `readonly`, `run-vectors-modern`, `cli-validate`, `corpus-validator`, `field-matrix-tests` (the Catch2 tests carrying the tags of the regex of step 1), `std` (WSL or a host with g++), `records`, `diff-verdicts`, `run-vectors-selftest`, `ui-double` (`check_ui_double.py`: the default build holds no test double) and the UI scenarios `ui-test-usual-project-timing`, `ui-test-a11y-names` and `ui-test-roundtrip-matrix`. The missing executable is built first by the mode itself. `verify.py full` is not needed (no new graphical component); `check_ui_logic` still passes (no logic in the UI).

```text
python tools/verify.py ui-full
```

`ui-full` runs only the long scenarios, on a Windows host with an interactive desktop: `ui-test-large-project` (`--timeout 1800`) and `ui-test-lossy-double` (it first builds the test-double build with `python tools/build.py windows modern --ui-test-double`, then runs with `--double-exe build/windows-modern-testdouble/net10-x64/Loomora.WinUI.exe`); it takes over an hour. When `ui-test-large-project` needs the regular executable and it is missing, the mode first builds it with `python tools/build.py windows modern` (own line, time and exit code; a failed build makes the step `FAIL`). Like `all` and `full`, it runs only when the owner asks for it.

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
| SC-010, FR-042 | `verify.py all` summary |
