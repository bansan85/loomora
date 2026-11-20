# Implementation Plan: WinUI 3 Interface Prototype (navigation only)

**Branch**: `feat/winui3-ui-prototype` | **Date**: 2026-11-20 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/003-winui3-ui-prototype/spec.md`

## Summary

Build the Modern Windows UI as a navigable prototype: one main window with 13 sections grouped under three parts (Create the project; Nails and strings; Realisation) plus a transversal Project and Settings, a workshop player window, and an AR placement session window. Every action shows a notice that it is not connected; nothing reads or writes a file, computes, or calls the backend. Accessibility (names, keyboard, Narrator, high contrast, text size, text state per part) is built in from the start.

Technical approach: WinUI 3 controls of Windows App SDK 2.6.5 only (no new package), one `Frame` per main window with page caching for FR-007, a shared `Notice` helper that wires every plain button, a `ContentDialog` for confirmations, a `Window` per secondary window, theme applied through `RequestedTheme` on the root element. See [research.md](research.md).

## Technical Context

**Language/Version**: C# on .NET 8 (Windows 10 1809 fallback target) and .NET 10 (Windows 11), XAML; both targets already declared in `Loomora.WinUI.csproj`.

**Primary Dependencies**: Microsoft.WindowsAppSDK.WinUI 2.6.5 and Microsoft.WindowsAppSDK.Runtime 2.6.5 (pinned, unchanged). No new package.

**Storage**: None. Sample data is embedded in code. The prototype reads and writes no file (FR-003, SC-002).

**Testing**: `dotnet build` with warnings as errors (`TreatWarningsAsErrors` is on); manual checks listed in [quickstart.md](quickstart.md) (keyboard only, Narrator, Windows high contrast, window widths, theme switch); `python tools/verify.py quick` on the branch.

**Target Platform**: Windows 10 version 1809 (build 17763) and Windows 11, x64 and ARM64, unpackaged and framework-dependent.

**Project Type**: Desktop application (WinUI 3).

**Performance Goals**: No numeric target; the prototype does no work. A page change or a notice appears without a visible delay on the UI thread (no blocking call in the prototype).

**Constraints**: No call to `loomora.dll` (`Native.cs` stays unused by the prototype); no file, network, camera or Bluetooth access; colours only through theme resources; texts in English (FR-016); state kept in memory for the session only.

**Scale/Scope**: 13 sections, 3 windows (main, player, AR session), 46 actions of the inventory, 2 dialog patterns (confirmation and unweaving).

## Constitution Check

*GATE: checked before Phase 0 and again after Phase 1 design.*

| Principle | Check | Result |
|-----------|-------|--------|
| I. Backend in C++11 | The backend (`core/`) is not touched. | PASS |
| II. Single boundary: C API | The prototype calls no backend function and adds no logic to the UI. No C API contract is added; `contracts/ui-navigation.md` is a UI contract only. | PASS (not applicable) |
| III. Fallbacks per case | No fallback is added. Every control used exists in Windows App SDK 2.6.5 (confirmed by the build). The existing 1809 fallback target is unchanged. | PASS |
| IV. Tests first | Deviation, by decision of the owner: no tests, because the prototype is an empty interface to review a visual proposal, with no logic. The manual acceptance checks are in `quickstart.md`. Recorded in ADR 0024 (`docs/implementation/adr/0024-winui3-prototype-without-tests.md`, branch `docs/adr-0024-winui3-no-tests`, not merged). | DEVIATION (owner decision, ADR 0024) |
| V. Sober evidence | No screenshot is stored. | PASS |
| VI. Git flow | Work is on `feat/winui3-ui-prototype`; nothing is merged until the owner validates the branch. | PASS |
| VII. Commits | English, Conventional Commits, title of 50 characters at most. | PASS (planned) |
| VIII. Implementation docs | The spec stays in `specs/`; no submodule is needed to build the prototype. | PASS |
| IX. Builds per platform | The Windows Modern UI is built with the .NET SDK pinned in `global.json`, as `tools/build.py` does. That SDK comes with Visual Studio, so this matches the constitution. | PASS |
| X. Host tools | No Python change. | PASS |

**Gate result**: passes. No open item.

## Project Structure

### Documentation (this feature)

```text
specs/003-winui3-ui-prototype/
├── spec.md
├── plan.md                  # this file
├── research.md              # Phase 0
├── data-model.md            # Phase 1 (UI entities, not data storage)
├── quickstart.md            # Phase 1 (build, run, manual checks)
├── contracts/
│   └── ui-navigation.md     # Phase 1 (sections, windows, notices, shortcuts)
├── checklists/
│   └── requirements.md
└── tasks.md                 # NOT created by /speckit-plan
```

### Source Code (repository root)

```text
ui/modern/windows-winui3/
├── App.xaml                 # edit: a Card style is added for the sections
├── App.xaml.cs              # edit: start the prototype window when probe mode is off
├── MainWindow.xaml(.cs)     # probe window, unchanged
├── Probe.cs, Native.cs, ProjectProbe.cs, SystemInfo.cs, Program.cs   # unchanged
├── Loomora.WinUI.csproj     # unchanged
└── Prototype/
    ├── Notice.cs            # shared notice and confirmation helper
    ├── SampleData.cs        # sample values (nothing is read from disk)
    ├── Navigation.cs        # parts, sections, tags and their page types
    ├── ShellWindow.xaml(.cs)        # main window: navigation, notice bar, theme, shortcuts
    ├── PlayerWindow.xaml(.cs)       # workshop player window (group J)
    ├── ArSessionWindow.xaml(.cs)    # AR placement session window (group H)
    └── Pages/
        ├── ProjectPage              # transversal: project file commands (A)
        ├── SourceImagePage          # part 1: source image (B)
        ├── SupportShapePage         # part 1: outer shape and exclusions (C 9–10)
        ├── Support3DPage            # part 1: 3D support, planned (D)
        ├── NailsPage                # part 2: nails (C 11–14)
        ├── StringsPage              # part 2: strings and spools (E)
        ├── ComputePage              # part 2: computation and editor (F)
        ├── ResultsPage              # part 3: results (30)
        ├── ExportPage               # part 3: export and print (31–33)
        ├── ArPage                   # part 3: AR placement, planned (34–35)
        ├── TransferPage             # part 3: server and Bluetooth (36–37)
        ├── WorkshopPage             # part 3: workshop entry (38)
        └── SettingsPage             # transversal: settings and accessibility (K)
```

Each page is a `.xaml` and a `.cs` file. The owner removed the `Prototype/` folder, so every file is written again from this plan.

**Structure Decision**: one WinUI project, one `Prototype` folder for everything that belongs to the prototype, pages in `Prototype/Pages/`, the probe files untouched. The prototype is the default start of the application when probe mode is off, so the probe modes keep their behaviour.

## Implementation order (input for tasks.md)

1. Shared pieces: `Card` style in `App.xaml`, `Notice` helper, `App.xaml.cs` start, shell with navigation and notice bar.
2. Part 1 pages, then part 2, then part 3 pages.
3. Player and AR session windows, with their keyboard handling and the unweaving dialog.
4. Settings: theme choice applied to every open window, shortcuts list, platform limits list.
5. Accessibility pass: names, help texts, live regions, focus order, text styles.
6. Responsive layout: pane collapse, compute panels below 900 epx (tabs, FR-008).
7. Build with warnings as errors; run the probe mode once to confirm it still works; run the manual checks of `quickstart.md`.

## Complexity Tracking

| Violation | Why Needed | Simpler Alternative Rejected Because |
|-----------|------------|-------------------------------------|
| Principle IV: no tests (owner decision) | The prototype is an empty interface to review a visual proposal; it has no logic. | Tests for a screen with no behaviour prove nothing; the manual checks in `quickstart.md` are the acceptance. Recorded in ADR 0024 (docs submodule). |
