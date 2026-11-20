# Data Model: WinUI 3 Interface Prototype

The prototype stores nothing. This model describes the UI entities that the code holds in memory and the sample values they show. Nothing here is persisted (Assumptions, SC-002).

## Part

A group of sections shown as a navigation header.

| Field | Type | Values / rule |
|-------|------|----------------|
| `Id` | string | `create`, `nails-strings`, `realisation` |
| `Title` | string | "Create the project", "Nails and strings", "Realisation" |
| `State` | enum | `NotStarted`, `InProgress`, `Done`; shown as text ("Not started", "In progress", "Done") |
| `Sections` | list of Section | in the order of the pane |

Sample states on start: `create` = Done, `nails-strings` = InProgress, `realisation` = NotStarted (FR-017). The state does not change when the reader presses actions, because no action is connected.

## Section

A navigation item with its page.

| Field | Type | Rule |
|-------|------|------|
| `Tag` | string | unique; used by `ShellWindow` to pick the page type |
| `Title` | string | shown in the pane and as the page title |
| `Part` | Part or none | `null` for transversal items (Project, Settings) |
| `PageType` | type | one of the 13 page classes in `Prototype/Pages/` |
| `Planned` | bool | true for 3D support and AR (label "planned" in the pane, FR-013) |

The 13 sections: Project (transversal); Source image, Support shape, 3D support (create); Nails, Strings and spools, Computation (nails-strings); Results, Export and print, Augmented reality, Transfer, Workshop (realisation); Settings (transversal).

## Action

One entry of the inventory (46 items in `spec.md`), realised as one control.

| Field | Type | Rule |
|-------|------|------|
| `Number` | int | 1 to 46, as in the spec |
| `Name` | string | the accessible name of the control |
| `Section` | Section | the page where the control sits |
| `Behaviour` | enum | `Notice` (shows the notice), `Confirm` (dialog, then notice), `OpenWindow` (opens a window), `LocalState` (only changes what is shown: a tab, a toggle, a radio choice, a step of the sample player) |
| `RequirementSection` | string | e.g. "§9.1" |

Rules: every action of `Notice` or `Confirm` shows the disclaimer of `Notice.Disclaimer`; `Confirm` is used for destructive actions (FR-004): delete result (30) and unweaving (40). `OpenWindow` is used for "Open in workshop" (30, 38), the workshop window (38) and "Start placement session" (35).

## Window

| Field | Type | Rule |
|-------|------|------|
| `Kind` | enum | `Main` (ShellWindow), `Player` (PlayerWindow), `AR` (ArSessionWindow) |
| `Opened from` | Section or window | Main: at start; Player: Workshop and Results pages; AR: AR page and Results page |
| `Closes to` | Window | Player and AR: the main window, on the page it was on (FR-005) |
| `Theme` | ElementTheme | read from the main window's theme when the window opens |

## Notice

| Field | Type | Rule |
|-------|------|------|
| `Text` | string | the action name in quotes, followed by `Notice.Disclaimer` |
| `Source` | Action | the action that produced it |

Notices are replaced by the next one; they are not stored.

## Preference (session only)

| Field | Type | Values |
|-------|------|--------|
| `Theme` | enum | `Default` (follow system, includes high contrast), `Light`, `Dark` |

Held by `ShellWindow.Theme` for the session, read by the other windows when they open (FR-009). Not saved between runs (Assumptions).

## Sample data

Static values in code, the same on every run (Assumptions, FR-015): one project with 1 frame, 1 layout, 1 image, 2 spools, 1 result; a list of 12 nails; a player sequence of 3000 steps with nail numbers 84, 154, 3, 89 ...; a result progress of step 124 of 3000. Each data page shows the banner "Sample data, not your project".
