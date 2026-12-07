# Spec 010 (vector path, CPU): final report (T097)

Written for: the project owner, to decide what is merged, validated and left open.

## Scope and branches

Six iterations were run on `feat/vector-path-cpu`, each merged into `master` with `--no-ff`. Iteration 6 merged its test branch (`feat/vp-it6-test`), which contains the test fixes and the whole-picture placement (`feat/vp-it6b-shapes`) and the triangulation check (`feat/vp-it6b-triangle`). All sub-agent branches and worktrees were deleted, except one worktree folder (`C:\t\loomora-vp-it6-test`) that is locked by a running process and must be removed by hand.

## Tests written

- Iteration 1, before any code: `core/tests/placement/test_motif.cpp`, `core/tests/path/test_vector_pattern.cpp`, `test_vector_route.cpp`, `test_vector_run.cpp`, `core/tests/format/test_motif_member.cpp`, `core/tests/jobs/test_jobs.cpp` (new cases), the fixture `core/tests/vectors-010.json`, `tools/check_vector_sequence.py --selftest`, the scenario `tests/ui/scenarios/compute-nails-motif.json`.
- Iteration 6: `core/tests/placement/test_motif_method.cpp` (motif method through the C API), motif cases for two outer rings, the vector refusal cases in `test_request.cpp`, the vector mode of `loomora_bench_path`.

## Tests run (WSL Ubuntu-26.04, g++ 15.2, Release)

- Full `loomora_tests`: 1071 cases, all pass.
- Tag `[path]`: 225 cases, all pass.
- Reference vectors (`test_vector_matches_reference_vectors`): all cases pass.
- `check_vector_sequence.py --selftest`: 6 of 6 pass.
- Bench SC-004 (250 nails): every pattern under 33 s, bound 120 s. SC-005 (Stop): about 0.21 s, bound 1 s.
- `validate_records.py`: 0 errors.
- `verify.py all` was run once, before the last fixes, and is not run again (owner decision).

## Not run

- Manual checks T069 to T082 (Q-1 to Q-14): need the Windows build.
- LEMON per-target C++11 builds (T005a): only the Linux host build was run.
- WinUI 3 build and the Compute nails page (T091, T098 display): the C# was never compiled.

## Tests changed, and why

Each change below was made because the expectation was stale against the spec or the owner decision. None was deleted.

- `test_pattern_complete_reports_6`: `added_strings` expected 0, now 13 (14 parts give 13 joining strings, O-6, R-05). The quickstart Q-7 text was aligned.
- `test_request.cpp` (old "mode vector is refused"): replaced by "mode vector is accepted, engine gpu is refused" (Q14).
- `refusal_of` helper: now goes through `loomora_path_job_create`, because picture checks run there (Q19). The assertions are unchanged.
- `test_vector_matches_reference_vectors`, triangulation cases (Q20): interior nails and interior strings are no longer compared to the fixture (the fixture uses a jittered grid, the product uses Poisson points and Triangle, R-06). Instead the test checks the outline nails and sides exactly, and the strings by invariants (admissibility, empty-circle Delaunay test, angle at least 20 degrees on the triangles found). This is a weakening of the reference comparison for triangulation, accepted by the owner. The empty-circle test has a retry that ignores nails the segment cannot see; it has not been measured how often it is used.
- Golden digests (`format_selftest.cpp`, 5 reference projects): recomputed, because `result.json` now always writes the four vector members (Q22, accepted).
- `test_motif.cpp`: construction only (`SolidShape` now holds all outer rings), no assertion changed.
- Fixture `core/tests/vectors-010.json` and `tools/gen_vector_vectors.py`: comment wording only.

## Decisions and deviations from the spec

- O-3, O-5 and O-6 decided as option A (owner, 2026-12-06): joining strings are new strings and count in `added_strings`; the contour layout adds nails.
- Q21 (owner delegated the choice): a picture with several solid shapes is placed as one picture (one bounding box, one lattice, one hatching family), not shape by shape. This follows the singular "outer outline" of R-03 and R-07 and the reference vectors. `SolidShape` holds all outer rings. No change to the C ABI (`LOOMORA_ABI_VERSION` stays 1).
- T032: the lattice placement returns the kept edges and their end nails, not every lattice node.
- Stop reason 6 `pattern_complete` added; 4 `no_improvement` is never returned by a vector run.
- The step kind is stored in the sequence file behind header bit 0x04; bit 0x02 stays rejected.
- Exact pairing uses LEMON's maximum weight perfect matching with the transform of R-09.
- Breaking change: older builds refuse layout and result files that carry the new members (accepted by the owner, per T097).

## Open items

1. `loomora_placement_check` and `loomora_placement_validate` do not handle motif requests: `parse_params` refuses them (missing frame). The page reads a run error with `PlacementBackend.Validate` on the generic request, so when a motif run returns an error code, the reason shown may be the wrong one. Not tested. To fix: teach `validate` the motif method, or have the page use the run's own message.
2. The request does not yet carry the vector `mode`, `fill_pattern` and motif fields; job.cpp re-reads them from the request text. Refusal shape: vector refusals are JSON text, photographic refusals are `field: rule`. Not unified (T054 partly).
3. `no_string_fits` and `nail_cap_exceeded` checks for contour layouts depend on the picture shapes (done in Job::create); the Compute nails display has no automatic test.
4. The result `algorithm` stays `greedy-line-search` for vector results (no token is defined in the spec).
5. JSON schemas: not checked whether the closed schemas list the new members.
6. Commit history: one 51-character subject (`e27fa052`), and default merge subjects of iteration 1 that are not Conventional Commits. Fixing them needs a history rewrite (T089, not done).
7. `architecture.md` section 8 items (T097): not written.
8. LEMON licence (T003): not recorded in this report; to be checked against the pinned commit.
9. ADR 0042 is still "Proposed"; its amendment of ADR 0037 point 3 and spec 006 FR-018 is not validated.

## Constitution checks

Read-only checks passed for: C++11 backend and CMake standard (I, T004, T006), no new C function and ABI version 1 (II), fallbacks unchanged (III), tests committed before code (IV), no image added (V), spec kept in `specs/010-vector-path-cpu/` (VIII), Python 3.8+ standard library only (X). Not checked: WinUI 3 build (IX). Git flow (VI): merges into `master` are `--no-ff` merges of feature branches.
