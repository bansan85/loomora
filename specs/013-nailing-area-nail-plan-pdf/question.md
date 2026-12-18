# Questions: spec 013 implementation

Each entry gives the question, the recommendation and the choice. A line marked `[x]` carries the owner's answer. A line marked `[ ]` has no answer: the orchestrator took the recommendation when it was needed.

- [ ] Q1 (before group 1, T001): `tasks.md` creates one branch, `feat/zone-nail-plan-pdf`, in one worktree. The owner's order asks for one worktree per sub-agent, and for each branch to be merged into master at the end of its group. Which branch layout should the work use? Why it matters: the two layouts give different merge history, and the owner's order decides which one applies.
  - A (Recommended): one branch and one worktree per sub-agent, named `feat/zone-nail-plan-pdf-<topic>` and `../loomora-nail-plan-<topic>`. Each branch is merged into master with `--no-ff` at the end of its group, then the branch and its worktree (with its submodules) are removed.
  - B: one feature branch `feat/zone-nail-plan-pdf` from master. The sub-agent branches are merged into it at the end of each group, and it is merged into master once, when the spec is finished.
  - C: no worktrees. All tasks run in the main checkout on `feat/zone-nail-plan-pdf`. This breaks the owner's worktree rule, so it is listed only to show that it was rejected.
  - Taken: A (no answer).

- [x] Q2 (before group 1): the spec folder was untracked, so no worktree could carry the contract and task edits. Where should the spec documents be committed? Why it matters: T006 edits the contract in the spec folder, and a worktree only receives tracked files.
  - A (Recommended): commit the spec documents, not this file, on `docs/spec-013-zone-nail-plan-pdf`, and merge that branch into master before group 1. Commit `690bcb5b`, merge `529d15cf`.
  - B: copy the spec folder into each worktree as untracked files, and copy the edited contract back by hand. This is error-prone.
  - C: let the agent that edits the spec folder work in the main checkout. This breaks the worktree rule.
  - Taken: A (applied before group 1, no answer needed).

- [ ] Q3 (every group): `CLAUDE.md` says a branch is merged only after the owner approves it. The owner's order asks to merge each group's branches at the end of the group, without waiting. Which rule applies to these merges? Why it matters: an unreviewed merge puts the test and implementation commits on master before the owner has read them.
  - A (Recommended): follow the owner's order. Merge each group's branches into master with `--no-ff` at the end of the group, without waiting. The final report lists every merge with its branch and commits, so the owner can revert any of them.
  - B: stop after each group and wait for the owner's approval before merging. This contradicts the owner's explicit order not to wait.
  - C: merge once, after group 3. This contradicts the order to merge at the end of each group.
  - Taken: A (no answer).

- [ ] Q4 (group 1 and group 2): `tasks.md` says "Do not commit" in T001, and says the commit is an owner step after group 3. Merging a group needs commits on its branches. Should the sub-agents commit their work? Why it matters: without commits the branches are empty, and the merge at the end of the group cannot happen.
  - A (Recommended): each sub-agent commits its work on its own branch, one commit per logical change, in Conventional Commits form. Group 3 adds its own commits. This overrides the "do not commit" wording of T001 and the "owner step" wording of the implementation strategy, for the work of groups 1 to 3.
  - B: the sub-agents leave their changes uncommitted, and the orchestrator commits each worktree as one commit. This keeps the history of each branch coarser.
  - C: no commits before group 3, then one commit on the feature branch. This cannot be merged at the end of each group, so it contradicts the order.
  - Taken: A (no answer).

- [ ] Q5 (group 1, T006): the ids of T006 break the naming rule of `tests/ui/automation-ids.md`, which requires the last word of an id to name the kind of control. `nails.export-plan` is a Button with no `-button` suffix, and `nails.export-plan-reason` and `nails.export-plan-status` are TextBlocks with no `-text` suffix. Which ids should the spec use? Why it matters: an id that breaks the rule is a contract the next pages copy, and the scenarios and the page code use these ids from now on.
  - A (Recommended, taken): rename the ids to `nails.export-plan-button`, `nails.export-plan-reason-text` and `nails.export-plan-status-text`, and keep `nails.plan-paper-combo`. Nothing uses them yet, so only the scenario generator, the contract, the automation ids file and the page of T009 change. The status id is added to the live region list of the automation ids file, because FR-018 needs it to be a live region.
  - B: keep the T006 ids, and add a named exception to the naming rule for the spec 013 ids.
  - C: keep the T006 ids, and loosen the naming rule for all pages so that a descriptive last word is allowed.
  - Taken: A (no answer). Sent to the ids agent (rename and live region list) and to the scenario agent (new names in its generator and scenario).

- [ ] Q6 (group 1, T005 step f): the read-only folder of the scenario is not read-only. The runner copies files only, and NTFS does not stop file creation in a folder with the read-only attribute, so the save fails only because the folder is missing. How should the scenario make the folder unwritable? Why it matters: FR-018 and US3 need a real refusal from a folder that cannot be written, and a missing folder proves a different case.
  - A (Recommended, taken): the runner creates the folder and applies a deny-write access rule for the current user, before the save, and removes the rule at the end of the scenario. The scenario declares it with one field. The runner change is Windows only and is checked in group 3.
  - B: put a read-only file named as the target inside the folder. This needs no runner change, but it repeats the locked-file case of step g.
  - C: keep the missing folder and rename the case in the spec. This changes the wording of FR-018 and US3, so it is rejected.
  - Taken: A (no answer). Sent to the scenario agent.

- [ ] Q7 (group 1, T005 step c): the UI scenario checks that the PDF file exists, and it does not check the PDF structure. Should the runner check the PDF header or structure? Why it matters: a file with the right name and wrong content would pass the scenario.
  - A (Recommended, taken): keep the existence check in the UI scenario. The PDF structure is proved by the export tests (T004 a and b, which run `tools/pdf_check.py`), so the runner needs no change.
  - B: add a runner check that the file starts with the `%PDF-` header. This is a small runner change, and it checks less than the export tests.
  - C: drop the existence check and rely on the export tests. This weakens the UI proof that the save works.
  - Taken: A (no answer).

- [ ] Q8 (group 1, found on master): the committed scenario `nails-name-rename-delete.json` uses `nails.back-to-the-nails-button`, while the generator emits `nails.back-button`, which `tests/ui/automation-ids.md` marks as off on Source. So `gen_ui_scenarios.py --check` already fails on master. Which id is right? Why it matters: the scenario must use the id that the page sets, or the runner cannot find the control.
  - A (Recommended, taken): check the id in the page XAML of `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml`, and make the scenario and the generator agree with it. This is fixed in group 3, and it is listed in the final report as a failure that already existed on master.
  - B: change the generator to emit the id of the committed scenario, and keep the scenario as it is. This follows the old scenario, not the page.
  - C: leave the drift and report it. The check stays red, which the owner has said is not acceptable.
  - Taken: A (no answer). Fixed in group 3 (T011).

- [ ] Q9 (group 2, T007): `nailing_area_name` has no length limit in the contract, and a single word longer than the caption line runs past the caption area. How should a long nailing area name be drawn? Why it matters: a plan printed at actual size must keep its caption inside the sheet, and a clipped or overflowing name shows the wrong label.
  - A (Recommended, taken): wrap the name over several caption lines, split at spaces, and break a word that is longer than a line at the last character that fits. The width is measured with the Helvetica widths of the writer, or 0.6 em per byte when no table exists. No new error code, and no change to the contract.
  - B: refuse a nailing area name longer than a fixed number of bytes, with `LOOMORA_ERR_INVALID_ITEM`. This adds a limit that the data model does not state, and it needs a contract change.
  - C: draw the name on one line and let the overflow be clipped by the sheet. The name is cut without any sign, so the plan prints a wrong label.
  - Taken: A (no answer). Sent to the core agent.

- [ ] Q10 (group 2, T007): the wasm export list `bridge/wasm/exports.txt` names the PDF export, and the new nail template export is not listed there. Should it be listed? Why it matters: the project rules say a new name is propagated to every list that names its neighbours.
  - A (Recommended, taken): add the new function name to the list, in the same format as the other lines, in its own commit.
  - B: leave the list alone and report it, because the wasm build is not part of this spec.
  - C: remove the nail template from the C API so that no list needs it. This removes a function the spec requires.
  - Taken: A (no answer). Sent to the core agent.

- [ ] Q11 (group 3, T011 step 2): the scenario steps 37 and 43 of `nails-nailing-area-plan-pdf` (`expect_live` on the status) read the live setting at once, while the export runs in the background. Run 1 read Polite and run 2 passed, so the check is timing dependent. Where should the fix go? Why it matters: a check that passes by timing is not a proof of FR-018, and the owner asked for green that holds on every run.
  - A (Recommended, taken): the runner's `expect_live` waits up to its timeout, as `expect` does, in `ui/modern/windows-winui3/UiTest/ScenarioRunnerA11y.cs`. This changes every scenario that uses `expect_live`, so the whole UI set is run again.
  - B: the scenario waits for the status text first (an `expect` on the text "unchanged" with a timeout), and then reads the setting. No runner change, but each scenario that needs the wait must add its own step.
  - C: keep the single read and accept a flaky step. This is not allowed, because the owner asked for a reliable check.
  - Taken: A (no answer). Sent to a new agent in the validation worktree.

- [ ] Q12 (group 3, T011 step 2): four UI scenarios (usual-project-timing, a11y-names, roundtrip-matrix, images-edit) end with an unhandled COMException 0x80004005 in FrameworkElement.MeasureOverride. The app crashes on the commit before spec 013 too (1d8cd155, same scenarios, same point), so the failure predates this feature. The captured stack has only WinRT and Microsoft.UI.Xaml frames, and two attempts (PngSource decode, picture bindings refreshed after the decode) did not change it. How should the crash be handled? Why it matters: T011 requires every check to pass, and these four are required proofs of the Images and project-open paths.
  - A (Recommended, taken): find the throwing element by bisection on the Images page and the shell, one build per experiment (about 8 minutes each), starting with the Home page recent list and the image thumbnails. Fix the root cause in the shared code, and add no test change. This is not finished in this run, so it stays open.
  - B: report the four scenarios as known failures that predate spec 013, and merge the rest of the branch. This leaves the required checks red.
  - C: rule out the environment first, with a clean Windows user profile or another display setting. This needs the owner to act on the machine.
  - Taken: A (no answer). Not finished in this run: open in the final report.

- [ ] Q13 (group 3, T011 step 3): the Windows Legacy MinGW x86 build compiles, but its import check reports 15 imports outside `tools/win2000_imports.json`: kernel32 FormatMessageA and LocalFree; msvcrt acos, iswctype, printf, putchar, puts, strcoll, strftime, strxfrm, towlower, towupper, wcscoll, wcsftime, wcsxfrm. The same 15 appear at 1d8cd155, so the failure predates spec 013. How should the Windows 2000 floor be kept? Why it matters: the floor is a promise about which system functions the binary may call, and the check is the proof of it.
  - A (Recommended, taken): add the 15 functions to the allowlist, because they come from the static C runtime and the Windows functions of the floor, and record in the allowlist why each one is there. The owner confirms each entry against the Windows 2000 DLL exports before release.
  - B: link the C runtime so that these calls are resolved at build time with no import, or replace the calls in the code. This needs a build change and a code review.
  - C: leave the check failing and report it. This leaves the Windows 2000 build without a record.
  - Taken: A (no answer). Not applied in this run: open in the final report.

- [ ] Q14 (convergence, before group 4): the convergence tasks T012 to T020 exist only on branch `chore/spec-013-converge` (commit bb1c6aa5), which is not merged. Group 4 works from `tasks.md` on master, and its tick lines must land on master. Should the branch be merged first? Why it matters: without it, the worktrees have no task list, and the ticks have no place on master. The branch changes only `tasks.md`, by 12 added lines.
  - A (Recommended, taken): merge it into master now with `--no-ff` (merge 5373ce23). The owner's order for this run merges at the end of each group without waiting, and this is the input of the run.
  - B: keep it unmerged, and base the group 4 worktrees on it. The group-end merges would then bring it into master anyway, with the same effect and less visibility.
  - C: leave the branch for the owner to merge alone, and tick the tasks on a separate branch. This splits the task list in two places.
  - Taken: A (no answer).

- [ ] Q15 (group 4, T016): the registration marks are a cross centred on the printable corner, and `mark_inset` keeps the cross on the page with `max(margin, 3 mm)`. So for margins from 1 to 3 mm the marks sit 3 mm inside the page edge, not on the printable corner, and at margin 0 half of each arm is cut by the page edge. How should the corner marks be drawn? Why it matters: FR-011 says the marks are at the four corners of the printable area, and a mark that is off the corner, or cut, does not help the person align the sheets.
  - A (Recommended, taken): each corner mark is two arms of 3 mm that start at the printable corner and point into the printable area, for every margin. No arm leaves the page. The nail plan and the Positioning template change together, because they share the function, so the byte expectations that cover the marks change and are listed in the report.
  - B: keep the centred cross, and use the printable corner only for margins of 3 mm and more. Margins from 0 to 3 mm keep the current drawing, and the deviation is listed in the coverage report. This keeps the Positioning output the same for the usual margins, but the marks differ by margin.
  - C: keep the drawing, and refuse margins below 3 mm with `LOOMORA_ERR_INVALID`. This changes the contract and the UI minimum, which the spec does not ask for.
  - Taken: A (no answer).

- [ ] Q16 (convergence, group 4, T017): FR-015 (the save dialog opens before any file is written) is proved only by code review. Can an automated check prove it? Why it matters: the coverage report must say how each requirement is proved, and a review claim without a location is weak evidence.
  - A (Recommended, taken): keep it as an owner check, with the code location named in the coverage report (the picker call in `ExportNailingAreaPlanAsync`, before `PartialPath` is created). The UI runner cannot watch the order of a system dialog, so no test can observe it.
  - B: add a runner step that watches the work folder while the dialog is open. This is a large runner feature for one ordering rule, and it is not reliable with a system dialog.
  - C: drop FR-015 from the spec. The spec asks for the rule, so this is rejected.
  - Taken: A (no answer).

- [ ] Q17 (convergence, group 4, T019): two changes are outside spec 013: the `deny_write_folders` field of the UI runner, and the clover sample count in `shape.cpp`. Should they stay? Why it matters: the owner's scope rule says a change outside the spec is justified or removed. The field is needed by the read-only scenario steps (f and g), and the clover count fixed shape tests that already failed on master.
  - A (Recommended, taken): keep both, and state in `test-coverage.md` a section "Changes outside the scope of spec 013" with the reason and the commit of each.
  - B: remove the clover count change. The shape tests would then fail on master, and a test must not be weakened to pass, so this is rejected.
  - C: remove the runner field, and prove the read-only steps by code review. This drops the proof of FR-017 and FR-018 by UI.
  - Taken: A (no answer).

- [ ] Q18 (convergence, group 4, T015): the UI runner reads only whether the file exists (Q7), so it cannot prove that the Positioning template prints the labels. How should the scenario prove it? Why it matters: US4 acceptance 1 and SC-008 need a check of the printed number, and the core tests prove it only at the core level.
  - A (Recommended, taken): add one runner step, `expect_pdf_text`, with a file path and a text. It inflates the FlateDecode streams with the .NET zlib stream, and passes when a stream holds the text. The new scenario checks a label, and the identifier of that nail is not printed in its place.
  - B: check only that the status says success and the file exists. This does not prove the label is printed.
  - C: keep the core test as the only proof, and mark US4 acceptance 1 as not automated. This leaves a requirement without a UI check.
  - Taken: A (no answer).

- [ ] Q19 (group 4, T016 follow-up): the corner mark is two strokes, and `tools/pdf_check.py` (CROSS_SHAPE) expects one 13-token line per mark, so its checks in `test_exports.cpp` would fail. Which form should the mark take? Why it matters: changing the checker changes a contract that a second tool (`check_exports_content.py`) also uses, while changing the drawing keeps both tools as they are.
  - A (Recommended, taken): write each corner mark as one line, `m l m l S`, through a new `Content` method. The checker stays as it is. A butt-cap limit (each outer corner about 0.18 mm short at 1 pt) is recorded as a `shortcut:` comment.
  - B: change `CROSS_SHAPE` in both checker tools to accept the two-line L. This changes two tools and their mutation tests.
  - C: keep the full cross, and clip the arms that leave the printable area. Off-page coordinates would stay in the stream, and the new test fails on them.
  - Taken: A (no answer).

- [ ] Q20 (group 5, T012): after the crash fix, `a11y-names` step 43 (`go shell.nav-network`) expects an available item, but the Network section is not available in this version (requirements §2.3, line 141, WinUI 3). Which correction? Why it matters: T012 requires `a11y-names` to pass, and the step encodes a state the product does not offer.
  - A (Recommended, taken): change step 43 to check that `shell.nav-network` is unavailable, as §2.3 states, and record the change as a wrong expectation of the test in the report.
  - B: enable the Network section. This is out of scope for spec 013 and contradicts §2.3.
  - C: remove step 43. This drops the check of the disabled rule, so the test becomes weaker.
  - Taken: A (no answer).

- [ ] Q21 (group 5, T012): after the crash fix, `a11y-names` step 31 (`expect_tab_order` from `shell.content-frame`, first `nails.add-button`) does not find the Add button on the Nails page, although the XAML has it and the step before found 27 controls. Is it an app defect, or a scenario state the fixture does not give? Why it matters: the Add button is the first control of the Nails list, so a missing button may be a real page defect.
  - A (Recommended, taken): diagnose from the log and the page state, with at most six build-and-run experiments. Fix the app if the page is wrong. Change the scenario only if it assumes a state the fixture does not give, and report the change.
  - B: treat it as an existing issue outside T012, and leave `a11y-names` failing. This leaves a required check red.
  - C: drop steps 31 to 41 from `a11y-names`. This removes the Nails checks, which is a weaker test.
  - Taken: A (no answer).

- [ ] Q22 (validation, after the full run): requirements §8.1 lists a scale control on the Positioning page, but the page has none. The validation branch removes the scale from `nail-template-api.md`. What should the requirement say? Why it matters: the constitution says a feature the platform lacks is listed in §2.3 as postponed, and never left out silently.
  - A (Recommended, taken): keep the requirement, and list the Positioning scale as postponed in §2.3, with its phase, and mark §8.1 as postponed. The phase is an owner input, so the §2.3 row is open until the owner gives it.
  - B: implement the scale control on the Positioning page. This is new work outside spec 013.
  - C: remove the scale from §8.1 for good. This changes the requirement without a postponement, so the gap is hidden.
  - Taken: A (no answer). Open item: the phase number is needed for the §2.3 row.

- [ ] Q23 (validation, after the full run): the text instructions print `nail=<id>` and `label=<label>` side by side, while the nail plan prints one number, the label when there is one, else the identifier (FR-007 and §8.2). Which rule holds? Why it matters: the number on the plan must be the number in the CSV `label` column, or the person cannot match a nail to its instruction (SC-003).
  - A (Recommended, taken): keep the plan's rule, and state in §8.2 that the instruction text prints the same number as the plan. This is a documentation change only.
  - B: change the instruction text to print one number. This changes a feature outside spec 013.
  - C: keep both as they are, and document the difference. This leaves two numbers for one nail.
  - Taken: A (no answer). Not applied yet: the §8.2 wording is pending the validation documents step.
