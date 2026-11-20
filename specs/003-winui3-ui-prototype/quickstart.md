# Quickstart: WinUI 3 Interface Prototype

How to build and check the prototype by hand. The checks are written here before the code (plan, principle IV).

## Prerequisites

- Windows 10 1809 or later, or Windows 11, x64 or ARM64.
- .NET SDK 10.0.404 or a later 10.0 patch (named in `ui/modern/windows-winui3/global.json`).
- .NET Desktop Runtime 8 or 10, and the Windows App Runtime 2.6 (pulled by the NuGet packages of the project).

## Build

```powershell
cd ui\modern\windows-winui3
dotnet build Loomora.WinUI.csproj -p:Platform=x64 -f net10.0-windows10.0.19041.0
```

Expected: `0 Avertissement(s)` / `0 Warning(s)` and `0 Erreur(s)` / `0 Error(s)`. Warnings are errors in this project (`TreatWarningsAsErrors`).

## Run

```powershell
.\bin\x64\Debug\net10.0-windows10.0.19041.0\Loomora.WinUI.exe
```

Expected: the main window opens on the Project page, with the three parts in the pane and their states as text.

## Probe mode still works

```powershell
.\bin\x64\Debug\net10.0-windows10.0.19041.0\Loomora.WinUI.exe --probe --probe-input "test"
```

Expected: the probe line is printed and the process exits with status 0, as before the prototype.

## Manual checks

Run each check and record the result in the report, not as an image.

| # | Check | Expected |
|---|-------|----------|
| C1 | Open each of the 13 sections in the pane | Each page shows its title and description; no error |
| C2 | Press each action of the inventory (46) | A notice names the action and says it is not connected; nothing changes on screen except the notice |
| C3 | Press "Save" on the Project page; confirm nothing is written | No new file in `Documents` or `%LOCALAPPDATA%\Loomora` (SC-002) |
| C4 | On Results, press "Delete" and cancel the dialog | No notice; the result stays |
| C5 | On Results, press "Delete" and continue | The notice appears; the result stays (nothing is deleted) |
| C6 | On Results, press "Open in workshop" | The player opens in its own window and takes focus |
| C7 | In the player, press Escape; time the round trip from Results to the player and back, keyboard only | The player closes; the main window is on Results (FR-005); the round trip takes under 15 s (SC-003) |
| C8 | In the player, press Space, then Left | The displayed step goes forward, then back |
| C9 | In the player, press "I am lost" | Confirmation dialog; continuing shows the notice |
| C10 | Keyboard only: Tab through Project, then Compute | Focus moves in reading order; the focus rectangle is always visible (FR-011) |
| C11 | Narrator (Win+Ctrl+Enter) on each of the 13 pages and the 2 secondary windows | Each control is read with a name; the notice is announced (SC-004) |
| C12 | Settings: choose Dark, then Light, then Follow Windows | The whole main window changes at once; the choice is kept in the session (FR-009) |
| C13 | Windows high contrast (Settings > Accessibility > Contrast themes), restart the app | The app follows the contrast theme; every text and control stays readable (SC-005) |
| C14 | Resize the main window to 1000 epx, then to 500 epx | At 500 epx the pane collapses and every item is reachable; the Compute panels are tabs below 900 epx (FR-008, SC-006) |
| C15 | Settings > Platform limits | Every disabled or planned feature is listed with its reason (FR-013) |
| C16 | Visit Nails and strings, then come back after Realisation | The typed values of the Nails page are still there (FR-007) |
| C17 | Part states | Project: Done; Nails and strings: In progress; Realisation: Not started (FR-017) |
| C18 | Look at each spool, direction and state | Each colour or symbol has a text label (FR-010) |
| C19 | Read the visible texts | All texts are in English (FR-016) |

## Verification of the branch

```powershell
python tools/verify.py quick
```

Runs the checks of the branch (build, ctest, vectors, `check_std`, `validate_records`). `verify.py full` is not run. `full` only runs the Linux UIs on Xvfb and cannot exercise the WinUI prototype, so it is not run for this branch. CLAUDE.md lists a new graphical component as a trigger for `full`; that reading of the trigger is to be confirmed by the owner, and the reason is recorded in the verification report of the branch.
