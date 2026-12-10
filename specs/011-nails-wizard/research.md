# Research: Nails wizard (zones, compositions and fills)

**Date**: 2026-12-10 | **Plan**: [plan.md](plan.md) | **Decision record**: ADR 0044

Each entry gives the decision, the reason and the alternatives. No `NEEDS CLARIFICATION` is left open in the plan.

## R1. Picture-dependent nails are computed by the placement run, not by the path engine

**Decision**: the UI asks `loomora_placement_run` for the nails of a picture-dependent fill, with the picture of the composition (as edited), the zone offset and the fill settings. The result is kept in memory for the run. The UI passes it to Compute path as it passes zone nails today.

**Reason**: the run contract already returns the nails in a handle, and the caller decides what to store (`c_api_placement.cpp`: "the caller keeps its layout as it was"). Correction (T006): the path request does not receive its nails from the caller. The path job reads the nails of the project layout (`core/src/path/check.cpp`). Task T013 adds an optional `nails` member to the request. No C signature changes (constitution II).

**Alternatives**: a new C function that computes a composition's nails from the project (rejected: it duplicates the composition reading of the run and adds an ABI surface). A path engine that calls the placement itself (rejected: a second caller of placement rules in the path module).

**Verified in T006**: the path job reads the layout nails. The test `core/tests/path/test_c_api_path.cpp` checks that it uses exactly those nails. Task T013 adds the `nails` member.

## R2. Storage of picture-dependent nails: none

**Decision**: nothing is stored for a picture-dependent fill (ADR 0044, point 3). Save writes the settings in `compute_nails` only.

**Reason**: the placement is deterministic (ADR 0034: same picture, settings and seed, same nails). A stored copy would need rewriting at each change of the picture, its adjustments or the zone offset.

**Alternatives**: a per-composition nails file or a nails member in `compute.json` (rejected: invalidation on every picture change). Measured cost of recomputation is the reason to revisit, not a reason to store now.

## R3. Zone-only nails stay in the layout

**Decision**: outline, grid and file imports store their nails in the layout entry (`nails.json` of the layout), as today. Generate nails replaces them.

**Reason**: a zone-only fill depends on the zone alone, so every composition that uses the zone gets the same nails, shifted by the zone offset (ADR 0035 point 4). No format change for these nails.

**Alternative**: a separate zone-nails file (rejected: no gain, one more entry to validate).

## R4. Format: layout nails are zone-only, compute_nails refers to its composition

**Decision**:
- `compute_nails` of a picture-dependent placement (`edge` with a photograph or solid shapes, `density`, `mesh` with contours, `motif`) requires its `composition` member, and holds no nail list.
- The rules of `jobs.cpp` (`check_compute_nails`) and of the validator enforce this for new saves.
- `layout.schema.json` and `compute.schema.json` are updated in the submodule, on a docs branch (constitution VIII).

**Reason**: the rule of ADR 0044 is checkable from the file alone, so `tools/check_loomora.py` can test it.

**Alternative**: refuse old files (rejected for now: the owner does not need old files to load, and no rule is broken by a file that still validates).

## R5. Old files: no conversion, no forced refusal

**Decision**: a file written before this change is loaded when it still passes the rules above. Its layout nails for a picture-dependent fill are ignored: the page shows the fill as "recomputed on use" and does not read those nails. No conversion is written.

**Reason**: the owner accepts that old files may become unreadable (ADR 0044, point 6). Forcing a refusal would need a version bump or a new rule that no current file breaks, which adds work for no benefit.

**Consequence**: FR-020 is met by the validator's report of any rule the file breaks. A stale layout nail set is a known gap of old files and is listed in the implementation notes.

## R6. Fill availability is a rule of the core, the page only shows it

**Decision**: the availability table of the spec (picture type against fill) is written once, in the core (`placement/params.cpp` or a new table next to it), and the page reads it through the existing check call. The page does not hold its own copy of the rule.

**Reason**: constitution II (no rule in the UI). A second copy would drift.

**Alternative**: the table in C# (rejected: a second copy of a core rule).

## R7. Order of the branches

**Decision**: three steps, in this order:
1. Core and format: rules of R4 and R5, tests first, merged after owner validation.
2. Motif fill: after spec 010 is merged or its contract is frozen (ADR 0042 validated).
3. Page: the Nails page, then removal of the three old pages, then the UI scenarios and automation ids.

**Reason**: the core rules are testable without the UI, and each merge keeps the build green. The page is the only step that breaks the current UI tests.

**Alternative**: one branch for everything (rejected: one merge would carry the format change, the motif dependency and the page at once, and its review would be too large).

## R8. Dependency on spec 010 (Motif placement)

**Decision**: the motif fill consumes the Motif placement of spec 010 as it is defined there (tokens, parameters, refusals, report). This spec does not redefine them.

**Status**: spec 010 is in progress (iterations of `tasks.md`, see `question.md` in the repository root). ADR 0042 is still pending owner validation. The motif part of this spec cannot start before that contract is frozen.

**Alternative**: define the motif contract here (rejected: it would duplicate spec 010 and conflict with its iterations).

## R9. Tests: written first, run on the owner's order only

**Decision**: each new behaviour gets a test file first (list in `plan.md`). None is run during implementation. The owner orders the run (`tools/verify.py --changed`, `ctest`, `run_vectors.py`, `check_loomora.py`, `run_ui_tests.py`).

**Reason**: constitution IV and the project memory rule on tests.

## R10. Performance of recomputation

**Decision**: no target now. The reference project of `quickstart.md` measures the time of one recomputation for a density fill at 100,000 nails and for a motif fill. The result goes in the verdict notes.

**Reason**: the spec assumption says the time is measured before release, not gated. A target set now would be a guess.
