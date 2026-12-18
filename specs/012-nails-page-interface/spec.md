# Feature Specification: Nails page interface (six tabs, dropdowns, picture edits)

**Feature Branch**: `feat/nails-page-interface` (worktree created by T000 in tasks.md)

**Created**: 2026-12-12

**Status**: Draft

**Input**: User description: "Implemente cette nouvelle interface à la place de spec 011." The design is the owner's Claude Design prototype of the Nails page, kept outside the repository.

**Supersedes**: the interface parts of spec 011 (`docs/implementation/specs/011-nails-wizard/spec.md`): the five-step wizard of FR-002, the source step of FR-004, the automation ids of FR-022, and the wizard layout of its Scope. The rules of spec 011 (availability, storage, refusals, sharing, Compute path) and ADR 0044 stay as they are.

## Scope

The Nails page keeps its list of zones and compositions. A new item opens a wizard of six tabs: Source, Picture, Zone, Fill, Options and Generate. The stage shows the support and the picture on every tab, and the nails on every tab after Source.

**Included**: the six tabs and their order, the dropdowns with thumbnails (Support and Image on the Source tab, Zone on the Zone tab, Fill on the Fill tab), the zone shapes of the support picker in the Zone dropdown, the picture controls of the Picture tab (position, orientation, size, crop, centring, adjustments, reset), the sub-options of each fill, the Options and Generate tabs, the composition name with rename and delete, the UI test scenarios and the automation ids of the new page.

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
| `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml` and `NailsPage.*.cs` | Rebuilt for six tabs, dropdowns and picture controls. |
| `tests/ui/scenarios/nails-wizard-steps.json`, `tests/ui/automation-ids.md`, `tools/gen_ui_scenarios.py` | Rewritten for the six tabs and the new ids. |
| Zone geometry of the core (`core/src/placement/`) | Accepts a zone of each of the eleven shapes (FR-009). |
| `.loomora` schema `compute.schema.json` and `tools/check_loomora.py` | No schema change (research R1, R7). |
| Archived contracts of spec 011 (`contracts/nails-page.md`, sections 2, 3 and 6) | Superseded by this spec. The archived files stay as history. |
| Requirements document §12 (interface and user flow) and §2.2 (functional parity) | §12: wording of the nail screens. §2.2: the parity sentence for the Nails page. |
| `core/src/c_api_placement.cpp`, `core/src/placement/`, `core/include/loomora_placement.h` | Additive `fit` key. The zone name rule becomes project-wide: a zone name used on another support is refused (FR-028). |
| `core/src/jobs/jobs.cpp`, `core/src/c_api_jobs.cpp`, `core/include/loomora_project.h` | New refusal `composition.duplicate_name` in the check of `loomora_jobs_validate` (FR-023). |
| `core/tests/placement/test_c_api.cpp` | The per-frame zone name tests move to the project scope. |
| `core/tests/format/field_matrix.json`, `tools/gen_field_matrix.py` | Regenerated when a line of the zone or composition name rule changes. |
| `tests/ui/scenarios/` | Wizard scenarios removed. Other scenario files and `tests/ui/matrix-values.json` updated. |
| `docs/requirements-specification.md` §2.2 and §2.3 | §2.2: parity sentence for the Nails page. §2.3: the other UIs listed as postponed. §12: wording of the nail screens (Impact row above). |

## Clarifications

### Session 2026-12-12

- Q: Should each composition have a name that the person types before saving, and can the person rename or delete it from the editor? → A: Option A. A Name field on the Generate tab, required before Save. Rename and Delete buttons in the editor.
- Q: Should the CSV coordinates shape be disabled on the Zone tab, with the same reason as on the support page, until reading a CSV file is available? → A: Option A. Shown disabled, with the same reason as on the support page: reading a CSV file is not available in this version.
- Q: When the person opens a saved composition, should the editor start on the Source tab with every tab reachable at once? → A: Option A. Opens on the Source tab, and every tab is reachable at once.
- Plan decision, 2026-12-12: a circular crop may place nails along the edge of the disc, and the owner accepts it (research R4).
- Plan decision, 2026-12-12: the name of a zone and the name of a composition are each unique in the project. The owner chose to align the zone rule on the composition rule (answer 5 above). The core rule for zones changes from per frame to per project (research R6).
- Q: While the person drags the Brightness, Contrast, Gamma, Blur or Threshold slider, should the stage redraw the picture continuously, or only when the slider is released? → A: Option B. Every slider updates the picture on the stage continuously while it is dragged.
- Q: Should Save refuse a composition whose name is already used by another composition of the project? → A: Option A. Save is refused with a message that the name is already used in the project.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Choose the support, the zone and the image from dropdowns (Priority: P1)

A person opens the Source tab. Support and Image are dropdowns, and the zone is chosen in the Zone dropdown of the Zone tab. The Zone and Image dropdowns show a thumbnail for each entry, so the person recognises a shape or a picture without reading its name.

**Why this priority**: every composition starts here. No other tab can be used before a support is chosen.

**Independent Test**: open a project with two supports and two pictures, open each dropdown, and pick each entry. The stage follows each choice, and the Generate tab shows no summary line.

**Acceptance Scenarios**:

1. **Given** Support A with two stored zones, **When** the person opens the Zone dropdown on the Zone tab, **Then** New zone is the first entry, followed by the two stored zones, a separator and the shapes. Each stored zone has a thumbnail of its shape and the number of compositions that use it.
2. **Given** Support B with no stored zone, **When** the person picks Support B, **Then** the zone becomes New zone, and the Zone dropdown lists New zone, the separator and the shapes, with no stored zone.
3. **Given** two imported pictures, **When** the person opens the Image dropdown, **Then** No picture is the first entry, followed by both pictures. Each picture has a thumbnail, its name and its type.

---

### User Story 2 - Draw a new zone with any shape of the support (Priority: P1)

On the Zone tab, a new zone takes one of the eleven shapes of the support picker. The shape is picked in the Zone dropdown, as a thumbnail, and the size fields follow the shape.

**Why this priority**: the zone is the area that receives the nails. A shape the support can have must also be available for the zone.

**Independent Test**: for each of the eleven shapes, pick it and check its thumbnail, its size fields and its outline on the stage.

**Acceptance Scenarios**:

1. **Given** a new zone, **When** the person opens the Zone dropdown, **Then** the eleven shapes appear after the separator, in the order of the support picker, as thumbnails, each with an accessible name.
2. **Given** Circle is picked, **When** the Zone tab is shown, **Then** the only size field is the diameter.
3. **Given** the Zone tab is open, **When** the person opens the Zone dropdown, **Then** CSV coordinates is shown disabled, with the reason that reading a CSV file is not available in this version.

---

### User Story 3 - Place and adjust the picture (Priority: P1)

On the Picture tab, the person places the picture under the zone and adjusts it. Each control changes the picture on the stage.

**Why this priority**: the picture-dependent fills read the picture as edited, so the adjustments decide the nails.

**Independent Test**: pick a picture, move each control in turn, check the stage after each change, then choose Reset all edits and check the defaults.

**Acceptance Scenarios**:

1. **Given** No picture, **When** the person opens the Picture tab, **Then** every picture control is disabled.
2. **Given** a picture at rotation 0, **When** the person clicks Rotate left, **Then** the picture turns 90 degrees to the left on the stage and the rotation reads -90 degrees.
3. **Given** a picture at brightness 0, **When** the person moves Brightness to 50, **Then** the picture on the stage becomes brighter.
4. **Given** a picture with edits and a crop set to Circular, **When** the person chooses Reset all edits, **Then** Image x, Image y, orientation, rotation, size and the adjustments return to their defaults, and the crop and the centring keep their values.

---

### User Story 4 - Choose the fill from a dropdown (Priority: P1)

On the Fill tab, the fill is picked from a dropdown of thumbnails. A fill the picture does not allow is disabled and shows its reason. When a picture change makes the chosen fill unavailable, the fill falls back to Outline and the page says so.

**Why this priority**: an unavailable fill must never be left selected, or the person gets a refusal later.

**Independent Test**: pick each picture type in turn and open the Fill dropdown. Then change the picture while Motif is chosen.

**Acceptance Scenarios**:

1. **Given** a photograph, **When** the person opens the Fill dropdown, **Then** Motif and Grid following the contours are disabled, each with the reason "Needs solid shapes".
2. **Given** Motif is chosen with solid shapes, **When** the picture becomes a photograph, **Then** the fill becomes Outline and the page shows "Fill set to Outline. Motif needs solid shapes."

---

### User Story 5 - Move through the six tabs (Priority: P2)

The six tabs appear as a tab bar. A tab can be reached by its label once the person has reached it. Next and Back move one tab.

**Why this priority**: the tab order follows the dependencies between choices, and the bar must show which tabs are open.

**Independent Test**: open a new composition, reach each tab with Next, go back with Back, and try to reach a tab that was not reached yet.

**Acceptance Scenarios**:

1. **Given** a new composition on the Source tab, **When** the person looks at the tab bar, **Then** Picture is the next reachable tab and the later tabs are disabled.
2. **Given** the Fill tab is open, **When** the person chooses Back, **Then** the Zone tab opens.
3. **Given** Generate nails has run, **When** the person changes any value, **Then** the report is cleared, and the stage stops showing the nails of the last run until the nails are generated again.

---

### User Story 6 - A stored zone stays read only (Priority: P2)

When the person picks a stored zone, the Zone tab shows its name, the number of compositions that use it and a note that its size and offset are read only.

**Why this priority**: a stored zone is shared by its compositions, so a change would move the nails of all of them.

**Independent Test**: pick Zone 1 on Support A and open the Zone tab.

**Acceptance Scenarios**:

1. **Given** Zone 1 is stored on Support A and used by two compositions, **When** the person picks it and opens the Zone tab, **Then** no shape or size control is editable, and the note names Zone 1 and the two compositions.

---

### User Story 7 - Name, rename and delete a composition (Priority: P2)

The Generate tab has a Name field. The name is required before Generate nails, which saves the composition. Once saved, the person can rename the composition or delete it from the editor.

**Why this priority**: the list of compositions needs names to tell saved compositions apart. Rename and Delete keep the list usable after the first save.

**Independent Test**: create a composition with an empty name, give it a name, save it, rename it and delete it.

**Acceptance Scenarios**:

1. **Given** a composition with an empty name, **When** the person chooses Generate nails, **Then** nothing is saved or run, and the page says that the name is missing.
2. **Given** a saved composition, **When** the person renames it, **Then** the list shows the new name.
3. **Given** a saved composition, **When** the person chooses Delete composition, **Then** the composition is removed from the list.

---

### Edge Cases

- Changing the support resets the zone to New zone (spec 011, contract section 5).
- A stored zone of another support is not listed in the Zone dropdown.
- Circular crop hides the parts of the picture outside the disc. It is not a refusal. A mesh with contours may place nails along the edge of the disc. This is accepted (plan decision, research R4).
- A new zone whose name another zone of the project already uses is refused, as FR-028 requires.
- Picture changed to No picture while the fill needs a picture: the fill becomes Outline and the notice says so.
- CSV coordinates cannot be picked in this version, so no CSV zone is created.
- Long names of supports, zones and pictures are shortened on screen. The full name stays in the accessible name.
- A window narrower than 960 px: the stage and the panel stack, as in spec 011. Every dropdown stays usable.

## Requirements *(mandatory)*

### Functional Requirements

**Tabs and stage**

- **FR-001**: The Nails page has six tabs in this order: Source, Picture, Zone, Fill, Options and Generate. This replaces the five steps of spec 011 (FR-002). A tab can be reached by its label once it has been reached. Next and Back move one tab. Back on Source returns to the list. A saved composition opens on the Source tab, and every tab is reachable at once.
- **FR-002**: The stage stays visible on every tab. It shows the support and the picture as edited (spec 011, FR-003), and the nails on every tab after Source. The zone outline is drawn from the Zone tab on, so Source and Picture show none.

**Source tab**

- **FR-003**: The Source tab has two dropdowns: Support and Image. The Support dropdown lists the supports of the project. Each entry shows the number of zones stored on that support. The zone is chosen on the Zone tab (FR-004).
- **FR-004**: The Zone dropdown is on the Zone tab. It lists New zone first, then the stored zones of the chosen support, a separator that cannot be chosen, and the eleven shapes (FR-007). Each stored zone has a thumbnail of its shape and shows the number of compositions that use it.
- **FR-005**: Choosing a support resets the zone to New zone (spec 011, contract section 5).
- **FR-006**: The Image dropdown lists No picture first, then every imported picture. Each picture has a thumbnail, its name and its type (Photograph or Solid shapes). The type is set on the Images page and is not edited on the Nails page (spec 011, FR-004).

**Zone tab**

- **FR-007**: A new zone takes one of eleven shapes, in this order: Circle, Ellipse, Rectangle, Square, Regular polygon, Heart, Drop, Star, Clover, Crescent moon and CSV coordinates. This is the shape list of the support picker. CSV coordinates is disabled in this version, with the same reason as on the support page. The shapes are the entries of the Zone dropdown (FR-004), as thumbnails, and each thumbnail has an accessible name. Choosing a shape while a stored zone is shown starts a new zone. This replaces the shape list of spec 011 (FR-005).
- **FR-008**: The size fields follow the shape. Circle takes a diameter. Square takes a side. Ellipse, Rectangle, Regular polygon, Heart, Drop, Star, Clover and Crescent moon take a width and a height (bounding box). CSV coordinates takes no size field, because this version cannot read its file. The zone offset x and y in mm stays as in spec 011 (FR-005, ADR 0038).
- **FR-009**: The core accepts a zone of each of the eleven shapes. The nails of a zone lie inside its outline.
- **FR-010**: A stored zone is read only on the Zone tab. The tab shows its name and the number of compositions that use it.
- **FR-028**: The name of a zone is unique in the project. A new zone whose name another zone of the project uses is refused on save, as for compositions (research R6).

**Picture tab**

- **FR-011**: The Picture tab holds these controls, in this order: Image x and Image y (mm, from the centre of the crop frame), Orientation (rotate left, rotate right, mirror horizontal, mirror vertical), Rotation (-180 to 180 degrees), Size (10 to 300 percent, default 100), Crop to the support, Centring, Adjustments and Reset all edits.
- **FR-012**: Rotate left and rotate right turn the picture by 90 degrees. Mirror horizontal and mirror vertical are toggles.
- **FR-013**: Crop to the support has two values. Circular keeps a disc inscribed in the support. Rectangular keeps the rectangle around the support. The default is Rectangular.
- **FR-014**: Centring has three values: Centre on the subject (default), Centre on the frame and Manual. It sets how the crop frame is placed on the picture.
- **FR-015**: The adjustments are Brightness (-100 to 100, default 0), Contrast (-100 to 100, default 0), Gamma (0.1 to 3, default 1), Blur (0 to 100, default 0), Threshold (0 to 255, off until its check is on, the slider then sets the value) and two checkboxes, Grayscale and Invert. Each adjustment changes the picture on the stage continuously while its slider is dragged.
- **FR-016**: Reset all edits restores Image x, Image y, orientation, rotation, size and the adjustments to their defaults. It keeps the crop and the centring.
- **FR-017**: Every picture control is disabled while No picture is chosen.

**Fill tab**

- **FR-018**: The Fill tab has a dropdown of the six fills. Each entry has a thumbnail and its name. A fill the picture does not allow is disabled and shows its reason (spec 011, FR-007).
- **FR-019**: When a picture change makes the chosen fill unavailable, the fill becomes Outline. The page shows the notice "Fill set to Outline. [fill name] [reason]."
- **FR-020**: The sub-options of the chosen fill appear on the Fill tab. Density shows its method (blue noise, Voronoi halftoning, Poisson disk sampling). Motif shows its pattern (hatching, triangulation) and its step. Grid and Grid following the contours show the grid spacing (spec 011, FR-012).

**Options and Generate tabs**

- **FR-021**: The Options tab holds the number of nails (5 to 100,000, default 500), the nail diameter and the minimum distance (spec 011, FR-012, unchanged).
- **FR-022**: The Generate tab shows a Name field, the storage note of the fill, the Generate nails button and the report (spec 011, FR-013). The Generate tab shows no summary line. The Name field is required before Generate nails.
- **FR-023**: The Nails page has no Save button. Generate nails first saves the composition held by the editor, storing a new zone before it, and then runs the fill. A missing name or a refused save stops the run, and the reason is shown. A name that another composition of the project already uses is refused with the message "The name is already used in the project." A change to any value after Generate nails clears the report and stops the stage from showing the nails of that run. A successful run that creates the first composition of the project opens the Compute path tab.
- **FR-024**: The editor of a saved composition has a Rename button and a Delete button. Rename applies the name rule of FR-023 before the new name is kept. Rename changes the name shown in the list. Delete removes the composition from the list.

**Platform and tests**

- **FR-025**: This feature builds the WinUI 3 UI only. Its controls, labels and order match the approved design. Each other UI follows in its own spec.
- **FR-026**: Each control has an automation id and an accessible name, listed in `tests/ui/automation-ids.md`. The ids of the five-step wizard are removed in the same change (spec 011, FR-022).
- **FR-027**: The UI test scenarios cover each tab, each dropdown, and the name, rename and delete of a composition. They replace `tests/ui/scenarios/nails-wizard-steps.json`.

### Key Entities *(include if feature involves data)*

- **Zone**, **layout** and **computed name** name the same item: this spec says zone, the core API says layout, and the core field is `computed_name`.
- **Composition**: a name, one zone, at most one picture with its edits, and the settings of one fill. Its nails are computed for a picture-dependent fill (spec 011).
- **Zone**: a shape from the eleven, its size, its offset and its minimum distance. A stored zone also has a name and the compositions that use it. Its nails are shared by its compositions when its fill stores them (spec 011).
- **Picture edit**: the Image x and y, the orientation, the rotation, the size, the crop, the centring and the adjustments of one composition.
- **Image**: an imported file, with its name and its type, listed in the Image dropdown. The type is set on the Images page.
- **Picture**: the image as placed and edited on one composition, on the Picture tab.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A person builds a composition with a new zone, a picture, a fill and generated nails by visiting each tab once, in order, without leaving the page.
- **SC-002**: In 100% of the cases checked, the zone shape list matches the support picker list: the same eleven shapes in the same order.
- **SC-003**: In 100% of the cases tested, each picture control (orientation, rotation, size, crop, centring and adjustments) changes the picture on the stage.
- **SC-004**: In 100% of the cases tested, every disabled fill and picture control shows its reason.
- **SC-005**: In 100% of the cases tested, every dropdown entry, radio button and tab has an accessible name.
- **SC-006**: In 100% of the cases tested, a change of a value after Generate nails clears the report.
- **SC-007**: In 100% of the cases tested, the nails generated for each of the eleven zone shapes lie inside the outline.
- **SC-008**: In 100% of the cases tested, a composition with an empty name, or with a name another composition of the project already uses, cannot be saved by Generate nails, and a renamed composition shows its new name in the list.

## Assumptions

- The approved design is the owner's Claude Design prototype of the Nails page. The owner keeps it outside the repository.
- Thumbnails are drawn from the shape or the picture. They are not stored in the `.loomora` file.
- Centring sets how the crop frame is placed on the picture. Image x and y stay editable in every centring mode.
- Gamma and Threshold change the picture on the stage, as the other adjustments do.
- Continuous redraw during a drag (FR-015) calls the core at each step of the drag. The response time target for that redraw is 100 ms per step (plan). It is measured in iteration 3 (T008 in tasks.md).
- The crop and the centring return to the Picture tab. The Composition tab had dropped them, and the owner asked for them again. The core supports the Circular crop for Nails through the `fit` key (research R4).
- The support picker and the zone share one list of shapes in the core. A change to the support list also changes the zone list.
- The rules of spec 011 (availability, storage, refusals, sharing and Compute path) stay as they are. Files saved before this change are not supported (see Not included).
- Open point: whether Generate nails should also write the `.loomora` file is not decided. Today only the title-bar Save writes it.
- Open point: a filter that would keep only the zones whose nails do not depend on the picture content is not implemented. The model has no flag for it, because only the fills depend on the picture. The Zone dropdown lists every stored zone of the support.
- The Compute path page fills, when it opens, only the fields the project does not hold. These are the composition (when the project has exactly one), the first spool, the maximum string length in metres (the length of that spool) and the number of lines. The number of lines is the spool length in millimetres divided by the smaller side of the extent of the nails of the layout, rounded to the nearest integer and kept between 1 and the field maximum. It stays empty when there is no composition, no spool, no nail, or when that side is 0. A choice made later on the page fills nothing. The opacity field shows the opacity of the chosen spool, and 0.1 is the default of a new spool.
- Open point: when the page opens with a composition and no spool, the line count stays empty and the maximum string length keeps its value. The computed defaults need a spool, so the static defaults (3000 lines, 300 m) do not apply in that case. Whether they should is not decided.
