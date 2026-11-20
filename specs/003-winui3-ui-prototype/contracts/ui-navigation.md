# UI Contract: Navigation, Windows and Notices

This is the contract of the prototype's interface: what a reader can reach and how each action answers. It is a UI contract. The backend C API (`core/include/loomora.h`) is not involved, because the prototype calls no backend function (plan, principle II).

## Main window (`ShellWindow`)

Navigation pane, top to bottom:

| Position | Item (Tag) | Page | Part |
|----------|------------|------|------|
| top | Project (`project`) | ProjectPage | transversal |
| header | Create the project — state | | |
| 1 | Source image (`source`) | SourceImagePage | Create the project |
| 2 | Support shape (`shape`) | SupportShapePage | Create the project |
| 3 | 3D support, planned (`support3d`) | Support3DPage | Create the project |
| header | Nails and strings — state | | |
| 4 | Nails (`nails`) | NailsPage | Nails and strings |
| 5 | Strings and spools (`strings`) | StringsPage | Nails and strings |
| 6 | Computation (`compute`) | ComputePage | Nails and strings |
| header | Realisation — state | | |
| 7 | Results (`results`) | ResultsPage | Realisation |
| 8 | Export and print (`export`) | ExportPage | Realisation |
| 9 | Augmented reality, planned (`ar`) | ArPage | Realisation |
| 10 | Transfer (`transfer`) | TransferPage | Realisation |
| 11 | Workshop (`workshop`) | WorkshopPage | Realisation |
| footer | Settings (`settings`) | SettingsPage | transversal |

Rules:
- Every item is reachable at any time (clarification Q2).
- The pane collapses below the width where `PaneDisplayMode="Auto"` decides (SC-006); every item stays reachable when it is open as an overlay.
- The notice bar (`NoticeBar`) is the only place where notices appear in the main window.

Keyboard shortcuts (main window):

| Keys | Shows the notice for |
|------|----------------------|
| Ctrl+N | New project |
| Ctrl+O | Open project |
| Ctrl+S | Save project |
| Ctrl+P | Print |

## Player window (`PlayerWindow`)

- Opened by "Open in workshop" (Results) and by the Workshop page (`OpenWindow`).
- Maximised; caption buttons present.
- Keys: Space or Right = next step; Left = previous step (step back, FR-014); Escape = close the window, or, when a confirmation dialog is open, close that dialog first (a second Escape closes the window).
- Close button "Close player" closes the window and returns to the main window on the same page (FR-005).
- The sample step changes only what is shown; the notice "progress is not saved" is shown in the window's own notice bar.
- "I am lost" opens a confirmation dialog, then an unweaving step asking for the nail number (action 40).

## AR session window (`ArSessionWindow`)

- Opened by "Start placement session" (AR page) and by "Augmented reality" on a Results row (action 30 "place with AR").
- Shows the sample current nail, distances, pose error and its tolerance; the buttons show the notice of their own window.
- Close button and Escape close the window and return to the main window (FR-006).

## Notices and confirmations

- A button with no own behaviour shows: `"<accessible name>". Not connected in this prototype: nothing was run, computed, sent or saved.`
- A button tagged `confirm` (delete result, unweave) first opens a `ContentDialog` titled `Confirm "<name>"?`, primary "Continue", close "Cancel"; only "Continue" shows the notice. Nothing is deleted in any case (FR-004).
- A `LocalState` control (tab, toggle, radio choice, sample step) does not show a notice.

## Theme

- Settings offers: follow Windows (default), light, dark. Choice applies to every open window at once (FR-009).
- High contrast is never overridden by the application.

## Accessibility contract

- Every control has an accessible name (`AutomationProperties.Name`) (FR-011).
- Notices and status texts are announced politely (`LiveSetting="Polite"`).
- Focus order follows the reading order of each page.
- Colour never carries information alone: states and directions have text (FR-010).
