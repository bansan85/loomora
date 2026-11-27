# Quickstart: validating the Composition tab (spec 007)

Run in order. Each step states the expected outcome. Backend tests are written and seen to fail before their code (constitution IV). Commands run from the repository root unless stated.

## 0. Preconditions

- Branch `007-job-composition` checked out; no merge.
- The docs submodule is needed only to read the schema and the ADRs: `git -c protocol.file.allow=always submodule update --init docs/implementation`.
- Build directory per worktree (the default of `verify.py`).

## 1. Backend tests fail first (principle IV)

1. Add the cases of `contracts/c-api.md` section 4 and `data-model.md` validation rules.
2. Build and run the core tests: `python tools/verify.py --changed` (selects `build`, `ctest`, `format-files`, `run-vectors-legacy`).
   **Expected before code**: the new cases fail; existing cases pass.

## 2. Backend implementation passes

1. Same command.
   **Expected**: every case passes; `format-files` clean; `run-vectors-legacy` unchanged for a file without compositions (byte-identical).
2. `python tools/verify.py field-matrix` after any change to the format rules.
   **Expected**: the fast generator checks pass.
3. `python tools/verify.py ctest` for the full set of core tests.
   **Expected**: `100% tests passed`.

## 3. Compatibility

1. Save a project with two compositions with the current build.
2. Open it with the previous build (the one before this branch) and save it again.
   **Expected**: no error; the compositions are still in `compute.json` (the file's entries are compared, the composition members are byte-identical).
3. Open a project without compositions in the new build and save it.
   **Expected**: `compute.json` identical to the input, or differing only in normalisation that the existing vectors already accept.

## 4. Build the WinUI host

1. Visual Studio, `ui/modern/windows-winui3/Loomora.WinUI.csproj`, targets `net8.0-windows10.0.19041.0` and `net10.0-windows10.0.19041.0`, platforms x64 and ARM64, warnings as errors.
   **Expected**: build succeeds for the four combinations.
2. The DLL of each build is copied next to `Loomora.WinUI.exe` (feedback memory: copy dll next to exe).

## 5. Manual checks (written before the UI code; run by the owner or an agent, result recorded in the verdict notes, not screenshots)

| # | Check | Expected |
|---|---|---|
| M1 | Add a new support | Shape Rectangle, 200 mm × 200 mm. |
| M2 | Open the Composition tab | Between Network and Compute nails; only the support selector enabled. |
| M3 | Choose a support, then a layout | Layout at x 0.0, y 0.0 mm; drawn at the centre. |
| M4 | Type x 20 and y −10 | Layout moves; fields and stage agree. |
| M5 | Drag the layout with the mouse | x and y fields show the new position to 0.1 mm. |
| M6 | Drag the layout so a nail leaves the support | Move refused, message names the nail, layout keeps its last valid position. |
| M7 | Keyboard only: Tab to the stage, arrows, Shift + arrows | Moves of 0.1 mm and 1 mm; focus ring visible. |
| M8 | Choose an image; drag, zoom, rotate 90°, mirror, crop by drag, circular fit | Each change shows on the stage and in the fields; the imported image file is byte-identical. |
| M9 | Adjust brightness and grayscale | The stage shows the adjustments; the Images page picture type is unchanged. |
| M10 | Save as "Test"; close and reopen the project | Every value restored; a second "Test" is refused with the message. |
| M11 | Compute nails with the composition | Generated nails all lie inside the support at the offset; the image, support and layout selectors are gone. |
| M12 | Compute path with the composition | Summary line shows the composition; no Edit image button; the job uses the composition values. |
| M13 | Edit a composition used by a result | Confirmation names the results; nothing deleted before "Delete results". |
| M14 | Theme and text size | Light and dark themes; contrast 4.5:1 on text; layout stacks below 1040 px and below 720 px. |
| M15 | Reduced motion (Windows animation effects off) | No move animation when the layout is chosen. |

## 6. Drag cost (decides D6)

1. Layouts of 200, 2,000 and 20,000 nails on a 200 mm support; drag the layout for 10 s each.
2. Record the time of one `loomora_composition_fit_check` call and the frame time of the stage.
   **Expected**: the per-move check fits in one frame up to the threshold of D6; the threshold is written into `data-model.md` before tasks.
3. Store the measurement as a result record in `docs/implementation/validation/results/007-job-composition/` (new behaviour: evidence allowed; no image).

## 7. Graphical check

1. `python tools/verify.py full` (new graphical component). Its screenshots are listed as candidates only; none is committed without the owner's approval (CLAUDE.md, screenshots).

## 8. Done when

- Steps 1 to 4 pass; M1 to M15 recorded; step 6 threshold written; the ADR 0035 proposal is ready for the owner.
- The report lists the branch, the commits (none yet), what was verified and what was not.
