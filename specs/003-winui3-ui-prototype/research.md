# Research: WinUI 3 Interface Prototype

Each decision answers an open technical question of the plan. No NEEDS CLARIFICATION remains.

## 1. Navigation of the main window

**Decision**: `NavigationView` with `PaneDisplayMode="Auto"`, the three parts as `NavigationViewItemHeader` entries (their text carries the state, e.g. "Nails and strings: In progress"), Project in the top items and Settings in `FooterMenuItems`. Each item has a `Tag` mapped to a page type in `ShellWindow`.

**Rationale**: built-in pane that collapses by width (SC-006), keyboard and Narrator support from the control itself, headers give a text anchor for the state (FR-017, FR-010).

**Alternatives considered**: `TabView` (poor fit for 13 sections and no collapse at narrow width); an assistant with Next/Back (rejected by clarification Q2).

## 2. Keeping page state while navigating (FR-007)

**Decision**: `Frame` with `CacheSize="12"` and `NavigationCacheMode.Required` on each page, set by `Notice.WireAll`.

**Rationale**: the frame keeps every page instance, so typed values and selections survive a round trip in the session. The state is memory only (Assumptions).

**Alternatives considered**: recreating pages each time (loses state, violates FR-007); storing state in settings (persistence is out of scope).

## 3. Second windows (player, AR session)

**Decision**: one `Window` class per window (`PlayerWindow`, `ArSessionWindow`). The player is maximised through `AppWindow.Presenter` as `OverlappedPresenter.Maximize()`, which keeps the title bar and its close button. Escape closes it; a "Close player" button does the same.

**Rationale**: a maximised window keeps the standard caption buttons that screen reader and keyboard users know; FR-005 requires the return to the main window, which a close does without extra steps.

**Alternatives considered**: `AppWindowPresenterKind.FullScreen` (hides the caption, so a mouse user has no visible close control; kept as a later option if the owner asks for true full screen).

## 4. Theme and high contrast (FR-009, SC-005)

**Decision**: a theme choice sets `RequestedTheme` on the root `Grid` of each window (`ShellWindow.ApplyTheme`); the default follows the system. Colours come only from `ThemeResource` (for example `ApplicationPageBackgroundThemeBrush`, `TextFillColorPrimaryBrush`, `CardBackgroundFillColorDefaultBrush`). High contrast is followed automatically because the system contrast theme is the default.

**Rationale**: the platform applies the contrast themes to every resource key; a hard-coded colour would break high contrast.

**Alternatives considered**: custom colour tokens (generated from a design-token source, §12.1, later phase).

## 5. Accessibility

**Decision**:
- Every control has `AutomationProperties.Name`; controls with a non-obvious purpose get `AutomationProperties.HelpText` and a `ToolTipService.ToolTip`.
- The notice bar and the status texts have `AutomationProperties.LiveSetting="Polite"`.
- Shortcuts: Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+P on the main window; Space, Left, Right, Escape in the player. Each shortcut only shows the notice, except Escape and the arrows in the player, which move the displayed step.
- Text uses the built-in text styles (`TitleLargeTextBlockStyle`, `BodyTextBlockStyle`, `DisplayTextBlockStyle`), so it follows the Windows text size (FR-012).

**Rationale**: names and live regions are what Narrator reads; styles are what the text-size setting scales.

**Alternatives considered**: fixed font sizes (ignore the system text size, rejected).

## 6. Notices and confirmations

**Decision**: one `InfoBar` per main window (`NoticeBar`) with `IsClosable`; `Notice.WireAll(page)` attaches a click handler to each plain `Button` of a page (Tag empty), a confirmation `ContentDialog` to each `Button` tagged `confirm`, and skips buttons tagged `window` (they have their own handler, for example "Open in workshop"). Wiring runs on `Loaded` and is idempotent (remove then add).

**Rationale**: one place decides what a button does while the prototype is not connected; no page repeats the same handler (about 50 buttons).

**Alternatives considered**: a handler written in each page (repetitive, easy to miss one button).

## 7. Responsive compute page (FR-008)

**Decision**: `ComputePage` listens to its own `SizeChanged`. At 900 epx or more, the three panels (source and target, preview, parameters) sit in three columns; below, they go into a `Pivot` with one item per panel, so the narrow layout uses tabs as FR-008 says.

**Rationale**: a `Pivot` keeps the panel content in one place; the code switches its parent only.

**Alternatives considered**: stacking the panels in one scroll view (simpler, but FR-008 says tabs; the change would need a spec update).

## 8. Localisation

**Decision**: English strings written in XAML and code for this prototype (FR-016). The later version moves them to `Resources.resw` or to the core translation source (§11).

**Rationale**: a prototype does not need the translation pipeline; the names of the controls stay stable, so the move is mechanical.

## 9. Coexistence with the probe

**Decision**: `App.OnLaunched` starts `ShellWindow` when `Probe.Enabled` is false, and keeps `MainWindow` for the probe modes. The first-frame marker stays for both.

**Rationale**: the probe harness (`--probe`, `--validate-project`) keeps its window and its exit behaviour; the default start becomes the prototype.

**Alternatives considered**: a menu item in the probe window to open the prototype (keeps the default start unchanged, but the reader would not see the interface when launching the app).

## 10. Build

**Decision**: `dotnet build Loomora.WinUI.csproj -p:Platform=x64 -f net10.0-windows10.0.19041.0`, as `tools/build.py` does with the SDK pinned in `global.json` (10.0.404, roll forward to later 10.0 patches). The baseline build of the project before the prototype succeeded with 0 warnings and 0 errors.

**Rationale**: the existing pipeline; no new tool.

**Alternatives considered**: Visual Studio (named by constitution principle IX; to be confirmed by the owner, see plan).
