# Tasks: WinUI 3 Interface Prototype (navigation only)

**Input**: Design documents from `/specs/003-winui3-ui-prototype/`

**Prerequisites**: plan.md (required), spec.md (required for user stories), research.md, data-model.md, contracts/ui-navigation.md, quickstart.md

**Tests**: none. Owner decision: no tests for this feature yet. The acceptance checks are the manual checks C1 to C19 of quickstart.md, run in the Polish phase.

**Organization**: tasks are grouped by user story so that each story can be built and checked on its own. Project root for every path: `ui/modern/windows-winui3/`.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: can run in parallel (different files, no dependency on an unfinished task)
- **[Story]**: US1 navigation, US2 actions without effect, US3 windows, US4 accessibility and themes, US5 planned and limited features

## Phase 1: Setup

**Purpose**: connect the prototype to the application start.

- [X] T001 Add a `Card` style (target `Border`: Padding 16, CornerRadius 8, BorderThickness 1, BorderBrush `CardStrokeColorDefaultBrush`, Background `CardBackgroundFillColorDefaultBrush`) to the `ResourceDictionary` of `App.xaml`
- [X] T002 In `App.xaml.cs` `OnLaunched`: when `Probe.Enabled` is false, create `new Prototype.ShellWindow()`, call `Activate()` and return; keep the `MainWindow` probe path unchanged; keep the `CompositionTarget.Rendering` first-frame hook for both paths

**Checkpoint**: the application starts on the prototype window path; probe path untouched.

---

## Phase 2: Foundational (blocking prerequisites)

**Purpose**: shared helpers, navigation model and main window shell. No user story can start before this phase is done.

- [X] T003 [P] Create `Prototype/Notice.cs` (namespace `Loomora.WinUI.Prototype`): `public const string Disclaimer = "Not connected in this prototype: nothing was run, computed, sent or saved."`; `WireAll(Page)` sets `NavigationCacheMode = Required` and subscribes `Loaded` to `Wire(page)`; `Wire` walks the visual tree, a plain `Button` gets `OnPlain` (remove then add), a `Button` with Tag `confirm` gets `OnConfirm`, Tag `window` is skipped; `NameOf(Button)` reads `AutomationProperties.GetName` then `Content`, fallback "Action"; `Show(Button)` calls `ShellWindow.Current?.Notify("\"" + name + "\". " + Disclaimer)`; `ConfirmAsync(XamlRoot, title, body, primary)` returns true on `ContentDialogResult.Primary`, close text "Cancel", default button Close
- [X] T004 [P] Create `Prototype/SampleData.cs`: static values from data-model.md "Sample data": project counts (1 frame, 1 layout, 1 image, 2 spools, 1 result); 12 nail rows (id, x, y, diameter, type); 2 spool rows (name, colour, opacity, diameter, available length, domain); result row "step 124 of 3000"; player sequence starting 84, 154, 3, 89; spool active "Spool 1"; 2 sample Bluetooth devices; 2 sample connected devices; 2 printers
- [X] T005 [P] Create `Prototype/Navigation.cs`: enum or constants for `Part` (`create` "Create the project" Done; `nails-strings` "Nails and strings" InProgress; `realisation` "Realisation" NotStarted) with text states "Done", "In progress", "Not started"; the section table: Tag, title, part or null, planned flag, for the 13 sections (`project`, `source`, `shape`, `support3d` planned, `nails`, `strings`, `compute`, `results`, `export`, `ar` planned, `transfer`, `workshop`, `settings`), page types are added by T020a, once the 13 pages exist
- [X] T006 Create `Prototype/ShellWindow.xaml` as in contracts/ui-navigation.md: `RootGrid` (Background `ApplicationPageBackgroundThemeBrush`, two rows), `NoticeBar` (InfoBar, Severity Informational, IsClosable, `AutomationProperties.LiveSetting="Polite"`), `Nav` (NavigationView, PaneDisplayMode Auto, IsBackButtonVisible Collapsed, IsSettingsVisible False, OpenPaneLength 260, SelectionChanged `Nav_SelectionChanged`), menu items in order: `ProjectItem` (Tag project), header with the state text of part 1, items source, shape, support3d ("3D support (planned)"), header of part 2 with state, nails, strings, compute, header of part 3 with state, results, export, ar ("Augmented reality (planned)"), transfer, workshop; `FooterMenuItems`: settings; `ContentFrame` (Frame, CacheSize 12)
- [X] T007 Create `Prototype/ShellWindow.xaml.cs`: `public static ShellWindow? Current`; `public ElementTheme Theme`; constructor: `InitializeComponent()`, `Current = this`, `Title = "Loomora"`, `AppWindow.Resize(new Windows.Graphics.SizeInt32(1180, 780))`, four accelerators on `RootGrid` (Ctrl+N "New project", Ctrl+O "Open project", Ctrl+S "Save project", Ctrl+P "Print") each calling `Notify("\"" + name + "\". " + Notice.Disclaimer)` and setting `Handled`, then `Nav.SelectedItem = ProjectItem`; `Notify(string)` sets `NoticeBar.Message` and `IsOpen`; `ApplyTheme(ElementTheme)` sets `Theme` and `RootGrid.RequestedTheme`; `Nav_SelectionChanged` maps the item Tag through `Navigation.cs` and calls `ContentFrame.Navigate(type)` when a type is mapped (until T020a, nothing is navigated)

**Checkpoint**: the shell builds and shows the pane with the three parts and their states; no page yet.

---

## Phase 3: User Story 1 - Reach every area from the navigation (P1) 🎯 MVP

**Goal**: each of the 13 sections opens its page, with a title, a one-sentence description and the sample-data banner.

**Independent Test**: start the app, select each of the 13 items; each page displays with no error (quickstart C1).

- [X] T008 [P] [US1] Create `Prototype/Pages/ProjectPage.xaml` and `.cs`: `Page` root with ScrollViewer; title "Project"; one-sentence description; InfoBar "Sample data, not your project" (IsClosable False, IsOpen True); `public sealed partial class ProjectPage : Page`; constructor calls `InitializeComponent()` then `Notice.WireAll(this)`
- [X] T009 [P] [US1] Create `Prototype/Pages/SourceImagePage.xaml` and `.cs` with title "Source image", description, sample banner, same constructor pattern
- [X] T010 [P] [US1] Create `Prototype/Pages/SupportShapePage.xaml` and `.cs` with title "Support shape", description, sample banner
- [X] T011 [P] [US1] Create `Prototype/Pages/Support3DPage.xaml` and `.cs` with title "3D support", description, sample banner, and a "Planned (P2)" InfoBar (Severity Informational, IsClosable False, IsOpen True)
- [X] T012 [P] [US1] Create `Prototype/Pages/NailsPage.xaml` and `.cs` with title "Nails", description, sample banner
- [X] T013 [P] [US1] Create `Prototype/Pages/StringsPage.xaml` and `.cs` with title "Strings and spools", description, sample banner
- [X] T014 [P] [US1] Create `Prototype/Pages/ComputePage.xaml` and `.cs` with title "Computation", description, sample banner
- [X] T015 [P] [US1] Create `Prototype/Pages/ResultsPage.xaml` and `.cs` with title "Results", description, sample banner
- [X] T016 [P] [US1] Create `Prototype/Pages/ExportPage.xaml` and `.cs` with title "Export and print", description, sample banner
- [X] T017 [P] [US1] Create `Prototype/Pages/ArPage.xaml` and `.cs` with title "Augmented reality", description, sample banner, and a "Planned (P2)" InfoBar
- [X] T018 [P] [US1] Create `Prototype/Pages/TransferPage.xaml` and `.cs` with title "Transfer", description, sample banner
- [X] T019 [P] [US1] Create `Prototype/Pages/WorkshopPage.xaml` and `.cs` with title "Workshop", description, sample banner
- [X] T020 [P] [US1] Create `Prototype/Pages/SettingsPage.xaml` and `.cs` with title "Settings", description (no sample banner: settings are not sample data)
- [X] T020a [US1] Map each section Tag to its page type in `Prototype/Navigation.cs` and make `Nav_SelectionChanged` in `Prototype/ShellWindow.xaml.cs` navigate with it (depends on T008 to T020)

**Checkpoint (US1)**: build passes with the 13 pages; selecting each item shows its page (quickstart C1). MVP reached.

---

## Phase 4: User Story 2 - Act without any effect (P1)

**Goal**: every action of the inventory (items 1 to 46 of spec.md) is a control on its page, and pressing it shows the notice. Nothing is computed, written or sent.

**Independent Test**: press each action button; each one shows the notice; no file is created (quickstart C2, C3).

Each task below adds the controls of one page. Plain buttons get no Click handler (wired by `Notice.WireAll`); destructive buttons get Tag `confirm`; buttons that open a window get Tag `window` and are wired in US3. Every control gets `AutomationProperties.Name` in the same edit.

- [X] T021 [P] [US2] `Prototype/Pages/ProjectPage.xaml`: buttons New project, Open project, Save, Save as, Import project file, Export (profile full / light radios, subset of results checkboxes), Validate file; ListView of 3 recent projects (sample); buttons with Ctrl shortcut hints in their names. Covers items 1–4
- [X] T022 [P] [US2] `Prototype/Pages/SourceImagePage.xaml`: Import image button (PNG, JPG, WebP); crop radios (circular, rectangular) and a centring control; sliders brightness, contrast, gamma, blur; checkboxes grayscale and invert; threshold slider; text "Detected type: photo with shades"; button "Use suggested mode"; note "Images never leave this device". Covers items 5–8
- [X] T023 [P] [US2] `Prototype/Pages/SupportShapePage.xaml`: ComboBox with the 11 shapes (circle, ellipse, rectangle, square, regular polygon, heart, drop, star, clover, crescent moon, free silhouette); TextBoxes for width, height, sides, inner radius, outer radius (mm); exclusion-zone ListView with buttons Add, Remove (Tag confirm), Move up, Move down. Covers items 9–10
- [X] T024 [P] [US2] `Prototype/Pages/Support3DPage.xaml`: flat / 3D support radios; support type radios (solid, shell, guide) each with a one-line explanation; buttons Import mesh (STL, OBJ), Create primitive (ComboBox of 8 primitives), Extrude 2D shape, Revolve profile, Boolean operation; "Show mesh check" button with a sample report text (watertight, manifold, triangle count, volume); nail side radios (exterior, interior); string domain radios (exterior, interior, both); 3D view placeholder with buttons Rotate, Zoom, Section cut. Covers items 15–19
- [X] T025 [P] [US2] `Prototype/Pages/NailsPage.xaml`: count slider (100–500), TextBox minimum distance (mm), TextBox diameter (mm); generation method radios (edge detection, ink density, adaptive grid) and button Generate nails; buttons Import table (CSV, TSV, JSON) and Import vector (SVG, DXF); nail ListView with the 12 sample rows; selected-nail panel with TextBoxes x, y, label. Covers items 11–14
- [X] T026 [P] [US2] `Prototype/Pages/StringsPage.xaml`: spool ListView (2 sample rows, each with a text colour name); buttons Add spool, Remove spool (Tag confirm); palette ComboBox (CMYK, grayscale, custom up to 12 colours); strategy radios (sequential, interleaved) with an explanation TextBlock for each; support colour ComboBox (black, white, coloured); TextBoxes max string length (m) and max line count. Covers items 20–23
- [X] T027 [P] [US2] `Prototype/Pages/ComputePage.xaml`: a Grid named `Panels` with three Border panels named `SourcePanel` (tiles "Source" and "Target"), `PreviewPanel` (placeholder "Preview: not computed" and ProgressBar), `ParamsPanel`; ComboBox computation mode (vector / solid, photographic greedy, least squares, metaheuristic); a `VectorPanel` (Visibility Collapsed, shown by the mode ComboBox in code-behind) with fill-pattern radios (hatching with angle and step, triangulation, polygonal patterns, Eulerian path); sliders nails, transparency, contrast; TextBoxes lines and string diameter; resolution ComboBox (1 px per string, 2 px high quality, 0.5 px low memory); engine ComboBox (automatic, CPU, GPU); buttons Start computation, Stop, Save result, Compare sequential and interleaved; text "Residual contrast: not computed". Covers items 24–29
- [X] T028 [P] [US2] `Prototype/Pages/ResultsPage.xaml`: ListView with one sample row "Result 1: circle, 200 nails, 3000 lines, step 124 of 3000"; per-row buttons Open in workshop (Tag window), Export (plain), Print (plain), Place with AR (Tag window), Delete (Tag confirm). Covers item 30
- [X] T029 [P] [US2] `Prototype/Pages/ExportPage.xaml`: three groups in one page: (a) PDF nail template: scale TextBox (percent), enlarge checkbox, tiling ComboBox (A4, A3), overlap TextBox (mm), registration marks checkbox, printer ComboBox (sample printers), buttons Print and Export PDF; (b) Manual instructions: text / CSV list button, illustrated data sheet button, safety margin TextBox (10 %); (c) Machine exports: checkboxes nails CSV / JSON, nails DXF / SVG, drilling G-code, weaving G-code, structured SVG, machine JSON / CSV, feed rate TextBox, button Export selected. Covers items 31–33
- [X] T030 [P] [US2] `Prototype/Pages/ArPage.xaml`: card "Mode A: film the shape" with a one-sentence description and a "Not available: no camera in the prototype" line; card "Mode B: four markers" with side TextBox (40 mm), margin TextBox (30 mm), tolerance TextBox (1 mm), button Export marker sheet; button Start placement session (Tag window, wired in US3). Covers items 34–35 (launch only)
- [X] T031 [P] [US2] `Prototype/Pages/TransferPage.xaml`: local server card (button Start server, button Stop server, QR placeholder with text pattern "http://<IP>:<PORT>/project/<TOKEN>", token expiry text, ToggleSwitch "Remote TLS" disabled with the reason "Not connected in this prototype (§9.2)"); connected devices ListView (2 sample rows); Bluetooth card (button Scan, device ListView with 2 sample rows, button Send selected results, ProgressBar at 0). Covers items 36–37
- [X] T032 [P] [US2] `Prototype/Pages/WorkshopPage.xaml`: ComboBox results (1 sample); scrolling mode radios (manual, automatic, voice) with one explanation each; pace Slider 3 to 10 s; TextBlock "Saved progress: step 124 of 3000" (sample); button Open workshop window (Tag window, wired in US3). Covers item 38 (launch part)
- [X] T033 [P] [US2] `Prototype/Pages/SettingsPage.xaml`: language ComboBox (English, Français) with the note "Display only in this prototype"; winding direction radios (relative to travel, dial, technical CW / CCW); workshop accessibility ToggleSwitches (pace beep, visual pulse on each step, voice); the keyboard shortcuts list as TextBlocks (Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+P, Space, Left, Right, Escape in the player). Covers items 42–44 and 46 (item 41 theme in US4, item 45 in US5)

**Checkpoint (US2)**: every action of items 1–40, 42–44, 46 is on its page and shows the notice when pressed (quickstart C2); the Delete buttons ask for confirmation (C4, C5).

---

## Phase 5: User Story 3 - Move between windows (P1)

**Goal**: the player and the AR session open in their own windows, close with Escape or their close button, and the main window keeps its page.

**Independent Test**: from Results, open the player, press Escape; the main window is unchanged on Results (quickstart C6, C7).

- [X] T034 [P] [US3] Create `Prototype/PlayerWindow.xaml`: Grid with header TextBlock "Workshop: Result 1 (sample)", a `NoticeBar` InfoBar (IsClosable, LiveSetting Polite), large text (`DisplayTextBlockStyle`) "Current nail 84", "Next nail 154", direction line "Clockwise (↻) seen from the tip" text plus pictogram, active spool "Spool 1: black", ProgressBar and text "Step 124 of 3000" (LiveSetting Polite), mode RadioButtons (manual, automatic, voice), pace Slider 3–10 s, ToggleSwitch "Visual pulse on each step", buttons Previous step, Next step, Repeat, I am lost, Close player; text "Prototype: progress is not saved."
- [X] T035 [P] [US3] Create `Prototype/PlayerWindow.xaml.cs`: constructor takes `ShellWindow owner`; `Title = "Loomora: workshop"`; `ElementTheme` from `ShellWindow.Current?.Theme` applied to the root `RequestedTheme`; maximise with `(AppWindow.Presenter as OverlappedPresenter)?.Maximize()`; accelerators on the root: Space and Right = next step, Left = previous step, Escape = close; sample step index over `SampleData` sequence, Next and Previous change only the displayed nail numbers and the progress text; Close player and Escape call `Close()`; Notice wiring: "I am lost" calls `Notice.ConfirmAsync` with the unweaving title and body (undo the string of the last nail, enter its number), then shows the notice in the window's own NoticeBar; Repeat and mode buttons change only what is shown
- [X] T036 [P] [US3] Create `Prototype/ArSessionWindow.xaml` and `.cs`: window title "Loomora: AR placement (sample)"; camera placeholder Border with text "No camera in the prototype"; nail card (current nail "Nail 12 of 200", x and y in mm, diameter, protrusion); distances to the two nearest driven nails; pose error "1.2 mm (tolerance 2 mm)"; buttons Previous nail, Next nail, Confirm driven, Undo last, Close session; TextBox "Show only the next N nails"; ComboBox order (by number, nearest); constructor applies the theme from `ShellWindow.Current`; Escape closes; buttons without own behaviour show the notice in the window's NoticeBar via `Notice.Disclaimer`
- [X] T037 [US3] In `Prototype/Pages/ResultsPage.xaml.cs`: Click on "Open in workshop" opens `new PlayerWindow(ShellWindow.Current).Activate()`; Click on "Place with AR" opens `new ArSessionWindow().Activate()`; both buttons keep Tag window (depends on T028, T034, T036)
- [X] T038 [US3] In `Prototype/Pages/WorkshopPage.xaml.cs`: Click on "Open workshop window" opens `new PlayerWindow(ShellWindow.Current).Activate()` (depends on T032, T034)
- [X] T039 [US3] In `Prototype/Pages/ArPage.xaml.cs`: Click on "Start placement session" opens `new ArSessionWindow().Activate()` (depends on T030, T036)

**Checkpoint (US3)**: open and close the player and the AR session with the keyboard only; the main window keeps its page (quickstart C6, C7, C8, C9).

---

## Phase 6: User Story 4 - Use the interface without a mouse or without seeing it (P1)

**Goal**: keyboard, screen reader, high contrast, text size and themes work on every page.

**Independent Test**: keyboard-only walk-through of stories 1 to 3; Narrator reads every control with a name; Windows high contrast keeps every text readable (quickstart C10 to C13, C16, C17).

- [X] T040 [US4] In `Prototype/Pages/SettingsPage.xaml`: theme RadioButtons (Follow Windows (default), Light, Dark) with the note "High contrast follows Windows automatically"; in `SettingsPage.xaml.cs` SelectionChanged calls `ShellWindow.Current?.ApplyTheme(ElementTheme.Default | Light | Dark)`
- [X] T041 [P] [US4] Review names and help texts in `Prototype/Pages/SourceImagePage.xaml`, `SupportShapePage.xaml`, `Support3DPage.xaml`: `AutomationProperties.Name` on every control that lacks one; `AutomationProperties.HelpText` on controls whose purpose is not in their name (e.g. the crop radios, the mesh check)
- [X] T042 [P] [US4] Review names and help texts in `Prototype/Pages/NailsPage.xaml`, `StringsPage.xaml`, `ComputePage.xaml`
- [X] T043 [P] [US4] Review names and help texts in `Prototype/Pages/ResultsPage.xaml`, `ExportPage.xaml`, `ArPage.xaml`, `TransferPage.xaml`, `WorkshopPage.xaml`
- [X] T044 [P] [US4] Review names and help texts in `Prototype/Pages/ProjectPage.xaml`, `SettingsPage.xaml`, and in `Prototype/PlayerWindow.xaml`, `Prototype/ArSessionWindow.xaml`
- [X] T045 [US4] Live regions: `LiveSetting="Polite"` on the text of the residual gauge in `ComputePage.xaml` and on the step text of `PlayerWindow.xaml` (check it is not already set by T034 and T027)
- [X] T046 [US4] Text styles: confirm every text in the 13 pages and the two windows uses a built-in style (`TitleLargeTextBlockStyle`, `SubtitleTextBlockStyle`, `BodyTextBlockStyle`, `CaptionTextBlockStyle`, `DisplayTextBlockStyle`) and no fixed `FontSize` (FR-012); fix the files that set one
- [X] T047 [US4] Theme in the windows: `ShellWindow.ApplyTheme` reaches every page and both secondary windows (`RootGrid.RequestedTheme`); check the player and the AR session read the theme when they open (T035, T036)

**Checkpoint (US4)**: quickstart C10 to C13 pass; C16 (state kept after navigation) and C17 (part states) pass.

---

## Phase 7: User Story 5 - Understand what is planned, limited or disabled (P2)

**Goal**: planned and disabled features are labelled in place and listed with their reasons.

**Independent Test**: Settings > Platform limits lists every §2.3 item that applies to Windows 10 and 11, each with its reason (quickstart C15).

- [X] T048 [US5] In `Prototype/Pages/SettingsPage.xaml` and `.cs`: a "Platform limits" section listing, with a reason each: augmented reality placement (no camera or no permission, §8.4 and §2.3); 3D support (planned P2, §3.6); remote TLS, not connected in this prototype (§9.2); Bluetooth transfer, not connected in this prototype (§9.3); speech recognition (system API only, disabled when absent, §10.1, §16.1 no. 4). Each item is a TextBlock with the feature name and the reason
- [X] T049 [P] [US5] Verify in `Prototype/Navigation.cs` and `Prototype/ShellWindow.xaml` that "3D support (planned)" and "Augmented reality (planned)" carry the suffix, and that the Planned InfoBars of `Support3DPage.xaml` and `ArPage.xaml` are present (T011, T017)

**Checkpoint (US5)**: quickstart C15 passes; every planned item says so in place.

---

## Phase 8: Polish & cross-cutting concerns

**Purpose**: layout at narrow width, build, probe check, manual acceptance, branch verification.

- [X] T050 Responsive compute page (FR-008): in `Prototype/Pages/ComputePage.xaml.cs` subscribe `SizeChanged`; at 900 epx or more, add three columns (1*, 1.6*, 1*) to `Panels` and place `SourcePanel`, `PreviewPanel`, `ParamsPanel` in them; below 900 epx, move the three panels into a `Pivot` (one item each: "Source and target", "Preview", "Parameters") and remove the columns. The controls stay the same (depends on T027)
- [X] T051 [P] Check that no code in `ui/modern/windows-winui3/Prototype/` reads or writes a file, opens a socket, uses the camera or Bluetooth, or calls `Native`: search for `Windows.Storage`, `File.`, `Directory.`, `HttpClient`, `Socket`, `Bluetooth`, `MediaCapture`, `Native.` and fix any hit (SC-002, FR-003)
- [X] T052 Build with warnings as errors: `dotnet build Loomora.WinUI.csproj -p:Platform=x64 -f net10.0-windows10.0.19041.0` in `ui/modern/windows-winui3/`, 0 warnings and 0 errors; fix each XAML and C# error found
- [X] T053 Probe mode still works: `Loomora.WinUI.exe --probe --probe-input "test"` prints the probe line and exits with status 0 (quickstart "Probe mode still works")
- [X] T054 Manual acceptance: run quickstart checks C1 to C19 and record each result in the report (text only, no screenshot committed)
- [X] T055 Check the Windows 10 1809 target: build `-f net8.0-windows10.0.19041.0` once and record the result
- [X] T056 Run `python tools/verify.py quick` on the branch and record the result (quickstart "Verification of the branch")
- [X] T057 Commit the prototype in logical commits on `feat/winui3-ui-prototype`, one per phase, titles of 50 characters at most, Conventional Commits, English (e.g. `feat: add prototype shell and navigation`, `feat: add prototype pages and actions`, `feat: add player and AR windows`, `feat: add accessibility and themes`)

- [X] T058 [P] Measure the contrast ratios of text and controls on light, dark and high-contrast themes, on each of the 13 pages and the 2 secondary windows: text 4.5:1 or more, controls 3:1 or more, focus indicators 4.5:1 or more in high contrast (SC-005, §12.1); record the ratios in the report
- [X] T059 [P] Build for ARM64: `dotnet build Loomora.WinUI.csproj -p:Platform=ARM64 -f net10.0-windows10.0.19041.0` in `ui/modern/windows-winui3/`, 0 warnings and 0 errors (spec Scope: x64 and ARM64)

---

## Dependencies & Execution Order

- Phase 1 → Phase 2 → Phase 3 (US1, MVP) → Phase 4 (US2) → Phase 5 (US3) → Phase 6 (US4) → Phase 7 (US5) → Phase 8.
- Within Phase 2: T003, T004, T005 are parallel; T006 needs T005; T007 needs T005 and T006.
- Within Phase 3: the 13 page tasks are parallel (different files). T020a needs all of them (it names the page classes); T007 does not.
- Phase 4: the 13 page tasks T021 to T033 are parallel. T037 to T039 are in Phase 5 because they add window handlers.
- Phase 5: T034 and T036 are parallel; T035 needs T034; T037 needs T028, T034, T036; T038 needs T032, T034; T039 needs T030, T036.
- Phase 6: T041 to T044 are parallel; T040 and T047 touch shared files; T045 and T046 run after the page tasks they review.
- Phase 8: T050 needs T027; T051 can run any time after Phase 5; T052 to T056 run in order after all the rest; T058 and T059 run after T056 and before the final commit T057.

### Parallel examples

- Phase 3: launch T008 to T020 together (13 different page files).
- Phase 4: launch T021 to T033 together (13 different page files).
- Phase 6: launch T041, T042, T043, T044 together.

## Implementation Strategy

### MVP first (User Story 1)

1. Phases 1 and 2: connect the start path and build the shell.
2. Phase 3: the 13 pages. Stop: the application navigates everywhere (quickstart C1).

### Incremental delivery

1. US1 → navigation works (MVP).
2. US2 → every action is on its page and gives its notice.
3. US3 → player and AR session in their own windows.
4. US4 → keyboard, Narrator, themes, high contrast.
5. US5 → planned and limited features labelled and listed.
6. Polish → narrow width, build, probe, manual acceptance, branch verification, commits.

Each story ends with its checkpoint, so it can be shown and reviewed before the next one starts.

---

## Notes

- Task count, story breakdown and MVP are given in the completion report of the command, not in this file.
- No task writes a file in the prototype; sample data is code (SC-002).
- Each `[P]` task edits only the files it names.

## Phase 9: Convergence

- [X] T060 Make the Compute layout switch use the width of the main window (not the page width) so that the tabs appear below 900 epx of the window, in `ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml.cs` (`OnPageSizeChanged`) per FR-008 (partial)
- [X] T061 Add the InfoBar "Sample data, not your project" (IsClosable False, IsOpen True) to `Prototype/PlayerWindow.xaml` and `Prototype/ArSessionWindow.xaml`, which show sample data without it per FR-015 (missing)
