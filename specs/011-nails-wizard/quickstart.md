# Quickstart: validation of the nails wizard

**Status**: this runbook is written, not run. It runs only when the owner orders it (constitution IV, project rule on tests).

## Prerequisites

- Worktree `../loomora-nails-wizard` on branch `feat/nails-wizard`, submodules initialised: `git -c protocol.file.allow=always submodule update --init docs/implementation`.
- Core build in WSL under `$HOME` (for example `~/loomora-build/nails-wizard`), constitution IX.
- Modern UI build with Visual Studio on Windows 11 x64.
- Spec 010 merged, or its Motif contract frozen (ADR 0042 validated). Without it, the motif checks are skipped and reported as not run.

## 1. Format and core (no UI)

1. Build the core and the tests.
2. Run `ctest` on the test groups `format`, `jobs`, `placement` and `path`. Expected: the new tests of `plan.md` pass, and the existing path tests pass unchanged.
3. Run `python tools/check_loomora.py` on the sample projects of `tests/`. Expected: files that follow `contracts/nails-format.md` pass. A `compute_nails` with a picture-dependent placement and no `composition` is reported with `jobs.composition_required`.
4. Run `python tools/verify.py --changed`. This runs the checks that match the changed files.

## 2. Determinism (ADR 0034)

1. Take a project with a photograph and a density fill.
2. Run the placement twice with the same settings and seed. Expected: identical nails.
3. Change the brightness of the picture by 1. Expected: the nails change. The stored zone nails do not change.

## 3. Sharing of zone-only nails (spec US1)

1. Create a zone with a grid fill. Generate and save.
2. Set the zone offset to 10 mm on x, then add a composition on the same support that uses the zone.
3. Expected: its nails are the zone's nails shifted by the zone offset.
4. Try to delete the zone. Expected: refused, and the refusal names both compositions.

## 4. Recomputation time (R10)

1. Take a reference project with 100,000 nails requested for a density fill, and one for a motif fill.
2. Measure the time of one recomputation, three runs, median.
3. Write the numbers in the verdict notes. Do not store them as evidence (constitution V).

## 5. UI (Windows, owner runs)

1. Run `python tools/gen_ui_scenarios.py --check`. Expected: the new scenarios are generated and their ids match `tests/ui/automation-ids.md`.
2. Run `python tools/run_ui_tests.py` on the scenarios `nails-*`. Expected: each step of the wizard is reached, and the refusals show their reasons.
3. Not run by an agent: the manual check of the layout on narrow and wide windows.

## Not checked by this runbook

- Platforms other than Windows 11 x64 (Legacy UIs, Linux, Android, Apple, WebAssembly). They are outside this feature (spec, Not included).
- Old files written before this change. Their validation report is the only check (FR-020).
