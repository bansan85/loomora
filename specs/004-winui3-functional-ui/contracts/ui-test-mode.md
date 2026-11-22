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

Exit status: 0 all passed (skips allowed and counted), 1 a failure, 2 usage or no interactive desktop (the line says so; `verify.py` reports it as a skip with the reason, never as a pass).

## Scenario file

JSON with `name`, `files` (inputs copied into the work directory: pictures, nail tables, `.loomora` references and corpus files) and `steps`. A step is one of:

| Step | Effect |
|---|---|
| `{"go": "<page>"}` | select a navigation item (fails when the item is unavailable) |
| `{"set": "<automation id>", "value": v}` | type into a text box, choose in a combo box, toggle, select a radio |
| `{"invoke": "<automation id>"}` | press a button through its invoke peer; fails if disabled |
| `{"pick": "<path>"}` | answer the next file or folder picker with this path |
| `{"answer": "<dialog button>"}` | answer the next dialog |
| `{"expect": "<automation id>", "value": v}` | read the control back and compare |
| `{"expect_disabled": "<automation id>", "reason": "..."}` | disabled, named, reason in the help text, and an invoke is refused |
| `{"expect_list": "<automation id>", "rows": [...]}` | rows in order, cell by cell |
| `{"expect_file": "<path>", "check": "validate" \| "matrix:<name>" \| "same-bytes"}` | check the produced file (validate with the backend; compare with the independent expected content; unchanged bytes and modification time) |
| `{"restart": true}` | close the session and start a fresh one on the same application data folder |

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
| `unsaved` | prompts on New, Open, Close, quit; cancel keeps the project |
| `atomic-save` | a save that fails (locked target) leaves the previous file complete |
| `workshop-progress` | step, quit, reopen, resume; the project file bytes and modification time unchanged; progress in the application data folder |
| `exports-content` | PDF template, instructions, machine and nail files match the result (counts, order, labels) |
| `disabled-features` | the nine disabled features (research D13) and the Settings list |
| `3d-preserved` | a project with a 3D frame, its mesh, a 3D layout and a result: opens, listed read-only "3D, planned", not offered to workshop or exports, Save and export carry it unchanged (compared with the independent checker) |
| `open-errors` | a read-only file, a missing file, a locked file and a path on a missing drive: a message with reason, what stayed unchanged and the next step; the session is unchanged |
| `usual-project-timing` | open, save and export of the usual project (200 nails, 3,000 steps, 3 images) are each under 3 s on the reference test bench |
| `validate-file` | the "Validate a file" command reports a valid, a warning-only and an invalid file without replacing the current project |
| `file-activation` | a second launch with a path and a file drop open the file in the running instance |
| `fallbacks` | WebP and print availability checks disable only their own control, with the reason, when the system lacks the capability (simulated by a test switch of the test-double build) |
| `settings` | each setting applied, kept across `restart`, absent from every project file |
| `a11y-names` | every control has a name; status changes are announced (live region events counted) |
| `large-project` | the 100,000-nail / 5,000,000-step project opens, shows, saves; the UI thread never blocks more than 1 s (measured by a heartbeat) |

## Rules

- A scenario reads values back through the controls, not through the session objects.
- The runner never calls `Native` or the session to set a value; only the peers.
- Timeouts are explicit per step and a timeout is a FAIL naming the step.
- `tools/run_ui_tests.py` runs every scenario (or a chosen one), prints the lines, and returns the worst status; logs go under the build directory.
