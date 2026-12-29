# Automation ids of the WinUI 3 pages

The automation ids (`AutomationProperties.AutomationId`) are the contract of the UI tests (`--ui-test`, spec 004, research D11 and `contracts/ui-test-mode.md`): the runner finds a control by its id, never by its position or text. An id is unique in the application, stable (it is never renamed without updating the scenarios) and written `<page>.<control>`: lowercase words separated by hyphens, the last word naming the kind of control.

| Suffix | Control |
|--------|---------|
| `-button`, `-menu-button`, `-menu-item` | Button, drop-down button, menu item |
| `-radio`, `-group` | One radio button, the group of radio buttons that holds it |
| `-combo`, `-box`, `-number`, `-check`, `-toggle`, `-slider` | Combo box, text box, number box, check box, toggle switch, slider |
| `-list`, `-section`, `-notice`, `-progress` | List, expander, info bar, progress bar |
| `-link` | Hyperlink button |
| `-text`, `-heading` | Read-only text a test reads back, a section heading |
| `-canvas`, `-icon`, `-image`, `-panel` | Drawing, icon, nail image, hosted user control |

The pages cached by the navigation frame are not in the visual tree while hidden, so a test only finds the ids of the page it is on, plus the `shell.` ids.

Not covered by this list, on purpose:

- the items of a list (rows built from a `DataTemplate`) and the entries of a combo box, except the entries of the shape, fill and image dropdowns of the Supports and Images editors, which have their own ids in their sections (spec 012, Q8): a test reads or chooses the other entries through the id of the list or combo box (`expect_list`, `set`);
- layout panels, even named ones, and decorative drawings;
- controls created in code-behind and the secondary windows (image editor, AR session, dialogs): they get their ids where they are built.

Live regions: the status texts and info bars that report progress, errors, saved and refused are marked `AutomationProperties.LiveSetting` (Polite, Assertive for a refusal or an error that needs attention): `shell.notice-bar`, `project.report-source-text`, `supports.fixed-refusal-text` (Assertive), `supports.fixed-report-text`, `supports.shape-problem-notice` (Assertive), `supports.read-only-notice`, `string.job-text`, `string.ready-text`, `string.run-status-text`, `string.engine-text`, `workshop.step-line-text`, `workshop.step-text`, `workshop.repeat-text`, `workshop.bookmark-status-text` and `settings.register-files-text`. WinUI does not raise the `LiveRegionChanged` event for them by itself, so `ui/modern/windows-winui3/Prototype/LiveRegions.cs` raises it at each change of the text, or of the opening of the bar (watched for every page by the shell). The scenario `a11y-names` checks both the setting and the event.

The rows of a list are named for a screen reader by the `ToString()` of the item (the peer of a row reads it): a result row reads its result name (`ResultRow`), a row of the Settings list of unavailable features reads its location and its reason (`AutomationProperties.Name` of the row).

The accessible name is the text the control already shows when no explicit `AutomationProperties.Name` was needed. Where a control had none, it was added (marked "added" below). Texts read back by a test have no name of their own: their text is their name. A control of a feature listed in `Session/Unavailable.cs` is shown disabled, with the reason of the feature as its help text and appended to its name (for example "Connect. Remote computation is not available in this version."); the names of the tables below are the names before that suffix.

## Shell window (`shell.`)

Source: `ui/modern/windows-winui3/Prototype/ShellWindow.xaml`. The window: notice bar, navigation pane, page title and the frame that hosts the pages.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| InfoBar `NoticeBar` | `shell.notice-bar` | Group | Notices (added) |
| NavigationView `Nav` | `shell.nav` | Tree | Pages (added) |
| NavigationViewItem `ProjectItem` | `shell.nav-project` | ListItem | Home (always in the navigation, with or without a project; opening a project does not change the page shown; a project created with New shows the Supports page on its list, and its shape picker is not shown until the Add support button is pressed) |
| NavigationViewItemHeader | `shell.nav-header-inputs` | Text | Inputs |
| NavigationViewItem "Supports" | `shell.nav-supports` | ListItem | Supports |
| NavigationViewItem "Images" | `shell.nav-images` | ListItem | Images |
| NavigationViewItem "Spools" | `shell.nav-spools` | ListItem | Spools |
| NavigationViewItemHeader | `shell.nav-header-computation` | Text | Computation |
| NavigationViewItem "Network" | `shell.nav-network` | ListItem | Network |
| NavigationViewItem "String" | `shell.nav-string` | ListItem | String |
| NavigationViewItemHeader | `shell.nav-header-realisation` | Text | Realisation |
| NavigationViewItem "Workshop" | `shell.nav-workshop` | ListItem | Workshop |
| NavigationViewItem "Nail positioning" | `shell.nav-positioning` | ListItem | Nail positioning |
| NavigationViewItem "Path export" | `shell.nav-path-export` | ListItem | Path export |
| NavigationViewItem "Transfer" | `shell.nav-transfer` | ListItem | Transfer |
| NavigationViewItem "Settings" | `shell.nav-settings` | ListItem | Settings |
| Frame `ContentFrame` | `shell.content-frame` | Pane | Page content (added) |
| UserControl `ShellBar` | none (its controls have the `project.` ids of the next section) | | The title bar of the window |
| TextBlock | `shell.page-title` | Text | Title of the page shown (data-bound), inside `shell.page-title-button` |
| Button | `shell.page-title-button` | Button | Title of the page. Its tab stop and hand cursor are on only while a sub-window is shown: a click on it returns the page to its main window (the list), as the back button of the sub-window did. Greyed while a sub-window is shown |
| TextBlock | `shell.page-subtitle-separator` | Text | `>`, shown between the title and the sub-window (decorative, not read) |
| TextBlock | `shell.page-subtitle` | Text | Name of the sub-window shown (Add support, Edit, Import image, Add spool, Add String), absent on the main window |

## Title bar (`project.`)

Source: `ui/modern/windows-winui3/Prototype/ShellTitleBar.xaml`. The title bar is part of the shell, so these controls are reachable from every page. The window drags by the parts of the bar that hold no control. The product has no Project page: the controls keep their `project.` ids.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button "New project" (icon only) | `project.new-project-button` | Button | New project |
| Button "Open project" (icon only, the main part of a split button) | `project.open-project-button` | Button | Open project |
| Button (the arrow of Open) | `project.open-recent-menu-button` | Button | Recent projects (opens the menu below) |
| MenuFlyoutItem (created in code, one per recent project whose file exists, 8 at most, N from 1, the most recent first) | `project.recent<N>-menu-item` | MenuItem | the file name without its extension (opens the project like Open; the help text is its path) |
| MenuFlyoutItem (created in code, only when the list is empty) | `project.no-recent-menu-item` | MenuItem | No recent project (disabled; the help text says no project has been opened yet) |
| Button "Save" (icon only, the main part of a split button) | `project.save-button` | Button | Save. Always enabled, except with no project and for a light project (disabled, with the reason as help text). Its help text says what it does now: it writes the file, or, with no change to save or a file that cannot be written, it works like Save as (the help text then contains "like Save as"). A project with no file yet asks for one |
| Button "Save as" (icon only, the ellipsis next to Save) | `project.save-as-button` | Button | Save as (disabled like Save) |
| TextBox | `project.title-box` | Edit | Project title (disabled with no project and for a light project; a change is applied as it is typed) |
| Button (a lock; in the bar only while the project is read-only) | `project.read-only-button` | Button | Read-only project (a click shows the reason in the notice bar) |
| Button (a warning; in the bar only while the last report is worth showing and concerns the open project or a failed Open) | `project.report-button` | Button | Validation report (shows the popup below again) |

## Report popup (`project.`)

Source: `ui/modern/windows-winui3/Session/ReportDialog.cs`. A modal ContentDialog opened after an Open that has an error, a warning or the light profile, and by `project.report-button`. Its buttons are in the popup, never in the title bar. The sections are present only when they have a line. A report that arrives while an earlier popup is open or closing is shown when that popup has closed.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Grid (the content) | `project.report-panel` | Group | Validation report |
| TextBlock | `project.report-source-text` | Text | text shown when an Open fails (what the report is about and how it ended; announced politely); empty after a successful Open |
| ItemsControl | `project.errors-list` | List | Validation errors |
| ItemsControl | `project.warnings-list` | List | Validation warnings |
| ItemsControl | `project.notes-list` | List | Validation notes |
| Button (copy icon) | `project.copy-report-button` | Button | Copy report (plain text to the clipboard; the icon is a check mark for 1.5 s) |
| Button (download icon) | `project.export-report-button` | Button | Export report (plain text to a `.txt` file chosen in the save picker) |
| Button (cross icon) | `project.close-report-button` | Button | Close report |

## Home (`home.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/HomePage.xaml`. The page of a window with no project. The recent projects keep the `project.` ids they had.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button "New project" | `home.new-project-button` | Button | New project (once the project is created, the Supports page is shown on its list) |
| Button "Open…" | `home.open-project-button` | Button | Open project |
| TextBox | `home.recent-filter-box` | Edit | Filter recent projects (keeps the rows whose title holds the text) |
| TextBlock | `home.no-recent-text` | Text | text shown when no row is: No recent project yet, or No recent project matches the filter |
| GridView `RecentList` | `project.recent-list` | List | Recent projects (only the entries whose file exists, the filter applied; a row has two cells: its file name without the extension and Opened today, yesterday, N days ago, ...) |
| Button in each row (a Cancel icon) | `project.recent<N>-remove-button`, N the row index, the first row is 1 | Button | Remove <title> from the recent list (added; shown while the pointer is over the row or the button has keyboard focus, hidden otherwise; its tooltip is Remove from the list) |
| HyperlinkButton "Quick tour" | `home.quick-tour-link` | Button | Quick tour (disabled, planned for a later version) |
| HyperlinkButton "Long tour" | `home.long-tour-link` | Button | Long tour (disabled, planned for a later version) |
| HyperlinkButton "Tips" | `home.tips-link` | Button | Tips (opens the tips dialog) |
| HyperlinkButton "Website" | `home.website-link` | Button | Website (opens https://github.com/bansan85/loomora in the default browser) |

## Tips dialog (`tips.`)

Source: `ui/modern/windows-winui3/Prototype/TipsDialog.cs`. A ContentDialog with no standard button, opened by `home.tips-link`. It opens on the tip after the last one shown (kept in settings.json as `tip`), the arrow keys go from tip to tip and Escape closes it.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Grid (the content) | `tips.card` | Group | Tip |
| TextBlock | `tips.title-text` | Text | the title of the tip |
| TextBlock | `tips.body-text` | Text | the text of the tip |
| TextBlock | `tips.counter-text` | Text | Tip N of M |
| Button (back arrow) | `tips.previous-button` | Button | Previous tip (the first tip goes back to the last) |
| Button "Next" | `tips.next-button` | Button | Next tip (the last tip goes on to the first) |
| Button (cross icon) | `tips.close-button` | Button | Close tips |

## Images (`images.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/ImagesPage.xaml`. The Import button (shown as "+") is above the list. A click on a row opens its editor; each row also ends with a "…" button that opens the row menu (Edit and Remove). A row whose image has an issue shows a warning button before the "…" button.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Image `ImagesIntroImage` (introduction of the list) | `images.intro-image` | Image | The exploded view of the image layer, a heart-shaped plate (`ui/assets/exploded-view/overview-image.svg`) |
| Button "+" (tooltip Import image) | `images.import-image-button` | Button | Import image (imports the file, then opens the editor on Source) |
| ListView `ImageList` | `images.image-list` | List | Images of the project (a click on a row opens its editor, as Edit… does; a set with the name of a row clicks that row) |
| SelectorBar | `images.subtabs` | SelectorBar | Source, Customisation, Anchored nails (the sub-tabs of the editor) |
| SelectorBarItem "Source" | `images.tab-source` | SelectorBarItem | Source: the controls of the editor below, unchanged |
| SelectorBarItem "Customisation" | `images.tab-customisation` | SelectorBarItem | Customisation (see its section below) |
| SelectorBarItem "Anchored nails" | `images.tab-anchored` | SelectorBarItem | Anchored nails (see its section below) |
| Button "…" of a row | `images.image<N>-actions-button` | Button | Edit or remove <name of the image> (`<N>` is the identifier of the image; disabled with the reason as help text when the project is light, absent, or another operation runs) |
| Button of a row (warning icon) | `images.image<N>-warning-button` | Button | Warning for <name of the image>: its issues, as the tooltip and the help text. Shown only while the image has one. A click, Enter or Space opens a flyout with each issue in full |
| MenuFlyoutItem "Edit…" | `images.edit-menu-item` | MenuItem | Edit (opens the editor of the image in the page, in place of the list; a click on the row does the same, a click on the "…" button does not) |
| MenuFlyoutItem "Remove" | `images.remove-menu-item` | MenuItem | Remove (asks for confirmation when results use the image) |

The row menu is created in code (`ImagesPage.xaml.cs`): its items exist while the menu is open. A test invokes the button of the row, then the item.

The editor (`ImagesPage.Edit.cs`, `ImagesPage.xaml`): a view of the page that replaces the list while one image is edited, as the supports editor does. It is not a dialog and not a window. Opened by a click on a row or by the Edit item of the row menu, and after an import it opens on Source. There is no OK: each change is stored when its control commits it (Enter, lost focus, a toggle, a selection, the release of a slider), and a refused value is not stored, with its reason shown. Back shows the list again. The editor has no title and no mode.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBox (name) | `images.edit-name-box` | Edit | Name (the name of the image, stored on Enter or when the box loses focus. A name that is empty or longer than 256 UTF-8 bytes is refused, with the reason in `images.edit-problem-text`) |
| TextBlock (the new image) | `images.edit-image-text` | Text | `New image: <file name>` once a replacement is chosen; collapsed while the image stays |
| Button "Replace image…" | `images.edit-replace-button` | Button | Replace image |
| ComboBox (type) | `images.edit-type-combo` | ComboBox | Image type (its items are named Solid shapes and Photograph; each shows its icon, a drawing of the type) |
| TextBlock (problem) | `images.edit-problem-text` | Text | the reason the name or the replacement is refused (collapsed when there is none) |

The editor has no Cancel button. Its title (`shell.page-title-button`) returns to the list.

### Customisation sub-tab (`images.tab-customisation`)

Three groups, collapsed by default. Each control updates the preview while it is dragged. Reset all edits restores rotation, mirrors, tones and filters only.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Expander "Orientation" | `images.orientation-section` | Group | Orientation (collapsed by default) |
| Expander "Tone" | `images.tone-section` | Group | Tone (collapsed by default) |
| Expander "Filters" | `images.filters-section` | Group | Filters (collapsed by default) |
| Button | `images.rotate-left-button`, `images.rotate-right-button` | Button | Rotate left, Rotate right (90 degrees) |
| ToggleButton | `images.mirror-horizontal-toggle`, `images.mirror-vertical-toggle` | ToggleButton | Mirror horizontal, Mirror vertical |
| Slider | `images.rotation-slider` | Slider | Rotation in degrees (-180 to 180) |
| Slider | `images.brightness-slider`, `images.contrast-slider`, `images.gamma-slider` | Slider | Brightness, Contrast, Gamma |
| Slider | `images.blur-slider`, `images.threshold-slider` | Slider | Blur, Threshold |
| CheckBox | `images.threshold-check` | CheckBox | Threshold |
| CheckBox | `images.grayscale-check`, `images.invert-check` | CheckBox | Grayscale, Invert |
| Image | `images.customisation-preview` | Image | The image as customised, in its frame at the width in centimetres (the box of the stage), on a copy of at most 512 pixels |
| Button `ZoomOutButton` (in the stage) | `images.zoom-out-button` | Button | Zoom out, on every sub-tab (divides the zoom by 1.25, around the middle of the stage) |
| Button `ZoomInButton` (in the stage) | `images.zoom-in-button` | Button | Zoom in, on every sub-tab (multiplies the zoom by 1.25, around the middle of the stage) |
| Button `ResetViewButton` (in the stage) | `images.reset-view-button` | Button | Reset view (default zoom, no pan), on every sub-tab |
| Button | `images.reset-edits-button` | Button | Reset all edits, outside the groups |

### Anchored nails sub-tab (`images.tab-anchored`)

The anchored nail sets of the image (ADR 0048). No nail is placed here. The notice of a fill reset ("Fill of "<set>" set to Edge. ...", one line per reset set) has no automation id yet. A new set has no fill: its Fill box shows the placeholder Choose a fill and no entry is selected.

The sets come first: a dropdown with + and - beside it. The width, which is the image's own, sits under the stage in the left column. The fill, the options and the values below are those of the chosen set. A set that a String uses is read only: its fields are off, its name stays editable, and the note under the dropdown names the Strings.

Two groups below the Fill list: Nails, open at first, and the options of the chosen fill, closed at first and shown for Edge, Density, Motif and Grid following the contours. For Edge the options group sits above Nails, for the other fills below it. Opening one group closes the other. Open the options group before a test reads or sets its controls.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox | `images.anchored-set-combo` | ComboBox | Anchored nail set: the sets of the image, by name. A name typed in the box is stored on Enter or when the box loses focus; it must be unique in the image. Disabled while the image has no anchored set |
| Button "+" | `images.anchored-add-set-button` | Button | New anchored nail set: adds a set named "Anchored nails" with the lowest free number, and selects its name in the dropdown. It is the accent button |
| Button "−" | `images.anchored-remove-set-button` | Button | Delete anchored nail set: removes the chosen set, after the dependents dialog lists the Strings it removes. Disabled with no set |
| TextBlock | `images.anchored-set-note-text` | Text | The note under the dropdown when Strings use the chosen set: it is read only and names those Strings (collapsed otherwise) |
| ComboBox | `images.anchored-fill-combo` | ComboBox | Fill of the chosen set: no entry is selected while the set has no fill (the placeholder Choose a fill), then only the fills the image type allows: Edge, Motif and Grid following the contours for solid shapes, Edge and Density for a photograph. Hidden with no set |
| NumberBox | `images.anchored-width-number` | NumberBox | Width (cm) of the image, under the stage in the left column, on the Anchored nails sub-tab: 10 by default, stored on commit (Enter or lost focus). It is indicative until the image is placed on the support. A value that is not above 0, above 1000 or not a number is not stored, and its reason shows in `images.edit-problem-text` |
| TextBlock | `images.anchored-height-text` | Text | Height of the image in centimetres, from its pixel ratio (empty while the width is refused) |
| CheckBox "Show nails" | `images.anchored-show-nails-check` | CheckBox | Show nails, under the stage: shows or hides the anchored nails (checked by default, not stored) |
| CheckBox "Enlarge nails" | `images.anchored-enlarge-nails-check` | CheckBox | Enlarge nails, under the stage: each nail is at least 5 px across at any zoom when checked, and at its real diameter when cleared (checked by default, not stored) |
| Expander "Nails" | `images.anchored-nails-section` | Group | Nails (expanded by default) |
| Expander named after the fill, e.g. "Density" | `images.anchored-options-section` | Group | The options of the chosen fill (collapsed by default, hidden with no fill) |
| ComboBox | `images.anchored-edge-detector-combo` | ComboBox | Edge detector: Canny (the default), Sobel. Shown for Edge only |
| NumberBox | `images.anchored-edge-low-number`, `images.anchored-edge-high-number` | NumberBox | Edge low and high thresholds, whole numbers from 0 to 255 (50 and 150 by default). High below low is not stored, and its reason shows in `images.edit-problem-text`. Shown for Edge only |
| RadioButtons | `images.anchored-density-radio` | RadioButtons | Density method |
| RadioButton | `images.anchored-density-blue-noise-radio`, `images.anchored-density-voronoi-radio`, `images.anchored-density-poisson-radio` | RadioButton | Density: Blue noise, Voronoi halftoning, Poisson disk sampling |
| NumberBox | `images.anchored-density-percent-number` | NumberBox | Density percent, from 0 to 100 (50 by default). Shown for Density only |
| RadioButtons | `images.anchored-motif-radio` | RadioButtons | Motif pattern |
| RadioButton | `images.anchored-motif-hatching-radio`, `images.anchored-motif-triangulation-radio` | RadioButton | Motif: Hatching, Triangulation |
| NumberBox | `images.anchored-motif-step-number`, `images.anchored-grid-spacing-number` | NumberBox | Motif step and Grid spacing in millimetres |
| NumberBox | `images.anchored-diameter-number`, `images.anchored-min-distance-number`, `images.anchored-max-number` | NumberBox | Nail diameter, Minimum distance in millimetres (defaults to 10 mm), Maximum number of nails (whole number from 5 to 100,000, default 500, required) |

## Job stage (`imgedit.`)

Source: `ui/modern/windows-winui3/Prototype/JobStage.xaml` (the image stage and its rail, hosted by the String tab; the ids keep the `imgedit.` prefix, and the Images page edits in the page itself, see above).

On the Data stage of a String and in the read-only previews (the stage in `LayoutMode`) the view is zoomed with the mouse wheel around the pointer, or with the strip, and moved by dragging the empty stage or with the middle button (`StageView`); the wheel does not change the size of the image, which is set with its handles, the Size slider, or the + and - keys (Data sub-tab).

The outline of the image on the Data stage and its eight handles are drawn in `DrawingStyle.ImageColor` (orange), a colour apart from the accent colour of the support outline (the accent colour of the theme, solid) and from the other drawings, in the light and the dark theme.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Image `PreviewImage` (added id) | `imgedit.preview-image` | Image | none of its own: the image processed by the backend, inside the "Image preview" border |
| Buttons of the strip `ViewTools` on the layout stage (Data stage of a String) | `string.zoom-in-button`, `string.zoom-out-button`, `string.reset-view-button` | Button | Zoom in, zoom out, reset the view. The zoom text is not shown on this stage (`ShowZoomText` is off) |
| Button `ZoomOutButton` (strip `ViewTools`) | `string.zoom-out-button` | Button | Zoom out (divides the zoom by 1.25, around the middle of the stage) |
| Button `ZoomInButton` (strip `ViewTools`) | `string.zoom-in-button` | Button | Zoom in (multiplies the zoom by 1.25, around the middle of the stage) |
| Button `ResetViewButton` (strip `ViewTools`) | `string.reset-view-button` | Button | Reset view (zoom 100 %, no pan) |
| Button `RotateLeftButton` (added id) | `imgedit.rotate-left-button` | Button | Rotate left |
| Button `RotateRightButton` (added id) | `imgedit.rotate-right-button` | Button | Rotate right |

## Supports (`supports.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/SupportsPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| SelectorBar | `supports.subtabs` | SelectorBar | Shape, Fixed nails (the sub-tabs of the editor, above the rail of fields they switch; the stage beside the rail belongs to the whole editor) |
| SelectorBarItem "Shape" | `supports.tab-shape` | SelectorBarItem | Shape: the stage of the support and the rail of the controls below. Fixed nails has the same layout: the rail beside the stage from a page of 960 px, under it on a narrower page |
| SelectorBarItem "Fixed nails" | `supports.tab-fixed-nails` | SelectorBarItem | Fixed nails. Opening it on a new support saves the support first |
| Stage `SupportStage` | `supports.stage` | Pane | The one stage of the editor, shared by Shape and Fixed nails: the support at scale, filled with its colour, with the support outline, the millimetre rulers, zoom (wheel around the pointer, buttons) and pan (drag of the empty area). On Shape it draws the support alone, read only (the fields set the support), and it is named after the size of the support, `Support 200.0 × 150.0 mm` (`No support outline` while a field is refused). On Fixed nails it adds the nailing area and the nails of the chosen set, and it is named after the position of the set, `Layout x 0.0 mm, y 0.0 mm`. The nailing area of an editable set shows its box with eight handles: a press inside the box moves the area, a handle resizes it, and the fields follow. No zone is drawn |
| Path `SupportFill` (in the stage) | `supports.support-fill` | Path | Name `Support fill`: the support filled with its colour |
| Path `NailingAreaPath` (in the stage) | `supports.nailing-area` | Path | Name `Nail layout shape`: the nailing area of the chosen set, dashed. Fixed nails only: collapsed while the stage has no nailing area |
| Path `NailsPath` (in the stage) | `supports.nails` | Path | Name `Nails`: the nails of the chosen set. Fixed nails only: collapsed while the stage has no nails |
| Image `IntroImage` (introduction of the list) | `supports.intro-image` | Image | A support: a square board, with nails placed in a heart shape and string between them (`ui/assets/exploded-view/overview-support.svg`, shown above the list only) |
| Button `ZoomOutButton` (in the stage) | `supports.zoom-out-button` | Button | Zoom out (divides the zoom by 1.25, around the middle of the stage) |
| Button `ZoomInButton` (in the stage) | `supports.zoom-in-button` | Button | Zoom in (multiplies the zoom by 1.25, around the middle of the stage) |
| Button `ResetViewButton` (in the stage) | `supports.reset-view-button` | Button | Reset view (default zoom, no pan). Another size of the support resets the view too |
| TextBlock `FreeShapeText` | `supports.free-shape-text` | Text | No preview for CSV coordinates: the outline comes from a CSV file. |
| ListView `SupportList` | `supports.support-list` | List | Supports of the project (a click on a row does nothing: Edit and Remove are in the menu of the row) |
| Button "…" of a row | `supports.support<N>-actions-button` | Button | Edit or remove <name of the support> (`<N>` is the identifier of the support; disabled with the reason of `support.3d` as help text for a 3D support) |
| MenuFlyoutItem "Edit…" (row menu, created in code) | `supports.edit-menu-item` | MenuItem | Edit (opens the editor of the support, read-only in a light project) |
| MenuFlyoutItem "Remove" (row menu, created in code) | `supports.remove-menu-item` | MenuItem | Remove (removes the support; the dependents dialog asks first when results or layouts use it; disabled with the reason as help text for a light project or while an operation runs) |
| Button "Add support" | `supports.add-support-button` | Button | Add support, shown as + (opens the shape picker of a new 2D support, `supports.shape-picker`; tooltip Add support) |
| ScrollViewer `PickerScroll` | `supports.shape-picker` | Group | Shape picker of a new support (opened by +, replaces the list while it is open) |
| ItemsControl `ShapeTiles` | `supports.shape-picker-grid` | Group | Shapes of a new support (one tile per shape, in the order of the shape box). Each tile has the Tag `window` and its English shape name as CommandParameter |
| Button tile "Circle" | `supports.shape-circle` | Button | Circle (opens the editor of a new support on this shape) |
| Button tile "Ellipse" | `supports.shape-ellipse` | Button | Ellipse (opens the editor of a new support on this shape) |
| Button tile "Rectangle" | `supports.shape-rectangle` | Button | Rectangle (opens the editor of a new support on this shape) |
| Button tile "Square" | `supports.shape-square` | Button | Square (opens the editor of a new support on this shape) |
| Button tile "Regular polygon" | `supports.shape-regular-polygon` | Button | Regular polygon (opens the editor of a new support on this shape) |
| Button tile "Heart" | `supports.shape-heart` | Button | Heart (opens the editor of a new support on this shape) |
| Button tile "Drop" | `supports.shape-drop` | Button | Drop (opens the editor of a new support on this shape) |
| Button tile "Star" | `supports.shape-star` | Button | Star (opens the editor of a new support on this shape) |
| Button tile "Clover" | `supports.shape-clover` | Button | Clover (opens the editor of a new support on this shape) |
| Button tile "Crescent moon" | `supports.shape-crescent-moon` | Button | Crescent moon (opens the editor of a new support on this shape) |
| Button tile "CSV coordinates" | `supports.shape-csv-coordinates` | Button | CSV coordinates (disabled: its help text is the reason of `support.csv`, not available in this version) |
| TextBox `NameBox` | `supports.name-box` | Edit | Support name (a new support starts with the description of its shape, `ShapeSpec.Description`, e.g. `Rectangle 200 mm`, and the name follows the shape until a name is typed; an emptied box follows it again and is saved as the description) |
| Button `ColourButton` | `supports.colour-button` | Button | Colour (opens the colour picker; the support takes the colour confirmed there; disabled with the reason as help text for a light project). The runner cannot drive the picker: no step sets the colour |
| TextBlock `ColourHex` | `supports.colour-hex-text` | Text | The colour of the support, `#rrggbb` (lower case) |
| InfoBar `ReadOnlyBar` | `supports.read-only-notice` | Group | Read-only notice (added) |
| InfoBar `ProblemBar` | `supports.shape-problem-notice` | Group | Shape problem (added) |
| ShapeConfigPanel `SupportShape` | `supports.support-shape-panel` | Group | Support shape (added) |
| Button "Choose CSV file" | `supports.choose-csv-file-button` | Button | Choose CSV file (disabled with the reason as help text: not available in this version) |
| TextBlock `CsvNameText` | `supports.csv-name-text` | Text | No file chosen |
| RadioButtons "Support type" | `supports.support-type-group` | Group | Support type |
| RadioButtons "Nail side" | `supports.nail-side-group` | Group | Nail side |
| Button "Import mesh" | `supports.import-mesh-button` | Button | Import mesh |
| Expander "Exclusion zones (not implemented)" | `supports.exclusion-zones-section` | Group | Exclusion zones of a support, not implemented: the section is disabled |
| ListView `ZoneList` | `supports.zone-list` | List | Exclusion zones of the support |
| Button "Add zone" | `supports.add-zone-button` | Button | Add zone |
| Button "Remove zone" | `supports.remove-zone-button` | Button | Remove zone |
| ComboBox `ZoneSupportBox` | `supports.zone-support-combo` | ComboBox | Zone support |
| NumberBox `ZoneXBox` | `supports.zone-x-number` | Spinner/Edit | Zone X (mm) |
| NumberBox `ZoneYBox` | `supports.zone-y-number` | Spinner/Edit | Zone Y (mm) |

### Fixed nails sub-tab (`supports.tab-fixed-nails`)

The fixed nail sets of the support, with the controls that create and edit one. A stored set is read only while a String uses it: its shape, sizes and offset are shown and cannot change, and its name can still change. A stored set that no String uses stays editable. Each change of a value computes the nails again in real time, and a successful run stores them. A new set is named by its description (kind, size and offset) until a name is typed. Its note names the Strings that use it (`supports.fixed-set-note-text`).

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox | `supports.fixed-set-combo` | ComboBox | Fixed nail set: the sets of the support, then New fixed nail set while a new set is made. Editable while a set is shown: the text of the box is the name of the set, typed to rename it or to name a new set, stored on Enter or when the box loses focus. Fixed nails opens on the first set. Empty and disabled when the support has no set and + was not pressed: no field is shown until + starts one. Disabled while an operation is pending |
| Button "+" | `supports.fixed-add-set-button` | Button | New fixed nail set: starts a new set with the defaults. Disabled while a new set is shown. The main action, in the accent colour, while the support has no set shown |
| Button "−" | `supports.fixed-remove-set-button` | Button | Delete fixed nail set: deletes the chosen stored set through the dependents dialog, then shows the first set left |
| Expander | `supports.fixed-layout-block` | Group | Layout (the shape, the fill, the placement, Combine with outline): the blocks of the fields of a set are Layout, Size and position, and Nails. One is open at a time, the first when a set is chosen. A field of a closed block is not shown |
| Expander | `supports.fixed-size-block` | Group | Size and position (the grid spacing, the shape panel with its sizes and options, X and Y): the second block of the fields of a set |
| Expander | `supports.fixed-nails-block` | Group | Nails (the maximum number of nails, the diameter and the minimum distance): the third block of the fields of a set |
| ComboBox | `supports.fixed-area-combo` | ComboBox | Nailing area shape (labelled Shape in the Layout block): the eleven shapes, CSV coordinates disabled with its reason |
| NumberBox | `supports.fixed-area-diameter-number`, `supports.fixed-area-side-number`, `supports.fixed-area-width-number`, `supports.fixed-area-height-number`, `supports.fixed-area-corner-number`, `supports.fixed-area-sides-number`, `supports.fixed-area-points-number`, `supports.fixed-area-inner-number`, `supports.fixed-area-petals-number`, `supports.fixed-area-petal-width-number`, `supports.fixed-area-crescent-number`, `supports.fixed-area-offset-number`, `supports.fixed-area-exponent-number` | Spinner/Edit | The sizes and details of the nailing area, the fields of the shape panel of the Shape sub-tab with the prefix `supports.fixed-area-` |
| NumberBox | `supports.fixed-area-offset-x-number`, `supports.fixed-area-offset-y-number` | NumberBox | Nailing area x and Nailing area y in millimetres (labelled X (mm) and Y (mm)) |
| ComboBox | `supports.fixed-fill-combo` | ComboBox | Fill: Outline, Interior (grid spacing shown for Interior), under the shape. Hidden on a set that a String uses |
| ComboBox | `supports.fixed-placement-combo` | ComboBox | Placement (labelled Placement), under the Fill: Delaunay, Grid. Shown for Interior only, Delaunay for a new set, Grid for a stored set without it. Hidden on a set that a String uses |
| CheckBox | `supports.fixed-outline-check` | CheckBox | Combine with outline, under the Placement: shown for Interior only, checked for a new set, unchecked for a stored set without it. Hidden on a set that a String uses |
| NumberBox | `supports.fixed-count-number`, `supports.fixed-diameter-number`, `supports.fixed-min-distance-number` | NumberBox | Maximum number of nails (whole number from 5 to 100,000, default 500), Nail diameter in millimetres (labelled Diameter (mm)), Minimum distance in millimetres (labelled Minimum distance (mm), default 10 mm, help text: the smallest distance between the centres of two nails, and between a nail centre and the edge of the support) |
| TextBlock (live region, Assertive) | `supports.fixed-refusal-text` | Text | Reason of a refused run or a refused rename or deletion, under the rail |
| TextBlock | `supports.fixed-set-note-text` | Text | The Strings that use the stored set |
| Panel | `supports.fixed-nails-panel` | Pane | The content of the Fixed nails sub-tab |
| Panel | `supports.fixed-area-shape-panel` | Pane | The shape panel of the nailing area, with the fields `supports.fixed-area-<field>` (the ids above) |
| NumberBox | `supports.fixed-grid-spacing-number` | Spinner/Edit | Grid spacing, shown for the Interior fill |
| TextBlock | `supports.fixed-reason-text` | Text | The reason the nails are not computed (a value is missing or refused), hidden when there is none |
| ComboBoxItem | `supports.fixed-shape-<shape>` | ComboBoxItem | The shape's name, one item per nailing area shape. The CSV coordinates item is disabled with its reason |
| ComboBoxItem | `supports.fixed-fill-outline`, `supports.fixed-fill-interior` | ComboBoxItem | Outline, Interior (the interior fill) |
| ComboBoxItem | `supports.fixed-placement-delaunay`, `supports.fixed-placement-grid` | ComboBoxItem | Delaunay, Grid (the interior placement) |
| TextBlock (live region, Polite) | `supports.fixed-report-text` | Text | Report of the last successful run: the nails placed and missing, with the reason. Hidden until a run reports |
| CheckBox "Show fixed nail area" | `supports.fixed-show-area-check` | CheckBox | Show fixed nail area, under the stage: checked by default. A cleared box stops the drawing of the nailing area and its handles. Shown on Fixed nails only. A view option, not stored |
| CheckBox "Show nails" | `supports.fixed-show-nails-check` | CheckBox | Show nails, under the stage: checked by default. A cleared box stops the drawing of the nails. Shown on Fixed nails only. A view option, not stored |
| CheckBox "Enlarge nails" | `supports.fixed-enlarge-nails-check` | CheckBox | Enlarge nails, under the stage: checked by default, so each nail is drawn at least 5 px across. Cleared, the nails are drawn at their real size. Shown on Fixed nails only. A view option, not stored |

## Spools (`spools.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/SpoolsPage.xaml`. The opacity of a spool is set on the Parameters sub-tab of the String tab (`string.opacity-number`).

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Image `SpoolsIntroImage` (introduction of the list) | `spools.intro-image` | Image | The exploded view of the spool layer, the reel of the spool (`ui/assets/exploded-view/overview-spool.svg`) |
| TextBlock `EditorTitle` | `spools.editor-title-text` | Text | name of the spool being edited; empty for a new spool |
| ListView `SpoolList` | `spools.spool-list` | List | Spools (a click on a row does nothing: Edit and Delete are in the menu of the row) |
| Button "..." of a row | `spools.spool<N>-actions-button` | Button | Edit or delete <name of the spool> (`<N>` is the identifier of the spool; opens the menu below; disabled with the reason as help text when the project is light or an operation is running) |
| MenuFlyoutItem "Edit..." (row menu, created in code) | `spools.edit-menu-item` | MenuItem | Edit (opens the editor of the spool) |
| MenuFlyoutItem "Delete" (row menu, created in code) | `spools.delete-menu-item` | MenuItem | Delete (removes the spool; the dependents dialog asks first when results were computed with it) |
| Button "+" (tooltip "Add spool") | `spools.add-spool-button` | Button | Add spool |
| TextBox `NameBox` | `spools.name-box` | Edit | Spool name |
| Button `ColourButton` | `spools.colour-button` | Button | Colour |
| TextBlock `ColourHex` | `spools.colour-hex-text` | Text | text shown |
| NumberBox `DiameterBox` | `spools.diameter-number` | Spinner/Edit | Spool diameter (mm), its spin buttons step by 0.1 mm |
| NumberBox `LengthBox` | `spools.length-number` | Spinner/Edit | Spool length (m) |
| Button `SaveButton` ("OK"; tooltip "Add spool" for a new spool) | `spools.save-spool-button` | Button | Save spool (Add spool for a new spool) |

## Network (`network.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/NetworkPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| RadioButtons `LocationRadios` | `network.location-group` | Group | Computation location |
| RadioButton "This device" | `network.this-device-radio` | RadioButton | This device |
| RadioButton "A remote server" | `network.a-remote-server-radio` | RadioButton | A remote server |
| TextBox "Server address" | `network.server-address-box` | Edit | Server address |
| Button "Connect" | `network.connect-button` | Button | Connect |
| Button "Disconnect" | `network.disconnect-button` | Button | Disconnect |
| ToggleSwitch "Remote TLS" | `network.remote-tls-toggle` | Toggle | Remote TLS |

## String (`string.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/StringPage.xaml`, with `StringPage*.cs`. The String tab replaces the Nails and Compute path pages (spec 014, contracts/ui.md section 4). Its ids are new: the controls of the former Compute path page keep their names under `string.`.

### Page

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBlock (live region, Assertive) | `string.refusal-text` | Text | The reason of a refused action on the page, empty when there is none |

### List

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Image (introduction of the list) | `string.intro-image` | Image | The exploded view of the string layer (`ui/assets/exploded-view/overview-strings.svg`) |
| Button "+" of the list | `string.add-button` | Button | Add String (opens the editor on a new String) |
| ListView | `string.string-list` | List | Strings (name, support, image) |
| Button "…" of a row | `string.string<N>-actions-button` | Button | Edit or delete <name of the String> (`<N>` is the identifier of the String. It opens the menu below) |
| MenuFlyoutItem "Edit…" (row menu, created in code) | `string.string<N>-edit-menu-item` | MenuItem | Edit (opens the editor of the String, as a click on the row does) |
| MenuFlyoutItem "Delete" (row menu, created in code) | `string.string<N>-delete-menu-item` | MenuItem | Delete (removes the String and keeps its saved results) |

### Editor

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| SelectorBar | `string.subtabs` | SelectorBar | Data, Parameters, Run |
| SelectorBarItem "Data" | `string.tab-data` | SelectorBarItem | Data |
| SelectorBarItem "Parameters" | `string.tab-parameters` | SelectorBarItem | Parameters |
| SelectorBarItem "Run" | `string.tab-run` | SelectorBarItem | Run |

### Data sub-tab

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBox | `string.name-box` | Edit | Name of the String (unique in the project). Renaming a String is done here |
| ComboBox | `string.support-combo` | ComboBox | Support. The nail sets do not disable it. A change of support chooses the nail source that the new support gives: its only fixed nail set, or else the anchored set of the image |
| ComboBox | `string.fixed-set-combo` | ComboBox | Fixed nail set: the layouts of the support, and No nails. Disabled when the support has no fixed nail set, or when the image is solid shapes (a solid shape image takes an anchored set), with the reason as placeholder and help text. No nails is enabled when the image is not solid shapes and has anchored sets. An anchored set of a photograph does not disable it: the String page shows the nail choice rules instead |
| ComboBox | `string.anchored-set-combo` | ComboBox | Anchored nail set: the anchored sets of the image, by name, and No nails, under the title "Anchored nails". Always shown. Disabled when the image has no anchored set, with the reason as placeholder and help text. No nails is enabled when the image is not solid shapes and the support has fixed nail sets |
| TextBlock | `string.nail-problem-text` | Text | The reason the nail source cannot be saved, under the nail dropdowns. Collapsed when there is none |
| ComboBox | `string.image-combo` | ComboBox | Image, each entry as its name then its type ("Portrait, Photograph", spec 012 FR-006). The nail sets do not disable it. A change of image chooses the nail source that the new image gives: a solid shape image takes its anchored set |
| NumberBox | `string.image-x-number`, `string.image-y-number` | NumberBox | Image x and Image y in millimetres, from the centre of the support |
| Slider | `string.size-slider` | Slider | Size in percent (10 to 300, default 100) |
| Button | `string.reset-placement-button` | Button | Reset position and size (0, 0, 100) |
| ListView | `string.spool-list` | List | Spools of the String (multiple selection) |
| Stage | `string.stage` | Pane | The one stage of the String, on every sub-tab: the support outline, the image as customised and placed, the nails of the chosen fixed nail set, or the anchored nails of the image (drawn while Show nails is checked, updated at each change), and the strings of the job (listed under Parameters). Rulers, zoom, pan and the image handles. Zoom buttons: `string.zoom-in-button`, `string.zoom-out-button`, `string.reset-view-button` (see the imgedit section). A click on the drawing of the path opens the path viewer, once the job is finished |
| CheckBox "Show strings" | `string.show-strings-check` | CheckBox | Shows or hides the strings over the image, to check them against the original image. Checked by default, disabled when there is no path, not stored |
| CheckBox "Show nails" | `string.show-nails-check` | CheckBox | Shows or hides the nails on the stage (the fixed nail set or the anchored nails). Checked by default, not stored |
| CheckBox "Show image" | `string.show-image-check` | CheckBox | Shows or hides the image on the stage, to see the strings better. Checked by default, not stored |

### Parameters sub-tab

Every parameter of the former Compute path page, with the same members, ranges and defaults. Its ids are renamed from `compute.` to `string.` (for example `string.lines-number`). A String without a line count or a maximum length shows the values of `loomora_jobs_string_defaults`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBox `ResultNameBox` | `string.result-name-box` | Edit | Name of the result |
| ListView `SpoolPicker` | `string.spool-list` | List | Spools of the job |
| NumberBox `OpacityBox` | `string.opacity-number` | Spinner/Edit | Opacity (of the first spool chosen, the spool of the job; shown only while a spool is chosen; a valid value is saved in that spool at once, with the dependents dialog when results use it) |
| TextBlock `JobText` | `string.job-text` | Text | Job summary |
| TextBlock `ReadyText` | `string.ready-text` | Text | The reason Start is disabled, when the String is not ready (its text is its accessible name) |
| Button `StartButton` | `string.start-button` | Button | Start, or Stop while a run is in progress: the same button (see the Run sub-tab) |
| Canvas `PathStrings` (child of the stage, the strings of the job) | `string.path-strings` | Pane | Name: `Path strings, spool colour <#rrggbb>, opacity <n>, lines shown <n>`. The layer slider sets the lines shown |
| Path `SupportFill` (child of the stage, the support background) | `string.support-fill` | Path | Name `Support fill`. Drawn in layout mode only |
| Path `NailingAreaPath`, Path `NailsPath` (children of the stage) | `string.nailing-area`, `string.nails` | Path | Names `Nail layout shape` and `Nails`: the nailing area, in layout mode only, and the nails of the chosen fixed nail set, drawn on every sub-tab while Show nails is checked. Each is collapsed while the stage has none |
| Grid `PathViewer` (overlay of the shell window) | `string.path-viewer` | Pane | Path viewer: 90 % of the window's width and height, centred. Shown by a click on the drawing of the path in the stage, hidden by its close button |
| Image `PathViewerImage` (in the viewer) | `string.path-viewer-image` | Image | The drawing of the path at its computation size (the canvas of the job, 0.5, 1 or 2 px per string), 1 px per canvas pixel; name: `Path drawing at computation size, W x H px`; the pointer's position across the viewer chooses the part of the drawing at its centre (the middle of the viewer shows the middle of the drawing) |
| Button `PathViewerCloseButton` (in the viewer) | `string.path-viewer-close-button` | Button | Close the path viewer |
| Button `PathViewerDownloadButton` (in the viewer) | `string.path-viewer-download-button` | Button | Save the drawing at its computation size as a PNG |
| Slider `LayerSlider` | `string.layer-slider` | Slider | Layer |
| TextBlock `VectorFillText` | `string.vector-fill-text` | Text | The fill comes from the motif of the anchored nail set: <pattern>. |
| Expander `PhotoPanel` | `string.algorithm-section` | Group | Algorithm |
| ComboBox `AlgorithmBox` | `string.algorithm-combo` | ComboBox | Algorithm |
| Expander `AlgorithmParamsPanel` | `string.algorithm-parameters-section` | Group | Algorithm parameters |
| TextBlock `GreedyParamsHint` | `string.greedy-params-hint-text` | Text | Greedy has no extra parameter. |
| NumberBox "Regularisation lambda" | `string.regularisation-lambda-number` | Spinner/Edit | Regularisation lambda |
| CheckBox "Non-negative least squares" | `string.non-negative-least-squares-check` | CheckBox | Non-negative least squares |
| RadioButtons "Metaheuristic variant" | `string.metaheuristic-variant-group` | Group | Metaheuristic variant |
| RadioButton "Genetic algorithm" | `string.genetic-algorithm-radio` | RadioButton | Genetic algorithm (added) |
| RadioButton "Simulated annealing" | `string.simulated-annealing-radio` | RadioButton | Simulated annealing (added) |
| NumberBox "Iterations" | `string.iterations-number` | Spinner/Edit | Iterations |
| NumberBox `SeedBox` | `string.seed-number` | Spinner/Edit | Seed |
| TextBlock `ProblemText` | `string.problem-text` | Text | The problem message, read from its text (no accessible name) |
| TextBlock `NotSavedText`, shows "Saved in the project: the image type, the image, the support, the nail layout, the spools, the opacity of the first spool chosen (in that spool), the name of the result, the fill pattern and its parameters, the algorithm and its parameters, the seed, the comparison of the weaving orders, the number of lines, the maximum string length, the error threshold, the start nail, the string diameter, the contrast, the resolution and the engine." | `string.not-saved-text` | Text | What is saved |
| Expander "Weaving and limits" | `string.weaving-and-limits-section` | Group | Weaving and limits |
| NumberBox `LinesBox` | `string.lines-number` | Spinner/Edit | Number of lines |
| NumberBox `MaxLengthBox` | `string.maximum-string-length-number` | Spinner/Edit | Maximum string length (m) |
| NumberBox `ErrorThresholdBox` | `string.error-threshold-number` | Spinner/Edit | Error threshold (%) |
| NumberBox `StartNailBox` | `string.start-nail-number` | Spinner/Edit | Start nail |
| CheckBox `CompareCheck` | `string.compare-check` | CheckBox | Compare sequential and interleaved. Disabled: the comparison is planned |
| RadioButtons "Weaving strategy" | `string.weaving-group` | Group | Weaving strategy, in the Weaving and limits section. Shown only when the String has two or more spools |
| RadioButton "Sequential" | `string.sequential-radio` | RadioButton | Sequential: the spools are computed one after the other |
| RadioButton "Interleaved" | `string.interleaved-radio` | RadioButton | Interleaved: after each nail, the spool that lowers the error most pulls its string to the next nail |
| Expander "Quality and engine" | `string.quality-and-engine-section` | Group | Quality and engine |
| TextBlock `StringDiameterText` | `string.string-diameter-text` | Text | The diameter of each chosen spool, as "name: diameter mm" (its text is its accessible name) |
| ComboBox `ResolutionBox` | `string.resolution-combo` | ComboBox | Resolution |
| ComboBox `EngineBox` | `string.engine-combo` | ComboBox | Engine |
| TextBlock `EngineText` | `string.engine-text` | Text | The engine line it shows (its text is its accessible name) |

### Run sub-tab

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBox | `string.result-name-box` | Edit | Name of the result |
| Button | `string.start-button` | Button | Start, or Stop while a run is in progress: one button whose text and automation name change. Start saves the String, then starts the run. The text reads Stop from the moment the click starts the run, before the nail rules are saved. Start is disabled with the reason of the first missing item, as its help text |
| TextBlock (live region, Polite) | `string.run-status-text` | Text | The status line of the run, for the String the job belongs to: the failure, else why the run ended (Line limit reached, String limit reached, Error threshold reached, No line improves the image, Stopped by you), then whether a stopped run is saved (The computation is not saved.). Empty while a run is in progress and when there is none |
| StackPanel | `string.progress-panel` | Pane | Computation progress: the texts below |
| TextBlock (live region, Polite) | `string.progress-phase` | Text | The phase of the run |
| TextBlock | `string.progress-lines` | Text | `Lines: <n>` |
| TextBlock | `string.progress-length` | Text | `String used: <n> mm` |
| TextBlock | `string.progress-error` | Text | `Error: <n> %` |
| TextBlock (live region, Polite) | `string.progress-reason` | Text | The reason the run stopped or failed, empty when there is none |
| TextBlock (live region, Polite) | `string.progress-level` | Text | The notice "Lower resolution used: memory is limited", shown when the run uses a lower resolution than requested, empty otherwise (name: Resolution used) |
| TextBlock | `string.anchored-count-text` | Text | Nails placed: <n> of <max>, under the stage check boxes, once the placement ends (anchored nails only) |

## Workshop (`workshop.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/WorkshopPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ListView `InProgressList` | `workshop.in-progress-list` | List | Paths in progress |
| ListView `AvailableList` | `workshop.available-list` | List | Available results |
| Button `BackButton` | `workshop.back-button` | Button | Back to the paths |
| TextBlock `PathTitle` | `workshop.path-title-text` | Text | text shown |
| TextBlock `CurrentNailText` | `workshop.current-nail-text` | Text | text shown |
| TextBlock `NextNailText` | `workshop.next-nail-text` | Text | text shown |
| TextBlock `StepLineText` | `workshop.step-line-text` | Text | the line of the current step, from `loomora_workshop_describe` in the winding convention of Settings (announced politely) |
| TextBlock `SpoolHintText` | `workshop.spool-hint-text` | Text | the spool and the stored rotation of the current step |
| NailImage `WholeImage` | `workshop.whole-image` | Image | Whole support with the current nail |
| TextBlock `ZoomCaption` | `workshop.zoom-caption-text` | Text | text shown |
| NailImage `ZoomImage` | `workshop.zoom-image` | Image | Zoom on the current nail |
| ProgressBar `StepProgress` | `workshop.step-progress` | ProgressBar | Workshop progress |
| TextBlock `StepText` | `workshop.step-text` | Text | text shown |
| ProgressBar `LengthProgress` | `workshop.length-progress` | ProgressBar | Length of string consumed |
| TextBlock `LengthText` | `workshop.length-text` | Text | text shown |
| Button `PreviousButton` | `workshop.previous-nail-button` | Button | Previous nail |
| Button `NextButton` | `workshop.next-nail-button` | Button | Next nail |
| Button `RepeatButton` | `workshop.repeat-button` | Button | Repeat |
| Button `LostButton` | `workshop.lost-button` | Button | I am lost |
| TextBlock `RepeatText` | `workshop.repeat-text` | Text | text shown |
| Button `AddBookmarkButton` | `workshop.add-bookmark-button` | Button | Add bookmark at the current step |
| TextBlock `BookmarkStatus` | `workshop.bookmark-status-text` | Text | text shown |
| TextBlock `NoBookmarksText` | `workshop.no-bookmarks-text` | Text | No bookmark yet. |
| ListView `BookmarkList` | `workshop.bookmark-list` | List | Bookmarks |
| Expander "Mode and pace" | `workshop.mode-and-pace-section` | Group | Mode and pace |
| RadioButtons `ModeButtons` | `workshop.mode-group` | Group | Mode |
| RadioButton "Manual mode" | `workshop.manual-mode-radio` | RadioButton | Manual mode |
| RadioButton "Automatic mode" | `workshop.automatic-mode-radio` | RadioButton | Automatic mode |
| RadioButton `VoiceRadio` | `workshop.voice-mode-radio` | RadioButton | Voice mode |
| TextBlock `VoiceReasonText` | `workshop.voice-reason-text` | Text | text shown |
| TextBlock `ModeText` | `workshop.mode-text` | Text | Mode: manual. Press Next nail or Space to advance. |
| Slider `PaceSlider` | `workshop.pace-slider` | Slider | Pace in seconds per nail |
| ToggleSwitch `PulseSwitch` | `workshop.pulse-toggle` | Toggle | Visual pulse on each nail |
| Button (one per row of the in progress list, in the template) | `workshop.result<N>-continue-button`, N the result id | Button | Continue <name> (added; opens the player on the path at the step saved in its progress record) |
| Button (one per row of the available list, in the template) | `workshop.result<N>-start-button`, N the result id | Button | Start a new path from <name> (added; opens the player at step 1, or at the saved step when a progress record exists) |
| Button (one per row, in the template) | `workshop.result<N>-actions-button`, N the result id | Button | Rename or delete <name> (same menu and states as on the Transfer page; the results on a 3D frame are not listed here) |

The "I am lost" wizard (`unweave.`) is a ContentDialog built in `ui/modern/windows-winui3/Prototype/WorkshopDialogs.cs`. It uses the `unweave.` prefix of the scenario `tests/ui/scenarios/workshop-progress.json`, not `workshop.lost-`. Its stages show one input at a time; the groups of the stages not shown are collapsed.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBlock (prompt of the stage) | `unweave.prompt-text` | Text | text shown |
| RadioButtons "Spool of the last nail" (interleaved results only) | `unweave.spool-group` | Group | Spool of the last nail |
| NumberBox "Nail number" | `unweave.nail-number` | NumberBox | Nail number |
| RadioButtons "Winding direction, seen from the tip" | `unweave.direction-group` | Group | Winding direction, seen from the tip |
| RadioButtons "Step you are at" (when several steps are left) | `unweave.pick-group` | Group | Step you are at |
| TextBlock (notice of the stage) | `unweave.notice-text` | Text | text shown |
| TextBlock (result: the step found) | `unweave.result-text` | Text | text shown |
| Button "Next" (named by its text in the dialog) | `unweave.next-button` | Button | Next |
| Button "Resume here" (named by its text in the dialog) | `unweave.resume-button` | Button | Resume here |
| Button "Cancel" (named by its text in the dialog) | `unweave.cancel-button` | Button | Cancel |

## Nail positioning (`positioning.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/PositioningPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox "Nail layout" | `nails-positioning-layout-combo` | ComboBox | Nail layout (the layout of the first result when none is chosen) |
| Button "Nail template" | `positioning.nail-template-button` | Button | Nail template |
| Button "Nail plan" | `positioning.nail-plan-button` | Button | Nail plan (opens the view of the nail plan) |
| Button "Nail files" | `positioning.nail-files-button` | Button | Nail files |
| Button "Augmented reality" | `positioning.augmented-reality-button` | Button | Augmented reality |
| Button "Back to Nail positioning" | `positioning.template-back-button` | Button | Back to Nail positioning |
| RadioButtons `OutputRadios` | `positioning.output-group` | Group | Template output |
| RadioButton "PDF file" | `positioning.pdf-file-radio` | RadioButton | PDF file |
| RadioButton "Local printer" | `positioning.local-printer-radio` | RadioButton | Local printer |
| ComboBox `PrinterBox` | `positioning.printer-combo` | ComboBox | Printer |
| ComboBox "Tiling paper size" | `positioning.tiling-paper-size-combo` | ComboBox | Tiling paper size |
| TextBox "Overlap in millimetres" | `positioning.overlap-in-millimetres-box` | Edit | Overlap in millimetres |
| NumberBox `MarginBox` | `positioning.margin-box` | Spinner/Edit | Print margin in millimetres |
| CheckBox "Registration marks" | `positioning.registration-marks-check` | CheckBox | Registration marks |
| Button `TemplateButton` | `positioning.template-export-button` | Button | Export PDF… |
| Button "Back to Nail positioning" | `positioning.nail-files-back-button` | Button | Back to Nail positioning |
| RadioButtons `NailFileRadios` | `positioning.nail-file-group` | Group | Nail file |
| RadioButton "CSV" | `positioning.csv-radio` | RadioButton | CSV |
| RadioButton "JSON" | `positioning.json-radio` | RadioButton | JSON |
| RadioButton "DXF" | `positioning.dxf-radio` | RadioButton | DXF |
| RadioButton "SVG" | `positioning.svg-radio` | RadioButton | SVG |
| RadioButton "Drilling G-code" | `positioning.drilling-g-code-radio` | RadioButton | Drilling G-code |
| TextBox `NailFeedBox` | `positioning.nail-feed-box` | Edit | Feed rate |
| Button "Export nail file" | `positioning.export-nail-file-button` | Button | Export nail file |
| Button "Back to Nail positioning" (nail plan view) | `positioning.plan-back-button` | Button | Back to Nail positioning |
| ComboBox "Paper of the nail plan" | `positioning.plan-paper-combo` | ComboBox | Paper of the nail plan: A4 (selected by default) or A3 |
| Button "Export nail plan (PDF)" | `positioning.export-plan-button` | Button | Export nail plan (PDF). Enabled when the chosen layout has nails and the project can be exported; a disabled button gives its reason as help text |
| TextBlock (live region, Polite, Assertive for a refusal or a failure) | `positioning.export-plan-status-text` | Text | Outcome of the last export: progress, success, a refusal or a failure. Refusals and failures give their reason, what stayed unchanged and the next step |
| Button "Back to Nail positioning" | `positioning.ar-back-button` | Button | Back to Nail positioning |
| InfoBar "Planned notice" | `positioning.planned-notice` | Group | Planned notice |
| TextBox "Marker side, millimetres" | `positioning.marker-side-millimetres-box` | Edit | Marker side, millimetres |
| TextBox "Marker sheet margin, millimetres" | `positioning.marker-sheet-margin-millimetres-box` | Edit | Marker sheet margin, millimetres |
| TextBox "Placement tolerance, millimetres" | `positioning.placement-tolerance-millimetres-box` | Edit | Placement tolerance, millimetres |
| Button "Export marker sheet" | `positioning.export-marker-sheet-button` | Button | Export marker sheet |
| Button "Start placement session" | `positioning.start-placement-session-button` | Button | Start placement session |

## Path export (`path-export.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/PathExportPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox `PathBox` | `path-export.path-combo` | ComboBox | Path to export |
| Button "Text or CSV list" | `path-export.text-or-csv-list-button` | Button | Text or CSV list |
| Button "Illustrated data sheet" | `path-export.illustrated-data-sheet-button` | Button | Illustrated data sheet |
| TextBox "Safety margin in percent" | `path-export.safety-margin-in-percent-box` | Edit | Safety margin in percent |
| RadioButtons `MachineFileRadios` | `path-export.machine-file-group` | Group | Machine file |
| RadioButton "Weaving G-code" | `path-export.weaving-g-code-radio` | RadioButton | Weaving G-code |
| RadioButton "Structured SVG" | `path-export.structured-svg-radio` | RadioButton | Structured SVG |
| RadioButton "Machine JSON" | `path-export.machine-json-radio` | RadioButton | Machine JSON |
| RadioButton "Machine CSV" | `path-export.machine-csv-radio` | RadioButton | Machine CSV |
| TextBox `FeedRateBox` | `path-export.feed-rate-box` | Edit | Feed rate |
| Button "Export machine file" | `path-export.export-machine-file-button` | Button | Export machine file |

## Transfer (`transfer.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/TransferPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| RadioButtons `ProfileRadios` | `transfer.profile-group` | Group | Export profile |
| ListView `ResultList` | `transfer.result-list` | List | Results to send |
| TextBlock `QrText` | `transfer.qr-text` | Text | QR code placeholder |
| TextBlock `ResultsText` | `transfer.results-text` | Text | Results in the pairing |
| ListView `ConnectedList` | `transfer.connected-list` | List | Connected devices |
| Expander "Bluetooth" | `transfer.bluetooth-section` | Group | Bluetooth |
| Button "Scan for Bluetooth devices" | `transfer.scan-for-bluetooth-devices-button` | Button | Scan for Bluetooth devices |
| ListView `BluetoothList` | `transfer.bluetooth-list` | List | Bluetooth devices |
| Button `SendButton` | `transfer.send-selected-results-button` | Button | Send selected results |
| ProgressBar "Bluetooth transfer progress" | `transfer.bluetooth-transfer-progress` | ProgressBar | Bluetooth transfer progress |
| Expander "Export options" (on the Transfer page) | `transfer.export-options-section` | Group | Export options |
| RadioButtons "Save as profile" (moved) | `transfer.export-profile-group` | Group | Save as profile |
| RadioButton "Full profile" (moved) | `transfer.full-profile-radio` | RadioButton | Full profile |
| RadioButton "Light profile" (moved) | `transfer.light-profile-radio` | RadioButton | Light profile |
| RadioButtons "Results to save" (moved) | `transfer.results-to-save-group` | Group | Results to save |
| RadioButton "All results" (moved) | `transfer.all-results-radio` | RadioButton | All results |
| RadioButton "Selected results" (moved) | `transfer.selected-results-radio` | RadioButton | Selected results |
| ListView (on the Transfer page, "Results of the project") | `transfer.results-list` | List | Results of the project (one row per result) |
| Button in each row (moved) | `transfer.result<N>-actions-button`, N the result id | Button | Rename or delete <name> |
| CheckBox (one per result, built by the page) | `transfer.result<N>-check`, N the result id | CheckBox | Include Result <N> (shown with Selected results) |
| TextBlock (moved) | `transfer.no-results-text` | Text | The project has no result to export. |
| Button "Export…" (moved) | `transfer.export-button` | Button | Export (disabled, with the reason as help text, while the project has no saved file, has unsaved changes or the session is busy) |
| TextBlock (moved) | `transfer.export-hint-text` | Text | the reason Export is disabled (empty when it can run) |
| TextBlock (new) | `transfer.export-report-text` | Text | the report of the last export: where it went and with what (announced politely) |
| ItemsControl (new) | `transfer.export-warnings-list` | List | Export warnings (added; shown only with a warning) |

The Results and Export options are on the Transfer page. The Transfer item is not available in this version, so these controls cannot be reached yet.
Overlap, not merged: the "Export profile" group (`transfer.profile-group`) and the "Results to send" list (`transfer.result-list`) are the controls of this page that already existed; the moved "Save as profile" group and "Results of the project" list are next to them.

## Settings (`settings.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/SettingsPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox "Language" | `settings.language-combo` | ComboBox | Language (disabled, its reason is the help text) |
| TextBlock `LanguageReasonText` | `settings.language-reason-text` | Text | the reason Language is disabled |
| RadioButtons "Theme" | `settings.theme-group` | Group | Theme |
| RadioButton "Follow Windows (default)" | `settings.follow-windows-radio` | RadioButton | Follow Windows (default) |
| RadioButton "Light theme" | `settings.light-theme-radio` | RadioButton | Light theme |
| RadioButton "Dark theme" | `settings.dark-theme-radio` | RadioButton | Dark theme |
| Button `RegisterFilesButton` | `settings.register-files-button` | Button | Register .loomora files |
| TextBlock `RegistrationText` | `settings.register-files-text` | Text | (its text: whether the files are registered) |
| Expander "Workshop" | `settings.workshop-section` | Group | Workshop |
| RadioButtons "Winding direction" | `settings.winding-direction-group` | Group | Winding direction |
| RadioButton "Relative to travel" | `settings.relative-to-travel-radio` | RadioButton | Relative to travel |
| RadioButton "Dial" | `settings.dial-radio` | RadioButton | Dial |
| RadioButton "Technical: CW or CCW" | `settings.technical-cw-or-ccw-radio` | RadioButton | Technical: CW or CCW |
| ToggleSwitch "Pace beep" | `settings.pace-beep-toggle` | Toggle | Pace beep |
| ToggleSwitch "Visual pulse on each step" | `settings.visual-pulse-on-each-step-toggle` | Toggle | Visual pulse on each step |
| ToggleSwitch "Voice" | `settings.voice-toggle` | Toggle | Voice (disabled, its reason is the help text) |
| TextBlock `VoiceReasonText` | `settings.voice-reason-text` | Text | the reason Voice is disabled |
| Expander "Keyboard shortcuts" | `settings.keyboard-shortcuts-section` | Group | Keyboard shortcuts |
| TextBlock `UnavailableHeading` | `settings.unavailable-heading` | Text | Features not available here |
| ListView `UnavailableList` | `settings.unavailable-features-list` | List | Features not available here (one row per feature of `Session/Unavailable.cs`, two cells: its location, then its reason) |

## Shape configuration panel (`shape.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/ShapeConfigPanel.xaml`. A user control hosted by the Shape sub-tab of the Supports page (`supports.support-shape-panel`) and by the Fixed nails sub-tab (with its shape box hidden). On the Shape sub-tab its ids keep the `shape.` prefix. On the Fixed nails sub-tab the same fields take the prefix `supports.fixed-area-` (section Fixed nails sub-tab), so that every id stays unique.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox `ShapeBox` | `shape.shape-combo` | ComboBox | Shape on the Supports page for an existing support (hidden for a new support: its shape comes from the picker, and on the Fixed nails sub-tab, where the Nailing area dropdown chooses it), the label of the box (a text on its left when the options column is wide, above the box when it is narrow), set by the page. Each item shows a pictogram and its shape name, which is the accessible name of the item |
| TextBlock `FreeShapeHint` | `shape.free-shape-hint-text` | Text | text shown (Coordinates come from a CSV file (x, y in mm).) |
| NumberBox `WidthBox` | `shape.width-number` | Spinner/Edit | Width (mm): Rectangle, Ellipse, Heart, Drop, Clover |
| NumberBox `HeightBox` | `shape.height-number` | Spinner/Edit | Height (mm): Rectangle, Ellipse, Heart, Drop, Clover |
| NumberBox `DiameterBox` | `shape.diameter-number` | Spinner/Edit | Diameter (mm): Circle, Regular polygon, Star, Crescent moon (one size: the width and the height) |
| NumberBox `SideBox` | `shape.side-number` | Spinner/Edit | Side (mm): Square (one size: the width and the height) |
| NumberBox `SidesBox` | `shape.sides-number` | Spinner/Edit | Sides |
| NumberBox `PointsBox` | `shape.points-number` | Spinner/Edit | Points |
| NumberBox `InnerBox` | `shape.inner-number` | Spinner/Edit | Inner radius (%) |
| NumberBox `PetalsBox` | `shape.petals-number` | Spinner/Edit | Petals (3 to 20) |
| NumberBox `PetalWidthBox` | `shape.petal-width-number` | Spinner/Edit | Petal width (%, 1 to 100). Empty: the petals keep the default width for their number, shown as the placeholder |
| Button `ClearPetalWidthButton` (×, beside the field) | `shape.petal-width-clear-button` | Button | Clear petal width (empties the field; enabled while the field holds a value) |
| NumberBox `CrescentBox` | `shape.crescent-number` | Spinner/Edit | Circle radius (%) |
| NumberBox `OffsetBox` | `shape.offset-number` | Spinner/Edit | Circle offset (%) |
| NumberBox `CornerBox` | `shape.corner-number` | Spinner/Edit | Corner radius (%) |
| NumberBox `ExponentBox` | `shape.exponent-number` | Spinner/Edit | Exponent m |

A number field that holds a value out of range has a 2 px frame in the error colour (`SystemFillColorCriticalBrush`) and its message (for example `Corner radius (%): must be from 0 to 50`) as its help text; the shape problem notice of the Supports page shows the same message. Such a value is not taken: the shape keeps its last valid values, and OK does not save. The bounds are in `Prototype/ShapeFieldRules.cs` and `Prototype/FieldRules.cs`; every number field of the pages works this way (`Prototype/FieldGate.cs`).

## Result menu and rename dialog (`result-menu.`)

Source: `ui/modern/windows-winui3/Prototype/ResultRowSource.cs` (the menu a result row opens with its `transfer.result<N>-actions-button` (Transfer) or `workshop.result<N>-actions-button`) and `WorkshopDialogs.cs` (the rename dialog). Created in code: the menu items exist while the menu is open, the box while the rename dialog is open. A test sets the box first, then answers the dialog with `answer` "Rename".

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| MenuFlyoutItem "Rename" | `result-menu.rename-menu-item` | MenuItem | Rename |
| MenuFlyoutItem "Delete" | `result-menu.delete-menu-item` | MenuItem | Delete (its confirmation is a dialog: `answer` "Delete") |
| TextBox in the rename dialog | `result-menu.new-name-box` | Edit | New name of the result |

## Unsaved prompt (`unsaved.`)

Source: `ui/modern/windows-winui3/Session/UnsavedPrompt.cs`. The ContentDialog shown before New, Open, Close, the window close and the quit when the project has unsaved changes. Its buttons are parts of the dialog template; they are named when the dialog opens. The ids are written without the kind suffix: `save`, `discard` and `cancel` are the names of the three answers the scenarios use. Escape closes the dialog like Cancel.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button (primary) "Save" | `unsaved.save` | Button | Save |
| Button (secondary) "Discard" | `unsaved.discard` | Button | Discard |
| Button (close) "Cancel" | `unsaved.cancel` | Button | Cancel |

## New project prompt (`new.`)

Source: `ui/modern/windows-winui3/Session/ProjectCommands.cs`. The ContentDialog New shows before it closes a saved project (its file stays as it is). A project with unsaved changes gets the unsaved prompt above instead, with the note that New closes it. Escape closes the dialog like Cancel.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button (primary) "Create" | `new.create-button` | Button | Create |
| Button (close) "Cancel" | `new.cancel-button` | Button | Cancel |

## Dependents dialog (`dependents.`)

Source: `ui/modern/windows-winui3/Session/DependentsDialog.cs`. The ContentDialog shown before a removal that would also remove the items that depend on it (`loomora_editor_dependents`): the Strings, fixed nail sets and results. Its title reads Remove <kind> "<name>"?. It lists one line per item: Fixed nail set "<name>", String "<name>" or Result "<name>". The buttons are parts of the dialog template, named when the dialog opens. Cancel (or Escape) changes nothing; "Remove all" runs the removal with the cascade confirmed. A removal with no dependent shows no dialog.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button (primary) "Remove all" | `dependents.confirm-button` | Button | Remove all |
| Button (close) "Cancel" | `dependents.cancel-button` | Button | Cancel |
| StackPanel of the items | `dependents.results-list` | Group | Items that will be removed |

## Progress dialog (`progress.`)

Source: `ui/modern/windows-winui3/Session/OperationProgress.cs`. The ContentDialog shown while an Open lasts more than 400 ms (a quick one shows none). Its Cancel button is a part of the dialog template, named when the dialog opens; it stops the operation and the project is left as it was. Escape closes the dialog like Cancel. The bar is determinate when the backend gives a total.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ProgressBar | `progress.operation-progress` | ProgressBar | Opening the file, or Validating the file |
| Button (close) "Cancel" | `progress.cancel-button` | Button | Cancel |

Total: 453 ids.
