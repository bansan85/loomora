# Implementation Plan: Path Computation

**Branch**: `feat/path-computation` (planned; spec and plan are in the main working copy, not committed) | **Date**: 2026-11-25 (revised after the merge of spec 004) | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/006-path-computation/spec.md`

## Summary

Connect the greedy line search (requirements §5.2, the P0 path algorithm) so that "Start computation", "Stop" and "Save computation" of the Compute path page work, and a computed sequence is stored as a result that the workshop and the exports already use (spec 004).

The clarifications of 2026-11-22 add three things to the plan:

1. **A C++11 port of Clipper2**, taken from the owner's fork `bansan85/Clipper2`, pinned as a submodule. The whole library is ported with the fewest possible changes (FR-022, FR-023). Its results must match the official C++17 version on the test corpus: same polygons, same vertex order, coordinates within 1 micrometre.
2. **Every backend target compiles the feature** (FR-020). macOS Mavericks is the floor for clang: clang 3.4 of Xcode 5.1 with libc++. Its unit tests run in a Mavericks virtual machine (FR-021).
3. **Determinism per platform and toolchain** (FR-014, SC-004), and **the 10-second threshold of SC-001 only on the reference bench**; other targets are measured and reported without a threshold.

The work splits in two, as in spec 004 (constitution, principle II: no logic in a UI):

1. **Backend (C++11, additive C API)**: a `path` module holding the canvas, the admissibility graph, the exact lazy greedy selection and the job state machine, behind `loomora_path.h`. It reads the frame, layout and spool from the project, and returns the steps, the progress, a preview raster and the settings object. Results are stored through the existing `loomora_editor_add_result`. The polygon operations come from the Clipper2 port.
2. **UI (C#, WinUI 3)**: a `PathComputationSession` that runs the job on a worker thread, decodes the target and encodes the preview PNG through the system services, and binds the Compute path page. No scoring, no residual, no rasterising and no length rounding in C#.

The backend part does not depend on spec 004. The UI part depends on spec 004's `ProjectSession`, which is merged: spec 004 is archived in `docs/implementation/specs/004-winui3-functional-ui/`, and its `ProjectSession`, `Native.cs`, `Services/Clock.cs`, `Services/Pictures.cs` and the disabled Compute path page exist in the repository. The port does not depend on either: it can be built and accepted first.

Decisions and their rationale: [research.md](research.md). Entities and rules: [data-model.md](data-model.md). Interfaces: [contracts/c-api-path.md](contracts/c-api-path.md), [contracts/ui-compute-path.md](contracts/ui-compute-path.md), [contracts/clipper2-port-acceptance.md](contracts/clipper2-port-acceptance.md). Validation steps: [quickstart.md](quickstart.md).

## Technical Context

**Language/Version**: Backend C++11 as a target property (never global, `CXX_EXTENSIONS OFF`) for the `path` module and for the Clipper2 port (target `loomora_clipper2`). Floor for clang on macOS Mavericks: clang 3.4 of Xcode 5.1 with libc++; no C++14 or later language feature and no library function absent from that toolchain (spec, Clarifications). UI C# on .NET 8 and .NET 10, XAML, as spec 004. Host tools Python 3.8+ standard library.

**Primary Dependencies**:
- Clipper2 from the owner's fork `bansan85/Clipper2`, at a pinned commit that contains the C++11 port (FR-022, FR-023). Upstream is the official Clipper2 (C++17). Its licence is to be verified in the fork before pinning (expected to be Boost 1.0 like Clipper 6.x; not checked yet).
- nanoflann (BSD 2-Clause, header-only, C++03), pinned (ADR 0031, research D16).
- The existing RapidJSON wrapper for JSON (ADR 0022).
- UI: unchanged from spec 004 (WinUI 3 2.6.5, .NET base library). Picture decode and encode: the Windows imaging service (system service, spec 004).

**Storage**: the `.loomora` file (spec 002) for the result: `sequence.bin`, `settings.json` (full profile), thumbnail, item JSON. Nothing about a running computation is written to disk (requirements §10). The compute parameters (the request) are read from and written to the official entry `compute.json` (ADR 0029; contract `project-format.md` §4.7; `compute.schema.json`), through the `jobs` module and `loomora_editor_set_compute`, which exist in `core/`.

**Testing**:
- Catch2 for the backend (`core/tests/path/`), exact vectors from an independent Python generator (`tools/gen_path_vectors.py`), the file checker (`tools/check_loomora.py`), the independent sequence checker (`tools/check_path_sequence.py`, SC-002), and the `--ui-test` mode of the WinUI executable.
- Port acceptance (FR-022): `tools/check_clipper2_port.py` compares the output of the official C++17 Clipper2 and of the C++11 port on the corpus (official Clipper2 test suite plus the reference cases of the path computation). Rules in [contracts/clipper2-port-acceptance.md](contracts/clipper2-port-acceptance.md).
- Mavericks: the unit tests run and pass in a Mavericks virtual machine (FR-021).

**Target Platform**: every backend target listed in FR-020 (the list is kept in the spec only). macOS Mavericks is built natively in a Mavericks VM (clang 3.4, libc++); the latest macOS version is still open: ADR 0027 fixes it at gate G5. UI: Windows 10 1809+ and Windows 11, x64 and ARM64.

**Project Type**: desktop application (WinUI 3) over a C++11 library with a C API.

**Performance Goals**: 3,000 lines over 250 nails within 10 s on the reference bench at standard resolution (SC-001, requirements §5.3). Every line within a few milliseconds, so that Stop takes effect within one second (SC-006). Other targets: measured and reported, no threshold (Clarifications).

**Constraints**:
- The port changes the upstream Clipper2 sources only where C++11 requires it: no algorithm change, no change of the integer coordinate type or of the public interface used (FR-023).
- The backend compiles on every target of FR-020; a target that cannot build blocks the merge (constitution IX).
- C API additive, `LOOMORA_ABI_VERSION` untouched (ADR 0023); backend reads no clock and no random source; the job copies its inputs and uses no global state.
- Determinism: same request, same steps, on the same platform and toolchain (FR-014, SC-004); differences between targets are reported to the owner.
- Memory bounded by the estimate of data-model.md (canvas, admissibility, candidate heaps), resolution lowered automatically when `available_bytes` is short (FR-013); no fixed nail limit: the memory check decides (research D12).

**Scale/Scope**: one new backend module (`path`, 7 source files, plus `c_api_path.cpp`), 13 new C functions, one new header, one new session class, one page rewired, one scenario file, one generator, one checker, one acceptance harness, one reference fixture, one benchmark; plus the Clipper2 port (whole library, size to be measured by spike S-CL1).

## Constitution Check

*GATE: checked before Phase 0 and again after Phase 1 design.*

| Principle | Check | Result |
|-----------|-------|--------|
| I. Backend in C++11 | The `path` module and the Clipper2 port are C++11 targets with `CXX_STANDARD 11` as target properties; the port is a separate target `loomora_clipper2`, so no standard leaks into the backend. The Python generator and checkers of `tools/` (`gen_path_vectors.py`, `check_path_sequence.py`, the reference build of Clipper2) are test oracles, as the spec 002 checkers are; the backend stays one C++11 implementation (confirmed by the owner, 2026-11-25). | PASS |
| II. One boundary: the C API | Unchanged: every function is C over caller buffers and opaque handles; the result object (length rounding included) is built by `loomora_path_job_result_json` in the backend; C# only calls, passes the name and the clock, and displays; the thumbnail PNG, size rule included, is built by `loomora_path_job_thumbnail_png` in the backend. The port is internal to the backend and not exposed. | PASS |
| III. Fallbacks per case | No platform fallback planned. If a Clipper2 construct cannot be ported for clang 3.4, FR-023 forbids changing the algorithm: the owner decides (rewrite of that construct, or a declared per-platform fallback in `fallbacks.json`). The resolution degrade is driven by memory, not by platform (research D9), so it is not declared. | PASS (planned) |
| IV. Tests first | The port acceptance harness and its corpus are written first and fail until the port exists; then the path tests, as before. | PASS (planned) |
| V. Sober evidence | The port acceptance record is stored once, when first run on each floor target. The SC-001 measurements of the other targets are stored once each, as records; re-runs are a line in the verdict notes. No screenshot. | PASS |
| VI. Git flow | The port lives on a branch of the fork (`bansan85/Clipper2`), pinned as a submodule in `loomora`. Pushing to the fork needs an explicit authorisation (the memory rule authorises pushes only to `bansan85/loomora` and `bansan85/loomora-docs`). No merge, no submodule pointer move without the owner's approval. | PASS (gated, see G4) |
| VII. Commits | English, Conventional Commits, title at most 50 characters, in `loomora` and in the fork. | PASS (planned) |
| VIII. Implementation docs | ADR 0031 extends ADR 0022 for the third-party libraries and names the Clipper2 fork (not Clipper 6.4.2). A new ADR 0027 records that the macOS Mavericks floor is built natively in a Mavericks virtual machine with Xcode 5.1 (research D18). ADR 0025 and 0026 are spec 004's records (renumbering proposed to spec 005 in tasks T013). ADR 0027 is free. | PASS (gated, see G2 and G5) |
| IX. Builds | Every backend target compiles (FR-020; tasks T026 to T032 and T082). Mavericks is built natively in a VM with Xcode 5.1; ADR 0020 notes that no osxcross 10.6 SDK has been verified and that osxcross cannot prove the clang 3.4 floor. Constitution 1.0.2 (2026-11-25) aligns IX with ADR 0019 (QEMU/KVM in WSL2). G3 (the explicit VM order) still applies to T030 to T032 and T088. | PASS (constitution 1.0.2; G3 pending) |
| X. Host tools | `tools/check_clipper2_port.py`, `tools/gen_path_vectors.py` and `tools/check_path_sequence.py` use the standard library only. | PASS |

**Gate result**: conditional on the gates G1 to G5 below (the constitution IX conflict is closed by version 1.0.2). No code is written before them.

## Gates before any code

- **G1 (owner, T001)**: the owner decisions of "Owner decisions needed" are confirmed or changed (research D1 to D21).
- **G2 (owner)**: ADR 0031 accepted (number 0031: 0025 and 0026 belong to spec 004, 0027 is kept for the Mavericks floor). It names the Clipper2 fork at a pinned commit, the nanoflann pin, the licences, the rejected alternatives (Clipper 6.4.2, Boost.Geometry, CGAL, GEOS, Clipper2 upstream as is) and the toolchains to compile. ADR 0027 accepted for the native Mavericks build (research D18).
- **G3 (owner)**: an explicit order to prepare a macOS Mavericks virtual machine with Xcode 5.1 (ADR 0019: no image is downloaded without it; the Apple licence question stays the owner's, as decided on 2026-11-15). Without it, FR-021 cannot be met and the plan stops at the Mavericks step. The macOS Mavericks floor is refused for this spec (owner decision, 2026-11-27).
- **G4 (owner)**: authorisation to push the port branch to `bansan85/Clipper2`, or the owner pushes it. Until then the branch stays local.
- **G5 (owner)**: confirmation that the Mavericks floor is built natively (research D18), not with osxcross. The macOS Mavericks floor is refused for this spec (owner decision, 2026-11-27).

## Project Structure

### Documentation (this feature)

```text
specs/006-path-computation/
├── spec.md
├── plan.md                              # this file
├── research.md                          # Phase 0: decisions D1 to D21
├── data-model.md                        # Phase 1: request, job, progress, result payload (unchanged by the port)
├── quickstart.md                        # Phase 1: validation steps, updated for the port and Mavericks
├── contracts/
│   ├── c-api-path.md                    # backend functions (unchanged by the port)
│   ├── ui-compute-path.md               # page controls, session flows, automation ids
│   └── clipper2-port-acceptance.md      # new: acceptance procedure of the port (FR-022)
├── checklists/requirements.md
└── tasks.md                             # NOT created by /speckit-plan
```

### Source Code (repository root)

```text
third_party/clipper2/                    # submodule: owner's fork bansan85/Clipper2, pinned commit with the C++11 port (ADR 0031)
third_party/nanoflann/                   # submodule: nanoflann, pinned (ADR 0031)
cmake/loomora_clipper2.cmake             # new: separate C++11 target loomora_clipper2 (sources of the port, path verified in the fork)

core/
├── include/
│   └── loomora_path.h                   # new: estimate, validation, job lifecycle, progress, steps, preview, settings, result object
├── src/
│   ├── path/                            # new module (C++11)
│   │   ├── geometry.hpp/.cpp            # micrometre points, tangents, segment distance, arcs
│   │   ├── canvas.hpp/.cpp              # canvas size per level, target resample, darkness, mask, Q16 residual
│   │   ├── admissibility.hpp/.cpp       # bitset of admissible (i, r_i, j, r_j), built in chunks; Clipper2 for the region and the widened tangent
│   │   ├── greedy.hpp/.cpp              # exact lazy greedy selection, ties, stop conditions
│   │   ├── job.hpp/.cpp                 # state machine, advance, progress, steps, settings, result object, target adjustments (image_ops)
│   │   ├── request.hpp/.cpp             # JSON request parsing and refusals (field names)
│   │   ├── preview.hpp/.cpp             # RGBA8 drawing of the sequence (page preview)
│   │   └── png.hpp/.cpp                 # thumbnail PNG encoder (zlib; 256, 128 or 64 px; at most 64 KiB)
│   └── c_api_path.cpp                   # thin C wrappers
└── tests/
    ├── path/
    │   ├── test_geometry.cpp, test_admissibility.cpp, test_canvas.cpp, test_request.cpp
    │   ├── test_greedy_vectors.cpp      # exact comparison with vectors-006.json
    │   ├── test_lazy_equals_full.cpp    # random small instances, test-side seed
    │   ├── test_job_chunks.cpp, test_job_stop.cpp, test_c_api_path.cpp
    │   ├── test_result_round_trip.cpp   # add_result, save, reopen, steps equal
    │   ├── test_determinism.cpp, test_settings.cpp, test_validate.cpp, test_preview.cpp
    │   ├── spike_admissibility.cpp      # not in ctest; spike S-P1 (T041)
    │   ├── test_result_workshop_export.cpp  # save, workshop and export of a result (SC-003)
    │   ├── bench_path.cpp               # not in ctest; measurement for SC-001
    │   └── fixtures/reference_project.hpp   # reference project builder (T045)
    ├── clipper2-corpus/                 # new: corpus of the port acceptance (official Clipper2 tests + reference cases)
    └── vectors-006.json                 # generated by tools/gen_path_vectors.py

tools/
├── gen_path_vectors.py                  # new: independent integer implementation, stdlib only, --check
├── check_path_sequence.py               # new: second independent checker of FR-002 on saved files (SC-002)
├── check_clipper2_port.py               # new: acceptance harness of the port (FR-022), stdlib only
├── gen_clipper2_corpus.py               # new: corpus generator of the port acceptance (stdlib only)
├── clipper2_dump/                       # new: C++11 dumper of the corpus cases (reference and port)
├── test_check_clipper2_port.py          # new: tests of the acceptance harness, written first
└── test_check_path_sequence.py          # new: tests of the sequence checker, written first

ui/modern/windows-winui3/
├── Native.cs                            # edit: declarations of the path functions only
├── Session/PathComputationSession.cs    # new: job handle, worker loop, progress marshalling, save
├── Services/                            # picture decode (spec 004) and Memory.cs (T074); the thumbnail PNG is encoded by the backend
└── Prototype/Pages/ComputePage.xaml(.cs) # edit: Start, Stop, Save computation bound; progress; disabled items keep their reasons

tests/ui/scenarios/compute-path.json     # new
tests/ui/fixtures/path-reference.loomora # new, written by loomora_path_fixture (T045)
```

**Structure Decision**: also new, outside the default build: the fuzz target `core/fuzz/fuzz_path_request.cpp` (T077). The path algorithm is one backend module behind one header, like the other modules of spec 004. The Clipper2 port is a separate C++11 target with its own sources in a pinned submodule, so that the minimal-change rule (FR-023) can be checked by a diff against the upstream commit. The session is the only new UI class; the page is edited in place.

## Delivery order

Each step is a commit group sized for one agent task (under about 250,000 tokens), as the project's rule requires. Nothing starts before the gates G1 to G5 are passed (the port is a step of the spec, not a prerequisite of the gates).

0. **Gates**: G1 to G5.
1. **Port acceptance first (tests first)**: `tools/check_clipper2_port.py` and the corpus of `core/tests/clipper2-corpus/`. The reference outputs are produced by the official C++17 Clipper2 at the pinned upstream commit, on the host. The harness fails until the port exists.
2. **Spike S-CL1 (inventory)**: list the C++14/17 constructs of the fork (language and library), list the Clipper2 functions the path computation calls (integer paths, difference, open-path offset with butt ends, and their equivalents), measure the size of the change. Result written in research D17. No change is committed to the fork before this spike.
3. **Port in the fork**: a branch of the fork, minimal changes (FR-023), compiled with `clang++ -std=c++11` and `g++ -std=c++11` on the host, acceptance passes on the host. Each change is a commit in the fork with its reason.
4. **Port on every target** (FR-020): every target listed in FR-020, each with its toolchain in the tasks (T026 to T032). One acceptance record per target. A target that fails goes to the owner.
5. **Backend `path`, geometry and canvas**: micrometre points, tangents and arcs, canvas size per level, target resampling, mask, Q16 residual (the mask uses the Clipper2 region); tests pass.
6. **Admissibility**: the bitset builder over the grid; nanoflann prefilter; Clipper2 for the widened tangent and the region; brute-force comparison in tests.
7. **Spike S-P1 (admissibility)**: time the admissibility build with Clipper2 for 250 and 1,000 nails (task T041). If the 250-nail build takes more than 4 s, report to the owner before building on it.
8. **Greedy**: exact lazy selection, ties, stop conditions; `test_lazy_equals_full` and the vectors pass. The SC-001 measurement on the reference bench (`bench_path`, T078) follows in the verification step; if the target is missed, the inner loop changes first (D7, T080).
9. **Job and C API**: lifecycle, advance with callback, progress, steps, preview, settings, result object, validation and estimate; `test_job_chunks`, `test_job_stop`, `test_result_round_trip`; the Mavericks unit tests follow in the verification step (T088, FR-021).
10. **UI session and page**: `PathComputationSession`, the page bound, the progress panel, Save computation through `loomora_editor_add_result`; `--ui-test` scenario.
11. **Verification and records**: `verify.py quick`, one SC-001 record per target measured, verdict notes, the spec archive only after the owner's approval.

## Owner decisions needed

The defaults below are used by the plan and the tests. Each one can change before tasks are written.

1. **Minimum step** = the layout's `min_distance_mm` (research D12).
2. **Nail limit**: none fixed (decided 2026-11-25); the memory check refuses what does not fit (research D12). Spec 005 can create up to 100,000.
3. **Start rotation** = CW; the sequence is left open at the last nail (research D5, D10).
4. **Error threshold** reported as `100 × sqrt(E / E0)` (research D1).
5. **Score** not divided by length (research D12).
6. **Light and dark support** rule taken from requirements §4 as written (research D2). Confirmed 2026-11-25 against requirements §4.2; vectors frozen with one case per support colour.
7. **String diameter and transparency**: the page values are used, starting from the spool. If the owner prefers the spool values only, the page fields become read-only (research D15).
8. **Contrast** (research D2): the stored range is the frozen -100 to 100 of ADR 0025 (the prototype page has it, default 0). The multiplier of the darkness is `c = 1 + p / 100` (0 to 2, neutral at the default). Decided 2026-11-25.
9. **Clipper2 fork** `bansan85/Clipper2`, C++11 port of the whole library with minimal changes, pinned (research D17). Clipper 6.4.2, Boost.Geometry, CGAL and GEOS are not used.
10. **Mavericks floor** built natively in a Mavericks VM with Xcode 5.1 (clang 3.4, libc++), not with osxcross (research D18). Gate G5.
11. **Upstream updates** are separate specifications that reuse the port corpus (research D21).
12. **Publication of the Clipper2 port** (gate G4, OWNER): either the branch `cpp11` is published on `bansan85/Clipper2` so that the submodule can pin its commit, or the port is vendored in `loomora` as a subtree. The choice is recorded in ADR 0031. Without one of them, the pin (T023) cannot be done.
13. **One spool per computation** (research D15; multi-spool is out of scope, requirements §7): the page's spool list is multi-select (prototype); Start is disabled with the reason when the selection is not exactly one spool. Decided 2026-11-25: one spool per computation; the page keeps its multi-select list.
14. **Image adjustments in the target** (decided 2026-11-25): the backend applies the adjustments of the image stored in `compute.json` (brightness, contrast, gamma, blur, threshold, grayscale, invert) to the target when the job is created, with `core/src/image_ops`, before the darkness rule (research D2). The UI passes the target as it is.

## Complexity Tracking

No constitution violation. Items to watch:

| Item | Risk | Mitigation |
|---|---|---|
| Size of the C++11 port | The fork is C++17; the number and nature of the constructs is unknown until spike S-CL1. | Spike before the port (step 2); acceptance harness first (step 1); the owner is told the measured size before step 3. |
| clang 3.4 floor | Constructs missing from clang 3.4 or libc++ of Xcode 5.1 would block FR-021 on Mavericks. | Native build in the VM (step 4); a construct that cannot be ported is decided by the owner (FR-023), not silently removed. |
| Mavericks VM availability | No VM exists (ADR 0019); its image needs an explicit order (G3). | Gate G3; without it, the Mavericks step waits and the other targets proceed. |
| Floating point in Clipper2 | The offset may use doubles, so a coordinate can differ by rounding across targets. | Acceptance tolerance of 1 µm (FR-022); the 1 µm safety margin of research D6; determinism per platform (FR-014). |
| Speed of the lazy greedy (SC-001) | The initial candidate evaluation is quadratic in nails. | Spike S-P1 (step 8); fallbacks in order: a tighter coverage loop, fewer candidates per state (research D7). |
| Memory of the candidate heaps | `4 N²` entries of about 12 bytes: about 48 MB at 1,000 nails. | Memory check counts the heaps at their upper bound (D9, NO_MEMORY refusal); heaps built per visited state only. |
| Two sources of truth for the string diameter | A page value and a spool value can differ. | Owner decision 7; both values are stored in the result settings. |
| Interface change of spec 004 | Resolved: spec 004 is merged and archived. | The archived documents are the reference for the UI part. |
| Cross-spec data (`compute.json` members, minimum distance home) | Members decided by ADR 0026 and 0028 (accepted 2026-11-24 and 2026-11-25), storage by ADR 0029. Spec 005 Key Entities (T013) still open. | Spec 006 uses the `compute.json` names; T012 is closed; T013 is for the owner of spec 005. |
| Checklist items on implementation details | The spec names languages, compilers and libraries (FR-020, FR-022, FR-023); the checklist marks 14/16. | The details stay in this plan; the spec can be rewritten to refer to the plan (owner decision, not done here). |
