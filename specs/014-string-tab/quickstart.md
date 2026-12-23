# Quickstart: Fixed nails, anchored nails and the String tab (spec 014)

A validation guide for the owner. The manual part runs the user stories of spec.md on the WinUI 3 UI. The automated part lists the commands. Nothing here runs on its own: the tests run only when the owner orders it (CLAUDE.md, TDD).

## Prerequisites

- The implementation worktree with `docs/implementation` checked out (`git -c protocol.file.allow=always submodule update --init docs/implementation`).
- The WinUI 3 UI built with Visual Studio (constitution IX). The core built as before.
- A new empty project, a solid-shapes image (2048 by 2048, a bird outline) and a photograph.

## Manual scenarios

1. **Fixed nails (User Story 1)**
   - Add a square support of 200 mm. Open Fixed nails. Create a Circle nailing area of 150 mm at offset 0, fill Outline, 200 nails. Generate.
   - Expect 200 nails on the circle, centred, and the set listed and read only.
   - Open the Fill dropdown: expect Outline and Grid only.
2. **Anchored rules (User Story 2)**
   - On Images, press "+" and pick the solid-shapes image. Expect the editor on Anchored nails with no fill chosen.
   - Try to leave the tab: expect the editor to stay open with the reason.
   - Choose Edge, maximum 300. Leave the tab. Reopen the image: expect Edge and 300.
   - Import the photograph and choose "No anchored nails". Expect it saved with no rules.
   - On the photograph, open the fill list: expect Motif and Grid following the contours disabled with their reasons.
   - Import a second solid-shapes image, choose Motif, then set its type to photograph on Source. Expect the fill set to Edge with the notice "Fill set to Edge. Motif [reason]." and the maximum kept.
   - Press "+", pick a file, then choose Remove image on Source before any choice. Expect the image gone and the editor closed.
3. **Customisation (User Story 4)**
   - On the solid-shapes image, Rotate left, Mirror horizontal, raise Brightness. Expect the preview to follow each change. Reset all edits: expect the defaults.
4. **Strings (User Story 3)**
   - Add a String: the square support, its fixed set, the photograph, one spool. Start. Expect the live result on the 200 nails.
   - In that String, open the Image dropdown: expect the solid-shapes image disabled with the reason.
   - Add a circular support of 400 mm with no fixed nail and one exclusion zone. Add a String on it with the solid-shapes image. Start. Expect at most 300 nails inside the support and none in the exclusion zone, "Anchored nails placed: <n> of 300" on Run, then the live result.
   - In the second String, open the Support dropdown: expect the square support disabled with the reason.
   - On the solid-shapes image, the anchored fills stay enabled. On Support > Fixed nails of the circular support, Generate is disabled with a reason naming the second String.
5. **Results (FR-033)**
   - Save the second computation. Change the image maximum to 100. Open the result in the Workshop: expect the nails of the saved run, unchanged.
6. **Deletion (FR-043, FR-044)**
   - Remove the square support. Expect one confirmation listing its fixed nail set, the first String and its results. Cancel: expect nothing removed. Confirm: expect all of them gone.
7. **Save and reopen (User Story 5)**
   - Save the project, close it, open it. Expect every String, set, customisation and rule back.

## Automated checks (run only on the owner's order)

| What | Command |
|---|---|
| Core tests of this feature | `<build>/core/tests/loomora_tests "[string],[anchored],[result-nails],[dependents]"` (Catch2 tags, `core/tests/CMakeLists.txt:213-215`) |
| Checks matching the changed files | `python tools/verify.py --changed` |
| Format checker self-test and schema | `python tools/check_loomora.py --selftest` |
| UI scenarios generated from the contract | `python tools/gen_ui_scenarios.py --check` |
| UI self-tests | `python tools/verify.py ui-selftest` |
| SC-009 timing (host benchmark, research R11) | build the target `loomora_bench_string_anchored`, then run it on the Windows 10 x64 bench machine (the run of the validation task on the host is an indication only) |

Expected: every listed test passes, `gen_ui_scenarios.py --check` reports no difference, and the benchmark prints a time to the first string of at most 2 seconds for both inputs. The benchmark measures the path job only (spec SC-009).
