# Feature Specification: Nails page interface (three tabs, dropdowns, image edits)

> **Replaced**: the Nails page of this spec is replaced by spec 014 (`docs/implementation/specs/014-string-tab/`), which adds the String tab and moves the nail rules to the Support and Images tabs. This spec stays as history.

**Feature Branch**: `feat/nails-page-interface` (worktree created by T000 in tasks.md)

**Created**: 2026-12-12

**Status**: Draft

**Input**: User description: "Implemente cette nouvelle interface à la place de spec 011." The design is the owner's Claude Design prototype of the Nails page, kept outside the repository.

**Supersedes**: the interface parts of spec 011 (`docs/implementation/specs/011-nails-wizard/spec.md`): the five-step wizard of FR-002, the source step of FR-004, the automation ids of FR-022, and the wizard layout of its Scope. The rules of spec 011 (availability, storage, refusals, sharing, Compute path) and ADR 0044 stay as they are.

## Scope

The Nails page keeps its list of nailing areas and compositions. A new item opens a wizard of three tabs: Source, Image and Nailing area. The stage shows the support, the nailing area outline and the image on every tab, and the nails on every tab after Source.

**Included**: the three tabs and their order, the dropdowns with thumbnails (Support and Image on the Source tab, nailing area and Fill on the Nailing area tab), the nailing area shapes of the support picker in the Nailing area dropdown, the image controls of the Image tab (position and size, orientation, adjustments, reset), the sub-options of each fill, the Options and the Generate button of the Nailing area tab, the composition name on the Source tab with rename and delete, the UI test scenarios and the automation ids of the new page.

**Not included**:

| What | Why |
|---|---|
| Availability, storage, refusal and sharing rules | Spec 011 (FR-007 to FR-020) and ADR 0044 define them. This spec does not change them. |
| Compute path page | Its rules stay as in spec 011, and its nails come from the Nails page (spec 011, FR-018). Its fields fill on open (Assumptions). |
| Files saved before this change | Owner decision (ADR 0044), as in spec 011. |
| Legacy, Android, web, Linux, Apple and other MAUI UIs | This feature builds the WinUI 3 UI only. Each other UI follows in its own spec (CLAUDE.md, User interfaces). |
| Motif engine and its parameters | Spec 010 defines them. |

**Impact on existing work** (what this change breaks, to be rewritten in the same change):

| Item | Impact |
|---|---|
| `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml` and `NailsPage.*.cs` | Rebuilt for three tabs, dropdowns and image controls. |
| `tests/ui/scenarios/nails-wizard-steps.json`, `tests/ui/automation-ids.md`, `tools/gen_ui_scenarios.py` | Rewritten for the three tabs and the new ids. |
| Nailing area geometry of the core (`core/src/placement/`) | Accepts a nailing area of each of the eleven shapes (FR-009). |
| `.loomora` schema `compute.schema.json` and `tools/check_loomora.py` | No schema change (research R1, R7). |
| Archived contracts of spec 011 (`contracts/nails-page.md`, sections 2, 3 and 6) | Superseded by this spec. The archived files stay as history. |
| Requirements document §12 (interface and user flow) and §2.2 (functional parity) | §12: wording of the nail screens. §2.2: the parity sentence for the Nails page. |
| `core/src/c_api_placement.cpp`, `core/src/placement/`, `core/include/loomora_placement.h` | The nailing area name rule becomes project-wide: a nailing area name used on another support is refused (FR-028). |
| `core/src/jobs/jobs.cpp`, `core/src/c_api_jobs.cpp`, `core/include/loomora_project.h` | New refusal `composition.duplicate_name` in the check of `loomora_jobs_validate` (FR-023). |
| `core/tests/placement/test_c_api.cpp` | The per-frame nailing area name tests move to the project scope. |
| `core/tests/format/field_matrix.json`, `tools/gen_field_matrix.py` | Regenerated when a line of the nailing area or composition name rule changes. |
| `tests/ui/scenarios/` | Wizard scenarios removed. Other scenario files and `tests/ui/matrix-values.json` updated. |
| `docs/requirements-specification.md` §2.2 and §2.3 | §2.2: parity sentence for the Nails page. §2.3: the other UIs listed as postponed. §12: wording of the nail screens (Impact row above). |

## Clarifications

### Session 2026-12-12

- Q: Should each composition have a name that the person types before saving, and can the person rename or delete it from the editor? → A: Option A. A Name field on the Generate tab, required before Save. Rename and Delete buttons in the editor.
- Q: Should the CSV coordinates shape be disabled on the Nailing area tab, with the same reason as on the support page, until reading a CSV file is available? → A: Option A. Shown disabled, with the same reason as on the support page: reading a CSV file is not available in this version.
- Q: When the person opens a saved composition, should the editor start on the Source tab with every tab reachable at once? → A: Option A. Opens on the Source tab, and every tab is reachable at once.
- Plan decision, 2026-12-12: the name of a nailing area and the name of a composition are each unique in the project. The owner chose to align the nailing area rule on the composition rule (answer 5 above). The core rule for nailing areas changes from per frame to per project (research R6).
- Q: While the person drags the Brightness, Contrast, Gamma, Blur or Threshold slider, should the stage redraw the image continuously, or only when the slider is released? → A: Option B. Every slider updates the image on the stage continuously while it is dragged.
- Q: Should Save refuse a composition whose name is already used by another composition of the project? → A: Option A. Save is refused with a message that the name is already used in the project.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Choose the support, the nailing area and the image from dropdowns (Priority: P1)

A person opens the Source tab. Support and Image are dropdowns, and the nailing area is chosen in the Nailing area dropdown of the Nailing area tab. The Nailing area and Image dropdowns show a thumbnail for each entry, so the person recognizes a shape or an image without reading its name.

**Why this priority**: every composition starts here. No other tab can be used before a support is chosen.

**Independent Test**: open a project with two supports and two images, open each dropdown, and pick each entry. The stage follows each choice, and the Nailing area tab shows no summary line.

**Acceptance Scenarios**:

1. **Given** Support A with two stored nailing areas, **When** the person opens the Nailing area dropdown on the Nailing area tab, **Then** New nailing area is the first entry, followed by the two stored nailing areas, a separator and the shapes. Each stored nailing area has a thumbnail of its shape and the number of compositions that use it.
2. **Given** Support B with no stored nailing area, **When** the person picks Support B, **Then** the nailing area becomes New nailing area, and the Nailing area dropdown lists New nailing area, the separator and the shapes, with no stored nailing area.
3. **Given** two imported images, **When** the person opens the Image dropdown, **Then** No image is the first entry, followed by both images. Each image has a thumbnail, its name and its type.

---

### User Story 2 - Draw a new nailing area with any shape of the support (Priority: P1)

On the Nailing area tab, a new nailing area takes one of the eleven shapes of the support picker. The shape is picked in the Nailing area dropdown, as a thumbnail, and its sizes and details follow the shape.

**Why this priority**: the nailing area is the area that receives the nails. A shape the support can have must also be available for the nailing area.

**Independent Test**: for each of the eleven shapes, pick it and check its thumbnail, its size fields and its outline on the stage.

**Acceptance Scenarios**:

1. **Given** a new nailing area, **When** the person opens the Nailing area dropdown, **Then** the eleven shapes appear after the separator, in the order of the support picker, as thumbnails, each with an accessible name.
2. **Given** Circle is picked, **When** the Nailing area tab is shown, **Then** the only size field is the diameter.
3. **Given** Clover is picked, **When** the Nailing area tab is shown, **Then** the fields are the width, the height, the petals and the petal width, as on the Supports page.
4. **Given** the Nailing area tab is open, **When** the person opens the Nailing area dropdown, **Then** CSV coordinates is shown disabled, with the reason that reading a CSV file is not available in this version.

---

### User Story 3 - Place and adjust the image (Priority: P1)

On the Image tab, the person places the image under the nailing area and adjusts it. Each control changes the image on the stage.

**Why this priority**: the image-dependent fills read the image as edited, so the adjustments decide the nails.

**Independent Test**: pick an image, open the groups, move each control in turn, check the stage after each change, then choose Reset all edits and check the defaults.

**Acceptance Scenarios**:

1. **Given** No image, **When** the person opens the Image tab, **Then** every image control is disabled.
2. **Given** an image at rotation 0, **When** the person clicks Rotate left, **Then** the image turns 90 degrees to the left on the stage and the rotation reads -90 degrees.
3. **Given** an image at brightness 0, **When** the person moves Brightness to 50, **Then** the image on the stage becomes brighter.
4. **Given** an image with edits, **When** the person chooses Reset all edits, **Then** Image x, Image y, orientation, rotation, size and the adjustments return to their defaults.

---

### User Story 4 - Choose the fill from a dropdown (Priority: P1)

On the Nailing area tab, below the nailing area, the fill is picked from a dropdown of thumbnails. A fill the image does not allow is disabled and shows its reason. When an image change makes the chosen fill unavailable, the fill falls back to Outline and the page says so.

**Why this priority**: an unavailable fill must never be left selected, or the person gets a refusal later.

**Independent Test**: pick each image type in turn and open the Fill dropdown. Then change the image while Motif is chosen.

**Acceptance Scenarios**:

1. **Given** a photograph, **When** the person opens the Fill dropdown, **Then** Motif and Grid following the contours are disabled, each with the reason "Needs solid shapes".
2. **Given** Motif is chosen with solid shapes, **When** the image becomes a photograph, **Then** the fill becomes Outline and the page shows "Fill set to Outline. Motif needs solid shapes."

---

### User Story 5 - Move through the three tabs (Priority: P2)

The three tabs appear as a tab bar. A tab can be reached by its label once the person has reached it. Next and Back move one tab.

**Why this priority**: the tab order follows the dependencies between choices, and the bar must show which tabs are open.

**Independent Test**: open a new composition, reach each tab with Next, go back with Back, and try to reach a tab that was not reached yet.

**Acceptance Scenarios**:

1. **Given** a new composition on the Source tab, **When** the person looks at the tab bar, **Then** Image is the next reachable tab and the later tabs are disabled.
2. **Given** the Nailing area tab is open, **When** the person chooses Back, **Then** the Image tab opens.
3. **Given** Generate has run, **When** the person changes any value, **Then** the report is cleared, and the stage stops showing the nails of the last run until the nails are generated again.

---

### User Story 6 - A stored nailing area stays read only (Priority: P2)

When the person picks a stored nailing area, the Nailing area tab shows its name, the number of compositions that use it and a note that its size and offset are read only.

**Why this priority**: a stored nailing area is shared by its compositions, so a change would move the nails of all of them.

**Independent Test**: pick Nailing area 1 on Support A and open the Nailing area tab.

**Acceptance Scenarios**:

1. **Given** Nailing area 1 is stored on Support A and used by two compositions, **When** the person picks it and opens the Nailing area tab, **Then** no shape or size control is editable, and the note names Nailing area 1 and the two compositions.

---

### User Story 7 - Name, rename and delete a composition (Priority: P2)

The Source tab has a Name field. The name is required before Generate, which saves the composition. Once saved, the person can rename the composition or delete it on the Nailing area tab.

**Why this priority**: the list of compositions needs names to tell saved compositions apart. Rename and Delete keep the list usable after the first save.

**Independent Test**: create a composition with an empty name, give it a name, generate it, rename it and delete it.

**Acceptance Scenarios**:

1. **Given** a composition with an empty name, **When** the person chooses Generate, **Then** nothing is saved or run, and the page says that the name is missing.
2. **Given** a saved composition, **When** the person renames it, **Then** the list shows the new name.
3. **Given** a saved composition, **When** the person chooses Delete composition, **Then** the composition is removed from the list.

---

### Edge Cases

- Changing the support resets the nailing area to New nailing area (spec 011, contract section 5).
- A stored nailing area of another support is not listed in the Nailing area dropdown.
- A new nailing area whose name another nailing area of the project already uses is refused, as FR-028 requires.
- Image changed to No image while the fill needs an image: the fill becomes Outline and the notice says so.
- CSV coordinates cannot be picked in this version, so no CSV nailing area is created.
- Long names of supports, nailing areas and images are shortened on screen. The full name stays in the accessible name.
- A window narrower than 960 px: the stage and the panel stack, as in spec 011. Every dropdown stays usable.

## Requirements *(mandatory)*

### Functional Requirements

**Tabs and stage**

- **FR-001**: The Nails page has three tabs in this order: Source, Image and Nailing area. This replaces the five steps of spec 011 (FR-002). A tab can be reached by its label once it has been reached. Next and Back move one tab. Back on Source returns to the list. A saved composition opens on the Source tab, and every tab is reachable at once. When the first spool of the project is validated, the Nails page opens on its list of compositions and nailing areas, with no composition started.
- **FR-002**: The stage stays visible on every tab. It shows the support and the image as edited (spec 011, FR-003), the nailing area outline on every tab, and the nails on every tab after Source.

**Source tab**

- **FR-003**: The Source tab has two dropdowns, Support and Image, and the Name field of the composition (FR-022). The Support dropdown lists the supports of the project. When the project has exactly one support, or exactly one image, a new composition selects that support or that image. The nailing area is chosen on the Nailing area tab (FR-004).
- **FR-004**: The Nailing area dropdown is on the Nailing area tab. It lists New nailing area first, then the stored nailing areas of the chosen support, a separator that cannot be chosen, and the eleven shapes (FR-007). Each stored nailing area has a thumbnail of its shape and shows the number of compositions that use it.
- **FR-005**: Choosing a support resets the nailing area to New nailing area (spec 011, contract section 5).
- **FR-006**: The Image dropdown lists No image first, then every imported image. Each image has a thumbnail, its name and its type (Photograph or Solid shapes). The type is set on the Images page and is not edited on the Nails page (spec 011, FR-004).

**Nailing area tab**

- **FR-007**: A new nailing area takes one of eleven shapes, in this order: Circle, Ellipse, Rectangle, Square, Regular polygon, Heart, Drop, Star, Clover, Crescent moon and CSV coordinates. This is the shape list of the support picker. CSV coordinates is disabled in this version, with the same reason as on the support page. The shapes are the entries of the Nailing area dropdown (FR-004), as thumbnails, and each thumbnail has an accessible name. Choosing a shape while a stored nailing area is shown starts a new nailing area. This replaces the shape list of spec 011 (FR-005).
- **FR-008**: The size fields follow the shape, as the shape panel of the Supports page does. Circle takes a diameter. Square takes a side. Regular polygon, Star and Crescent moon take a diameter, the shorter side of their box. Ellipse, Rectangle, Heart, Drop and Clover take a width and a height (bounding box). CSV coordinates takes no size field, because this version cannot read its file. The nailing area offset x and y in mm stays as in spec 011 (FR-005, ADR 0038).
- **FR-008a**: The details of the shape are the ones of the Supports page: the corner of a rectangle and a square, the sides of a regular polygon, the points and the inner radius of a star, the circle radius and offset of a crescent moon, the petals and the petal width of a clover, the exponent m of a drop. A new nailing area starts on the defaults of the support picker. A value typed in a field stays when the shape changes, and a value out of range stops Generate. The details are stored with the nailing area in the `.loomora` file, in its shape member, which the core reads as it reads the shape of a support (no change of the file format).
- **FR-009**: The core accepts a nailing area of each of the eleven shapes. The nails of a nailing area lie inside its outline.
- **FR-010**: A stored nailing area is read only on the Nailing area tab. The tab shows its name and the number of compositions that use it.
- **FR-028**: The name of a nailing area is unique in the project. A new nailing area whose name another nailing area of the project uses is refused on save, as for compositions (research R6).

**Image tab**

- **FR-011**: The Image tab holds these groups, collapsed by default. Position and size holds Image x and Image y (mm, from the center of the crop frame) and Size (10 to 300 percent, default 100). Orientation holds rotate left, rotate right, mirror horizontal, mirror vertical and Rotation (from -180 to 180 degrees). Tone holds Brightness, Contrast and Gamma. Filters holds Blur, Threshold, Grayscale and Invert. Reset all edits sits outside the groups.
- **FR-012**: Rotate left and rotate right turn the image by 90 degrees. Mirror horizontal and mirror vertical are toggles.
- FR-013 and FR-014 are not used: the image has no crop to the support and no centering.
- **FR-015**: The adjustments are Brightness (-100 to 100, default 0), Contrast (-100 to 100, default 0), Gamma (0.1 to 3, default 1), Blur (0 to 100, default 0), Threshold (0 to 255, off until its check is on, the slider then sets the value) and two checkboxes, Grayscale and Invert. Each adjustment changes the image on the stage continuously while its slider is dragged.
- **FR-016**: Reset all edits restores Image x, Image y, orientation, rotation, size and the adjustments to their defaults.
- **FR-017**: Every image control is disabled while No image is chosen.

**Fill (Nailing area tab)**

- **FR-018**: The Fill dropdown, on the Nailing area tab, lists the six fills. Each entry has a thumbnail and its name. A fill the image does not allow is disabled and shows its reason (spec 011, FR-007).
- **FR-019**: When an image change makes the chosen fill unavailable, the fill becomes Outline. The page shows the notice "Fill set to Outline. [fill name] [reason]."
- **FR-020**: The sub-options of the chosen fill appear under the Fill dropdown. Density shows its method (blue noise, Voronoi halftoning, Poisson disk sampling). Motif shows its pattern (hatching, triangulation) and its step. Grid and Grid following the contours show the grid spacing (spec 011, FR-012).

**Options and Generate (Nailing area tab)**

- **FR-021**: The Options section of the Nailing area tab holds the number of nails (5 to 100,000, default 500), the nail diameter and the minimum distance (spec 011, FR-012, unchanged).
- **FR-022**: The Nailing area tab shows, after the Options section, the storage note of the fill, the Generate button and the report (spec 011, FR-013). The tab shows no summary line. The Name field on the Source tab is required before Generate.
- **FR-023**: The Nails page has no Save button. Generate first saves the composition held by the editor, storing a new nailing area before it, and then runs the fill. A missing name or a refused save stops the run, and the reason is shown. A name that another composition of the project already uses is refused with the message "The name is already used in the project." A change to any value after Generate clears the report and stops the stage from showing the nails of that run. A successful run that creates the first composition of the project opens the Compute path tab.
- **FR-024**: On the Nailing area tab, a saved composition has a Rename button and a Delete button. Rename applies the name rule of FR-023 before the new name is kept. Rename changes the name shown in the list. Delete removes the composition from the list.

**Platform and tests**

- **FR-025**: This feature builds the WinUI 3 UI only. Its controls, labels and order match the approved design. Each other UI follows in its own spec.
- **FR-026**: Each control has an automation id and an accessible name, listed in `tests/ui/automation-ids.md`. The ids of the five-step wizard are removed in the same change (spec 011, FR-022).
- **FR-027**: The UI test scenarios cover each tab, each dropdown, and the name, rename and delete of a composition. They replace `tests/ui/scenarios/nails-wizard-steps.json`.

### Key Entities *(include if feature involves data)*

- **Nailing area**, **layout** and **computed name** name the same item: this spec says nailing area, the core API says layout, and the core field is `computed_name`.
- **Composition**: a name, one nailing area, at most one image with its edits, and the settings of one fill. Its nails are computed for an image-dependent fill (spec 011).
- **Nailing area**: a shape from the eleven, its sizes and details (FR-008, FR-008a), its offset and its minimum distance. A stored nailing area also has a name and the compositions that use it. Its nails are shared by its compositions when its fill stores them (spec 011).
- **Image edit**: the Image x and y, the orientation, the rotation, the size and the adjustments of one composition.
- **Image**: an imported file, with its name and its type, listed in the Image dropdown. The type is set on the Images page.
- **Image**: the image as placed and edited on one composition, on the Image tab.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A person builds a composition with a new nailing area, an image, a fill and generated nails by visiting each tab once, in order, without leaving the page.
- **SC-002**: In 100% of the cases checked, the nailing area shape list matches the support picker list: the same eleven shapes in the same order.
- **SC-003**: In 100% of the cases tested, each image control (orientation, rotation, size and adjustments) changes the image on the stage.
- **SC-004**: In 100% of the cases tested, every disabled fill and image control shows its reason.
- **SC-005**: In 100% of the cases tested, every dropdown entry, radio button and tab has an accessible name.
- **SC-006**: In 100% of the cases tested, a change of a value after Generate clears the report.
- **SC-007**: In 100% of the cases tested, the nails generated for each of the eleven nailing area shapes lie inside the outline.
- **SC-008**: In 100% of the cases tested, a composition with an empty name, or with a name another composition of the project already uses, cannot be saved by Generate, and a renamed composition shows its new name in the list.

## Assumptions

- The approved design is the owner's Claude Design prototype of the Nails page. The owner keeps it outside the repository.
- Thumbnails are drawn from the shape or the image. They are not stored in the `.loomora` file.
- Gamma and Threshold change the image on the stage, as the other adjustments do.
- Continuous redraw during a drag (FR-015) calls the core at each step of the drag. The response time target for that redraw is 100 ms per step (plan). It is measured in iteration 3 (T008 in tasks.md).
- The support picker and the nailing area share one list of shapes in the core. A change to the support list also changes the nailing area list.
- The rules of spec 011 (availability, storage, refusals, sharing and Compute path) stay as they are. Files saved before this change are not supported (see Not included).
- Open point: whether Generate should also write the `.loomora` file is not decided. Today only the title-bar Save writes it.
- Open point: a filter that would keep only the nailing areas whose nails do not depend on the image content is not implemented. The model has no flag for it, because only the fills depend on the image. The Nailing area dropdown lists every stored nailing area of the support.
- The Compute path page fills, when it opens, only the fields the project does not hold. These are the composition (when the project has exactly one), the first spool, the maximum string length in meters (the length of that spool) and the number of lines. The number of lines is the spool length in millimeters divided by the smaller side of the extent of the nails of the layout, rounded to the nearest integer and kept between 1 and the field maximum. It stays empty when there is no composition, no spool, no nail, or when that side is 0. A choice made later on the page fills nothing. The opacity field shows the opacity of the chosen spool, and 0.1 is the default of a new spool.
- Open point: when the page opens with a composition and no spool, the line count stays empty and the maximum string length keeps its value. The computed defaults need a spool, so the static defaults (3000 lines, 300 m) do not apply in that case. Whether they should is not decided.
