# Quickstart: Nail Generation

**Feature**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md)

How to build, check and try the feature. Commands are run from the repository root. Builds on Windows use the host presets; WSL builds go under `~/loomora-build/<target>` (constitution IX).

## 1. Backend checks (no UI needed)

```powershell
python tools/gen_placement_vectors.py --check          # independent reference values match core/tests/vectors-005.json
cmake --build --preset host-msvc --target loomora_tests
ctest --preset host-msvc -R placement --output-on-failure
```

Triangle (research R15) is downloaded by the build (CMake `FetchContent` from netlib, SHA-256 pinned) into the build directory; it needs the network the first time. It is built as C with the backend, unmodified; its Delaunay refinement tests are in the same placement group.

Expected: every placement test passes; the golden digests of `vectors-005.json` match on this toolchain. The same group runs with the `host-gcc` and `host-clang` presets in WSL (build directory under `~/loomora-build/`), and in the MinGW-w64 Windows 2000 build of the backend (toolchain `cmake/toolchains/mingw-w64-win2000-i686.cmake`, WSL). The digests must be identical on all of them (research R4).

Benchmark (records a result only when the numbers are new, principle V):

```powershell
cmake --build --preset host-msvc --target loomora_bench_placement
.\build\host-msvc\loomora_bench_placement.exe 100000
```

The target and the binary path are the names this plan proposes; they are confirmed against `CMakePresets.json` when the step is implemented.

It prints the time to place 100,000 nails for each method and the stop latency. Expected: stop answered within 1 s (SC-005).

## 2. Full quick verification

```powershell
python tools/verify.py quick
```

Runs the build, ctest (including the placement group), the reference vectors, `check_std` (no C++14 construct in the new sources), `check_ui_logic` (no placement rule in the UI) and `validate_records`. One line per check; logs under the build directory. `verify.py full` is not needed: no graphical component changes (principle IV).

## 3. The application

```powershell
python tools/build.py windows modern
.\build\windows-modern\net10-x64\Loomora.WinUI.exe
```

1. Open a project that has a frame with a circular support and a nail layout (for example `tests/ui/fixtures/nails/circle-outline.loomora`, written by `python tools/gen_ui_scenarios.py --fixtures`: the frame Circle 200, a circle of 400 mm, and its layout Circle 5 mm).
2. Go to **Compute nails**. Choose the support, the layout, **Evenly along the outline**, Number of nails 200.
3. Press **Generate nails**. The progress shows; the report says `200 nails created in "Computed nails".`
4. Go to **Nail layouts**: the new layout holds 200 nails. Save, close, reopen: the same 200 nails, the same parameters on the Compute nails page.
5. Choose **Denser where the image is darker** with a picture, Density 100 %, Interior checked, 300 nails. Generate twice with the same settings: the nails are identical (SC-003). Compare with the seed changed by hand in `compute.json`: the nails differ.
6. With 100,000 nails, press **Stop** after a second: no new layout; the page says so.

## 4. Automated UI scenarios

```powershell
python tools/run_ui_tests.py --scenario nails-outline-200
python tools/run_ui_tests.py --scenario nails-stop
python tools/run_ui_tests.py --scenario nails-reopen
python tools/run_ui_tests.py --scenario nails-disabled-states
```

One result line per check. These use the `--ui-test` mode of spec 004 (no screenshot).

## 5. What a reviewer checks by reading

- No `sin`, `cos`, `atan2`, `exp`, `log` in `core/src/placement/` (`grep` returns nothing).
- No `<random>` distribution in `core/src/placement/`.
- No thread in `core/src/placement/` and no clock.
- The UI page has no validation rule: it calls `loomora_placement_validate` and shows its message. `grep` in `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml.cs` finds no comparison of the count, the thresholds, the density, the spacing, the minimum distance or the name.
