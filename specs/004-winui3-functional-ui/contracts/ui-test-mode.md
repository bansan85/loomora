# Contract: the `--ui-test` mode

`Loomora.WinUI.exe --ui-test <scenario.json> [--workdir <dir>] [--report <file>]` runs a scenario against the real main window and exits. It is a probe mode like `--validate-project`: no human input, no network, nothing outside the work directory and the scenario's own application data folder (a private one, never the user's).

## Result lines

One line per check on standard output (and in the report file), then a summary:

```text
PASS <scenario>/<step> <what was checked>
FAIL <scenario>/<step> <kind>.<field>: expected <x>, read <y>
SKIP <scenario>/<step> <reason>
summary: <n> checks, <p> passed, <f> failed, <s> skipped
```

Option of the test-double build only: `--lossy <kind.field>` (with `--ui-test`) makes `ProjectSession` drop that field from the project on every save (`kind.field` as `tools/gen_field_matrix.py` names a field: `manifest.title`, `spool.diameter_mm`, `jobs.layouts.*.min_distance_mm`; `*` stands for every member of an object). The option exists only in the build made by `python tools/build.py windows modern --ui-test-double` (MSBuild property `LoomoraUiTestDouble=true`, symbol `LOOMORA_UI_TEST_DOUBLE`, output `build/windows-modern-testdouble/`); the default and published builds refuse it as an unknown option (status 2) and contain neither the option nor the class behind it, which `python tools/check_ui_double.py` checks. A field the double cannot drop prints a `FAIL <scenario>/lossy-double LOSSY-DOUBLE-ERROR <kind.field>: <reason>` line.

Exit status: 0 all passed (skips allowed and counted), 1 a failure, 2 usage or no interactive desktop (the line says so; `verify.py` reports it as a skip with the reason, never as a pass).

## Scenario file

JSON with `name`, `files` (optional: fixtures) and `steps`; the runner ignores the descriptive keys `description` and `assumptions`. A step is one of:

| Step | Effect |
|---|---|
| `{"go": "<automation id>"}` | select a navigation item by its id as written in `tests/ui/automation-ids.md` (for example `shell.nav-project`, `shell.nav-images`); fails when the item is unavailable |
| `{"set": "<automation id>", "value": v}` | type into a text box, choose in a combo box, toggle, select a radio |
| `{"invoke": "<automation id>"}` | press a button through its invoke peer; fails if disabled |
| `{"expect": "<automation id>", "value": v}` | read the control back and compare; on an InfoBar the value read is its Message text (`"contains": "<text>"` instead of `value` compares a part of the text) |
| `{"expect_disabled": "<automation id>", "reason": "..."}` | disabled, named, reason in the help text, and an invoke is refused |
| `{"pick": "<path>"}` | answer the next file or folder picker with this path, relative to the work directory |
| `{"answer": "<dialog button>"}` | answer the next dialog |
| `{"expect_list": "<automation id>", "rows": [...]}` | rows in order, cell by cell |
| `{"expect_file": "<path>", "check": "validate" \| "matrix:<kind>" \| "image-fields" \| "image-upright" \| "same-bytes", "case": "<variant>", "ignore": ["<kind.field>", ...]}` | check the produced file (validate with the backend; compare with the independent expected content; `image-fields` (with an `images` array of `{name, width_px, height_px}` in the order of the import): `python tools/gen_ui_scenarios.py --check-image-fields <file> --images <json>`, the `image.name`, `image.width_px` and `image.height_px` of every image, each field that differs named in the failure; `image-upright`: `python tools/gen_ui_scenarios.py --check-upright <file>`, every picture stored upright and no metadata in any entry; unchanged bytes and modification time); `case` is the variant name of the field matrix the file is compared with (for example `text-emoji`) and goes with `matrix:<kind>`; `matrix:<kind>` compares only the entries of that kind (`project`, `frames`, `layouts`, `nails`, `images`, `spools`, `results`, `jobs`, `extensions`: `--kind` of `tools/gen_field_matrix.py --check`); the optional `ignore` lists fields the application sets on its own (`manifest.modified_at`), each passed as `--ignore`; the optional `results` lists result identifiers (numbers) and goes with `matrix:results`: only those results are compared and the file may hold no other (`--results` of `tools/gen_field_matrix.py --check`; the steps of a result are its `sequence.bin`, part of `results`) |
| `{"wait": <milliseconds>}` | pause (at most 10,000 ms) for what a page does after an action returned, for example a save that refills the list the next step selects from |
| `{"restart": true}` | close the session as `close` does (an armed `answer` responds to a prompt) and start a fresh one on the same application data folder; when the process has already exited, only start the fresh one |
| `{"lock": "<path>"}` | hold the file in the work directory with exclusive access (created empty when absent) until `unlock <path>` or the end of the run |
| `{"unlock": "<path>"}` | release a file held by `lock` |
| `{"close": true}` | close the main window as its close button does; an armed `answer` responds to the prompt if one appears; the step passes only when the process exits within the timeout. With `"stays": true` it passes only when the process is still running after the timeout (a Cancel answer keeps the session) |
| `{"expect_no_file": "<pattern>"}` | no file in the work directory matches the glob (for example `*.tmp-*`, the temporary file `<target>.tmp-<random>` of a save) |
| `{"launch": "<path>"}` | start a second instance of the application with the file as its command-line argument, as the shell does for a double-click or "Open with"; passes when the second process exits within the timeout while the first is still running (the first opens the file as Open does; an armed `answer` responds to its prompt) |
| `{"drop": "<path>"}` | drop the file on the main window as a file drag and drop does; same behaviour as Open |
| `{"timer": "<name>"}` | start (or restart) a named stopwatch of the application process |
| `{"timer_stop": "<name>", "max_ms": N}` | stop the stopwatch and write one line with the measured time: PASS when it is at most `max_ms` (any time passes when `max_ms` is absent: the time is only reported), FAIL `timer.<name>: expected at most N ms, read M ms` above it, FAIL when no such timer was started. The two steps must be in the same application process (no `restart` or `close` between them). The measure runs from the start step to the end of the stop step, so it includes the polling of the `expect` steps in between (50 ms at most) and not the file pickers, which a `pick` step answers at once |
| `{"heartbeat": "start"}` / `{"heartbeat": "check", "max_ms": N}` | watch the UI thread (SC-004): a timer of the window's dispatcher ticks every 100 ms (`UiTest/Heartbeat.cs`); `check` ends the watch and passes when the longest time between two ticks, the time since the last tick included, was at most `max_ms` (default 1000), FAIL `heartbeat: expected the UI thread blocked at most N ms, read M ms` otherwise. The PASS line gives the longest gap measured. The two steps must be in the same application process |
| `{"expect_named": "window" \| "<automation id>"}` | every working control under the scope (`window`: the shell and the page shown; or the control with this id) has an automation id that is listed in `tests/ui/automation-ids.md` (an id with `<N>` there stands for digits) and a non-empty accessible name read through its peer; working controls are buttons, check and radio buttons, text, number and password boxes, combo boxes, sliders, toggle switches, radio groups, lists, expanders, progress bars, info bars and navigation items; the parts of a control's own template and the rows of a list are not counted (`automation-ids.md`, "Not covered"); one FAIL line per control that lacks an id, a listed id or a name, and per row of a list whose name is empty or is the name of its class |
| `{"expect_live": "<automation id>", "setting": "polite" \| "assertive" \| "any"}` | the control is a live region: its `AutomationProperties.LiveSetting` and the live setting of its peer are Polite or Assertive (the one named when `setting` is given; `any` is the default) |
| `{"expect_announced": "<automation id>"}` | the control raised a `LiveRegionChanged` event that the runner received as a UI Automation client (the way a screen reader does: an event handler on the window, subtree scope), since the last action step (`go`, `set`, `invoke`, `drop`, `launch` empty the list of events); passes within the step timeout, fails with the ids that did raise one |
| `{"expect_tab_order": "<scope id>", "first": "<automation id>"}` | gives the focus to `first`, then moves it as the Tab key does (`FocusManager.TryMoveFocus(Next)`) until it leaves the scope (the control with this id, usually `shell.content-frame`) or comes back to a stop already visited; passes when every stop has an automation id (its own or its control's), the stops follow the reading order (a stop is after the previous one when it is on a lower row, or on the same row and not to its left; positions are those of the content, scrolling does not change them) and every enabled working control of the scope is reached by Tab (the radio buttons of a group count as the group, an empty list takes no focus; a list is entered on its first row); the Tab key is posted to the window of the XAML content (`WM_KEYDOWN` and `WM_KEYUP` on the content bridge), never sent with `SendInput`: the system keyboard goes to the window in front, which another application or another test run may own, so the window does not need to be in front |

Paths of `pick`, `expect_file`, `lock`, `unlock`, `launch`, `drop` and `expect_no_file` are relative to the work directory, which is created empty for each run. The `files` key lists fixtures copied from `tests/ui/fixtures/` into the work directory at the same relative path; a scenario lists one only when a step opens a file that no earlier step creates (the scenarios create their own project files with Save as). A scenario never copies itself into the work directory.

Automation ids are stable and documented per page in the scenario helper (`<page>.<control>`, for example `layouts.nail.label`). Every working control must have one and an accessible name (a missing one fails the scenario `a11y-names`).

## Scenarios that must exist

| Scenario | Covers |
|---|---|
| `roundtrip-matrix` | every page, every field of the field matrix typed through the controls, save, `restart`, read back |
| `open-valid` | every reference file and valid corpus file opens with the expected content on each page |
| `open-invalid` | every invalid corpus file is refused with the expected issue; the current project is unchanged |
| `light-readonly` | light project: editing controls disabled with a reason; workshop and exports work |
| `export-profiles` | full / light × all / subset; each export validated and compared |
| `dependents` | change or remove an input; the list of results is shown; cancel changes nothing; confirm deletes |
| `unsaved` | prompts on New, Open and window close (`close`); cancel keeps the project and the session; a close while a save runs |
| `atomic-save` | a save that fails (locked target) leaves the previous file complete |
| `workshop-progress` | step, quit, reopen, resume; the project file bytes and modification time unchanged; progress in the application data folder |
| `exports-content` | PDF template, instructions, machine and nail files match the result (counts, order, labels) |
| `disabled-features` | the nine disabled features (research D13) and the Settings list |
| `3d-preserved` | a project with a 3D frame, its mesh, a 3D layout and a result: opens, listed read-only "3D, planned", not offered to workshop or exports, Save and export carry it unchanged (compared with the independent checker) |
| `open-errors` | a read-only file, a missing file, a locked file and a path on a missing drive: a message with reason, what stayed unchanged and the next step; the session is unchanged |
| `usual-project-timing` | open, save and export of the usual project (200 nails, 3,000 steps, 3 images, generated by `tools/gen_large_project.py --kind usual`) are each timed by `timer` / `timer_stop` and must be under 3 s (SC-004); the limit is checked on the machine that runs the scenario, which is not the reference test bench of requirements section 15.1.2, so the measured times are reported with it |
| `validate-file` | the "Validate a file" command reports a valid, a warning-only and an invalid file without replacing the current project |
| `file-activation` | a second launch with a path and a file drop open the file in the running instance |
| `lossy-double` | the test of the test (FR-043, SC-009): a scenario file with no steps, `{"lossy_double": {"scenario": "roundtrip-matrix", "fields": ["<kind.field>", ...]}}`, run by `tools/run_ui_tests.py` and not by the application: for each field the named scenario runs on the test-double build with `--lossy <field>` and must fail with a FAIL line that names the field (`PASS lossy-double/<field> ...`); a run that passes, that fails without naming the field, or that the double could not apply, is a FAIL line; without the test-double build the scenario is a SKIP with the reason. The `fields` list is the one place to extend when a scenario covers a new field |
| `fallbacks` | WebP and print availability checks disable only their own control, with the reason, when the system lacks the capability (simulated by a test switch of the test-double build) |
| `settings` | each setting applied, kept across `restart`, absent from every project file |
| `a11y-names` | every working control has a listed id and a name (the rows of the lists too); status changes (progress, errors, saved, refused) are live regions and raise `LiveRegionChanged` events the runner receives as a UI Automation client; Tab follows the reading order on the Project, Nail layouts and Workshop pages |
| `large-project` | the 100,000-nail / 5,000,000-step project (generated by `tools/gen_large_project.py --kind large`, about 14 MB, written into `tests/ui/fixtures/large/` by `tools/gen_ui_scenarios.py --fixtures`, never committed) opens, is browsed, saves; the UI thread never blocks more than 1 s (measured by a `heartbeat`); the times of the open and the save are reported, with no limit; run it with `--timeout 600` |

## Rules

- A scenario reads values back through the controls, not through the session objects.
- The runner never calls `Native` or the session to set a value; only the peers.
- The control's `Text` property is never read or written. A text box is read and typed through its Value pattern; a number box through its RangeValue pattern (the value is a number, read back as the shortest text that round-trips, `350` not `350.0`); a combo box is read through the value of its peer and set by expanding it, selecting the item peer with that name and collapsing it. Evidence (WinAppSDK 2.6.5): the managed `TextBoxAutomationPeer` answers null to `GetPattern(Value)` and `GetPattern(Text)` and is not an `IValueProvider`, while the same control exposes the Value and Text patterns to any UI Automation client (checked with a client outside the process: Edit element with ValuePattern, TextPattern). The framework supplies those patterns behind the system provider, not through the managed peer, so the runner asks the system UI Automation client (`IUIAutomation`, on a thread pool thread, never the UI thread) for the element with the automation id and uses its ValuePattern: the same path as a screen reader. There is no fallback to `Text`: a control whose pattern cannot be reached fails the step.
- Items of a combo box that are data objects (`ItemsSource`) are named by the peer after the object's `ToString()`, not after `DisplayMemberPath`; a page that binds such a combo box must give the items a name for the peers (an `ItemContainerStyle` setting `AutomationProperties.Name`, or a `ToString()` that returns the display text) or a scenario cannot choose or read them.
- `launch` starts the second instance with the environment variable `LOOMORA_UI_TEST_APPDATA` set to the private application data folder of the run (the same value the first instance gets). The application uses it as its application data folder and as the key by which a second instance finds the first one, so a test never reaches a Loomora a person is using.
- `drop` is delivered to the OLE drop target that the main window registers (the data object is the one the shell makes for the file: a file drop list); no mouse moves. It fails with the reason when the window registers no target or the target accepts no drop effect. Observed with WinAppSDK 2.6.5: no window of the main window tree carries the `OleDropTargetInterface` property that `RegisterDragDrop` leaves, even when an element has `AllowDrop` and drop handlers (checked in a scratch run), so the step cannot reach the window yet and fails with "the main window is not a drop target"; how the framework registers its target must be settled with the application's drop support before the `file-activation` scenario can pass.
- When the runner copies a fixture it keeps the attributes of the source (`errors/readonly.loomora` stays read-only); `tools/run_ui_tests.py` also removes read-only files when it empties a work directory.
- Timeouts are explicit per step and a timeout is a FAIL naming the step.
- `tools/run_ui_tests.py` runs every scenario (or a chosen one), prints the lines, and returns the worst status; logs go under the build directory.
