# Feature Specification: Composition tab (WinUI 3)

**Feature Branch**: `007-job-composition` (not created yet; no commit made)

**Created**: 2026-11-27

**Status**: Draft (owner decisions recorded, 2026-11-27)

**Scope**: WinUI 3 UI only (owner's decision). The other UIs are out of this specification.

**Input**: User description: "Support: the default shape is a rectangle, not a circle. A file-format change. In Computation, between Network and Compute nails, a new tab that combines the image, the support and the nail layout, with a large preview. Choose the support first; then the nail layout, centred on the support by default, positioned in x and y by input fields or by dragging it in the preview; then the image, edited as in the Compute path edit window (resize, move, crop), by input or by mouse in the preview. The Edit image for this job button of Compute path disappears; Compute path selects a composition instead."

## Reading of the request and owner decisions

- The default-shape change is a UI default: a new support starts as a rectangle. It changes no stored value.
- The file-format change is an **additive** storage of what the new tab decides: the layout position on the support, the image geometry and the image adjustments of a job. Today the job edit lives only in memory, and compute.json has no place for a layout position.
- The new tab is named **Composition**. A composition is a named project item, like images, supports, nail layouts and spools: several can exist, each reusable by any number of results.
- **Decided**: Compute nails takes a composition as its input (instead of its own image, support and nail layout).
- **Decided**: the image adjustments are edited in the Composition tab.
- **Decided**: a layout that would put any nail outside its support is refused.
- **Decided**: the format change is additive; the format version stays the same.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Compose a job in the Composition tab (Priority: P1)

The person opens the Composition tab, placed in the Computation group between Network and Compute nails. The tab asks for the support first. Once a support is chosen, it offers its nail layouts, then the images. A large preview shows the support outline, the nails of the layout and the image with its crop frame, as the large preview of the Compute path edit window does today. The person saves the result as a named composition.

**Why this priority**: It is the feature itself. Compute nails and Compute path both need a composition.

**Independent Test**: From an empty composition list, choose a support, a nail layout and an image, adjust them, save a composition named "Test", and check that it appears in the list with the values shown in the preview.

**Acceptance Scenarios**:

1. **Given** a project with one support, one nail layout and one image, **When** the person opens the Composition tab, **Then** only the support selector is enabled; the layout and image selectors are disabled until a support is chosen.
2. **Given** a support is chosen, **When** the person chooses a nail layout, **Then** the layout is placed at the centre of the support (x = 0.0 mm, y = 0.0 mm) and the preview shows it there.
3. **Given** a support and a layout are chosen, **When** the person chooses an image, **Then** the image appears in the preview with the default fit (rectangular, centred on the subject), and the imported image is unchanged.
4. **Given** a complete composition, **When** the person saves it with a name, **Then** it appears in the list of compositions of the project and survives closing and reopening the project with every value unchanged.
5. **Given** a project with no image, **When** the person opens the Composition tab, **Then** the tab says that an image must be imported first, and no composition can be saved.

---

### User Story 2 - Position the nail layout on the support (Priority: P1)

The person places the nail layout on the support. The default is the centre of the support. The person types the horizontal position (x) and the vertical position (y) in millimetres, or drags the layout in the large preview with the mouse. Both methods show the same value.

**Why this priority**: The layout position is new stored information; the task is not complete without it.

**Independent Test**: Choose a 200 mm × 200 mm support and a layout; type x = 20 and y = −10; check the preview and the stored values; then drag the layout with the mouse and check that the input fields show the new values.

**Acceptance Scenarios**:

1. **Given** a layout is chosen on a support, **When** no position was set, **Then** x and y both show 0.0 mm.
2. **Given** x = 20.0 is typed, **When** the field loses focus, **Then** the layout moves 20 mm to the right in the preview and the stored value is 20.0.
3. **Given** the layout is dragged in the preview, **When** the mouse button is released, **Then** the x and y fields show the new position to 0.1 mm.
4. **Given** a move would place any nail outside the support, **When** the change is made, **Then** the move is refused, the layout keeps its last valid position, and the reason is shown.
5. **Given** a value that is not a number is typed, **When** the person confirms, **Then** the previous value is kept and a message names the field.

---

### User Story 3 - Edit the image and its adjustments in the Composition tab (Priority: P1)

The person edits the image in the Composition tab, with the same controls and the same behaviour as the Compute path edit window: rotation by quarter turns and by slider, mirror (horizontal and vertical), zoom, move, free or square crop, circular or rectangular fit, centring choice, and the image adjustments (brightness, contrast, gamma, blur, threshold, grayscale, invert). Every geometry change can be made by input and by mouse in the large preview. The imported image never changes.

**Why this priority**: The image is one of the three parts of the composition, and its geometry and adjustments are stored for the first time.

**Independent Test**: On a composition with an image, zoom to 150 %, rotate 90°, move the picture by 30 px to the right by drag, crop to a 200 × 120 px frame, set brightness to 10; save; reopen; check that the values and the preview are the same, and that the source image file is byte-identical.

**Acceptance Scenarios**:

1. **Given** an image is chosen, **When** the person drags the picture in the preview, **Then** the picture moves with the pointer and the pan values update.
2. **Given** an image is chosen, **When** the person drags a corner or an edge of the crop frame, **Then** the frame resizes, keeps a minimum size, and the width and height fields update.
3. **Given** the fit is set to circular, **When** the preview is shown, **Then** the crop frame is drawn as a circle and the saved crop is the circle's bounding square.
4. **Given** any change in the tab, **When** the person opens the Images page, **Then** the imported image is unchanged.
5. **Given** the person zooms out so that the picture no longer covers the crop frame, **When** the change is made, **Then** the uncovered area is shown clearly and the composition is still saved.

---

### User Story 4 - Compute nails from a composition (Priority: P2)

Compute nails takes one composition as its input. Its own image, support and nail layout selectors are replaced by one composition selector. The nails it generates replace the nails of the composition's nail layout, computed on the composition's support, at the composition's position, with the composition's image as edited. Its placement method, its parameters and its target zones are unchanged. The number of nails, the zone and the minimum distance of the layout are still set on the Nail layouts page.

**Why this priority**: It connects the composition to the nail generation. It can follow User Stories 1 to 3.

**Independent Test**: Create a composition with a layout of 200 nails on a 200 mm support, offset it by 10 mm; run Generate nails with the edge placement; check that every generated nail lies inside the support and that the layout now holds the generated nails.

**Acceptance Scenarios**:

1. **Given** the Compute nails page, **When** it is opened, **Then** the image, support and nail layout selectors are absent and one composition selector is shown.
2. **Given** a composition is chosen, **When** Generate nails is run, **Then** the nails replace those of the composition's layout, and each lies inside the composition's support at its position.
3. **Given** a generated nail would fall outside the support, **When** the run finishes, **Then** the run is refused with the reason, and the layout keeps its previous nails.
4. **Given** the chosen composition is incomplete (its layout, support or image is missing), **When** the page is shown, **Then** Generate nails is disabled and the reason is shown.
5. **Given** a layout whose nails are replaced is used by results, **When** the run would replace them, **Then** the person is asked to confirm the deletion of those results first; nothing is deleted before the confirmation.

---

### User Story 5 - Choose a composition in Compute path (Priority: P2)

Compute path no longer has the Edit image for this job button, nor its own image, support and nail layout selectors. It has one composition selector, with a summary of the composition (support, layout, image, position, number of changes made to the image). The rest of Compute path (spools, algorithm, parameters, result name) is unchanged.

**Why this priority**: It connects the composition to the computation of the path.

**Independent Test**: Create two compositions; in Compute path, select the second one; check that the summary shows its values and that the result computed uses its support, layout and image geometry.

**Acceptance Scenarios**:

1. **Given** the Compute path page, **When** it is opened, **Then** the Edit image for this job button is absent and the image, support and nail layout selectors are absent.
2. **Given** several compositions, **When** the person selects one, **Then** the summary shows its values, and the job uses exactly these values.
3. **Given** no composition exists, **When** the Compute path page is opened, **Then** the selector is empty, a message says to create a composition in the Composition tab, and computing is disabled.
4. **Given** a result was computed from a composition, **When** that composition is edited or deleted later, **Then** the person is asked to confirm the deletion of the results computed from it, and nothing is deleted before the confirmation.

---

### User Story 6 - Default shape of a new support (Priority: P2)

When the person adds a support, the shape selected by default is a rectangle, not a circle. The default dimensions are unchanged (200 mm × 200 mm). The person can still choose any other shape.

**Why this priority**: Small and independent, but it touches every new support.

**Independent Test**: Click the add support button on a new project; check that the shape shown is Rectangle with 200 mm × 200 mm.

**Acceptance Scenarios**:

1. **Given** the Supports page, **When** the person creates a new support, **Then** its shape is Rectangle and its width and height show 200 mm.
2. **Given** an existing circular support, **When** the project is opened, **Then** its shape is still Circle.

---

### Edge Cases

- A support is changed after a composition used it (its size or shape): the composition keeps its values, is marked as needing a check when its layout no longer fits, and Compute path and Compute nails refuse it until the person fixes it. It is never moved silently.
- The layout, the image or the support of a composition is deleted: the composition stays in the project, marked as incomplete; it cannot be used for computation until the person chooses the missing item again.
- A composition is deleted while a result uses it: the results computed from it are listed and deleted only after confirmation.
- The crop frame is larger than the picture after a zoom out: the frame is limited to the picture area, or the uncovered area is shown; the saved values match what is drawn.
- Rotation of 90° with a non-square crop: the frame keeps its size on the support; the picture rotates under it.
- A position typed with more than one decimal: rounded to 0.1 mm, and the displayed value is updated.
- A layout with a very large number of nails: the preview stays responsive; nails too small to see are drawn as simple markers.
- A project saved before this change, with no composition: it opens unchanged; Compute path and Compute nails show their composition selector empty, and no value is invented.
- Two compositions with the same name: refused, with a message asking for a different name.
- Image adjustments already stored for an image before this change: they are not lost (see Assumptions).

## Requirements *(mandatory)*

### Functional Requirements

**Support and default shape**

- **FR-001**: A new support MUST start with the Rectangle shape, 200 mm × 200 mm, instead of Circle. Existing supports are not changed.
- **FR-002**: Exclusion zones keep their current default (a circle of 20 mm).

**Composition tab and order of choices**

- **FR-003**: The Computation group MUST contain a tab named **Composition**, placed between Network and Compute nails, with the same navigation and style as the other pages of that group.
- **FR-004**: The Composition tab MUST show a large preview of the composition: the support outline, the nails of the chosen layout, and the chosen image with its crop frame.
- **FR-005**: The person MUST choose the support first. The nail layout and image selectors stay disabled until a support is chosen, and the tab explains why.
- **FR-006**: After the support, the person chooses a nail layout. Only layouts that belong to the chosen support may be chosen.
- **FR-007**: After the layout, the person chooses an image. The tab explains when no image exists in the project.

**Nail layout position**

- **FR-008**: When a layout is chosen, its position on the support MUST default to the centre of the support (x = 0.0 mm, y = 0.0 mm).
- **FR-009**: The position MUST be editable in millimetres as x (horizontal) and y (vertical), with 0.1 mm precision, through input fields.
- **FR-010**: The position MUST be changeable by dragging the layout in the large preview with the mouse. The input fields and the preview MUST always show the same value.
- **FR-011**: A position that would place any nail of the layout outside the support MUST be refused, with the reason shown. The layout keeps its last valid position.
- **FR-012**: Each position value MUST be a finite number; any other value is refused and the previous value is kept.

**Image edit and adjustments**

- **FR-013**: The image MUST be editable in the Composition tab with the same controls and behaviour as the Compute path edit window: rotation by quarter turns and by slider, mirror horizontal and vertical, zoom, move, free or square crop, circular or rectangular fit, and centring (on the subject, on the frame, or manual).
- **FR-014**: The image adjustments (brightness, contrast, gamma, blur, threshold, grayscale, invert) MUST be editable in the Composition tab, and belong to the composition (§4.2 of the requirements).
- **FR-015**: Every geometry change and adjustment MUST be possible by input and by mouse in the large preview (dragging the picture, dragging the crop frame and its corners).
- **FR-016**: The imported image MUST NOT change through any edit in the tab (§4.1 and §4.2).
- **FR-017**: The picture type (solid shapes or photograph, §4.1) stays on the Images page, per image; it is not part of the composition.

**Composition as a project item**

- **FR-018**: The person MUST be able to save the current choices as a named composition. Several compositions MAY exist in one project. A name is required and must be unique in the project.
- **FR-019**: A composition MUST keep: the support, the nail layout, the layout position (x, y), the image, the image geometry (rotation, mirror, zoom, pan, crop frame, fit, centring) and the image adjustments.
- **FR-020**: The person MUST be able to reopen, rename, edit and delete a composition from the tab.
- **FR-021**: Identifiers of compositions MUST be stable and never reused within a project, as required for all project items (§9.1).

**Compute nails**

- **FR-022**: The Compute nails page MUST take one composition as its input, in place of its own image, support and nail layout selectors.
- **FR-023**: The nails generated MUST replace the nails of the composition's nail layout, and MUST be computed on the composition's support, at the composition's layout position, with the composition's image as edited (geometry and adjustments).
- **FR-024**: A generated nail that would fall outside the support MUST refuse the run, with the reason shown; the layout keeps its previous nails.
- **FR-025**: The placement method, its parameters and the target zones of Compute nails keep their meaning. The number of nails, the zone and the minimum distance of a layout are still set on the Nail layouts page.
- **FR-026**: Replacing the nails of a layout used by results MUST ask the person to confirm the deletion of those results first (§9.1).

**Compute path**

- **FR-027**: The Compute path page MUST NOT show the Edit image for this job button, nor its own image, support and nail layout selectors.
- **FR-028**: The Compute path page MUST show one composition selector with a summary of the selected composition. The job MUST use exactly the values of the selected composition.
- **FR-029**: The other parts of the Compute path page (spools, algorithm, parameters, result name) are unchanged.
- **FR-030**: A result MUST record the composition it was computed with, so that editing a composition never silently changes an existing result.
- **FR-031**: When a composition used by results is edited or deleted, the person MUST be asked to confirm the deletion of those results; nothing is deleted before the confirmation.

**File format**

- **FR-032**: The compositions (layout position, image geometry, image adjustments) MUST be stored in the project file as an **additive** addition: optional members, no change of the format version. A project without compositions is valid and unchanged.
- **FR-033**: A project that contains compositions MUST open in a reader that does not know them, without error, and MUST keep them when that reader rewrites the file (§9.1, minor version rule).
- **FR-034**: The format addition MUST be recorded in an architecture decision (an amendment of the compute parameters decisions) and in the official schema, before the implementation is merged.
- **FR-035**: A composition that refers to a support, a layout or an image that does not exist MUST be opened with a warning naming the missing item; the composition is kept and marked as incomplete.

**Scope and parity**

- **FR-036**: This specification covers the WinUI 3 UI only. Other UIs keep their current behaviour until they are specified. Each function they lack MUST be listed in §2.3 of the requirements as postponed (CLAUDE.md, user interfaces), not left out silently.

**Presentation and interaction**

- **FR-037**: The large preview MUST draw the support at its real dimensions (mm), with millimetre rulers on its top and left edges. Its backdrop is the support's own colour when it has one, and a neutral board colour otherwise.
- **FR-038**: Every drag MUST have a keyboard equivalent: arrow keys move the layout by 0.1 mm and Shift + arrow by 1 mm; the picture and the crop frame can be nudged the same way. The preview is reachable with Tab, in the order of the steps.
- **FR-039**: The controls MUST follow the order of the choices (support, nail layout, position, image, adjustments, save). Each step is numbered, because the order is a real sequence. A later step is not offered before the one it needs.
- **FR-040**: The layout MUST adapt to the window width: the preview and the controls side by side from 1040 px; stacked below it, in two columns from 720 px and in one column below 720 px. The preview never shrinks below 480 px, and no horizontal scrolling appears.
- **FR-041**: The only animated moment is the move of the layout to the centre when a nail layout is chosen. It is skipped when Windows animation effects are off. Direct manipulation (drag, nudge) is never eased.
- **FR-042**: A refusal or an empty state MUST say what happened and what to do next, in the interface's voice, and name the concerned item (the nail number, the field, the page). Messages do not apologise.

### Key Entities *(include if feature involves data)*

- **Support**: an existing item (§3). Its shape default changes only for new supports.
- **Nail layout**: an existing item (§3.4, §9.1). Its nails are expressed in the coordinates of its support, origin at the centre of the support's bounding box, in millimetres. Compute nails replaces its nails.
- **Image**: an existing item (§4.1). Imported pictures are never modified. Its picture type stays on the Images page.
- **Composition** (new): a named, reusable item of the project. It refers to one support, one nail layout and one image, holds the layout position (x, y in mm on the support), the image geometry and the image adjustments. It has a stable identifier. It is the input of Compute nails and of Compute path.
- **Result** (existing, §9.1): now also records the composition it was computed from.

## Interface direction (design plan, reviewed against the brief)

**Subject and audience**: a string-art workshop. The person pins nails into a physical board and winds thread between them. The screen must read as that board, not as a chart. Primary job: place the nails and the picture on the board so the result is right before it is cut or drilled.

**Concept**: the stage is the board. The preview is drawn at the real scale of the support, on the support's colour, with millimetre rulers on its edges. Nails are drawn as pins with a small shadow; the layout is a dashed outline; the picture sits under a crop frame whose surround is dimmed. This is the one memorable element. Everything around it stays quiet.

**Colour** (the shell already follows the Windows light or dark theme):

| Token | Light | Dark | Use |
|---|---|---|---|
| chrome | #F4F3F0 | #1C1B19 | page and controls background |
| surround | #E4E1DB | #121110 | outside the board |
| ink | #1D1C1A | #ECEAE5 | text, rulers |
| ink-muted | #6B6862 | #A7A49D | units, hints |
| nail | #8A8F98, highlight #C9CDD3 | same | pins |
| handle | system accent colour | same | drag handles, focus ring |
| dim | 45 % of #141311 | 50 % of #000000 | outside the crop frame |
| error | system critical colour | same | refusals |

The board colour is the support's own colour; the neutral default is #D9D4C7. The accent is the Windows accent, not a brand colour, so handles match the user's system setting.

**Type**: Segoe UI Variable, the Windows system face. A native UI keeps the system face on purpose; the character comes from the board, not the chrome. Scale: page title 28 semibold; section title 20 semibold; body 14 regular; caption 12 regular for units and rulers. Numbers in the x and y fields and on the rulers use tabular figures. No all-caps labels, no eyebrow above a heading, no spaced dashes in labels.

**Layout, wide window (1040 px and more)**:

```
+--------------------------------------------------------------+
| Composition                                                  |
|                                                              |
|  +------------------------------------+  +-----------------+ |
|  |  0    50   100   150   200  mm     |  | 1 Support       | |
|  |  +-----------------------------+   |  |   Circle 200 mm | |
|  |  |  .  .  .  .  .  .  .  .  .  |   |  |                 | |
|  |  |  .  .   (image + crop)  .  . |   |  | 2 Nail layout   | |
|  |  |  .  .  .  .  .  .  .  .  .  |   |  |   Ring 200      | |
|  |  +-----------------------------+   |  |   x [ 0.0 ] mm  | |
|  |  x 100.0 mm    y 100.0 mm          |  |   y [ 0.0 ] mm  | |
|  +------------------------------------+  |                 | |
|                                          | 3 Image         | |
|                                          | 4 Adjustments   | |
|                                          | 5 Save          | |
|                                          +-----------------+ |
+--------------------------------------------------------------+
```

The stage takes the larger share of the width; the rail is fixed at about 320 px. Below 1040 px the rail moves under the stage (FR-040). Alignment: text in the rail is left-aligned; the board is centred in its area; the rulers align to the board edges.

**Principles**:
1. The board is the interface: scale, units and colour come from the support.
2. The order is the navigation: the steps follow the choices, and a later step waits for the one it needs.
3. A drag and a typed value are the same action: they always show the same value (FR-010).
4. Quiet chrome, one bold element: no gradients, no panel shadows, no decorative icons.
5. Motion only answers an action (FR-041).

**Copy**: section titles are the nouns of the steps (Support, Nail layout, Position, Image, Adjustments, Save). The button says "Save composition", and the confirmation says "Composition saved". A refusal reads: "Move refused. Nail 14 would leave the support. The layout stays at x 12.0 mm, y −4.5 mm." Empty states: "Choose a support to start." and "Import an image on the Images page first." Compute nails and Compute path show the same one-line summary of a composition, in the wording of the edit summary: "Test: Circle 200 mm, layout Ring 200, rotated 90°, crop 200 × 120 px."

**Review against the generic defaults**: the first idea was one card per step and a brand accent colour. The review removed the cards, which cut one task into unrelated boxes, and replaced the brand accent with the Windows accent. The step numbers stay because the order is a real sequence, the one case where numbering carries information.

**Accessibility floor**: text contrast of at least 4.5:1 in both themes; a visible focus ring on the preview and on every control; each nail announced by its number and position; reduced motion respected (FR-041).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A person creates a complete composition (support, layout, image, one crop) in under 3 minutes on the first attempt, without any help text.
- **SC-002**: A layout position typed in millimetres and the same position reached by mouse drag agree to 0.1 mm in 100% of tests.
- **SC-003**: Reopening a project restores every composition value exactly in 100% of tests, and the imported image file is byte-identical before and after editing in 100% of tests.
- **SC-004**: A new support shows Rectangle as its shape in 100% of creations; existing supports keep their shape in 100% of openings.
- **SC-005**: Projects saved before this change open with no change in 100% of tests; projects that contain compositions open without error in a reader that does not know them.
- **SC-006**: No result is deleted without the person's confirmation in 100% of tests.
- **SC-007**: Every nail generated for a composition lies inside its support in 100% of runs; a run that would place one outside is refused in 100% of tests.
- **SC-008**: A person completes a composition (support, layout, position, image, save) using the keyboard only, in under 5 minutes, on the first attempt.

## Decisions (owner answers, 2026-11-27)

1. **Compute nails and compositions**: Compute nails takes a composition as input (FR-022 to FR-026).
2. **Image adjustments**: edited in the Composition tab, and part of the composition (FR-014, FR-019).
3. **Layout partly outside its support**: refused (FR-011, FR-024).
4. **Format change**: additive; format version unchanged (FR-032, FR-033).

## Assumptions

- The position origin is the centre of the support's bounding box, in millimetres, as in §9.1 (geometric convention). A layout centred on a support stores (0, 0).
- A composition belongs to the project, like images, supports, nail layouts and spools; several compositions may use the same support, layout or image.
- The default rectangle keeps the current default dimensions (200 mm × 200 mm, a square, which is a rectangle in §3.2). The owner may change this value later.
- Zones keep their current circular default (FR-002).
- The format addition follows the precedent of the compute members added by ADR 0029 and 0033 and the minor-version rule of §9.1. The architecture decision required by FR-034 records it.
- Image adjustments already stored per image (brightness, contrast, gamma, blur, threshold, grayscale, invert, under the image's entry of compute.json) are not lost: they are the starting values of a composition created from that image. The picture type stays per image (FR-017). The exact storage is decided in the plan.
- Compute nails keeps its placement methods and parameters; only its inputs change (FR-022 to FR-025).
- The Composition tab uses the existing navigation of the Computation group; Network is unchanged.
- Other UIs (Legacy, the other Modern platforms) are out of this specification (FR-036).
- The tab is delivered in the WinUI 3 UI only, and reuses the image editing already in that UI.
- Results computed before this change keep their stored values; they do not record a composition and are not affected by the new tab.
- Nothing in this feature requires network access; the computation still runs on the device (§12, Network).
