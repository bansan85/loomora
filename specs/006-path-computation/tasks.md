# Tasks: Path Computation

**Input**: Design documents from `/specs/006-path-computation/`

**Prerequisites**: plan.md, spec.md (user stories US1 to US4, FR-001 to FR-023, Clarifications of 2026-11-22), research.md (D1 to D21), data-model.md, contracts/ (c-api-path, ui-compute-path, clipper2-port-acceptance), quickstart.md

**Tests**: REQUIRED. Constitution principle IV (tests first) applies to every feature. In every phase the test tasks come first and must fail before the code they cover exists. The Clipper2 port acceptance is written before the port.

**Organization**: Phase 1 gates and cross-spec proposals; Phase 2 the Clipper2 port and the blocking geometry, canvas, request, admissibility and greedy core; Phase 3 US1 (compute and save, the MVP); Phase 4 US2; Phase 5 US3; Phase 6 US4; Phase 7 polish, targets and records.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel with the other [P] tasks of its phase: different files, and no dependency on an unfinished task of the same phase (dependencies on earlier phases and on gates are allowed)
- **[Story]**: US1 compute and save, US2 know before starting, US3 stop, US4 reproducible and parameters kept
- **(FR-xxx, SC-xxx)** after a description: the requirement the task covers

## Rules for every task (repeated because agents read the task, not the docs)

- Everything written (code, comments, docs, commit messages) is **English**. Commits: Conventional Commits prefix, title at most 50 characters, imperative, ending with the attribution line the session gives. Never commit on `master`; never merge; never move the `docs/implementation` pointer without the owner's approval.
- Branches: `feat/path-computation` for `loomora` (base chosen by the owner); the Clipper2 port lives on a branch of the owner's fork `bansan85/Clipper2` (branch `cpp11`). **Push to the fork only after gate G4 (T005).** Agents work in their own worktree outside the repository (`../loomora-path-<topic>`), with their own build directory. WSL builds go under `~/loomora-build/<target>`, never `/tmp` and never inside the Windows tree. The fork is cloned outside the repository (for example `C:/r/Clipper2-c11`).
- Backend code is **C++11** (`CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON`, `CXX_EXTENSIONS OFF` as target properties, never global). C API additive, `LOOMORA_ABI_VERSION` stays 1, no C++ type or exception in a header; every entry point catches exceptions. The library reads no clock and no random source.
- **Third-party libraries of this feature**: the Clipper2 fork at a pinned commit with the C++11 port (FR-022, FR-023) and nanoflann (ADR 0031). Clipper 6.4.2 is **not** used. No other library without an ADR.
- **Floor for macOS Mavericks**: clang 3.4 of Xcode 5.1 with libc++, built natively in a Mavericks virtual machine (ADR 0027). osxcross is not used for this floor.
- **Reuse before writing**: JSON through `core/src/format/json/json_in.hpp` and `json_out.hpp`; polygon operations, offsets and containment through the Clipper2 port; neighbour queries through nanoflann; results through `ProjectEditor::add_result` and `encode_sequence`. Do not write a JSON parser, a polygon clipper, a k-d tree or a sequence encoder.
- The Clipper2 port changes the upstream sources only where C++11 requires it (FR-023): no algorithm change, no change of the integer coordinate type, no change of the public interface used by the path computation.
- The UI holds **no application logic**: no rounding, no result object, no scoring. It calls the C API through `PathComputationSession` and `ProjectSession`, and uses system services only. `python tools/check_ui_logic.py` stays green.
- Verification of a branch: `python tools/verify.py quick`. No screenshot is taken or committed (constitution, principle V).
- One delegated task is at most about 250k tokens of work: split larger ones.
- Spec 004 is merged and archived in `docs/implementation/specs/004-winui3-functional-ui/`: the spec 004 tasks named here (T0xx) are done. Tasks that amend another spec's document are proposals owned by that spec's owner (T013).

## Owner decisions and pending actions (validated by the owner, 2026-11-25)

Decisions. Every agent working on a task listed here follows the decision.

- **D-UI1 (T057, T058)**: the path job reads the saved project file. The page requires the project to be saved before a computation; edits not yet saved are not seen by validation or by the job. An in-memory snapshot of the project in the core is deferred; revisit it with the editor.
- **D-UI2 (T058, T062)**: validation messages are shown verbatim (`field: rule`), not with the short texts of the contract.
- **D-UI3 (T057, T075)**: available memory is read with `GC.GetGCMemoryInfo().TotalAvailableMemoryBytes` until `Services/Memory.cs` (T074) replaces it.
- **D-UI4 (T058, T069)**: "Stop" stays disabled, with the text "Stop is not available yet.", until T069.
- **D-MERGE**: no branch of this spec is merged into `master` before the spec is finished (phases 5 to 7 included). No intermediate merge without a new owner decision.
- **D-ADM** (closed 2026-11-26): the chunked admissibility table is kept (`AdmissibilityTable::build_step`, blocks of 4096 pairs). The on-demand variant (`feat/spec-006-admissibility-demand`) is abandoned and not merged; its history stays as reference.

Owner actions. The agents do not perform them.

- **A-FORK**: push the branch `cpp11` (commit `3adb5de`) to `bansan85/Clipper2`. Then T023 pins the submodule and records the commit in ADR 0031.
- **A-WSL**: run `wsl --shutdown` (WSL interop is broken: `UtilAcceptVsock`).
- **A-DOCS**: review the eight records under `validation/results/006-path-computation/` merged into the docs `master` at `23bad97`; then push the docs `master` to GitHub. The pointer `79ed8ab` resolves elsewhere only after that push.

Next tasks, started only on the owner's go.

- **NX-WIN2000**: real run on the VirtualBox VM "Windows 2000" (`validation/procedures/windows.md`, part B). Before running: check the WSL path of the fork (`/mnt/c/r/Clipper2-c11` was not found from WSL); add the shim of ADR 0002 in a working copy (`loomora_tests` does not link it); copy `vectors-006.json` into the guest at the path compiled in; record the snapshot `Claude Firefox 10` and do not touch it; leave the VM running as it was found. Result: `validation/results/006-path-computation/clipper2-win2000-i686.md`, in the docs repository on a new branch.
- **NX-PREVIEW**: run the full `loomora_tests` suite on the final preview state (`706964a`, `b86c24a`). The last full count (585 cases) predates these two commits.
- **NX-WINUI**: T062 needs `tests/ui/scenarios/compute-path.json` (T055), which is absent from `feat/spec-006-winui-compute`. T063 to T065 and T069 remain. The check is compilation only; no UI test without a new owner order.

---

### Decisions validated on 2026-11-26 (second round)

- **Stop during preparation** (T066, FR-007): the progress callback is also called after each preparation block, with 0 lines; a stop returns `LOOMORA_ERR_CANCELLED`. In progress on `feat/spec-006-backend-p5`.
- **Settings number format**: kept as written (`1`, not `1.0`). Values are equal.
- **Undelivered saved values (WinUI)**: Start is blocked with the reason; no silent remap, no rewrite of the project. In progress on `feat/spec-006-winui-compute`.
- **Stop confirmation**: none. The close and removal prompts during a run (FR-015) are a separate task, in progress on `feat/spec-006-winui-compute`.
- **Memory bound for 10,000 nails**: the memory check refuses the computation in this version (32 GB bound). Documented, not changed.
- **Section 2.3 phases**: 3 and 7 confirmed.
- **Vectors path (Windows 2000)**: a CMake cache variable replaces the build copy. In progress on `feat/spec-006-win2000-finish`.
- **Still open**: the texts of the Compute page (owner wording), Windows ARM64 with the Modern UI, and the speed option for SC-001 (structural change, not yet chosen).

### Decisions validated on 2026-11-26 (third round)

- **Admissibility**: the chunked table is kept; the on-demand branch is abandoned (D-ADM).
- **SC-001 relaxed**: 3,000 lines, or the end of the search when it stops earlier, whichever comes first, finishes within 2 minutes (replaces 10 seconds). Recorded in `spec.md` (commit `6d66b9e`).
- **Merge commit titles**: at most 50 characters on the local integration branch `feat/spec-006-integration` (`merge: backend phases 5 to 7`, `merge: Windows 2000 shim and tests`, `merge: WinUI compute page`). Nothing is merged into `master` (D-MERGE).
- **Compute page texts**: chosen by the agent (owner: "fait comme tu veux").

### Status on 2026-11-26

- Owner actions: A-FORK done (the port is on `bansan85/Clipper2`, `main` at `3adb5de`; the local branch `cpp11` is at the same commit). A-WSL done (`wsl` restarted). A-DOCS done (docs `master` pushed at `23bad97`).
- NX-PREVIEW done: the full suite on the Windows host (clang) passes, 588 cases (`c7c6b0d` fixes the `near` macro name in `test_validate.cpp`).
- NX-ADM: closed by D-ADM (branch abandoned, not merged). `Job::estimate_bytes` uses 80 bytes per candidate entry (`pairs * 4 * 80`); at 10,000 nails the bound is 32 GB and the memory check refuses that computation (owner accepted the documented refusal).
- NX-WIN2000: the port passes 100 of 100 in the VM (docs branch, not merged). The backend tests on Windows 2000 use the posix thread model (decision A): the test executable builds, but five imports are not exported by the guest DLLs (`kernel32`: `AddVectoredExceptionHandler`, `RemoveVectoredExceptionHandler`, `GetTickCount64`; `msvcrt`: `_strtoi64`, `_strtoui64`). They need ADR 0002-style replacements; none is added yet (owner decision).
- Not done: NX-ADM merge, T022 diff record, T031 (Mavericks VM), T055 (`compute-path.json`), T059, T062 to T065, T066 onward.

### Status on 2026-11-26 (branches, not merged)

- Branches to review: `feat/spec-006-backend-p5` (backend phases 5 to 7), `feat/spec-006-winui-compute` (UI), `feat/spec-006-win2000-finish` (Windows 2000 shim), docs `docs/win2000-path-tests`, `docs/adr-0031-pinned-commit`, `docs/clipper2-win2000-vm`. `feat/spec-006-admissibility-demand` is abandoned. Nothing is merged; D-MERGE and the owner's validation apply.
- Integration: `feat/spec-006-integration` merges the three backend, Windows 2000 and UI branches with short titles (`35b1c52`, `46e3778`, `d45e747`). Windows host (clang, Release): `loomora_tests` 600 cases passed, `[path]` 85 cases passed; WinUI `Loomora.WinUI` built with 0 errors and 0 warnings (host-msvc preset). Not merged into `master`; awaiting the owner's validation.
- Windows 2000: `loomora_tests [path]` passes in the VM (73 cases on that branch); selftests pass in the VM.
- Benchmark (T078, T080): 250 lines in 10.2 s after the band visit, about 0.041 s per line. The benchmark request has `max_length_m` 300 and stops at 747 lines, so it never reaches 3,000 lines. Without that cap the search stops at 1,435 lines after 35 s (no candidate with a positive gain). Gain evaluation costs about 170 microseconds; a further tenfold needs a structural change (question to the owner).
- ARM64 with the Modern UI: `not_tested`, not delivered in this spec (owner validated 2026-11-26; section 2.3 of `docs/requirements-specification.md`).

## Path Conventions

Backend `core/` (headers `core/include/`, module `core/src/path/`, entry `core/src/c_api_path.cpp`, tests `core/tests/path/`, fixtures `core/tests/path/fixtures/`); Clipper2 corpus `core/tests/clipper2-corpus/`; vectors `core/tests/vectors-006.json`; submodules `third_party/clipper2/` (owner's fork, port commit) and `third_party/nanoflann/`; tools `tools/` (`gen_path_vectors.py`, `check_path_sequence.py`, `check_clipper2_port.py`, `gen_clipper2_corpus.py`, `clipper2_dump/`); UI `ui/modern/windows-winui3/` (session `Session/`, page `Prototype/Pages/ComputePage.xaml(.cs)`); scenarios and fixtures `tests/ui/scenarios/`, `tests/ui/fixtures/`; docs `docs/implementation/` (submodule, separate branch; results under `validation/results/006-path-computation/`).

---

## Phase 1: Setup (gates, ADRs, proposals, skeletons)

**Purpose**: owner decisions and gates, the two ADRs, the nanoflann pin, build and test skeletons, and the cross-spec proposals.

- [x] T001 (owner, gate G1) Confirm or change the fourteen decisions of `plan.md`, section "Owner decisions needed"; write the answers in `specs/006-path-computation/research.md` (a short "Owner answers" list at the end of the file). Decisions 8 (contrast mapping) and 13 (one spool) are decided (2026-11-25). Still open and blocking before the implementation: 1 (minimum step), 3 (start rotation), 4 (error threshold reporting), 5 (score), 7 (string diameter source), 9 (fork), 10 (Mavericks native build, G5), 11 (upstream updates), 12 (port publication, G4). The open research items marked OWNER need the same answer. No code before this task is done.
- [x] T002 (owner, gate G2) Write ADR 0031 "External C++11 libraries for the path computation (extends ADR 0022)" in `docs/implementation/adr/0031-path-libraries.md` on the branch `docs/adr-0031-path-libraries`; list it in `docs/implementation/adr/README.md`. Content: the Clipper2 fork `bansan85/Clipper2` with its C++11 port (pinned commit filled by T023; the choice between publishing the fork and vendoring the port as a subtree, plan owner decision 12), its licence (to be verified in the fork), nanoflann, what is not used and why (Clipper 6.4.2, Boost.Geometry, CGAL, GEOS, Clipper2 upstream as is), the Windows 2000 and Mavericks consequences. Numbers 0025 and 0026 belong to spec 004 (proposal to spec 005 in T013); 0031 is the next free number for this spec, 0027 is T003's. Accepted by the owner before T007 and T023 are merged.
- [-] T003 (owner, gate G5) Write ADR 0027 "macOS Mavericks floor: clang 3.4 of Xcode 5.1 with libc++, built natively in a virtual machine" in `docs/implementation/adr/0027-mavericks-floor.md`; states that osxcross is not used for this floor, with the reason of ADR 0020 (the osxcross 10.6 route was never verified). List it in `docs/implementation/adr/README.md`. Fixes the latest macOS version and the Xcode version used by T032 and T082. Accepted by the owner before T031. **Refused by the owner on 2026-11-27 (Mavericks is out of scope).**
- [-] T004 (owner, gate G3) Give the explicit order to prepare a macOS Mavericks virtual machine with Xcode 5.1 (ADR 0019: no image is downloaded without it). The Apple licence question stays the owner's decision, as decided on 2026-11-15. Without this order, T030, T031, T032 and T088 wait. **Refused by the owner on 2026-11-27 (Mavericks is out of scope).**
- [x] T005 (owner, gate G4) Decide: authorise an agent to push the branch `cpp11` to `bansan85/Clipper2`, or push it yourself. Until then the branch stays local. The memory rule authorises pushes only to `bansan85/loomora` and `bansan85/loomora-docs`. Together with the choice of plan owner decision 12 (publish the port, or vendor it as a subtree).
- [x] T006 (owner) Decided 2026-11-25, option C: the technical names stay in the spec as requirements; the two checklist items "No implementation details" stay unchecked as an accepted exception. Nothing else to do.
- [x] T007 Add the submodule `third_party/nanoflann` pinned at the latest release tag that is header-only and C++03 compatible; check the licence (BSD 2-Clause) and `include/nanoflann.hpp` in the tree; record URL, tag and commit in ADR 0031. Depends on T002.
- [x] T008 [P] Create `core/include/loomora_path.h`: include guard, `extern "C"` block, `LOOMORA_API`, declaration of `uint32_t loomora_path_api_version(void)` (returns 1); include it at the end of `core/include/loomora.h`, after `loomora_project.h`.
- [x] T009 [P] Create the module skeleton `core/src/path/`: `geometry.hpp/.cpp`, `canvas.hpp/.cpp`, `admissibility.hpp/.cpp`, `greedy.hpp/.cpp`, `job.hpp/.cpp`, `request.hpp/.cpp`, `preview.hpp/.cpp`, each compiling with the namespace style of `core/src/format/`; create `core/src/c_api_path.cpp` with the body of `loomora_path_api_version`.
- [x] T010 [P] Register the tests in `core/tests/CMakeLists.txt`: the Catch2 files of `core/tests/path/` join the `loomora_tests` target, one line per file as it is created; every path test is tagged `[path]`; add `add_test(NAME loomora_path COMMAND loomora_tests "[path]")` so that `ctest -R loomora_path` selects them (quickstart §1); `bench_path.cpp`, `spike_admissibility.cpp` and the fixture executable of T045 are built but not registered with ctest. (FR-014)
- [x] T011 [P] Write `tools/gen_path_vectors.py` (Python 3.8+, standard library only): an independent integer implementation of research D1 to D7 that writes `core/tests/vectors-006.json` with 12 cases (layouts of 6 to 24 nails, canvases of 32 to 128 pixels; an exclusion, a length limit, an error threshold, a no-improvement case, a start nail). Option `--check` exits with status 1 if the committed file differs. The docstring lists the rules it implements. (FR-014)
- [x] T012 (owner, spec 004) Closed: the `compute_path` members proposed by spec 006 are decided by ADR 0026 (accepted 2026-11-24: `algorithm`, `max_length_m`, `error_threshold_pct`, `start_nail`; `nail_count` not stored) and ADR 0028 (accepted 2026-11-25: `frame`, `layout`, `image`, `spools`, `result_name`); storage in `compute.json` by ADR 0029. Nothing left to do here. (FR-011, FR-012)
- [x] T013 (owner, spec 005 — proposal, not blocking) Decide whether spec 005's Key Entities line describes the minimum distance as stored in `compute.json` (ADR 0029, `layouts.<lid>.min_distance_mm`), not as a spec 002 field. Also proposed to its owner (analysis CRS-1): renumber the ADR 0025 and 0026 records that spec 005 plans to write, because spec 004 already holds those numbers. Spec 006 does not edit spec 005. Accepted by the owner on 2026-11-27; the proposal goes to the owner of spec 005; spec 006 does not edit spec 005.
- [x] T014 Run `python tools/gen_path_vectors.py` to write `core/tests/vectors-006.json`, then run it with `--check` twice (identical result both times). Depends on T011.

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: the Clipper2 C++11 port with its acceptance (FR-022, FR-023), then the geometry, canvas, request, admissibility and greedy core that every user story uses. The backend cannot serve US1 until this phase is complete.

**Checkpoint**: the port passes the acceptance on the host (T021 to T023) and on every target that is available (T026 to T032); the Catch2 tests of this phase pass (`test_geometry`, `test_canvas`, `test_request`, `test_admissibility`, `test_greedy_vectors`, `test_lazy_equals_full`); the checker of T046 passes its own test.

### Clipper2 port and its acceptance (FR-022, FR-023, research D17)

- [x] T015 [P] Write `tools/test_check_clipper2_port.py` (standard library) first: cases with crafted dumps that must pass (identical), fail on rule 2 (a different vertex count), fail on rule 3 (a vertex order swap, and a coordinate 2 µm away), and pass on a coordinate 1 µm away. Fails until T016. (FR-022)
- [x] T016 Write `tools/check_clipper2_port.py` (Python 3.8+, standard library) applying the four comparison rules of `contracts/clipper2-port-acceptance.md`; one line per case (`PASS <case>` or `FAIL <case> <rule> <detail>`); exit status 0 when every case passes. Passes T015. (FR-022)
- [x] T017 Update `contracts/clipper2-port-acceptance.md` to define the input block of a corpus case file (the case name, the operation and the input paths, in the same text format as the dumps, before the `op` line). Frozen before T018. (FR-022)
- [x] T018 Write `tools/gen_clipper2_corpus.py` and generate the corpus in `core/tests/clipper2-corpus/`: the official Clipper2 test cases of the fork's base commit (its `CPP/Tests`), converted to the case format; the reference cases (outline minus exclusions of the reference project and the rectangles of `vectors-006.json`); the boundary cases listed in the contract. First clone `bansan85/Clipper2` into `C:/r/Clipper2-c11` (the empty folder left by an interrupted attempt is reused) and check out the base commit (the upstream commit the fork starts from). The generator is Python 3.8+, standard library only (constitution, principle X). The file list is reviewed by the owner before the corpus is frozen. Depends on T017. (FR-022)
- [x] T019 Write `tools/clipper2_dump/dump.cpp` in C++11: reads one corpus case file, runs the Clipper2 operation of the case, prints the dump of the contract. It must compile both against the official library (C++17 mode) for the reference and against the port (C++11 mode) for the port, without change. Depends on T017. (FR-022)
- [x] T020 Build the reference: the official Clipper2 at the fork's base commit (clone and checkout: T018) in C++17 on the host (`~/loomora-build/clipper2-ref`); run the dumper over the frozen corpus; keep the reference dumps outside the repository (they are regenerated, not committed). Depends on T018, T019. (FR-022)
- [x] T021 Spike S-CL1 (before the port): inventory of the C++14/17 constructs of the fork (language and library); list of the Clipper2 calls the path computation uses (integer paths, difference, open-path offset with butt ends) with their exact names in the fork; size of the change; licence check. Written into `research.md` D17 under "Spike S-CL1 result" and shown to the owner before T022. (FR-023)
- [ ] T022 Port Clipper2 to C++11 on branch `cpp11` of the fork, as the three delegated tasks T022a to T022c below (T022 is closed when T022c is done): the whole library, minimal changes (FR-023); each change is a commit with its reason; compile with `clang++ -std=c++11 -pedantic-errors` and `g++ -std=c++11` on the host; the acceptance of T016 passes on the host; the diff against the base commit is recorded (`git diff --stat` and the list of changed upstream files, each change with its reason in the commit message) in `docs/implementation/validation/results/006-path-computation/clipper2-port-diff.md`. Depends on T020 and T021. (FR-022, FR-023)
- [ ] T022a Port the integer polygon core that the path computation uses (difference, containment, integer paths) on branch `cpp11`, with the rules of T022; this is the first group of the file list of spike T021. Acceptance: the corpus cases of that group pass `tools/check_clipper2_port.py` (T016). Depends on T021. (FR-022, FR-023)
- [ ] T022b Port the open-path offset with butt ends and the other operations the path computation calls, the second group of the spike's file list; same rules and acceptance. Depends on T022a. (FR-022, FR-023)
- [ ] T022c Port the remaining files of the library (FR-023 covers the whole library), the last group; then record the diff against the base commit in `docs/implementation/validation/results/006-path-computation/clipper2-port-diff.md` (as in T022). Depends on T022b. (FR-022, FR-023)
- [x] T023 Pin the submodule `third_party/clipper2` on the port commit; record the commit in ADR 0031 (T002) and in the settings field `clipper2_commit` (research D14). Depends on T022c and T005 (gate G4): the port commit is published on `bansan85/Clipper2` before the pin, otherwise a clone of `loomora` cannot fetch it. (FR-022) **Done 2026-11-26**: submodule `third_party/clipper2` at `3adb5de` (commit `941abae`); the ADR 0031 record is on the docs branch `docs/adr-0031-pinned-commit`, not merged.
- [x] T024 Create `cmake/loomora_clipper2.cmake`: a static target `loomora_clipper2` built from the port sources (paths verified in the pinned tree), with `CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON`, `CXX_EXTENSIONS OFF` as target properties, its include directory as SYSTEM; `-pedantic-errors` is used by the compile check of T022c, not by this target (FLAG-1). Depends on T023. (FR-022)
- [x] T025 Edit `core/CMakeLists.txt`: include `cmake/loomora_clipper2.cmake`; link `loomora` and `loomora_shared` PRIVATE to `loomora_clipper2`; `third_party/nanoflann/include` and the port include directory as SYSTEM includes; glob with `CONFIGURE_DEPENDS` for `src/path/*.cpp` and `src/c_api_path.cpp`. Spec 004 T004 edits the same file: apply after it or rebase. Depends on T024, T007, T009, T010. (FR-020, FR-022)

### Acceptance of the port on each target (one record per target)

Each task builds the dumper of T019 against the port on its target, copies the port dumps to the host, runs `tools/check_clipper2_port.py` and stores one record under `docs/implementation/validation/results/006-path-computation/clipper2-<target>.md` (contract, Records). A target that fails is reported to the owner; no fallback is added without a decision.

- [x] T026 Windows 2000 floor: MinGW-w64 i686 with `cmake/toolchains/mingw-w64-win2000-i686.cmake` in WSL (`~/loomora-build/win2000-i686`). Depends on T022 (local commit; the pin T023 follows after G4). (FR-020) **Done 2026-11-26**: the port passes 100 of 100 in the Windows 2000 VM (record on the docs branch `docs/clipper2-win2000-vm`, not merged). The backend tests on Windows 2000 are blocked, see Status.
- [x] T027 Linux (gcc, i686 with `cmake/toolchains/linux-gcc-i686.cmake`) and Windows x64 (MinGW with `cmake/toolchains/mingw-w64-win-x86_64.cmake`), in WSL. Linux builds are made from WSL, as constitution IX says (decision of 2026-11-25). Depends on T022 (local commit; the pin T023 follows after G4). (FR-020)
- [x] T028 Android: `cmake/toolchains/android-ndk-r15c.cmake` (gnustl, C++11). Depends on T022 (local commit; the pin T023 follows after G4). (FR-020)
- [x] T029 WebAssembly: `cmake/toolchains/emscripten-wasm.cmake` and `cmake/toolchains/emscripten-js-fastcomp.cmake`, the dumper run under node. Depends on T022 (local commit; the pin T023 follows after G4). (FR-020)
- [x] T030 Target iOS: `cmake/toolchains/ios-xcode5.cmake`, in the Apple virtual machine. Gate G3 (T004) (constitution IX closed by version 1.0.2); if no machine, `not_tested` with the reason. Depends on T022 (local commit; the pin T023 follows after G4). (FR-020) `not_tested`: no iOS machine.
- [-] T031 Mavericks floor: build the dumper natively in the Mavericks virtual machine with Xcode 5.1 (clang 3.4, libc++), produce the port dumps there, compare on the host. Gates G3 (T004) and G5 (T003). Depends on T003, T004, T022 (local commit). (FR-020, FR-022) **Refused by the owner on 2026-11-27 (Mavericks is out of scope).**
- [x] T032 The latest macOS version run by the owner's virtual machine (gate G3; version fixed in ADR 0027 at gate G5, open until then, REF-1), built natively with the Xcode version of ADR 0027; `not_tested` with the reason if absent. Depends on T022 (local commit; the pin T023 follows after G4). (FR-020) `not_tested`: no macOS virtual machine runs on this host (Hyper-V enabled).

### Blocking path core (the port is available)

- [x] T033 [P] Write `core/tests/path/test_geometry.cpp` (Catch2, tag `[path]`): millimetre to micrometre conversion (round half away from zero, negative values); external and internal tangent points and lengths for three hand-computed pairs of effective circles (equal radii, unequal radii, and a pair too close for an internal tangent); arc angle from arrival to departure for each rotation. Expected values are written by hand. Fails until T036. (FR-002, FR-003)
- [x] T034 [P] Write `core/tests/path/test_canvas.cpp` (Catch2, tag `[path]`): canvas size per level (500 mm at 0.2 mm gives 2500 px `standard`, 5000 px `high_quality`, 1250 px `low_memory`; 600 mm gives 3000 px); box resampling of a 2 by 2 raster to 1 by 1; luma and darkness on a light and on a dark support (research D2, from `frame.background`), one case per support colour, the inversion applied once (decided 2026-11-25), and one case with a brightness adjustment and a manual inversion applied before the darkness (`image_ops`); contrast -100, 0 and +100 (multipliers 0, 1 and 2, research D2) with the clamp; scanline mask of a square with a square hole, computed from the Clipper2 region: the exact pixel count. Fails until T037. (FR-010, FR-013)
- [x] T035 [P] Write `core/tests/path/test_request.cpp` (Catch2, tag `[path]`): each refusal of `data-model.md` (quote its Rule column verbatim in the comments) returns `LOOMORA_ERR_INVALID_ITEM` with the field name; defaults (`line_count` 3000, `max_length_m` 300, `error_threshold_pct` 1, `contrast` 0, `resolution` standard, `engine` auto, `strategy` sequential); `mode` vector, `algorithm` least_squares or metaheuristic, `engine` gpu and `strategy` interleaved are refused; `resolution` other than `standard`, `high_quality`, `low_memory` is refused (field `resolution`); `contrast` outside -100 to 100 is refused (field `contrast`); `spools` with zero or two ids is refused (field `spools`); the member names are those of the table. Fails until T038. (FR-010, FR-011, FR-018)
- [x] T036 Implement `core/src/path/geometry.hpp/.cpp`: integer micrometre point (`int64`), conversion from millimetres (D3), external and internal tangents of two effective circles (radius `R_nail + e/2`, D5), tangent length in double rounded to micrometres for the budget, arc length around a nail, point-to-segment distance with the 1 µm margin (D3, D6). Uses only `<cmath>`. Passes T033. (FR-002, FR-003)
- [x] T037 Implement `core/src/path/canvas.hpp/.cpp`: canvas size per resolution level (D2, D9); RGBA8 to luma with integer weights; box resampling to the canvas; darkness with the support rule and contrast; Q16 fixed point; the mask by scanline fill over the region polygons (outline minus exclusions), computed once per job with the Clipper2 difference of the port (API names from T021). Passes T034. (FR-010, FR-013)
- [x] T038 Implement `core/src/path/request.hpp/.cpp`: parse with `core/src/format/json/json_in.hpp` (`parse_document`, `as_u32`, `as_number`, `as_string`, `as_bool`), no direct RapidJSON call; the member names, defaults and refusals of `data-model.md`; messages `"<field>: <message>"`; the darkness rule comes from `frame.background`. Passes T035. (FR-010, FR-011)
- [x] T039 [P] Write `core/tests/path/test_admissibility.cpp` (Catch2, tag `[path]`): on random small layouts (seed fixed in the test, `std::mt19937`), the admissible bits of `(i, r_i, j, r_j)` equal a brute-force reference in double with the same 1 µm margin; the widened tangent is tested with an offset of `e/2 + 1 µm` through the Clipper2 offset; symmetry `(i, r_i, j, r_j)` equals `(j, r_j, i, r_i)`; a nail blocks a segment that passes within its radius plus `e/2`; an exclusion blocks a segment that crosses it; a segment shorter than the minimum step is refused; no internal tangent when the centres are too close. Fails until T040. (FR-002, SC-002)
- [x] T040 Implement `core/src/path/admissibility.hpp/.cpp`: a builder with `build_step(max_pairs)` (chunked, for the prepare phase); nanoflann k-d tree over the nail centres with a small adaptor class, radius query around the segment midpoint with a conservative radius; exact test of each prefiltered nail (T036); the widened tangent as a Clipper2 rectangle (open path, butt ends, offset `e/2 + 1 µm`) tested against the region with the Clipper2 difference (empty means inside); computed once per unordered pair for its four rotation pairs; stored in `std::vector<bool>` with an index function. Passes T039. (FR-002, FR-022)
- [x] T041 Spike S-P1 in `core/tests/path/spike_admissibility.cpp` (not registered with ctest): time the admissibility build for 250 nails on a circular frame with two exclusions, then for 1,000 nails, then for 10,000 nails (time, and memory including the candidate heaps). Write the numbers in `research.md` D6 under "Spike S-P1 result". If the 250-nail build takes more than 4 s, stop and report to the owner; do not replace Clipper2 by own geometry without the owner's answer. Depends on T040. (indirectly SC-001; measured by T078)
- [x] T042 [P] Write `core/tests/path/test_greedy_vectors.cpp` (Catch2, tag `[path]`): load `core/tests/vectors-006.json`, run the greedy through its internal function (not the C API), compare steps (nail, rotation, type), stop reason, lines, length and final error exactly; check at every accepted line that the error decreases. Fails until T044. (FR-005, FR-014, SC-005)
- [x] T043 [P] Write `core/tests/path/test_lazy_equals_full.cpp` (Catch2, tag `[path]`): 200 random small instances (seed fixed); the full-scan reference is an oracle in this file, not in the module; the lazy selection gives identical steps and stop reasons. Fails until T044. (FR-014)
- [x] T044 Implement `core/src/path/greedy.hpp/.cpp`: internal function `run_greedy(input, max_lines, callback)`; states `(nail, rotation)` with max-heaps of candidates keyed by an upper bound of the gain (D7); gain `ΔE = Σ m (2 c r − c²)` in Q16 int64 over the coverage band (D4); residual update; accept only `ΔE > 0`; string budget at selection (D5); ties by larger gain, then smaller nail index, then CW before CCW; stop conditions in the order of `data-model.md`; no positive candidate at the start ends with `no_improvement`. Passes T042 and T043. (FR-001, FR-003, FR-005, FR-014)
- [x] T045 [P] Reference fixture: `core/tests/path/fixtures/reference_project.hpp` (circular 500 mm frame, two exclusions, a 250-nail layout, a gradient target as RGBA8, a 0.2 mm spool and a valid `compute.json` with the page parameters, written through `loomora_editor_set_compute` (ADR 0029), built with the existing editor API) and the executable `loomora_path_fixture` that writes `tests/ui/fixtures/path-reference.loomora` and a small variant; both accepted by `python tools/check_loomora.py`. Used by T055, T078, T050. (SC-001, SC-003)
- [x] T046 [P] Write `tools/test_check_path_sequence.py` first, then `tools/check_path_sequence.py` (Python 3.8+, standard library): reads a saved `.loomora` (zip, `results/<rid>/sequence.bin` decoded with the record layout of spec 002 `contracts/project-format.md` §5.1, which lives in the archived spec under `docs/implementation/`: the docs submodule is needed, otherwise exit status 2 with a message), rebuilds the geometry with its own code, reports every step that breaks FR-002; exit 0 when none. Tested on T045's fixtures and on one broken sequence. (FR-002, SC-002)

---

## Phase 3: User Story 1 - Compute a path and save it as a result (Priority: P1) MVP

**Goal**: a person starts a computation on a prepared project, sees its progress, and saves the result, which the workshop can step through.

**Independent test**: the reference project of T045, a run to completion, a save, a reopen: the result is listed, its steps pass `tools/check_path_sequence.py`, and the workshop steps through them in the computed order (quickstart §4).

### Tests for US1 (write first, must fail)

- [x] T047 [P] [US1] Write `core/tests/path/test_job_chunks.cpp` (Catch2, tag `[path]`): `advance(1)` repeated N times gives the same steps and progress as `advance(N)`; the admissibility built in several chunks equals one build. Fails until T051. (FR-014)
- [x] T048 [P] [US1] Write `core/tests/path/test_preview.cpp` (Catch2, tag `[path]`): the preview of a three-step sequence has the expected pixels and colour; its longest side is at most `max_side`; a NULL buffer returns the size needed; a buffer too small returns `LOOMORA_ERR_CAPACITY`; the thumbnail PNG is at most 64 KiB, its 128 px and 64 px fallbacks apply, inflating its IDAT with zlib gives the drawing, and two calls give the same bytes. Fails until T052. (FR-008)
- [x] T049 [US1] Write `core/tests/path/test_c_api_path.cpp` (Catch2, tag `[path]`) for the US1 subset of `contracts/c-api-path.md` (create, advance, progress, step_count, read_steps, preview, thumbnail_png, settings, result_json, free): the settings object has every key of research D14 with `seed` null (a NULL buffer returns the length; a short buffer `LOOMORA_ERR_CAPACITY`); NULL pointers give `LOOMORA_ERR_INVALID`; the size queries; the progress struct is 48 bytes; `loomora_path_api_version()` is 1; the result object has `levels` false, `length_mm` rounded up by the backend, and an empty name or one longer than 256 bytes is refused with `LOOMORA_ERR_INVALID_ITEM` (field `name`). Fails until T053. (FR-008, FR-009)
- [x] T050 [US1] Write `core/tests/path/test_result_round_trip.cpp` (Catch2, tag `[path]`): the reference project of T045; a job on a small case; `loomora_editor_add_result` with the result object and the steps; `loomora_editor_save_path`; `loomora_project_open_path`; `loomora_result_read_steps` gives the same steps; `tools/check_path_sequence.py` and `tools/check_loomora.py` accept the file. Fails until T053. (FR-008, FR-009, SC-002)

### Implementation for US1

- [x] T051 [US1] Implement `core/src/path/job.hpp/.cpp`: create from the request and the RGBA8 target (aspect check within 1 %, D11); apply to the target the image's adjustments from `compute.json` through `core/src/image_ops`, before the darkness rule (research D2, decided 2026-11-25); copy the frame outline and exclusions, the nails, the spool colour and diameter, and the layout minimum distance from `compute.json` through the `jobs` module (ADR 0029); prepare phase (T040, chunked); run phase (T044, callback after each line); progress values; steps: one `start` record, then one `segment` record per nail visit, with the rotation bit, `spool_index` 0, `level` 0; the result object built here (length rounding included). Passes T047. (FR-001, FR-003, FR-004)
- [x] T052 [P] [US1] Implement `core/src/path/preview.hpp/.cpp`: RGBA8 on white, colour from the spool, alpha from the transparency, longest side at most `max_side`, integer line rasterisation. Also `core/src/path/png.hpp/.cpp`: the thumbnail PNG encoder with zlib (256 px, then 128 px, then 64 px while the PNG is larger than 64 KiB; the same bytes on every call), used by `loomora_path_job_thumbnail_png` (T053). Passes T048. (FR-008)
- [x] T053 [US1] Declare in `core/include/loomora_path.h` and implement in `core/src/c_api_path.cpp` the US1 subset of `contracts/c-api-path.md`: create, free, advance, progress, step_count, read_steps, preview, thumbnail_png, settings, result_json. Every entry point catches exceptions (`std::bad_alloc` to `LOOMORA_ERR_NO_MEMORY`, others to `LOOMORA_ERR_INTERNAL`). The storage glue: an adapter that feeds the steps to `ProjectEditor::add_result` through its `StepSource`, reusing `encode_sequence`; no new codec. Passes T049 and T050. (FR-008, FR-009)
- [x] T054 [US1] Extend `core/tests/format/header_c89.c` and `core/tests/format/header_cpp98.cpp` to include `loomora_path.h`; add the path functions to `core/loomora.exp`, `core/loomora.map` and the Windows export list (the same files spec 004 T057 edits: coordinate with it). Depends on T053.
- [x] T055 [P] [US1] Write the first block of `tests/ui/scenarios/compute-path.json`: open `tests/ui/fixtures/path-reference.loomora`; "Start computation" enabled; start; wait for "Finished"; "Save computation"; the Results list shows one result with the name typed on the page. Blocks for pages not yet bound are `pending` and reported as SKIP naming this task. Depends on spec 004 T007 (runner skeleton) and T045. (FR-008) Partly: block 1 only (`20d168a`); the fixture is gitignored and was copied into the worktree. Blocks 2 to 4 and the Workshop row id are open.
- [x] T056 [US1] Extend `ui/modern/windows-winui3/Native.cs` (spec 004 T019 file) with `LibraryImport` declarations of the US1 subset of `loomora_path.h`, of `loomora_path_api_version`, `loomora_path_job_thumbnail_png`, `loomora_path_job_settings` and `loomora_path_job_result_json` (declarations and UTF-8 conversion only). Depends on T053 and spec 004 T019. Done on `feat/spec-006-winui-compute` (not yet on this branch).
- [x] T057 [US1] Create `ui/modern/windows-winui3/Session/PathComputationSession.cs`: job lifecycle (create, dispose); a worker loop with `Task.Run` calling `loomora_path_job_advance(job, 50, cb, user)` until the phase is `finished` or the call is cancelled; the callback marshalled to the UI thread; progress as observable properties; Save: read the steps, the settings and the thumbnail PNG (`loomora_path_job_thumbnail_png`; the size rule is in the backend, so no size logic here, CONST-2); the result object from `loomora_path_job_result_json` with the page Name and `created_at` from `Services/Clock.cs` (spec 004 T020) — no rounding and no JSON in C#; then `loomora_editor_add_result` on the editor handle of `ProjectSession` (spec 004 T023). Depends on T053, T056, spec 004 T020, T023, spec 004 T058. (FR-008) Done on `feat/spec-006-winui-compute` (not yet on this branch).
- [x] T058 [US1] Bind the first part of `ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml(.cs)`, replacing the disabled state of spec 004 T087: Name, Image, Support, Nail layout and Spool pickers fed by the project (the spool list `compute.spool-list`: exactly one spool, otherwise Start is disabled with the reason "Select one spool", FR-010); the **Start nail** picker, defaulting to the first nail of the layout (FR-004); the Nail layout picker shows the chosen layout's nail count (FR-012); "Start computation" and "Save computation" (Save needs a non-empty Name); the progress texts and automation ids of `contracts/ui-compute-path.md` (the prototype `compute.*` ids; the new progress ids are `compute.progress-*`); the parameters read from and saved to `compute.json` (ADR 0029) through the `jobs` module, with the member names of `data-model.md`. Depends on T057. (FR-001, FR-004, FR-006, FR-012) Done on `feat/spec-006-winui-compute` (not yet on this branch); compile only.
- [x] T059 [US1] In `ComputePage.xaml(.cs)`, refresh the `compute.path-preview` bitmap (new control) every 500 ms during a run and once at the end, from `loomora_path_job_preview` at 256 px. Depends on T052 and T058. (FR-006)

**Checkpoint US1**: T047 to T050 pass; the first block of `compute-path.json` passes on Windows 11 x64; a saved result opens in the workshop and passes `tools/check_path_sequence.py` (quickstart §4).

---

## Phase 4: User Story 2 - Know before starting what is missing (Priority: P1)

**Goal**: "Start computation" is enabled only when the inputs allow a computation; otherwise the reason names the missing or wrong item.

**Independent test**: each refusal of `data-model.md` disables "Start computation" with the matching reason; fixing the input enables it again (quickstart §5, second block).

- [x] T060 [P] [US2] Write `core/tests/path/test_validate.cpp` (Catch2, tag `[path]`): each refusal returns `LOOMORA_ERR_INVALID_ITEM` with the field name: a 3D frame (field `frame`, "3D, planned"), a layout of 1 nail (field `layout`); a layout whose estimate (canvas, admissibility, candidate heaps) does not fit the memory returns `LOOMORA_ERR_NO_MEMORY` instead, an image without target (field `image`), an aspect mismatch above 1 % (field `image`), a start nail not in the layout (field `start_nail`), a light copy (no target); no spool and two spools (field `spools`, reason "Select one spool"); a valid request returns 0 (a spool shorter than `max_length_m` is accepted: the run caps at the spool's length, see T066); the project handle is unchanged. Fails until T061. (FR-010)
- [x] T061 [US2] Declare in `core/include/loomora_path.h` and implement in `core/src/c_api_path.cpp` and `core/src/path/request.cpp`: `loomora_path_validate` and `loomora_path_canvas_bytes` exactly as `contracts/c-api-path.md`. Passes T060. (FR-010, FR-011)
- [x] T062 [US2] Extend `tests/ui/scenarios/compute-path.json` (second block): for each refusal of T060, "Start computation" is disabled and its reason equals the message of `loomora_path_validate`; after the input is fixed, the button is enabled; the nail count shown for the chosen layout matches the project; an out-of-range value shows the allowed range and keeps the previous valid value (FR-011). Depends on T055. (FR-010, FR-011, FR-012)
- [x] T063 [US2] In `ComputePage.xaml(.cs)` and `Native.cs`: declare `loomora_path_validate` and `loomora_path_canvas_bytes`; call `loomora_path_validate` on every change of the page (200 ms debounce); enable "Start computation" and clear the reason, or show the first refusal under the button; when a parameter is out of range, show its allowed range and keep the previous valid value (FR-011). Depends on T061 and T058. (FR-010, FR-011) Done on `feat/spec-006-winui-compute` (`f377f8c`, compile only).
- [x] T064 [US2] In `ComputePage.xaml(.cs)`, disable with their reason the choices this feature does not deliver (FR-018, `contracts/ui-compute-path.md`): picture type "Vector", algorithm "Least squares" and "Metaheuristic", engine "GPU", weaving strategy "Interleaved" and the "Compare sequential and interleaved" option. Each keeps its reason in `AutomationProperties.HelpText`. Depends on T058. (FR-018) Done on `feat/spec-006-winui-compute` (`5761aef` checks).
- [x] T065 [US2] In `ComputePage.xaml(.cs)`, make Name, Image, Support, Nail layout, Start nail, Spool and the parameters honour the read-only state of spec 004 T041 (light copy) and the running state (FR-016). Depends on T058 and spec 004 T041. (FR-016) Done on `feat/spec-006-winui-compute` (`f377f8c`).

**Checkpoint US2**: T060 passes; the second block of `compute-path.json` passes.

---

## Phase 5: User Story 3 - Stop a computation and keep what it drew (Priority: P2)

**Goal**: Stop ends the computation within one line, keeps the lines drawn, and nothing is saved until "Save computation". Closing, replacing or removing an input during a run asks first.

**Independent test**: start on the reference project, press Stop after about 500 lines; Stop takes effect within a second; the saved result holds exactly the lines shown (quickstart §5, third block).

- [x] T066 [P] [US3] Write `core/tests/path/test_job_stop.cpp` (Catch2, tag `[path]`): the callback returns 1 at line k; `LOOMORA_ERR_CANCELLED` is returned, exactly k lines are kept, the phase is `stopped`, `stop_reason` is `user`, the steps are readable; a further `advance` returns 0 and changes nothing; a cancel during the prepare phase gives zero lines and `step_count` 0; a spool shorter than `max_length_m` stops the run with `length_limit` at the spool's length (FR-005, Assumptions). Fails until T067. (FR-007, FR-017, SC-006) Done on `feat/spec-006-backend-p5` (`7c26cde`). Open: a Stop during the preparation is seen only after the first line (question to the owner).
- [x] T067 [US3] Complete the stop path in `core/src/path/job.cpp`: check the callback result after each line, the cancel transition, the zero-line rule (FR-017). Passes T066. No code change needed: the stop path already exists in `job.cpp`; the test of T066 passes.
- [x] T068 [US3] Extend `tests/ui/scenarios/compute-path.json` (third block): Stop ends the run within one second and keeps the lines (SC-006); Save computation saves exactly those lines; Save is disabled with zero lines (FR-017); Start is disabled while a run is in progress, in any window of the application (FR-019); starting a new computation while one is unsaved shows "Discard the unsaved computation?"; closing the window during a run shows the confirmation and saves nothing (FR-015); a first step with no admissible candidate shows "No string can be drawn with these nails and parameters" and saves nothing (edge case); removing the frame, layout, image or spool on another page during a run shows the dependents prompt and, on confirmation, stops the run (FR-015). Depends on T055. Done on `feat/spec-006-winui-compute` (`6a699ee`); not run (owner order needed).
- [x] T069 [US3] Implement Stop and the confirmations in `PathComputationSession.cs` (the callback reads a stop flag; the session holds at most one job, which gives FR-019) and `ComputePage.xaml(.cs)`; the discard and close prompts reuse the unsaved-changes dialog of spec 004 T032; the removal prompt reuses the dependents confirmation of spec 004 T059 and stops the job before the removal. Depends on T057, spec 004 T032 and T059. (FR-007, FR-015, FR-019) Partly (`0ab8527`): Stop works; the close and removal prompts of FR-015 are not done (separate task).

**Checkpoint US3**: T066 passes; the third block of `compute-path.json` passes.

---

## Phase 6: User Story 4 - Same inputs, same result, parameters kept (Priority: P2)

**Goal**: the same request gives the same steps on the same platform and toolchain; the parameters used are kept with the result (full profile); a canvas that does not fit the memory uses a lower level, and the level used is reported.

**Independent test**: compute twice with the same inputs and compare the steps; save in a full project and read the settings back (quickstart §4 and §5, fourth block).

- [x] T070 [P] [US4] Write `core/tests/path/test_determinism.cpp` (Catch2, tag `[path]`): the same request twice gives identical steps and progress; the same with different advance chunk sizes; with the image adjustments applied, the steps equal a run on the target pre-adjusted with `image_ops` and differ from the raw target (FR-001); with `available_bytes` below the canvas size of the requested level, the job uses a lower level, reports it in `level`, and its steps equal a run requested at that level. Fails until T072. (FR-013, FR-014, SC-004) Done on `feat/spec-006-backend-p5` (`7012f74`).
- [x] T071 [P] [US4] Write `core/tests/path/test_settings.cpp` (Catch2, tag `[path]`): the settings object of T053 reports the level used and the stop reason name exactly as the progress does, for a run that uses a lower level (memory case). Fails until T072. (FR-011, FR-013) Done on `feat/spec-006-backend-p5` (`7012f74`).
- [x] T072 [US4] Implement in `core/src/path/job.cpp` the memory-driven choice of the level (canvas bytes of `data-model.md`, D9), so that the level used reaches the progress and the settings object of T053. Passes T070 and T071. (FR-013) Done: `choose_level` and `LOOMORA_ERR_NO_MEMORY` already exist; proved by the tests of T070 and T071.
- [x] T073 [US4] Extend `core/tests/path/test_result_round_trip.cpp`: a full-profile result keeps `results/<rid>/settings.json`; a light export drops it (existing writer rule of spec 002, through `loomora_project_export_path`) and the steps stay readable; changing the parameters after a save leaves the saved settings unchanged (US4, acceptance 3). Depends on T072. (FR-008, FR-016) Done on `feat/spec-006-backend-p5` (`a198589`).
- [x] T074 [P] [US4] Create `ui/modern/windows-winui3/Services/Memory.cs`: available physical memory (`GlobalMemoryStatusEx` through a `LibraryImport` declaration in `Native.cs`; no logic beyond the call). Used by T075. (FR-013) Done on `feat/spec-006-winui-compute` (`0ab8527`): `Services/Memory.cs`, `GC.GetGCMemoryInfo` as fallback.
- [x] T075 [US4] In `PathComputationSession.cs`, pass `available_bytes` from `Services/Memory.cs` at create; store the settings with the result in the full profile only; show "Lower resolution used: memory is limited" when the run starts, if the level used is lower than requested; when `loomora_path_job_create` returns `LOOMORA_ERR_NO_MEMORY`, show "Not enough memory for this computation" and start nothing (FR-013). Depends on T057, T074, T072. (FR-013) Partly (`0ab8527`): available bytes at create; the full-profile-only rule on the editor side not checked.
- [x] T076 [US4] Extend the fourth block of `tests/ui/scenarios/compute-path.json`: parameters cannot be edited while running (FR-016); a saved result keeps its parameters when they are changed afterwards; the lower-resolution notice appears when the memory is limited, simulated through the runner if spec 004 supports it, otherwise `pending` and reported as SKIP naming this task. Depends on T055. Done on `feat/spec-006-winui-compute` (`6a699ee`); not run; the lower-resolution notice is not expressible (listed in the scenario).

**Checkpoint US4**: T070 to T073 pass; the fourth block of `compute-path.json` passes or is reported as SKIP with its reason.

---

## Phase 7: Polish, targets and records

- [x] T077 [P] Create the fuzz target `core/fuzz/fuzz_path_request.cpp` (request parsing and validation over random bytes and mutations of valid requests), added to `core/fuzz/CMakeLists.txt` as `loomora_fuzz_path_request`, not in the default build, same pattern as `loomora_fuzz_project`. Run for the time budget of the existing fuzz record (ADR 0014); store a run record only if it shows a finding or something new. (FR-011) Done on `feat/spec-006-backend-p5` (`5e1bd57`, `7b674ba` fix); libFuzzer variant not built on this host.
- [x] T078 [P] Create `core/tests/path/bench_path.cpp` (not registered with ctest): 3,000 lines over 250 nails, standard resolution, the reference project of T045; prints the prepare and run times and the machine (CPU, memory). Store the one record for the reference bench in `docs/implementation/validation/results/006-path-computation/bench-sc001.md`. The 10-second threshold applies here only (SC-001, research D20). Depends on T045 and T044. Done on `feat/spec-006-backend-p5` (`f812646`): bench built. SC-001 not met (see Status).
- [ ] T079 Run `bench_path` on each floor target where the port passed (T026 to T032) and on the backend targets of T082; store one record per target; no threshold on these targets (research D20, Clarifications 2026-11-22). Also run the vectors of `core/tests/vectors-006.json` on each target and compare the steps with the reference target: identical within a platform (FR-014); differences between targets are listed and reported to the owner (research D19, SC-004). Depends on T078, T082 and T026 to T032 (T082 comes after this task in the file: the run follows the dependency order, not the numbering).
- [x] T080 If T078 misses SC-001 (10 s): apply the optimisations of the complexity table of `plan.md` (tighter coverage loop, fewer candidates per state), re-run T078, then check that T042 and T043 still pass with unchanged expected values. Depends on T078. (SC-001) Partly (`a187063` on `feat/spec-006-backend-p5`): the band visit gives about 68 times the speed (250 lines: 10.2 s); SC-001 (3,000 lines in 10 s) not met.
- [x] T081 Windows 2000 floor: run `python tools/check_imports.py` on the backend test executable built with `cmake/toolchains/mingw-w64-win2000-i686.cmake` (`~/loomora-build/win2000-i686`). Any imported function outside the allowlist is reported to the owner; no fallback is added without a decision; `docs/implementation/validation/fallbacks.json` stays unchanged unless the owner decides. Depends on T053 and T026. (FR-020) Done: the posix test and self-test executables pass the import check against the guest DLLs (`feat/spec-006-win2000-finish`, `b4aa74a`).
- [x] T082 [P] Full backend compile (`loomora` with the path module and the port) on every FR-020 target except Windows 2000 (T081): Linux (T027), Windows x64 MinGW (T027), Android (T028), WebAssembly (T029), iOS (T030), Mavericks (T031), the latest macOS (T032); one record per target, appended to the same `clipper2-<target>.md` file as the port acceptance of T026 to T032 (constitution, principle V: one file per target). Depends on T053 and the port acceptance of each target. (FR-020, constitution IX)
- [x] T083 [P] Run `python tools/check_std.py` and check that `loomora_clipper2` and `loomora` keep their C++11 target properties and that nanoflann and the port include directory are SYSTEM includes. Depends on T025.
- [x] T084 [P] Update `docs/requirements-specification.md` (main repository, on the feature branch): §2.3 lists the path computation as not available on the other UIs (Legacy, Android, web, Linux, Apple, Windows MAUI), which are implemented in a later phase (decision of 2026-11-25), connected on the Windows Modern UI with the greedy engine; the other algorithms, the vector picture type, the GPU engine and multi-spool weaving stay unavailable; §5.2 states the delivered algorithm. (FR-020; Clarifications; CLAUDE.md, User interfaces) Done on `feat/spec-006-backend-p5` (`7224d10`): section 2.3 table; phase numbers to confirm (question to the owner).
- [x] T085 [P] Write `core/tests/path/test_result_workshop_export.cpp` (Catch2, tag `[path]`): save a computed result, write it first, before T053 (it fails until T053 passes; constitution IV), and run it at the phase 7 gate: save a computed result, run the workshop steps (`loomora_workshop_describe`) and every export of spec 004 on it (`loomora_export_machine`, `loomora_export_instructions`, `loomora_export_pdf_template`), check them against the steps. Depends on spec 004 (merged; its functions exist in `core/include/`). (SC-003) Done on `feat/spec-006-backend-p5` (`d65e5a0`) except `pdf_template` (takes nails, not a result).
- [x] T086 Verify the branch: `python tools/verify.py quick` (one line per check, logs under the build directory), `python tools/check_ui_logic.py` (green), `python tools/validate_records.py`, and `python tools/check_path_sequence.py` on the reference project after a run (the docs submodule is needed, see T046). No `full` run: no graphical component of the Linux UIs changes.
- [x] T087 Run `tests/ui/scenarios/compute-path.json` with the Windows 11 x64 executable from `python tools/build.py windows modern`, through the runner of spec 004; one line per check in the verdict notes on the docs branch; no image is taken or committed.
- [-] T088 Mavericks virtual machine: the path unit tests (`ctest -R loomora_path`, built natively with clang 3.4 and libc++) run and pass with the reference vectors of FR-014 (FR-021). No performance measurement here. Gates G3 (T004) and G5 (T003). Depends on T031 and T053. (FR-021) **Refused by the owner on 2026-11-27 (Mavericks is out of scope).**
- [ ] T089 Manual check SC-007 (quickstart §6): note the time and any question asked in the verdict notes. Not blocking the closure of spec 006; to be run by the owner on the Windows build; the verdict notes record the time and the questions.
- [x] T090 Check ADR 0031 and ADR 0027 against the implementation (fork commit, licences, C++11 target, toolchain records of T026 to T032 and T082, nanoflann as a SYSTEM include) and amend them on the docs branch if they do not match (the pattern of spec 004 T107).
- [ ] T091 Report to the owner: branches and commits (`loomora`, the fork, the docs repository); what was verified and what was not (port acceptance per target, SC-001 numbers on the reference bench, other targets' numbers without threshold, `--ui-test` results, Mavericks unit tests, manual check); screenshot candidates (none); the owner decisions taken (T001) and the gates (T002 to T005); the cross-spec proposals (T012, T013). Wait for explicit approval. Do not merge, do not move the submodule pointer, do not push without G4. Given in the chat on 2026-11-27; the owner's approval closes it.
- [ ] T092 Archive (after the owner's approval only): add `specs/006-path-computation/` to `docs/implementation/specs/006-path-computation/` in a commit on the docs branch, then remove it from `specs/` and fix the references in a commit of the main repository (as specs 002 and 003 were archived); update `.specify/feature.json`.

---

## Dependencies & Execution Order

### Phase dependencies

- **Phase 1 (T001 to T014)**: T001 first; T002 gates T007 and T023; T003 gates T031; T004 gates T030, T031, T032, T088; T005 gates every push to the fork; T006 gates T033. T012 is closed; T013 is a proposal and does not block.
- **Phase 2 (T015 to T046)**: the port first. Order: T015 before T016; T017 before T018 and T019; T018 and T019 before T020; T020 and T021 before T022; T022 before T023; T023 before T024 and T025 (the pin waits for gate G4, T005); the targets T026 to T032 may build from the local fork commit before the pin. The blocking path core (T033 to T046) needs T025 (the port is in the build) and T010/T009. T031 is gated by G3 and G5.
- **Phase 3 (US1, T047 to T059)**: needs phase 2. Backend tasks before the UI tasks. Spec 004 is merged and archived (`docs/implementation/specs/004-winui3-functional-ui/`): its tasks T007, T019, T020, T023, T027, T032, T041, T058, T059 and T087 are done, so the UI tasks can run.
- **Phase 4 (US2, T060 to T065)**: needs US1.
- **Phase 5 (US3, T066 to T069)**: needs US1; T067 extends T051; T069 needs spec 004 T059.
- **Phase 6 (US4, T070 to T076)**: needs US1; T072 extends T051 and the settings object of T053.
- **Phase 7 (T077 to T092)**: after the user stories. T088 needs the Mavericks VM (G3). T085 needs spec 004's backend. T091 and T092 wait for the owner.

### Story dependencies

- The Clipper2 port (phase 2) blocks everything that uses polygons; it can be accepted on the host and on the available targets before US1 is complete.
- US1 is the MVP and the base of the others. US2 needs the page of US1 but no change to the job. US3 and US4 need the job of US1 and are independent of each other.

### Parallel opportunities

- Phase 1: T007 to T011 (independent files); T013 (owner).
- Phase 2: T015 with T018 and T019 once T017 is done; the per-target tasks T026 to T029 and T032 in parallel once T022c is done (not marked [P]: their dependency is in the same phase); the test files T033, T034, T035, T039, T042, T043 in parallel; T045 and T046 in parallel.
- Phase 3: T047, T048 (tests); T052 (preview) in parallel with T051; T055 and T056 in parallel with the backend.
- Phase 4: T060 and T062 in parallel once the page exists; T064 and T065 after T058.
- Phase 6: T070, T071, T074 in parallel.
- Phase 7: T077, T078, T082, T083, T084, T085 in parallel where they run on different machines.

## Parallel example: User Story 1

```text
# tests written together, each in its own file:
T047 core/tests/path/test_job_chunks.cpp
T048 core/tests/path/test_preview.cpp
T050 core/tests/path/test_result_round_trip.cpp  (after T045 and T046)

# after the module, UI pieces in different files:
T055 tests/ui/scenarios/compute-path.json
T056 ui/modern/windows-winui3/Native.cs
```

## Implementation Strategy

### MVP first (User Story 1 only)

1. Phase 1 (gates, ADRs, submodule nanoflann, skeletons, vectors).
2. Phase 2: the Clipper2 port first, accepted on the host, then on the targets that are available; then the geometry, canvas, request, admissibility and greedy core. Stop at the checkpoint and run spike S-P1 (T041) before going on.
3. Phase 3 (US1). Validate the checkpoint: a computed result is saved, passes the sequence checker and steps through in the workshop.

### Incremental delivery

1. US1 (MVP).
2. US2: the page tells the person what is missing.
3. US3: Stop and the confirmations.
4. US4: reproducibility, settings, memory.
5. Phase 7: fuzz, benchmark, targets, Mavericks unit tests, verification, owner report.

Each increment is a commit group on `feat/path-computation` (and on `cpp11` in the fork for the port), merged only after the owner's approval.

---

## Summary

- **Total tasks**: 92 numbered (T001 to T092); T022 is split into T022a to T022c, so 95 executable lines.
- **Per phase**: Phase 1, 14 tasks (T001 to T014); Phase 2, 32 numbered tasks (T015 to T046; 34 executable lines with T022a to T022c: 20 for the port and its acceptance, 14 for the blocking core); US1, 13 tasks (T047 to T059); US2, 6 tasks (T060 to T065); US3, 4 tasks (T066 to T069); US4, 7 tasks (T070 to T076); Phase 7, 16 tasks (T077 to T092).
- **Parallel tasks** (marked [P], by the rule of the Format section): 28.
- **Independent test criteria**: US1, the saved result opens, passes the sequence checker and steps through in the workshop; US2, each refusal disables Start with its reason; US3, Stop keeps exactly the lines shown and removal of an input asks first; US4, the same request gives the same steps on the same platform, and the settings are kept.
- **Suggested MVP scope**: User Story 1 (T001 to T059), after the owner's decisions, ADR 0031 and ADR 0027, the Clipper2 port accepted on the host, and the spec 004 base.
- **Cross-spec**: T012 is closed (ADR 0026 and 0028); T013 (spec 005: Key Entities and the ADR 0025/0026 numbers, owner) is open. Spec 006 does not edit those documents.
- **Tests**: included because constitution principle IV applies to every feature; every test task is written before the code it covers, and the port acceptance before the port.
- **Format validation**: every task starts with `- [ ]`, has a task ID, the `[P]` marker only where parallel, the `[USn]` label only in phases 3 to 6, and a file path or a named artifact.

---

## Status on 2026-11-27

- Integration branch `feat/spec-006-integration`: the WinUI branch (errors list on show, network mode on change, project page events, one-spool check) and the matrix regeneration (cherry-picked from master, `dbffb54`). Not merged into `master`.
- Quick verification (`python tools/verify.py quick`) on the integration branch: 6 of 6 pass.
- Full UI battery on the final build (21 scenarios, one run each): 19 pass. `file-activation` failed at step 45 (errors list not refreshed on show, fixed; 64 of 64 on the fixed build). `open-invalid` failed at step 148 (known, present on `master`); it passed 798 of 798 in a later run of the five scenarios around the fix, so the cause needs a second look.
- `fallbacks` passes 17 of 17 with the test-double build. `lossy-double` passes (13 checks in the earlier run).
- Benchmark: SC-001 measured without the length cap, 1,435 lines in about 49 seconds (two runs), within the 2-minute rule. The benchmark source now has no cap (commit `0d9091d` on `feat/spec-006-backend-p5`).
- Windows 2000 (i686): `loomora_tests [path]` 85 of 85 pass in the VM (exit 0).
- Linux x86_64: `loomora_tests [path]` 85 of 85 pass; `ctest -R loomora_path` passes.
- Not verified: the Mavericks run (T088, `not_tested` by the owner's decision), the manual check SC-007 (T089, owner), ARM64 (`not_tested`), archive (T092, after owner approval).

## Follow-ups (not in this spec)

Found while validating spec 006. None of them is a task of this spec; each is handled as its own change.

- `dependents` (UI scenario): unstable on the same binary (374 of 374 on one run, 7 failures on another). Step 350 (spool list empty) already fails on master.
- `open-invalid` (UI scenario): step 148 expects "schema." and reads "num.not_finite ... (manifest.json)". Already fails on master.
- The `disabled-features` expectations, the hatching checks and the Network page write were aligned with spec 006 and are in the integration branch (see Status on 2026-11-27).
- Merged into `master` on 2026-11-27: the WebP fixture generator, the publish fix and the field matrix regeneration (fix branches deleted locally).
