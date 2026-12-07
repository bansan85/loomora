# Quickstart: Vector Path Computation (CPU)

**Status**: Scenarios written. Nothing in this file has been run. The commands in section 3 run only when the owner asks.

## 1. Setup

- Picture: a solid black square, 50 mm (proposed size). It is the spec US1 picture.
- Spool: a string diameter well below 1 mm (proposed), so V1 does not interfere except in its own scenario.
- Layouts: Q-1 to Q-6 use a new motif layout. Q-11 and Q-12 use a contour layout (Outline method).

**Important**: the Compute path page keeps its fill pattern section hidden until the owner validates the engine (spec Scope). The Compute path scenarios (Q-4 to Q-9) therefore send the core request of `contracts/vector-run.md` section 1 through the core test driver or the C API. They do not use the page. Only Q-1 to Q-3 use the Compute nails page.

## 2. Scenarios

Each scenario gives the steps, then the expected result.

### Q-1 Motif hatching placed in Compute nails

1. Open the square picture. Choose Compute nails, then Motif, then Hatching.
2. Set angle 45 and step 5. Place the motif with min distance 2 mm.
3. Expected: the layout is saved with `motif` = `{ "pattern": "hatching", "hatching": { "angle_deg": 45, "step_mm": 5 } }`. The nail count and `dropped_lines` = 0 are shown. Two lines chosen by eye are about 5 mm apart, and their ends lie on the outline.

### Q-2 Refusal: step out of range

1. Same picture. Set step 0.5 mm.
2. Expected: refused, text "hatching.step_mm (0.5 mm) is outside the range 1 to 100 mm". The layout is unchanged.

### Q-3 Refusal: step larger than the shape

1. Same picture. Set step 100 mm.
2. Expected: refused, text "no string of the pattern fits the shape: no line of hatching crosses the shape at this step". The layout is unchanged.

### Q-4 Refusal: GPU engine

1. Core request with the Q-1 motif, `mode` vector, `engine` gpu.
2. Expected: refused, text "vector runs on the CPU only".
3. Same request with `engine` auto, then with `engine` cpu. Expected: both run on the CPU.

### Q-5 Refusal: photograph

1. Same motif, a photographic picture of the same square.
2. Expected: refused, text "the picture is not solid shapes".

### Q-6 Refusal: parameter of the motif

1. Q-1 motif. Run request with `angle_deg` 30 and `step_mm` 5.
2. Expected: refused, code `parameter_mismatch`. The text names `angle_deg`: "the motif was made with angle_deg = 45, the run asks for 30: make a new motif in Compute nails".
3. Request triangulation on the same motif. Expected: refused, code `motif_of_other_pattern`, text "the layout is the motif of hatching, not of triangulation".

### Q-7 Hatching run to pattern complete

1. Q-1 motif, run with the photographic page values set to generous limits.
2. Expected: `stop_reason` 6, text "pattern complete". `duplicated_strings` = 0. `added_strings` = the number of joins between the parts (13 for the 14 parts of the 50 mm square, R-05 and O-6). `left_out_strings` = 0. `line_count` equals the number of steps. Each step starts where the previous one ended.

### Q-8 Determinism

1. Run Q-7 twice with the same project and parameters.
2. Expected: the two step sequences are identical, step by step.

### Q-9 Stop keeps the strings drawn

1. Triangulation motif with about 250 nails (the reference bench size, proposed). Start a run.
2. Press Stop after a few steps.
3. Expected: the run ends within one second. `stop_reason` 5 (user). The steps kept are exactly the steps drawn before Stop took effect.

### Q-10 Hole

1. Solid square with one square hole (proposed size, centred). Hatching motif.
2. Expected: no hatching string crosses the hole. Each part on each side of the hole is drawn, as spec Edge cases says.

### Q-11 Eulerian path on the square outline

1. Square with a contour layout (Outline method). Run the Eulerian path.
2. Expected: every side of the square is drawn once. `duplicated_strings` = 0. `added_strings` = 0. `stop_reason` 6.

### Q-12 Eulerian path with a hole

1. Square with one hole, contour layout that includes the hole's outline. Run the Eulerian path.
2. Expected: each cycle is walked once. The joins between the outer outline and the hole are counted in `added_strings`. `duplicated_strings` = 0.

### Q-13 Triangulation keeps the outline sides

1. Triangulation motif on the square.
2. Expected: every side of the outline that joins two nails is drawn as a step (FR-005). Every step joins two different nails (FR-002).

### Q-14 Two separate squares

1. Triangulation motif on a picture with two separate solid squares.
2. Expected: one `joining` step between the two parts. Its count is in `added_strings` (O-6). Every string stays inside one of the squares (FR-003).

## 3. Commands (Not Run Now)

These commands run only when the owner asks. Nothing here has been run.

- `python tools/verify.py --changed`: runs the checks that match the changed files (project rule).
- `python tools/verify.py <check>`: runs one check by name.
- `python tools/gen_vector_vectors.py` (proposed name): writes the reference vectors of FR-018.
- `python tools/check_vector_sequence.py --selftest` (proposed name): self-test of the independent checker.
- `python tools/check_vector_sequence.py <sequence file>` (proposed name): checks FR-002, FR-003 and FR-009 for one stored sequence.
- `ctest --test-dir <build dir> -R "test_motif|test_vector|test_jobs"` (proposed targets): the Catch2 tests of slices B to F, where `<build dir>` is under `~/loomora-build/<target>`.

Catch2 target names (proposed): `test_motif`, `test_motif_member`, `test_vector_pattern`, `test_vector_route`, `test_vector_run`, `test_jobs`.

`python tools/verify.py full` is not planned. This feature changes no Linux UI. The WinUI 3 page is checked by hand with Q-1 to Q-3, and `tests/ui/scenarios/compute-nails-motif.json` is run only on request.

Screenshots: none are planned. Any image needs the owner's authorization first.
