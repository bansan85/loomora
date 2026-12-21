# Loomora

## Commit conventions

- Commit messages are written in **English**.
- Conventional Commits prefix (`feat:`, `fix:`, `perf:`, `chore:`, ...), title of at most 50 characters, imperative mood.

## Git workflow

- `master` contains **only merge commits** (`git merge --no-ff`), except the empty root commit (`chore: start the project`), the only commit on `master` that is not a merge. Nothing is ever committed directly on `master`. The same holds for the documentation repository `../loomora-docs`.
- Every change, whoever makes it (Claude or an agent), is committed on a dedicated branch and merged into `master` afterwards, so the content of each change can be reviewed as one merge. An agent works in a separate git worktree created outside the repository (for example `../loomora-<topic>`) on its own branch and does not merge: Claude merges it, and only after the project owner has explicitly validated the branch.
- A branch is never merged on its own initiative. When it is finished, report it (branch, commits, what was verified and what was not) and wait for the owner's explicit approval before merging or deleting the worktree and the branch. A sub-agent's report is not an approval. Exception: in the documentation repository `../loomora-docs`, Claude merges its docs branches and moves the docs submodule pointer without asking.
- **Cloning the submodules is mandatory in every worktree.** A new worktree has no submodule checked out: right after creating it, run `git -c protocol.file.allow=always submodule update --init docs/implementation` (and any other submodule the work touches or reads), before any build, tool or edit that needs them. A sub-agent's prompt says so inline.
- **Removing a worktree: empty its submodules first.** When the owner asks to delete a worktree, first check each submodule checked out in it: `git -C <submodule> status --porcelain` and `git -C <submodule> log --branches --not --remotes` must both print nothing. Then empty each submodule folder and keep the folder as an empty directory, delete `.git/worktrees/<name>/modules`, and only then remove the worktree (`git worktree remove`, without `--force`). Do not run `git submodule deinit`: in a linked worktree it deletes the submodule entries of the `.git/config` that the main checkout shares. Git refuses to remove a worktree whose submodule folders are missing (they show as deleted), so the empty folders must stay.
- The tag `dont-move-me` points to the old `master` tip (the full history before it was rewritten to this standard); it is kept for reference and never moved.

## Implementation documentation

- `docs/implementation` is part of the Loomora project. Claude modifies it without asking, like the rest of the repository, and follows the commit conventions and branch rules of this file for it.
- Documentation tied to the implementation (not user documentation) lives in a git **submodule**, not in the main repository: the architecture decision records (`adr/`) and the whole validation folder (`validation/`: platforms, verdicts, deliverables, spikes, sources, fallbacks, `evidence/`, `results/<spec>/` for the measurement and test-run records of a spec, and `bug-reports/`). The submodule repository is `../loomora-docs`, checked out at `docs/implementation/`. Building the product never needs it; `git -c protocol.file.allow=always submodule update --init docs/implementation` fetches it when working on the implementation (the relative URL is a local sibling repository, which git refuses as a submodule transport unless `protocol.file.allow=always` is given). `tools/build.py` writes the deliverable records into `docs/implementation/validation/deliverables/` when the submodule is checked out; without it the build still works, prints a warning and writes no record (`tools/validate_records.py` then exits with status 2 and a message). The Spec Kit files stay in `specs/` while a spec is being implemented. **When the implementation of a spec is finished, the whole spec folder moves to `docs/implementation/specs/<id>/`** (a commit on a docs branch that adds it, then a commit in the main repository that removes it from `specs/` and fixes the references); spec 002 (`.loomora` format) was the first one archived, spec 001 (cross-platform) the second. Tools that read a file of an archived spec (the JSON schemas used by `tools/check_loomora.py`) read it there and need the submodule.
- The owner authorises Claude to modify `docs/implementation`, merge its docs branches and move the submodule pointer without asking. Adding an image still needs the owner's approval (see "Verification and cost").
- The test drivers (scripts that produced evidence: `gui-driver.py`, `trial-driver.py`, `probe-series.py`, ...) are tooling, not evidence: they live in the main repository under `tools/trials/<platform-id>/` (marked `-text`, because their sha256 is recorded in the verdicts).
- The requirements document is `docs/requirements-specification.md` (English), in the main repository.
- Evidence is sorted: each piece goes in a subfolder dedicated to the ADR or the change it belongs to, then to the platform (`validation/evidence/<adr-or-change>/<platform-id>/`).
- Store evidence only when it proves something new (a new feature or behaviour). Do not store again the same documents that were already validated: the tests (`run_vectors.py`, selftests, Catch2) are the proof that the behaviour is unchanged. A re-run is mentioned in the verdict notes, with its result, not stored again.

## Fallbacks

- Never apply the most restrictive fallback to everyone. Apply a fallback only to the problematic case (a given platform, compiler, OS version or architecture), and use the modern version everywhere else.
- Choose the mechanism per case: a compile-time switch for a target-wide limit (toolchain flag, feature macro in `core/src/internal/config.hpp`), a run-time check (`GetProcAddress`, version query) when one binary must serve old and new systems.
- Every fallback is declared in `docs/implementation/validation/fallbacks.json` with the platforms that take it (FR-021).

## C++ standards

- The backend (`core/`, the library `libloomora` and its tests) is always compiled as **C++11** (`CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON`, `CXX_EXTENSIONS OFF`), whatever the UI around it uses, because every UI links it. Set the standard as a target property, never globally, so a UI standard never leaks into the backend.
- Legacy UIs are written in **C++11**.
- Modern UIs may use up to **C++17** (for example gtkmm 4 needs it). Pick the lowest standard the toolkit accepts when it does not need more.
- Linux UIs are written in C++ (Xlib for Legacy, gtkmm for Modern) and built with CMake. Meson and Makefiles are not used.
- C and C++ files are formatted with `clang-format` (`.clang-format` at the root), on the lines a change touches only. Older code predates the formatter, so a whole-file reformat is a separate change.

## Where binaries are built

- Linux binaries (Legacy and Modern) are built from WSL, under `$HOME`, like the other host builds (decision of 2026-11-25, constitution IX). The glibc baseline is therefore not guaranteed by the build location: check each Linux binary on an older target before release.
- Windows binaries (including the Windows 2000 floor) are cross-compiled with MinGW-w64 from WSL, because Visual Studio no longer supports Windows 2000.

## User interfaces

- Every UI, on every platform (Legacy, Modern, MAUI, web), has the **same features and the same interface**: the same screens, controls, texts and behaviour. The functional reference is `docs/requirements-specification.md` (§2.2.1, functional parity).
- The layout adapts to the device (responsive design: window or screen size, phone or tablet, input method). The features do not change with the device.
- A function a platform cannot provide is disabled explicitly and listed in §2.3 of the requirements, never left out silently. A function planned for a later phase is listed in §2.3 as postponed, with its phase.
- Each UI lives in `ui/<legacy|modern>/<platform>/`, the MAUI UI included (`ui/modern/windows-maui/`).

## Linux Modern UI (GTK)

- The Modern UI uses gtkmm (the system packages) on top of GTK. The minimum GTK version is **3.10**: the UI must always build and run with only the 3.10 API.
- Newer features, up to the most recent GTK (including GTK 4 and later), are allowed, but each one is enabled only by a compile-time macro that checks the GTK version of the headers being built against (`GTK_CHECK_VERSION`, `GTK_MAJOR_VERSION`, or a project macro built on them). Without the macro the 3.10 code path is used.
- Each such feature is declared as a fallback in `docs/implementation/validation/fallbacks.json`, as the Fallbacks rule requires.

## Builds in WSL

- Any build done in WSL goes in a subfolder of `$HOME` (for example `~/loomora-build/<target>`), never in `/tmp` and never inside the Windows tree.

## Development method: TDD

- The project is developed **test-driven (TDD)**. For every change, the tests come first: write the test(s) that describe the expected behaviour, then write the code that makes them pass, then refactor.
- Writing the tests does not mean running them. The tests are run (`verify.py`, `ctest`, `run_vectors.py`, selftests, ...) only when the project owner asks for it; do not run them on your own initiative, not even to see them fail. The report says which tests were written and that they have not been run.
- This rule overrides the default runs described in "Verification and cost" below for the tests.
- It applies to every change, whoever makes it: a sub-agent's prompt states it inline (tests first, no test run).

## Verification and cost

- `python tools/verify.py quick` (the default) is a global sanity check of a few seconds to about a minute, not the functional proof: the build (core and the host UI, incremental), `format-files`, `run-vectors-legacy`, `ui-project`, `ui-logic` and `field-matrix` (the fast generator checks), one line per check, logs under the build directory. For a change, `python tools/verify.py --changed` runs the checks that match the changed files, and `python tools/verify.py <check>` runs one check by name. An agent runs it instead of improvising its own checks; the probe line, the vectors, ctest and `validate_records` are the functional proof when `--changed` or a check name selects them. `python tools/verify.py all` (the complete battery) is run only when the owner asks for it.
- `python tools/verify.py full` only for a graphical change: a new graphical component, a new graphics platform or toolkit, new font / Unicode / emoji / non-ASCII rendering support, or a change of how text is drawn. Never to "check that it still works". It runs the Linux UIs on a private Xvfb display (never WSLg's `:0`).
- At most one screenshot per distinct rendering scenario, taken only by `full`, never to check that something works.
- Screenshots and other images are not evidence by default: before adding any image to `docs/implementation` the owner's authorization is asked first. An agent does not commit images; it lists the candidates (scenario, why it proves something new, file name) in its report, and they are committed only after the owner approves. `verify.py full` prints its screenshots as candidates, not committed, and never copies them into the repository.
- One default variant per UI during the probe phase. The other variants (`--variants`: GTK 3.10 floor, GTK 4, i686 Xlib, Xlib core font) only on request or when their own files change.
- Sub-agent prompts state the scope and the essential rules inline (language, commit format, worktree, build location, what not to touch) instead of only pointing to linked documents, which cheaper models read badly, and ask for a final report of at most about 25 lines.
- Parallel agents each use their own worktree and their own build directory (the default build directory of `verify.py` is per worktree).
