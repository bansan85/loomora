# Feature Specification: WinUI 3 Interface Prototype (navigation only)

**Feature Branch**: `feat/winui3-ui-prototype`

**Created**: 2026-11-20

**Status**: Draft

**Input**: User description: "Implement, for Windows WinUI 3, the whole graphical interface that covers docs/requirements-specification.md. No real action: only the interface and the navigation between windows. List the actions, group the related features, keep a coherent interface consistent with the target system, with good UX, including for people with disabilities."

## Clarifications

### Session 2026-11-20

- Q: Where do export and printing, AR placement and transfer to the workshop belong? → A: In part 3 "Realisation": they are the physical execution of the weaving (option A).
- Q: How does the reader move between the three parts? → A: Free navigation from the pane, with a text state per part ("Not started", "In progress", "Done") so that the state does not rely on colour (option C).

## Scope

This feature is a **prototype of the interface**. It shows every screen and every control that the requirements document asks for, and lets the reader move between the screens and the windows. No action reads or writes a file, computes a path, drives a camera, a server or Bluetooth, or changes a project. Actions that would do something answer with a visible notice that they are not connected in this prototype. The backend (`loomora.dll`) is not called.

Target: the Modern Windows UI (`ui/modern/windows-winui3/`), x64 and ARM64, Windows 10 1809+ (fallback) and Windows 11, as declared in §2.1 and §2.2.1 of the requirements.

Other UIs (Legacy, Android, web, Linux, Apple) follow in later specs; this prototype does not check their functional parity (§2.2.1).

## Action inventory (from the requirements)

Grouped by functional area; the number is the requirements section.

**A. Project (§9.1, §8.4.3, §13)**
1. New project; open project; save; save as.
2. Import a project file; export a project with profile `full` or `light`, and with a subset of results.
3. Validate a project file (report of issues, warnings for large projects).
4. Show recent projects.

**B. Source image (§4)**
5. Import an image (PNG, JPG, WebP).
6. Crop with a circular or rectangular centring tool.
7. Adjust brightness, contrast, gamma, blur, grayscale, threshold; invert automatically or manually.
8. Show the detected image type and the suggested computation mode; accept or change it.

**C. Support shape and nails (§3.1–3.4)**
9. Choose an outer shape (circle, ellipse, rectangle, square, regular polygon, heart, drop, star, clover, crescent, free silhouette) and its parameters.
10. Add, remove and order interior exclusion zones (negative shapes).
11. Choose the number of nails, the minimum distance between nails, the nail diameter.
12. Generate nails automatically (edge detection, ink density, adaptive grid).
13. Import nails from a table (CSV, TSV, JSON) or a vector file (SVG, DXF).
14. List and select nails; edit a nail's coordinates and label.

**D. 3D support (§3.6, P2)**
15. Choose a flat (2D) or 3D support; choose the support type (solid, shell, guide).
16. Import a mesh (STL, OBJ); create a primitive; extrude a 2D shape; revolve a profile; apply booleans.
17. Show the mesh check report (watertight, manifold, triangles, volume).
18. Choose the nail side (exterior, interior) and the string domain (exterior, interior, both).
19. Show a 3D view of the support with rotation, zoom and section cut.

**E. Strings and spools (§7, §3.5)**
20. List spools: name, colour, opacity, diameter, available length, domain.
21. Add and remove a spool; choose a palette (CMYK, grayscale, custom up to 12 colours).
22. Choose the weaving strategy (sequential or interleaved) and explain the difference.
23. Set the support colour (black / white or coloured) and the estimated maximum string length and line count.

**F. Computation and editor (§5, §6, §2.4, §12)**
24. Choose the computation mode: vector / solid (with its fill pattern), photographic greedy, least squares, metaheuristic.
25. Set the number of nails, the number of lines, string transparency, string diameter, contrast.
26. Choose the resolution (1 px per string, 2 px high quality, 0.5 px low memory) and the engine (automatic, CPU, GPU).
27. Start, stop and save a computation; show progress and the residual contrast gauge.
28. Compare the sequential and interleaved simulations (§7.2).
29. Split-screen editor: source and target images, live preview, parameters; the panels become tabs on a narrow window.

**G. Results and export (§8.1–8.3)**
30. List results; per result: open in the workshop, export, print, place with AR, delete (with confirmation).
31. PDF nail template: scale (percent or target size), enlargement, tiling on A4 / A3 with overlap and registration marks, direct printing to a chosen printer.
32. Manual instructions: text / CSV list; illustrated data sheet with a 10 % safety margin.
33. Machine exports: nails CSV / JSON, nails DXF / SVG, drilling G-code, weaving G-code, structured SVG, machine JSON / CSV.

**H. Augmented reality (§8.4, P2)**
34. Mode A (film the shape) and mode B (four markers); marker sheet export (side, identifiers, margin, tolerance).
35. Start a placement session in its own window: current nail, depth, coordinates, distance to the two nearest driven nails, pose error; confirm a nail, undo, jump to a nail, show only the next N nails.

**I. Transfer (§9.2, §9.3)**
36. Local server: start, QR pairing (URL with token), list connected devices, remote TLS option (disabled, explained).
37. Bluetooth Low Energy: scan, choose a device, send selected results (light profile), progress.

**J. Workshop / player (§10)**
38. Choose a result, a scrolling mode (manual, automatic, voice) and the pace (3 to 10 s).
39. Open the player in its own full-screen window: current nail, next nail, winding direction, active spool, progress; next, previous (step back), repeat, mode switch.
40. "I am lost": unweaving wizard (§10.3), in a dialog, with the nail numbers asked in turn.

**K. Settings and accessibility (§11, §12.1, §6.3, §13, §2.3)**
41. Theme: follow system (default), light, dark; high contrast follows the system setting.
42. Language (display only in this prototype).
43. Winding direction convention: relative to travel, dial, technical CW / CCW.
44. Workshop accessibility: pace beep on or off, visual pulse on each step, voice on or off.
45. Platform limits list (§2.3): each disabled feature with its reason.
46. Keyboard shortcuts list.

## Groups of related functions and windows

- **Part 1 — Create the project**: source image (B); support shape and exclusion zones (C, items 9–10, the "Support shape" section); 3D support (D, planned).
- **Part 2 — Nails and strings**: nails (C, items 11–14, the "Nails" section); strings and spools (E); computation and editor (F).
- **Part 3 — Realisation**: results (30); export and print (31–33); augmented reality placement (34–35, planned); transfer (36–37); workshop (38–40).
- **Transversal**: project file commands (A, items 1–4, on the Project page, always reachable); settings and accessibility (K, items 41–46, in the footer).
- **Main window** (`ShellWindow`): navigation pane showing the three part headers in this order, each followed by its state as text, Project at the top and Settings in the footer. Every section stays reachable at any time, so a reader can return to part 1 to change the support after nails were placed. "Shape and nails" of the first draft is split into "Support shape" (part 1) and "Nails" (part 2), so the prototype has 13 sections.
- **Player window** (`PlayerWindow`): groups J (39, 40). Opened from the Workshop and Results pages. Its own keyboard: Space or Right arrow = next, Left arrow = previous, Escape = close.
- **AR session window** (`ArSessionWindow`): group H (35). Opened from the AR page and the Results page.
- **Dialogs** (in the main window): confirmation of delete result (30), remove spool (21), remove exclusion zone (10), and unweaving (40). The printer (31) and the mesh check (17) are in-page controls (a printer list and a report text), not dialogs.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Reach every area from the navigation (Priority: P1)

A reader starts the application and opens each section in the navigation pane, in order, without a dead end. Each section shows its title, a one-sentence description and its controls.

**Why this priority**: without the navigation, nothing else can be reviewed.

**Independent Test**: start the app, select each of the 13 sections; each one displays its page with no error.

**Acceptance Scenarios**:

1. **Given** the application is started, **When** the reader selects each navigation item, **Then** the matching page is shown and the item is marked as selected.
2. **Given** the window is narrower than 1000 epx, **When** the reader opens the navigation pane, **Then** the pane overlays the content and every item stays reachable.

### User Story 2 - Act without any effect (Priority: P1)

A reader presses an action (for example "Start computation", "Export PDF", "Start server"). Nothing is computed, written or sent. A notice states that the action is not connected in this prototype, and the notice is announced by screen readers.

**Why this priority**: the prototype must never suggest that data was saved or computed.

**Independent Test**: press each action button; no file is created under the user's folders; a notice appears for each one.

**Acceptance Scenarios**:

1. **Given** the Project page, **When** the reader presses "Save", **Then** a notice says the action is not connected and no file is written.
2. **Given** a result exists on the Results page, **When** the reader presses "Delete", **Then** a confirmation dialog appears; confirming shows the notice and deletes nothing.

### User Story 3 - Move between windows (Priority: P1)

From the Results page, the reader opens the workshop player in a second window, uses it, and closes it to return to the main window at the same page.

**Why this priority**: the requirements separate the editor from the player (§10.1, full screen).

**Independent Test**: open the player, press Escape, the main window is unchanged and still on the same page.

**Acceptance Scenarios**:

1. **Given** the Results page, **When** the reader presses "Open in workshop", **Then** a player window opens and takes focus.
2. **Given** the player is open, **When** the reader presses Escape or "Close player", **Then** the player closes and the main window keeps its page.

### User Story 4 - Use the interface without a mouse or without seeing it (Priority: P1)

A reader uses only the keyboard, or a screen reader, or a high-contrast theme, and can read and operate every page.

**Why this priority**: the request asks for good UX for people with disabilities.

**Independent Test**: complete User Stories 1 to 3 with the keyboard only; with a screen reader, every control has a name; with a high-contrast system theme, every text and control stays readable.

**Acceptance Scenarios**:

1. **Given** the keyboard only, **When** the reader presses Tab, **Then** the focus moves through the controls in reading order and the focus is always visible.
2. **Given** a screen reader, **When** it reads a control, **Then** the control has a name (and a help text when it is not obvious).
3. **Given** Windows high contrast is on, **When** the main window is shown, **Then** the app follows it without overriding colours.
4. **Given** the Settings page, **When** the reader chooses "Dark", **Then** the whole main window switches to dark immediately, and the choice is kept for the session.

### User Story 5 - Understand what is planned, limited or disabled (Priority: P2)

A reader sees which features are P2, which are disabled on the platform, and why (§2.3). Disabled features are shown as disabled with their reason, never hidden.

**Independent Test**: open Settings > Platform limits; the list holds exactly the items of the Settings section of this spec, each with its reason and its section: augmented reality without camera or permission (§8.4, §2.3); 3D support, planned (§3.6, P2); speech recognition through the system API, disabled when absent (§10.1, §16.1 no. 4); remote TLS and Bluetooth transfer, not connected in this prototype (§9.2, §9.3).

## Edge Cases

- Main window closed while a player or AR window is open: the secondary window closes with it; no state is kept.
- "Open in workshop" pressed twice: a second player window opens on the same sample step.
- Window narrower than 500 epx: the pane is an overlay, and the Compute panels stay as tabs; the primary actions remain reachable without horizontal scrolling.
- Largest system text size: texts wrap; no control is cut off.
- No camera or Bluetooth on the device: the screens still open; the prototype never asks for them.
- Escape pressed while a confirmation dialog is open: the dialog receives Escape first and closes; the player stays open. Escape with no dialog open closes the player.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The application MUST show the 13 sections (Project; Source image, Support shape, 3D support; Nails, Strings and spools, Computation; Results, Export and print, AR, Transfer, Workshop; Settings) in a navigation pane, grouped under the three parts of the "Groups" section in workflow order. Project is at the top of the pane and Settings in its footer.
- **FR-002**: Every action in the action inventory (items 1 to 46) MUST be visible on its screen, with a name, and MUST be operable with the keyboard.
- **FR-003**: No action MUST read or write a file, compute, call the backend, use the camera, the network or Bluetooth. Pressing an action MUST show a notice that it is not connected in this prototype.
- **FR-004**: Destructive actions (delete a result, remove a spool, remove an exclusion zone, unweave) MUST show a confirmation dialog before the notice.
- **FR-005**: The workshop player MUST open in its own window; Escape and a "Close" button MUST close it and return to the main window.
- **FR-006**: The AR placement session MUST open in its own window.
- **FR-007**: Each page MUST keep its state while the reader navigates away and back during the session (in memory only).
- **FR-008**: The main window MUST adapt to its width: the navigation pane collapses and the split-screen editor (Compute) becomes tabs below 900 epx.
- **FR-009**: Theme choice (follow system, light, dark) MUST apply to every open window; high contrast MUST follow the Windows setting.
- **FR-010**: Colours MUST always come with a text label or a pictogram (for example spool colour plus name, winding direction "clockwise" plus an arrow symbol).
- **FR-011**: Every interactive control MUST have an accessible name; every status change (computation state, notice, progress) MUST be announced politely to screen readers.
- **FR-012**: Text MUST use the system text styles so that it follows the Windows text size.
- **FR-013**: Features that are P2 or disabled on the platform MUST be labelled as such in place, and listed in Settings > Platform limits with their reason.
- **FR-014**: The player MUST offer a non-audio alternative to every audio cue (visual pulse on each step) and MUST keep a manual mode without voice.
- **FR-015**: The application MUST show sample data only, and MUST say so on each data page ("Sample data, not your project").
- **FR-016**: The interface texts MUST be in English in this prototype; they are later provided by the core translation source (§11).
- **FR-017**: Each of the three parts MUST show its state as text ("Not started", "In progress", "Done"), next to its header in the navigation pane. The states are sample values in the prototype and never depend on colour alone.

### Key Entities

- **Section**: a navigation item with a title, a description, a page and a list of actions.
- **Window**: main window, player window, AR session window; each one has a title and a list of sections or dialogs.
- **Part**: a group of sections in the main window (Create the project, Nails and strings, Realisation) with a header and a text state.
- **Notice**: a message shown after an action, with its action name; never persisted.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: 100 % of the 46 actions of the inventory are visible and reachable from the navigation within 2 steps from the main window (a section, then the control); the actions of the player window (39, 40) take 3 steps (section, Open in workshop, control).
- **SC-002**: 0 files are created, changed or deleted by the prototype during a full walk-through of every section.
- **SC-003**: A reader can open the player window and return to the main window with the keyboard alone in under 15 seconds.
- **SC-004**: Every control on every page has an accessible name, checked by a screen reader pass (Narrator) on each page.
- **SC-005**: All text and control colours keep the contrast ratios of §12.1 (4.5:1 text, 3:1 controls) in light, dark and high-contrast themes.
- **SC-006**: The interface stays usable (no horizontal scroll, all actions reachable) at 1000 epx and at 500 epx wide.

## Assumptions

- The prototype is the default content of the Modern Windows UI when the application starts without a probe argument; the probe window (`MainWindow`) keeps its behaviour for the probe modes.
- Sample data is embedded in the code and is the same on every run.
- There is no persistence of the prototype's state between runs.
- The prototype is verified by a successful build of the WinUI project and a launch of the application; the visual and screen reader checks are done by a human reviewer, and screenshots are not committed without the owner's approval.
- The Windows App SDK version and the .NET targets stay those of `Loomora.WinUI.csproj`.
- The disabled and P2 features are shown but not implemented; their final behaviour is the subject of later specs.
- Tests: none, by owner decision. The prototype is an empty interface to review a visual proposal; it has no logic to test.
