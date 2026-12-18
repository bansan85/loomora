# Feature Specification: Nailing area nail plan as PDF

**Feature Branch**: `feat/zone-nail-plan-pdf`

**Created**: 2026-12-14

**Status**: Draft

**Input**: User description: "I want to be able to print the nail plan of a nailing area as a PDF."

**Depends on**: the Nails page of the project (spec 011: compositions, nailing areas and Generate nails), spec 004 (PDF nail template, research D8, FR-026, FR-034 and FR-037), and the requirements document (§8.1 PDF nail template, §2.1 black on white for PDF and printing).

## Clarifications

### Session 2026-12-14

- Q: Should the Positioning template (§8.1, spec 004) also get the numbers and the crosshair in this spec? → A: Yes. The Positioning template gets the same numbers and crosshair as the nail plan, and its sheets change.
- Q: Which number should each nail show on the plan? → A: The number that the manual instructions show for it: its label when it has one, otherwise its identifier. The plan does not renumber the nails.
- Q: Should the nails that a picture-dependent fill computes be numbered on the plan? → A: Yes. They are numbered with the identifiers of their run, because the string playback along the path needs the same numbers.

## Scope

The Nail positioning page exports the nail plan of the nailing area of the layout chosen on the page as a PDF file. The plan is drawn at actual size on A4 or A3 sheets. Each nail is drawn with its diameter and carries its number. The sheets also show the nailing area outline, a centring crosshair and registration marks, so a person can print them and lay them on the support to place the nails.

**Included**: the export command on the Nail positioning page, the paper size choice, the numbered nail plan at actual size, the tiling of plans larger than one sheet, the caption of each sheet, the numbers and the centring crosshair on the sheets of the Positioning template, the refusal and reason rules, and the file save.

**Not included**:

| What | Why |
|---|---|
| Direct printing to a printer (§8.1) | The person prints the saved file with any PDF reader or print dialog. Direct printing is a separate change with its own fallback (FR-034 of spec 004). |
| A scale other than actual size | The Positioning template has a scale factor. The nail plan is drawn at 1:1 in this version. |
| A choice of print margin or overlap | The defaults of this spec apply (see Assumptions). |
| The UIs other than WinUI 3 | The Nails page is built on the Windows Modern UI only. Each other UI follows in its own spec (requirements §2.3). |
| Nail files (CSV, JSON, DXF, SVG, G-code) and the AR marker sheet | Other exports of the requirements document. |
| Storage of the computed nails for the string playback | The playback spec decides how the numbered nails of a run are stored. This spec only numbers them. |

**Impact on existing work** (what this change touches, rewritten in the same change):

| Item | Impact |
|---|---|
| `core/src/exports/` (PDF writer and nail template) | Adds the nail numbers and the centring crosshair to every sheet of the nail template, which serves the nail plan and the Positioning template. Adds the nailing area name to the nail plan sheets only. |
| Positioning template (spec 004, FR-026) and its export tests in `core/tests/exports/` | Its sheets gain the numbers and the crosshair. The export tests that compare its sheets are updated, and the change is reported. |
| Requirements §8.1 and §12 | §8.1: the nail plan export and its command on the Nail positioning page. §12: points to §8.1. |
| `tests/ui/automation-ids.md` and the UI scenarios of the Nail positioning page | Gain the export command. The Nails page loses it. |
| Legacy UIs that call `loomora_export_pdf_template` (checked in validation) | Their template output changes too, and their tests of that export are updated when they call it. |

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Export the numbered plan at actual size (Priority: P1)

A person has generated the nails of a composition on the Nails page. On the Nail positioning page they open the Nail plan view, choose the paper size, save the nail plan as a PDF, print it at 100 % and lay the sheets on the support to place the nails.

**Why this priority**: this is the whole request. Without it, the person cannot place the nails from a printed plan.

**Independent Test**: generate the nails of a nailing area, export the plan, print it at 100 % without scaling, and measure a known distance on the sheets. The distance matches the nailing area size within 0.5 mm.

**Acceptance Scenarios**:

1. **Given** a layout with stored nails chosen on the Nail positioning page and the paper size A4, **When** the person exports the plan and saves the file, **Then** a PDF is written with one sheet per tile, and each nail is drawn with its diameter at its position and carries its number.
2. **Given** a nailing area larger than one A4 sheet, **When** the plan is exported, **Then** the sheets follow FR-010 and FR-011: the overlap, the print margin, the registration marks and the caption of each sheet.
3. **Given** the plan printed at 100 % without fit-to-page, **When** the person measures the nailing area outline, **Then** the measure matches the nailing area size within 0.5 mm.
4. **Given** the same generated nails exported twice, **When** the two files are compared, **Then** they are identical.

---

### User Story 2 - The command says why a plan cannot be made (Priority: P2)

The person sees the export command for the nailing area at all times on the Nail positioning page. When a plan cannot be made, the command is disabled and the page gives the reason.

**Why this priority**: a plan from missing or outdated nails would print nails that the person did not check, so the rule must be visible.

**Independent Test**: open a new composition, generate the nails, go to the Nail positioning page and look at the export command, change a value, and look at the command again.

**Acceptance Scenarios**:

1. **Given** a layout with no nails, **When** the person looks at the export command on the Nail positioning page, **Then** it is disabled.
2. **Given** a layout with nails, **When** the person chooses it on the Nail positioning page, **Then** the export command is enabled.
3. **Given** a layout with nails and no composition name, **When** the person looks at the export command, **Then** it is enabled, because the plan does not need a name.

---

### User Story 3 - A failed or cancelled export changes nothing (Priority: P3)

The person cancels the save dialog, or the save location cannot be written. The project and the files at that location stay as they were, and the person sees the reason and the next step.

**Why this priority**: a half-written file can be printed by mistake, and a failed export must never change the project.

**Independent Test**: start an export, cancel the save dialog, then start it again on a read-only folder.

**Acceptance Scenarios**:

1. **Given** the export is in progress, **When** the person cancels it, **Then** no new file is left at the chosen location, and any file that was there before stays unchanged.
2. **Given** a save location that cannot be written, **When** the person saves, **Then** the page shows a message with the reason, the statement that nothing changed, and the next step, and the project is unchanged.

---

### User Story 4 - The Positioning template shows the same numbers and crosshair (Priority: P2)

A person prints the nail template of a result on the Positioning page. Each nail carries the number that the instructions show for it, and the sheets show the centring crosshair, as the nail plan does.

**Why this priority**: requirements §8.1 asks for both marks on the nail template. Without the numbers, the printed template cannot be matched to the instructions.

**Independent Test**: export the template of a result whose nails have labels and nails without labels, then check the numbers and the crosshair on the sheets.

**Acceptance Scenarios**:

1. **Given** a result with nails that have a label and nails that have none, **When** the person exports the template, **Then** each nail shows its label, or its identifier when it has none, the same number as the instructions show.
2. **Given** a frame, **When** the person exports its template, **Then** the centring crosshair sits at the centre of the frame's bounding box, on the sheet that holds that point.
3. **Given** the template of any frame, **When** the person looks for an option to turn the numbers or the crosshair off, **Then** no option exists in this version, as for the registration marks.

---

### Edge Cases

- What happens when a nail lies in an overlap band between two sheets? It is drawn on both sheets with the same number.
- What happens when the plan needs more than 10,000 sheets? The export is refused before any file is written, with the message "The plan needs more than 10,000 sheets, so it cannot be written as one file."
- What happens when the nailing area name or a label uses characters outside basic Latin letters, digits and punctuation? The sheets print those characters as "?". The rest of the text is printed as typed.
- What happens when two nails show the same number? Both are drawn with that number, and the export does not refuse the plan.
- What happens with the largest nail count of the Options tab (100,000 nails)? The file is written without error.
- What happens with a nailing area of each of the eleven shapes? The outline on the sheets is the shape of the nailing area, and every nail lies inside it.
- What happens when a file already exists at the chosen location? The system save dialog asks before it replaces the file.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The Nail positioning page MUST offer an export command for the nail plan of the layout the page exports from: the layout chosen on the page, or the layout of the first result when none is chosen.
- **FR-002**: The export command MUST be enabled when that layout has stored nails and the project can be exported (saved, with no unsaved changes, no operation running). It MUST NOT require a composition name.
- **FR-003**: When the export command is disabled, the command MUST give its reason as its help text, with no reason text beside it: "The layout chosen above has no nail to draw on the plan." when the layout has no nails, or the reason of the project otherwise.
- **FR-004**: Before the file is written, the person MUST choose the paper size, A4 or A3. A4 is the default.
- **FR-005**: The plan MUST be drawn at actual size (1:1): one millimetre of the nailing area is one millimetre on the printed sheet.
- **FR-006**: Each nail MUST be drawn as a circle at its position, with its stored diameter.
- **FR-007**: Each nail MUST carry the number that the manual instructions show for it: its label when it has one, otherwise its identifier. The export MUST NOT renumber the nails.
- **FR-008**: The numbers MUST read upright when a sheet is viewed in portrait orientation.
- **FR-009**: The plan MUST show the outline of the nailing area and a centring crosshair at the centre of the nailing area's bounding box.
- **FR-010**: A plan larger than one sheet MUST be split across sheets, with an overlap of 10 mm between neighbouring sheets and a print margin of 5 mm on all four edges.
- **FR-011**: Each sheet MUST show registration marks at the four corners of its printable area, and a caption with the nailing area name, the tile number, the column and the row.
- **FR-012**: A nail in an overlap band MUST appear on each sheet that shows its area, with the same number.
- **FR-013**: The file MUST open in common PDF readers and MUST print at actual size when the print dialog is set to 100 % or to no scaling.
- **FR-014**: The plan MUST be black on white, whatever the display theme (requirements §2.1).
- **FR-015**: The person MUST choose the file name and the location with the system save dialog. The export MUST NOT write a file before the location is chosen.
- **FR-016**: The export MUST NOT change the project, the composition, the nailing area or the nails.
- **FR-017**: A failed or cancelled export MUST NOT leave a partial file at the chosen location, and MUST NOT replace an existing file there.
- **FR-018**: Every error of the export MUST be shown with the reason, what stayed unchanged and the next step, and MUST be announced to screen readers (spec 004, FR-037).
- **FR-019**: Exporting the same plan twice MUST give identical files.
- **FR-020**: The Positioning template (spec 004, FR-026) MUST show on its sheets the nail numbers of FR-007 and the centring crosshair of FR-009. The numbers and the crosshair are always drawn: no option turns them off in this version.

### Key Entities *(include if feature involves data)*

- **Nail plan**: the result of the export. It holds the outline of the nailing area, the nails with their position, diameter and number, the paper size, the margin and the overlap. It is not stored in the project.
- **Sheet**: one page of the file. It shows one tile of the plan, with its caption and registration marks.
- **Nail template**: the tiled PDF of nails written by `loomora_export_nail_template`. The Positioning page prints it, and the nail plan of this spec is one use of it. The term "nail plan" names the nailing area export only.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A person exports the nail plan of a generated composition in at most three actions: choose the export command, choose the paper size, and confirm the save location.
- **SC-002**: In 100 % of the nailing areas tested, one of each of the eleven shapes, a distance of the nailing area printed at 100 % matches the nailing area size within 0.5 mm.
- **SC-003**: In 100 % of the plans tested, the number printed next to each nail is the number that the manual instructions show for the same nail.
- **SC-004**: The file opens without error in at least three PDF readers on at least three operating systems.
- **SC-005**: A plan of 500 nails, the default count, is written in under 5 seconds on the Windows test machine.
- **SC-006**: In 100 % of the cancelled or failed exports tested, the project is unchanged and no new file is left at the chosen location.
- **SC-007**: In 100 % of the pairs of exports tested, the two files are identical.
- **SC-008**: In 100 % of the Positioning template exports tested, each nail shows the number that the instructions show for it, and the crosshair lies at the centre of the frame's bounding box.

## Assumptions

- The plan is the nailing area of the composition on screen, drawn with the nails of its last successful Generate nails. When several compositions share a stored nailing area and its nails, each of them gives the same plan.
- A nail shows its label as its number when it has one, otherwise its identifier, as the format defines it (requirements §9, `nails.json`). The format checks the length of a label, up to 64 bytes, but not its uniqueness, so two nails can show the same number.
- The defaults are: A4, actual size, a print margin of 5 mm on each edge and an overlap of 10 mm between neighbouring sheets.
- The sheets use the standard PDF font, which covers basic Latin letters, digits and punctuation. Other characters print as "?".
- This spec covers the Windows Modern UI (WinUI 3) only, as the Nails page does. Each other UI gets the plan with its own Nails page.
- The person prints the saved file with any PDF reader or print dialog. The application does not send the plan to a printer in this version.
- The display theme does not change the plan (requirements §2.1).
- The identifiers of a run are the numbers of its nails. The same picture, settings and seed give the same identifiers (spec 005, FR-013), so the numbers of a plan are stable.
