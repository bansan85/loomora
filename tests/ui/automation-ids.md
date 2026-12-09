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
| `-canvas`, `-icon`, `-picture`, `-panel` | Drawing, icon, nail picture, hosted user control |

The pages cached by the navigation frame are not in the visual tree while hidden, so a test only finds the ids of the page it is on, plus the `shell.` ids.

Not covered by this list, on purpose:

- the items of a list (rows built from a `DataTemplate`) and the entries of a combo box: a test reads or chooses them through the id of the list or combo box (`expect_list`, `set`);
- layout panels, even named ones, and decorative drawings;
- controls created in code-behind and the secondary windows (image editor, AR session, dialogs): they get their ids where they are built.

Live regions: the status texts and info bars that report progress, errors, saved and refused are marked `AutomationProperties.LiveSetting` (Polite, Assertive for a refusal or an error that needs attention): `shell.notice-bar`, `project.report-source-text`, `layouts.status-bar`, `supports.shape-problem-notice` (Assertive), `supports.read-only-notice`, `supports.planned-notice`, `compute.job-text`, `compute.ready-text`, `compute.residual-text`, `compute.engine-text`, `workshop.step-line-text`, `workshop.step-text`, `workshop.repeat-text`, `workshop.bookmark-status-text` and `settings.register-files-text`. WinUI does not raise the `LiveRegionChanged` event for them by itself, so `ui/modern/windows-winui3/Prototype/LiveRegions.cs` raises it at each change of the text, or of the opening of the bar (watched for every page by the shell). The scenario `a11y-names` checks both the setting and the event.

The rows of a list are named for a screen reader by the `ToString()` of the item (the peer of a row reads it): a result row reads its result name (`ResultRow`), a row of the Settings list of unavailable features reads its location and its reason (`AutomationProperties.Name` of the row).

The accessible name is the text the control already shows when no explicit `AutomationProperties.Name` was needed. Where a control had none, it was added (marked "added" below). Texts read back by a test have no name of their own: their text is their name. A control of a feature listed in `Session/Unavailable.cs` is shown disabled, with the reason of the feature as its help text and appended to its name (for example "Connect. Remote computation is not available in this version."); the names of the tables below are the names before that suffix.

## Shell window (`shell.`)

Source: `ui/modern/windows-winui3/Prototype/ShellWindow.xaml`. The window: notice bar, navigation pane, page title and the frame that hosts the pages.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| InfoBar `NoticeBar` | `shell.notice-bar` | Group | Notices (added) |
| NavigationView `Nav` | `shell.nav` | Tree | Pages (added) |
| NavigationViewItem `ProjectItem` | `shell.nav-project` | ListItem | Home (always in the navigation, with or without a project; opening a project does not change the page shown; a project created with New on the Home page shows the Supports page) |
| NavigationViewItemHeader | `shell.nav-header-inputs` | Text | Inputs |
| NavigationViewItem "Supports" | `shell.nav-supports` | ListItem | Supports |
| NavigationViewItem "Images" | `shell.nav-images` | ListItem | Images |
| NavigationViewItem "Nail layouts" | `shell.nav-layouts` | ListItem | Nail layouts |
| NavigationViewItem "Spools" | `shell.nav-spools` | ListItem | Spools |
| NavigationViewItemHeader | `shell.nav-header-computation` | Text | Computation |
| NavigationViewItem "Network" | `shell.nav-network` | ListItem | Network |
| NavigationViewItem "Compute nails" | `shell.nav-compute-nails` | ListItem | Compute nails |
| NavigationViewItem "Compute path" | `shell.nav-compute` | ListItem | Compute path |
| NavigationViewItemHeader | `shell.nav-header-realisation` | Text | Realisation |
| NavigationViewItem "Workshop" | `shell.nav-workshop` | ListItem | Workshop |
| NavigationViewItem "Nail positioning" | `shell.nav-positioning` | ListItem | Nail positioning |
| NavigationViewItem "Path export" | `shell.nav-path-export` | ListItem | Path export |
| NavigationViewItem "Transfer" | `shell.nav-transfer` | ListItem | Transfer |
| NavigationViewItem "Settings" | `shell.nav-settings` | ListItem | Settings |
| Frame `ContentFrame` | `shell.content-frame` | Pane | Page content (added) |
| UserControl `ShellBar` | none (its controls have the `project.` ids of the next section) | | The title bar of the window |
| TextBlock | `shell.page-title` | Text | Title of the page shown (data-bound) |

## Title bar (`project.`)

Source: `ui/modern/windows-winui3/Prototype/ShellTitleBar.xaml`. The title bar is part of the shell, so these controls are reachable from every page and the `go` step that used to open the Project page is no longer needed. The window drags by the parts of the bar that hold no control. The controls keep the `project.` ids they had on the Project page, which no longer exists.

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
| Button "New project" | `home.new-project-button` | Button | New project (once the project is created, the Supports page is shown) |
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

Source: `ui/modern/windows-winui3/Prototype/Pages/ImagesPage.xaml`. The Import button (shown as "+") is above the list. A click on a row opens its editor; each row also ends with a "…" button that opens the row menu (Edit and Remove).

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button "+" (tooltip Import image) | `images.import-image-button` | Button | Import image |
| ListView `ImageList` | `images.image-list` | List | Images of the project (a click on a row opens its editor, as Edit… does; a set with the name of a row clicks that row) |
| Button "…" of a row | `images.image<N>-actions-button` | Button | Edit or remove <name of the image> (`<N>` is the identifier of the image; disabled with the reason as help text when the project is light, absent, or another operation runs) |
| MenuFlyoutItem "Edit…" | `images.edit-menu-item` | MenuItem | Edit (opens the editor of the image in the page, in place of the list; a click on the row does the same, a click on the "…" button does not) |
| MenuFlyoutItem "Remove" | `images.remove-menu-item` | MenuItem | Remove (asks for confirmation when results use the image) |

The row menu is created in code (`ImagesPage.xaml.cs`): its items exist while the menu is open. A test invokes the button of the row, then the item.

The editor (`ImagesPage.Edit.cs`, `ImagesPage.xaml`): a view of the page that replaces the list while one image is edited, as the supports editor does. It is not a dialog and not a window. Opened by a click on a row or by the Edit item of the row menu; Save stores the changes and shows the list again, Back shows it without storing anything. The editor has no title and no mode.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button "Back" | `images.back-to-the-images-button` | Button | Back to the images |
| TextBox (name) | `images.edit-name-box` | Edit | Name (the name of the image; Save is disabled while it is empty or longer than 256 UTF-8 bytes) |
| TextBlock (the picture) | `images.edit-image-text` | Text | text shown (the name of the picture, or the file name of the replacement once one is chosen) |
| Button "Replace image…" | `images.edit-replace-button` | Button | Replace image |
| ComboBox (type) | `images.edit-type-combo` | ComboBox | Picture type (its items are named Solid shapes and Photograph; each shows a pictogram) |
| TextBlock (problem) | `images.edit-problem-text` | Text | the reason the name or the replacement is refused (empty when there is none) |
| Button "Save" | `images.edit-save-button` | Button | Save |

The former `images.edit-cancel-button` (the Cancel button of the edit dialog) is replaced by the Back button.

## Composition (`composition.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/CompositionPage.xaml` and `CompositionPage.List.cs` (the list and its row menu). The Composition tab has two views: the list of the compositions, which it shows first, and the editor of one composition, which replaces the list: Edit… in the menu of a row, or +. Back returns to the list without saving; Save keeps the editor open. The sections and the stage of the editor keep their ids (the Job stage section below).

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ListView `CompositionList` | `composition.list` | List | Compositions (a click on a row does nothing: Edit and Remove are in the menu of the row) |
| Button "..." of a row | `composition.composition<N>-actions-button` | Button | Edit or remove <name of the composition> (`<N>` is the identifier of the composition; disabled with the reason as help text when the project is light) |
| MenuFlyoutItem "Edit…" (row menu, created in code) | `composition.edit-menu-item` | MenuItem | Edit (opens the editor of the composition) |
| MenuFlyoutItem "Remove" (row menu, created in code) | `composition.remove-menu-item` | MenuItem | Remove (removes the composition; the dependents dialog asks first when results were computed from it) |
| Button "+" | `composition.add-button` | Button | Add composition (opens the editor on a new composition, named with the first free default name) |
| Button "Back to the compositions" | `composition.back-to-the-compositions-button` | Button | Back to the compositions (leaves the editor without saving it) |
| StackPanel `Rail` | `composition.rail-panel` | Group | Composition steps (the six numbered sections of the editor, in Tab order) |
| ComboBox `LayoutBox` | `composition.layout-combo` | ComboBox | Nail layout |
| NumberBox `XBox` | `composition.x-box` | NumberBox | x in millimetres (the offset of the chosen layout) |
| NumberBox `YBox` | `composition.y-box` | NumberBox | y in millimetres (the offset of the chosen layout) |
| ComboBox `ImageBox` | `composition.image-combo` | ComboBox | Image |
| NumberBox `ImageXBox` | `composition.image-x-box` | NumberBox | Image x in millimetres |
| NumberBox `ImageYBox` | `composition.image-y-box` | NumberBox | Image y in millimetres |
| Button `RotateLeftButton` | `composition.rotate-left-button` | Button | Rotate left |
| Button `RotateRightButton` | `composition.rotate-right-button` | Button | Rotate right |
| ToggleButton `MirrorHorizontalButton` | `composition.mirror-horizontal-button` | Button | Mirror horizontal |
| ToggleButton `MirrorVerticalButton` | `composition.mirror-vertical-button` | Button | Mirror vertical |
| Slider `RotationSlider` | `composition.rotation-slider` | Slider | Rotation |
| SizeSlider `ZoomSlider` | `composition.zoom-slider` | Slider | Size |
| Slider `BrightnessSlider` | `composition.adjust-brightness-slider` | Slider | Brightness |
| Slider `ContrastSlider` | `composition.adjust-contrast-slider` | Slider | Contrast |
| Slider `GammaSlider` | `composition.adjust-gamma-slider` | Slider | Gamma |
| Slider `BlurSlider` | `composition.adjust-blur-slider` | Slider | Blur |
| Slider `ThresholdSlider` | `composition.adjust-threshold-slider` | Slider | Threshold (off until the slider is moved) |
| CheckBox `GrayscaleCheck` | `composition.adjust-grayscale-check` | CheckBox | Grayscale |
| CheckBox `InvertCheck` | `composition.adjust-invert-check` | CheckBox | Invert |
| TextBox `NameBox` | `composition.name-box` | TextBox | Composition name |
| Button `SaveButton` | `composition.save-button` | Button | Save composition |
| TextBlock `StatusText` | `composition.status-text` | Text | the result of the last action, or the next step (live region) |
| Button `RenameButton` | `composition.rename-button` | Button | Rename composition |
| Button `DeleteButton` | `composition.delete-button` | Button | Delete composition |
| TextBlock `EmptyText` | `composition.empty-text` | Text | what to choose first while no layout is chosen |

## Job stage (`imgedit.`)

Source: `ui/modern/windows-winui3/Prototype/JobStage.xaml` (the picture stage and its rail, hosted by the Composition and Compute pages; the ids keep the `imgedit.` prefix they had in the image editor window, which no longer exists: the Images page edits in the page itself, see above).

On the Composition tab and in the read-only previews (the stage in `LayoutMode`) the view is zoomed with the mouse wheel around the pointer, or with the strip, and moved by dragging the empty stage or with the middle button (`StageView`, as the support editor); the wheel does not change the size of the picture, which is set with its handles, the Size slider, or the + and - keys (Composition tab).

The outline of the picture on the Composition tab and its eight handles are drawn in `DrawingStyle.PictureColor` (orange), a colour apart from the accent colour of the support outline (the accent colour of the theme, solid) and from the other drawings, in the light and the dark theme.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Image `PreviewImage` (added id) | `imgedit.preview-image` | Image | none of its own: the picture processed by the backend, inside the "Picture preview" border |
| TextBlock `ZoomText` (of the strip `ViewTools`, in the stage of the Composition tab and of the read-only previews) | `composition.stage-zoom-text`, `nails.stage-zoom-text`, `compute.stage-zoom-text` | Text | The zoom of the view: `100 %` fits the whole support; the prefix is the page's (`JobStage.ViewIdPrefix`): the Composition tab, the preview of Compute nails, the preview of Compute path |
| Button `ZoomOutButton` (strip `ViewTools`) | `composition.zoom-out-button`, `nails.zoom-out-button`, `compute.zoom-out-button` | Button | Zoom out (divides the zoom by 1.25, around the middle of the stage) |
| Button `ZoomInButton` (strip `ViewTools`) | `composition.zoom-in-button`, `nails.zoom-in-button`, `compute.zoom-in-button` | Button | Zoom in (multiplies the zoom by 1.25, around the middle of the stage) |
| Button `ResetViewButton` (strip `ViewTools`) | `composition.reset-view-button`, `nails.reset-view-button`, `compute.reset-view-button` | Button | Reset view (zoom 100 %, no pan) |
| Button `RotateLeftButton` (added id) | `imgedit.rotate-left-button` | Button | Rotate left |
| Button `RotateRightButton` (added id) | `imgedit.rotate-right-button` | Button | Rotate right |

## Supports (`supports.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/SupportsPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button "Back to the supports" | `supports.back-to-the-supports-button` | Button | Back to the supports |
| SupportStage `SupportPreview` (canvas) | `supports.support-preview-canvas` | Image | Support preview, zones can be dragged, the view can be zoomed and moved (the support and its zones on millimetre rulers, as the Composition tab draws them; a wide page puts it beside the options, a narrow one above them; the mouse wheel zooms around the pointer, a drag of the empty stage moves the view, `StageView`) |
| TextBlock `ZoomText` (in the stage) | `supports.stage-zoom-text` | Text | The zoom of the view: `100 %` fits the whole support; it is reset when another support is opened |
| Button `ZoomOutButton` (in the stage) | `supports.zoom-out-button` | Button | Zoom out (divides the zoom by 1.25, around the middle of the stage) |
| Button `ZoomInButton` (in the stage) | `supports.zoom-in-button` | Button | Zoom in (multiplies the zoom by 1.25, around the middle of the stage) |
| Button `ResetViewButton` (in the stage) | `supports.reset-view-button` | Button | Reset view (zoom 100 %, no pan) |
| Polygon (in the stage) | `supports.support-outline` | Image | Support outline, solid line |
| TextBlock `FreeShapeText` | `supports.free-shape-text` | Text | No preview for CSV coordinates: the outline comes from a CSV file. |
| ListView `SupportList` | `supports.support-list` | List | Supports of the project (a click on a row does nothing: Edit and Remove are in the menu of the row) |
| Button "…" of a row | `supports.support<N>-actions-button` | Button | Edit or remove <name of the support> (`<N>` is the identifier of the support; disabled with the reason of `support.3d` as help text for a 3D support) |
| MenuFlyoutItem "Edit…" (row menu, created in code) | `supports.edit-menu-item` | MenuItem | Edit (opens the editor of the support, read-only in a light project) |
| MenuFlyoutItem "Remove" (row menu, created in code) | `supports.remove-menu-item` | MenuItem | Remove (removes the support; the dependents dialog asks first when results or layouts use it; disabled with the reason as help text for a light project or while an operation runs) |
| DropDownButton "Add support" | `supports.add-support-menu-button` | Button | Add support, shown as + (opens the kind menu below; tooltip Add support) |
| MenuFlyoutItem "2D" | `supports.2d-menu-item` | MenuItem | 2D (opens the shape picker of a new support, `supports.shape-picker`) |
| MenuFlyoutItem "3D" | `supports.3d-menu-item` | MenuItem | 3D (disabled with the reason of `support.3d` as help text; 3D supports are planned) |
| ScrollViewer `PickerScroll` | `supports.shape-picker` | Group | Shape picker of a new support (opened by 2D, replaces the list while it is open) |
| Button "Back to the supports" (of the picker) | `supports.shape-picker-back-button` | Button | Back to the supports (returns to the list) |
| ItemsControl `ShapeTiles` | `supports.shape-picker-grid` | Group | Shapes of a new support (one tile per shape, in the order of the shape box) |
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
| InfoBar `PlannedBar` | `supports.planned-notice` | Group | Planned notice |
| InfoBar `ReadOnlyBar` | `supports.read-only-notice` | Group | Read-only notice (added) |
| InfoBar `ProblemBar` | `supports.shape-problem-notice` | Group | Shape problem (added) |
| ShapeConfigPanel `SupportShape` | `supports.support-shape-panel` | Group | Support shape (added) |
| Button "Choose CSV file" | `supports.choose-csv-file-button` | Button | Choose CSV file (disabled with the reason as help text: not available in this version) |
| TextBlock `CsvNameText` | `supports.csv-name-text` | Text | No file chosen |
| RadioButtons "Support type" | `supports.support-type-group` | Group | Support type |
| RadioButtons "Nail side" | `supports.nail-side-group` | Group | Nail side |
| Button "Import mesh" | `supports.import-mesh-button` | Button | Import mesh |
| Expander "Exclusion zones" | `supports.exclusion-zones-section` | Group | Exclusion zones |
| ListView `ZoneList` | `supports.zone-list` | List | Exclusion zones of the support |
| TextBlock `NoZonesText` | `supports.no-zones-text` | Text | No exclusion zone yet. |
| Button "Add zone" | `supports.add-zone-button` | Button | Add zone |
| Button "Remove zone" | `supports.remove-zone-button` | Button | Remove zone |
| ComboBox `ZoneSupportBox` | `supports.zone-support-combo` | ComboBox | Zone support |
| NumberBox `ZoneXBox` | `supports.zone-x-number` | Spinner/Edit | Zone X (mm) |
| NumberBox `ZoneYBox` | `supports.zone-y-number` | Spinner/Edit | Zone Y (mm) |
| Button `SaveButton` | `supports.save-support-button` | Button | Add support (a new support) or Save support (an existing one), both shown as OK |
| Button `RemoveButton` | `supports.remove-support-button` | Button | Remove support |

## Nail layouts (`layouts.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/LayoutsPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button "Back to the nail layouts" | `layouts.back-to-the-nail-layouts-button` | Button | Back to the nail layouts |
| InfoBar `StatusBar` | `layouts.status-bar` | Group | Nail layouts status |
| ListView `LayoutList` | `layouts.layout-list` | List | Nail layouts of the project (a click on a row does nothing: Edit and Delete are in the menu of the row) |
| Button "..." of a row | `layouts.layout<N>-actions-button` | Button | Edit or delete <name of the layout> (`<N>` is the identifier of the layout; opens the menu below; disabled with the reason as help text when the project is light, the layout is on a 3D support or an operation is running) |
| MenuFlyoutItem "Edit..." (row menu, created in code) | `layouts.edit-menu-item` | MenuItem | Edit (opens the editor of the layout) |
| MenuFlyoutItem "Delete" (row menu, created in code) | `layouts.delete-menu-item` | MenuItem | Delete (removes the layout; the dependents dialog asks first when results were computed from it) |
| Button "+" (tooltip Add layout) | `layouts.add-layout-button` | Button | Add layout (opens the editor of a new layout; disabled, with the reason as help text, with no project, in a light project or with no 2D support) |
| TextBox `NameBox` | `layouts.name-box` | Edit | Layout name (a new layout starts with the description of its shape, `ShapeSpec.Description`, e.g. `Circle 500 mm`, and the name follows the shape until a name is typed; an emptied box follows it again and is saved as the description) |
| ComboBox `FrameBox` | `layouts.frame-combo` | ComboBox | Support of the layout |
| LayoutStage `LayoutPreview` (canvas) | `layouts.layout-preview-canvas` | Image | Layout preview, the shape can be resized with its handles, the view can be zoomed and moved (the support, the shape of the layout and its nails on millimetre rulers, as the support editor draws its stage; a wide page, from 960 px, puts it beside the options, a narrow one above them; the mouse wheel zooms around the pointer, a drag of the empty stage moves the view, `StageView`) |
| TextBlock `ZoomText` (in the stage) | `layouts.stage-zoom-text` | Text | The zoom of the view: `100 %` fits the whole support; it is reset when another editor is opened |
| Button `ZoomOutButton` (in the stage) | `layouts.zoom-out-button` | Button | Zoom out (divides the zoom by 1.25, around the middle of the stage) |
| Button `ZoomInButton` (in the stage) | `layouts.zoom-in-button` | Button | Zoom in (multiplies the zoom by 1.25, around the middle of the stage) |
| Button `ResetViewButton` (in the stage) | `layouts.reset-view-button` | Button | Reset view (zoom 100 %, no pan) |
| Polygon (in the stage) | `layouts.support-outline` | Image | Support outline, solid line |
| Polygon (in the stage) | `layouts.shape-outline` | Image | Shape of the layout, dashed line |
| Path (in the stage) | `layouts.nails-dots` | Image | Nails of the layout, dots |
| Path (in the stage) | `layouts.shape-handles` | Image | Shape handles: eight squares on the corners and the middle of the edges of the shape of the layout; dragging one resizes the shape about the centre of the support and writes its width and height in the shape fields at once (`shape.width-number`, `shape.height-number`; a single-size shape writes its one field, `shape.diameter-number` or `shape.side-number`), and a change of the fields redraws the shape. Not shown for a read-only (light) project. The shape has no position of its own (it is stored centred on the support), so it cannot be moved |
| TextBlock `PreviewHint` | `layouts.preview-hint-text` | Text | text shown |
| ShapeConfigPanel `NailShapePanel` | `layouts.nail-shape-panel` | Group | Nail shape (the zone the nails must lie in; starts as the shape of the support) |
| Button "Choose CSV file…" (under the shape panel, shown only for the shape CSV coordinates) | `layouts.choose-csv-file-button` | Button | Choose CSV file (runs the table import with the support of this layout chosen; the nails of the file become a new layout of that support, and the editor closes; disabled, with the reason as help text, in a light project) |
| TextBlock (under the button) | `layouts.csv-hint-text` | Text | Nails come from a table file (CSV, TSV, JSON, SVG or DXF). They are added as a new layout of this support. |
| NumberBox `OffsetXBox` | `layouts.offset-x-number` | Spinner/Edit | x (mm): the position of the layout on its support, x to the right; stored with the layout after the check, the stored position is shown when a value is refused; disabled for a new layout |
| NumberBox `OffsetYBox` | `layouts.offset-y-number` | Spinner/Edit | y (mm): the position of the layout on its support, y downwards; as x (mm) |
| Slider `NailCountSlider` | `layouts.nail-count-slider` | Slider | Maximum number of nails (slider): logarithmic, from 5 to 100,000 nails; its value is log10 of the number of nails, and its thumb tooltip gives the number |
| NumberBox `NailCountBox` | `layouts.nail-count-number` | Spinner/Edit | Maximum number of nails |
| NumberBox `NailDiameterBox` | `layouts.nail-diameter-number` | Spinner/Edit | Nail diameter (mm) |
| TextBox "Minimum distance (mm)" | `layouts.minimum-distance-box` | Edit | Minimum distance (mm) |
| Button `SaveButton` | `layouts.save-layout-button` | Button | Add layout for a new layout, Save layout for an existing one, both with the content "OK" |

The import dialog of "Import table" is built in `LayoutsPage.xaml.cs` (a ContentDialog; its buttons are parts of the dialog template, named when it opens). Choose CSV file opens it with the support of the layout chosen. The dialog stays open on an error: `layouts.import-summary-text` says how many errors the file has and that nothing was imported, and `layouts.import-issues-list` holds one text per error, "line N: reason".

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox | `layouts.import-frame-combo` | ComboBox | Support of the imported layout |
| Button "Choose table file…" | `layouts.import-file-button` | Button | Choose table file |
| TextBlock | `layouts.import-file-text` | Text | name of the picked file, or No file chosen |
| TextBlock | `layouts.import-summary-text` | Text | text shown |
| StackPanel of the errors | `layouts.import-issues-list` | Group | Errors of the file |
| Button (primary) "Import" | `layouts.import-confirm-button` | Button | Import |
| Button (close) "Cancel" | `layouts.import-cancel-button` | Button | Cancel |

## Spools (`spools.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/SpoolsPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button "Back to the spools" | `spools.back-to-the-spools-button` | Button | Back to the spools |
| TextBlock `EditorTitle` | `spools.editor-title-text` | Text | name of the spool being edited; empty for a new spool |
| TextBlock (lead text of the list) | `spools.lead-text` | Text | text shown |
| ListView `SpoolList` | `spools.spool-list` | List | Spools (a click on a row does nothing: Edit and Delete are in the menu of the row) |
| Button "..." of a row | `spools.spool<N>-actions-button` | Button | Edit or delete <name of the spool> (`<N>` is the identifier of the spool; opens the menu below; disabled with the reason as help text when the project is light or an operation is running) |
| MenuFlyoutItem "Edit..." (row menu, created in code) | `spools.edit-menu-item` | MenuItem | Edit (opens the editor of the spool) |
| MenuFlyoutItem "Delete" (row menu, created in code) | `spools.delete-menu-item` | MenuItem | Delete (removes the spool; the dependents dialog asks first when results were computed with it) |
| Button "+" (tooltip "Add spool") | `spools.add-spool-button` | Button | Add spool |
| TextBox `NameBox` | `spools.name-box` | Edit | Spool name |
| Button `ColourButton` | `spools.colour-button` | Button | Colour |
| TextBlock `ColourHex` | `spools.colour-hex-text` | Text | text shown |
| SpoolIcon `SpoolPreview` | `spools.colour-preview` | Image | Colour preview |
| NumberBox `DiameterBox` | `spools.diameter-number` | Spinner/Edit | Spool diameter (mm) |
| NumberBox `LengthBox` | `spools.length-number` | Spinner/Edit | Spool length (m) |
| NumberBox `OpacityBox` | `spools.opacity-number` | Spinner/Edit | Opacity |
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

## Compute nails (`nails.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBlock `StatusText` | `nails.status-text` | Text | the text itself: the refusal of the last save of the parameters, then why they cannot be saved (the outcome of the last Generate nails is in `nails.run-result-text`) |
| ComboBox `CompositionBox` | `computenails.composition-combo` | ComboBox | Composition |
| TextBlock `CompositionSummaryText` | `computenails.composition-summary` | Text | the text itself: the name, the support size, the layout and the rotation of the chosen composition (collapsed without one) |
| TextBlock "Placement" | `nails.placement-heading` | Text | Placement |
| RadioButtons `PlacementRadios` | `nails.placement-group` | Group | Placement (the four placements, one list, one selection) |
| RadioButton "Nails evenly spaced around the outline" | `nails.placement-outline-radio` | RadioButton | Nails evenly spaced around the outline (always enabled; disabled radios keep their id and give the reason as help text) |
| RadioButton "Along the contour of the shape" | `nails.placement-edges-radio` | RadioButton | Along the contour of the shape (enabled for solid shapes only) |
| RadioButton "Nails denser where the picture is dark" | `nails.placement-density-radio` | RadioButton | Nails denser where the picture is dark (enabled for photographs only) |
| RadioButton "Nails on a regular grid across the shape" | `nails.placement-mesh-radio` | RadioButton | Nails on a regular grid across the shape (enabled for solid shapes only) |
| ComboBox `EdgeDetectorBox` | `nails.edge-detector-combo` | ComboBox | Edge detector |
| NumberBox `LowThresholdBox` | `nails.low-threshold-number` | Spinner/Edit | Low threshold |
| NumberBox `HighThresholdBox` | `nails.high-threshold-number` | Spinner/Edit | High threshold |
| TextBlock `SobelReasonText` | `nails.sobel-threshold-reason` | Text | Why the thresholds are disabled: "Low and high thresholds apply to Canny only, and Sobel keeps their values." (shown for Sobel with the edge placement only) |
| NumberBox `ThresholdBox` | `nails.black-white-threshold-number` | Spinner/Edit | Black and white threshold (0 to 255; shown for a photograph with the singular-point placement only; its first value is the automatic one of the picture) |
| ComboBox `DensityMethodBox` | `nails.density-method-combo` | ComboBox | Density method |
| NumberBox `DensityBox` | `nails.density-number` | Spinner/Edit | Density (%) |
| ComboBox `MeshBox` | `nails.mesh-combo` | ComboBox | Mesh |
| NumberBox `GridSpacingBox` | `nails.grid-spacing-number` | Spinner/Edit | Grid spacing (mm) |
| CheckBox `MeshContoursCheck` | `nails.mesh-contours-check` | CheckBox | Take the contours into account (checked by default; the mesh of a solid shape follows its contours, ADR 0036) |
| TextBlock (hint) | `nails.replace-text` | Text | Where the generated nails go: they replace those of the nail layout of the composition (its number of nails, zone and minimum distance are set on the Nail layouts page) |
| TextBlock `SeedText`, shows "Seed: " and the 16 hex digits of the seed of compute_nails (collapsed without a project) | `nails.seed-text` | Text | the text itself |
| TextBlock `NotSavedText`, shows "Saved in the project: the composition, the placement and its parameters." | `nails.not-saved-text` | Text | What is saved |
| Button `GenerateButton` | `nails.generate-nails-button` | Button | Generate nails (enabled when `loomora_placement_validate` returns 0; disabled otherwise, with its message in `nails.generate-reason-text`) |
| TextBlock `RunResultText` | `nails.run-result-text` | Text | The outcome of the last Generate nails (the report, the stop text, the refusal), beside the button |
| JobStage `Preview` (read-only, the Composition stage) | `nails.preview` | Image | Preview of the image, the support and the nails: the composition as the Composition tab shows it |
| TextBlock `GenerateReasonText` | `nails.generate-reason-text` | Text | Why Generate nails is disabled (the message of the check, beside the button) |
| ProgressBar `RunProgress` | `nails.run-progress-bar` | ProgressBar | Nails placed (shown while Generate nails runs; the same button then reads Stop) |
| TextBlock `RunProgressText` | `nails.run-progress-text` | Text | Progress of Generate nails ("done of requested nails placed") |

## Compute path (`compute.`)

Source: `ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml`.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| TextBlock `StatusText` | `compute.status-text` | Text | Status |
| TextBox `ResultNameBox` | `compute.result-name-box` | Edit | Name of the result |
| ComboBox `CompositionBox` | `compute.composition-combo` | ComboBox | Composition of the job (its picture, support and nail layout are those of the composition) |
| TextBlock `CompositionSummaryText` | `compute.composition-summary` | Text | the text itself: the name, the support, the layout and the crop of the chosen composition (collapsed without one) |
| ListView `SpoolPicker` | `compute.spool-list` | List | Spools of the job |
| TextBlock `JobText` | `compute.job-text` | Text | Job summary |
| TextBlock `ReadyText` | `compute.ready-text` | Text | The reason Start computation is disabled (its text is its accessible name) |
| Button `StartButton` | `compute.start-computation-button` | Button | Start computation (disabled: the name ends with the reason of `compute.ready-text`) |
| Button `StopButton` | `compute.stop-button` | Button | Stop (disabled: the name ends with the reason of `compute.ready-text`) |
| Button `SaveResultButton` | `compute.save-result-button` | Button | Save computation (the name stays fixed; when disabled, the reason is in `compute.ready-text` and in the button help text) |
| TextBlock `SourceText` | `compute.source-text` | Text | text shown |
| JobStage `PathStage` | `compute.path-preview` | Pane | Preview of the composition and the path (the support, the nails, the rulers and the strings of the job); a click on the drawing of the path opens the path viewer, once the job is finished |
| Grid `PathViewer` (overlay of the shell window) | `compute.path-viewer` | Pane | Path viewer: 90 % of the window's width and height, centred; shown by a click on the path preview, hidden by its close button |
| Image `PathViewerImage` (in the viewer) | `compute.path-viewer-image` | Image | The drawing of the path at its computation size (the canvas of the job, 0.5, 1 or 2 px per string), 1 px per canvas pixel; name: `Path drawing at computation size, W x H px`; the pointer's position across the viewer chooses the part of the drawing at its centre (the middle of the viewer shows the middle of the drawing) |
| Button `PathViewerCloseButton` (in the viewer) | `compute.path-viewer-close-button` | Button | Close the path viewer |
| Button `PathViewerDownloadButton` (in the viewer) | `compute.path-viewer-download-button` | Button | Save the drawing at its computation size as a PNG |
| Slider `LayerSlider` | `compute.layer-slider` | Slider | Layer |
| TextBlock `LayerText` | `compute.layer-text` | Text | text shown |
| ProgressBar `ComputeProgress` | `compute.compute-progress` | ProgressBar | Computation progress |
| ProgressBar `ResidualGauge` | `compute.residual-gauge` | ProgressBar | Residual contrast gauge |
| TextBlock `ResidualText` | `compute.residual-text` | Text | Residual contrast |
| Expander `FillPanel` | `compute.fill-pattern-section` | Group | Fill pattern |
| RadioButtons `FillPatternRadios` | `compute.fill-pattern-group` | Group | Fill pattern |
| RadioButton "Hatching" | `compute.hatching-radio` | RadioButton | Hatching |
| RadioButton "Triangulation" | `compute.triangulation-radio` | RadioButton | Triangulation |
| RadioButton "Polygonal patterns" | `compute.polygonal-patterns-radio` | RadioButton | Polygonal patterns |
| RadioButton "Eulerian path" | `compute.eulerian-path-radio` | RadioButton | Eulerian path |
| NumberBox `HatchAngleBox` | `compute.hatch-angle-number` | Spinner/Edit | Hatching angle |
| NumberBox `HatchStepBox` | `compute.hatch-step-number` | Spinner/Edit | Hatching step |
| ComboBox `PolygonShapeBox` | `compute.polygon-shape-combo` | ComboBox | Polygon shape |
| NumberBox `CellSizeBox` | `compute.cell-size-number` | Spinner/Edit | Cell size (mm) |
| TextBlock `TriangulationHint` | `compute.triangulation-hint-text` | Text | Fills the shapes with triangles. No extra parameter. |
| TextBlock `EulerianHint` | `compute.eulerian-hint-text` | Text | One continuous line through the whole shape. No extra parameter. |
| Expander `PhotoPanel` | `compute.algorithm-section` | Group | Algorithm |
| ComboBox `AlgorithmBox` | `compute.algorithm-combo` | ComboBox | Algorithm |
| Expander `AlgorithmParamsPanel` | `compute.algorithm-parameters-section` | Group | Algorithm parameters |
| TextBlock `GreedyParamsHint` | `compute.greedy-params-hint-text` | Text | Greedy has no extra parameter. |
| NumberBox "Regularisation lambda" | `compute.regularisation-lambda-number` | Spinner/Edit | Regularisation lambda |
| CheckBox "Non-negative least squares" | `compute.non-negative-least-squares-check` | CheckBox | Non-negative least squares |
| RadioButtons "Metaheuristic variant" | `compute.metaheuristic-variant-group` | Group | Metaheuristic variant |
| RadioButton "Genetic algorithm" | `compute.genetic-algorithm-radio` | RadioButton | Genetic algorithm (added) |
| RadioButton "Simulated annealing" | `compute.simulated-annealing-radio` | RadioButton | Simulated annealing (added) |
| NumberBox "Iterations" | `compute.iterations-number` | Spinner/Edit | Iterations |
| NumberBox `SeedBox` | `compute.seed-number` | Spinner/Edit | Seed |
| TextBlock `ProblemText` | `compute.problem-text` | Text | Value not saved |
| TextBlock `NotSavedText`, shows "Saved in the project: the picture type, the image, the support, the nail layout, the spools, the name of the result, the fill pattern and its parameters, the algorithm and its parameters, the seed, the comparison of the weaving orders, the number of lines, the maximum string length, the error threshold, the start nail, the string diameter, the contrast, the resolution and the engine." | `compute.not-saved-text` | Text | What is saved |
| TextBlock `NailsText` | `compute.nails-text` | Text | Nails of the job |
| Expander "Weaving and limits" | `compute.weaving-and-limits-section` | Group | Weaving and limits |
| NumberBox `LinesBox` | `compute.lines-number` | Spinner/Edit | Number of lines |
| NumberBox `MaxLengthBox` | `compute.maximum-string-length-number` | Spinner/Edit | Maximum string length (m) |
| NumberBox `ErrorThresholdBox` | `compute.error-threshold-number` | Spinner/Edit | Error threshold (%) |
| NumberBox `StartNailBox` | `compute.start-nail-number` | Spinner/Edit | Start nail |
| CheckBox `CompareCheck` | `compute.compare-check` | CheckBox | Compare sequential and interleaved |
| Expander "Quality and engine" | `compute.quality-and-engine-section` | Group | Quality and engine |
| TextBlock `StringDiameterText` | `compute.string-diameter-text` | Text | The diameter of each chosen spool, as "name: diameter mm" (its text is its accessible name) |
| NumberBox `ContrastBox` | `compute.contrast-number` | Spinner/Edit | Contrast |
| ComboBox `ResolutionBox` | `compute.resolution-combo` | ComboBox | Resolution |
| ComboBox `EngineBox` | `compute.engine-combo` | ComboBox | Engine |
| TextBlock `EngineText` | `compute.engine-text` | Text | The engine line it shows (its text is its accessible name) |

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
| NailPicture `WholePicture` | `workshop.whole-picture` | Image | Whole support with the current nail |
| TextBlock `ZoomCaption` | `workshop.zoom-caption-text` | Text | text shown |
| NailPicture `ZoomPicture` | `workshop.zoom-picture` | Image | Zoom on the current nail |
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
| Expander "Export options" (moved from the Project page) | `transfer.export-options-section` | Group | Export options |
| RadioButtons "Save as profile" (moved) | `transfer.export-profile-group` | Group | Save as profile |
| RadioButton "Full profile" (moved) | `transfer.full-profile-radio` | RadioButton | Full profile |
| RadioButton "Light profile" (moved) | `transfer.light-profile-radio` | RadioButton | Light profile |
| RadioButtons "Results to save" (moved) | `transfer.results-to-save-group` | Group | Results to save |
| RadioButton "All results" (moved) | `transfer.all-results-radio` | RadioButton | All results |
| RadioButton "Selected results" (moved) | `transfer.selected-results-radio` | RadioButton | Selected results |
| ListView (moved, "Results of the project") | `transfer.results-list` | List | Results of the project (one row per result, as on the Project page before the move) |
| Button in each row (moved) | `transfer.result<N>-actions-button`, N the result id | Button | Rename or delete <name> |
| CheckBox (one per result, built by the page) | `transfer.result<N>-check`, N the result id | CheckBox | Include Result <N> (shown with Selected results) |
| TextBlock (moved) | `transfer.no-results-text` | Text | The project has no result to export. |
| Button "Export…" (moved) | `transfer.export-button` | Button | Export (disabled, with the reason as help text, while the project has no saved file, has unsaved changes or the session is busy) |
| TextBlock (moved) | `transfer.export-hint-text` | Text | the reason Export is disabled (empty when it can run) |
| TextBlock (new) | `transfer.export-report-text` | Text | the report of the last export: where it went and with what (announced politely) |
| ItemsControl (new) | `transfer.export-warnings-list` | List | Export warnings (added; shown only with a warning) |

The Results and Export options moved here from the Project page. The Transfer item is not available in this version, so these controls cannot be reached yet.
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

Source: `ui/modern/windows-winui3/Prototype/Pages/ShapeConfigPanel.xaml`. A user control hosted by the Supports page (`supports.support-shape-panel`) and the Nail layouts page (`layouts.nail-shape-panel`). Its ids keep the `shape.` prefix on both pages; only one page is in the visual tree at a time, so they stay unique.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ComboBox `ShapeBox` | `shape.shape-combo` | ComboBox | Shape on the Supports page for an existing support (hidden for a new support: its shape comes from the picker), Initial shape on the Nail layouts page (the header of the box, set by the page). Each item shows a pictogram and its shape name, which is the accessible name of the item |
| TextBlock `FreeShapeHint` | `shape.free-shape-hint-text` | Text | text shown (Coordinates come from a CSV file (x, y in mm).) |
| NumberBox `WidthBox` | `shape.width-number` | Spinner/Edit | Width (mm): Rectangle, Ellipse, Heart, Drop, Clover |
| NumberBox `HeightBox` | `shape.height-number` | Spinner/Edit | Height (mm): Rectangle, Ellipse, Heart, Drop, Clover |
| NumberBox `DiameterBox` | `shape.diameter-number` | Spinner/Edit | Diameter (mm): Circle, Regular polygon, Star, Crescent moon (one size: the width and the height) |
| NumberBox `SideBox` | `shape.side-number` | Spinner/Edit | Side (mm): Square (one size: the width and the height) |
| NumberBox `SidesBox` | `shape.sides-number` | Spinner/Edit | Sides |
| NumberBox `PointsBox` | `shape.points-number` | Spinner/Edit | Points |
| NumberBox `InnerBox` | `shape.inner-number` | Spinner/Edit | Inner radius (%) |
| NumberBox `PetalsBox` | `shape.petals-number` | Spinner/Edit | Petals (2 to 20) |
| ComboBox `CurveBox` | `shape.curve-combo` | ComboBox | Curve |
| NumberBox `CrescentBox` | `shape.crescent-number` | Spinner/Edit | Inner circle radius (%) |
| NumberBox `OffsetBox` | `shape.offset-number` | Spinner/Edit | Offset of the inner circle (%) |
| NumberBox `CornerBox` | `shape.corner-number` | Spinner/Edit | Corner radius (%) |
| NumberBox `ExponentBox` | `shape.exponent-number` | Spinner/Edit | Exponent m |
| TextBlock `DetailsHint` | `shape.details-hint-text` | Text | text shown (the values of the chosen shape) |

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

Source: `ui/modern/windows-winui3/Session/DependentsDialog.cs`. The ContentDialog shown by `ProjectSession.EditWithDependentsAsync` before a change or a removal that would also remove the layouts and results that depend on the item (the backend decides: a change of a name, a label or `available_length_mm` removes nothing and shows no dialog). It lists the dependent layouts and results by name. The buttons are parts of the dialog template, named when the dialog opens. Cancel (or Escape) changes nothing; "Remove the results" runs the change with `confirm_dependents` set.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| Button (primary) "Remove the results" | `dependents.confirm-button` | Button | Remove the results |
| Button (close) "Cancel" | `dependents.cancel-button` | Button | Cancel |
| StackPanel of the items | `dependents.results-list` | Group | Results that will be removed |

## Progress dialog (`progress.`)

Source: `ui/modern/windows-winui3/Session/OperationProgress.cs`. The ContentDialog shown while an Open lasts more than 400 ms (a quick one shows none). Its Cancel button is a part of the dialog template, named when the dialog opens; it stops the operation and the project is left as it was. Escape closes the dialog like Cancel. The bar is determinate when the backend gives a total.

| Control | Id | Role | Accessible name |
|---------|----|------|-----------------|
| ProgressBar | `progress.operation-progress` | ProgressBar | Opening the file, or Validating the file |
| Button (close) "Cancel" | `progress.cancel-button` | Button | Cancel |

Total: 355 ids on 21 files.
