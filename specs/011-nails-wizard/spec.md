# Feature Specification: Nails wizard (zones, compositions and fills)

**Feature Branch**: `feat/nails-wizard` (worktree `../loomora-nails-wizard`, created at implementation time)

**Created**: 2026-12-10

**Status**: Draft

**Input**: User description: "Implement the Design result of the nails prototype: one Nails page with a wizard replaces Nail layouts, Composition and Compute nails. Files saved before this change may become unreadable."

**Decision record**: ADR 0044 (`docs/implementation/adr/0044-nail-sets-zone-and-composition.md`) holds the rules this spec applies.

## Scope

The three pages Nail layouts, Composition and Compute nails become one Nails page. The page lists the zones and the compositions. A new item opens a wizard of five steps: source, zone and picture, fill, options, generate. The stage of the Composition tab (support, picture, zone and nails on millimetre rulers) stays on every step.

Two rules drive the page (ADR 0044):

- A fill that reads only the zone (outline, grid) stores its nails in the zone. Every composition that uses the zone shares them.
- A fill that reads the picture (along the contour of the picture, density, motif, grid following the contours) is recomputed from its composition when needed. Nothing is stored for it.

**Included**: the wizard and its five steps, the zone (shape, size, offset, minimum distance), the six fills, the availability of each fill by picture type, the options of each fill, the refusals with their reasons, the import of nails from a file, the sharing and deletion rules of zones, the reading of the nails by Compute path, the schema and the UI test scenarios of the new page.

**Not included**:

| What | Why |
|---|---|
| Motif engine, its tokens and its parameters | Spec 010 defines them. This spec consumes the Motif placement as spec 010 defines it. |
| Compute path page (fill pattern section, algorithm options) | Behaviour unchanged. Only the source of its nails changes (FR-018). |
| Reading and conversion of files saved before this change | Owner decision (ADR 0044): these files may become unreadable. No migration is provided. |
| Storage of computed picture-dependent nails | Rejected in ADR 0044. Measured before release. |
| Legacy, Android, web, Linux, Apple and Windows MAUI UIs | Outside the proof of concept, as in spec 006 and spec 010. |
| Fills on a parametric or geometric picture | Not implemented in the project yet. |

**Impact on existing work** (what this change breaks, to be rewritten in the same change):

| Item | Impact |
|---|---|
| `ui/modern/windows-winui3/Prototype/`: `LayoutsPage`, `CompositionPage`, `ComputeNailsPage`, `Navigation.cs`, `ShellWindow.xaml` | Replaced by the Nails page. |
| `tests/ui/scenarios/` (layouts, composition and nails scenarios), `tests/ui/automation-ids.md`, `tools/gen_ui_scenarios.py` | Rewritten for the new page and its automation ids. |
| `core/tests/placement/`, `core/tests/format/`, `tools/gen_field_matrix.py`, `core/tests/format/field_matrix.json` | Updated for the zone rules and the picture-dependent fills. |
| `.loomora` schema `compute.schema.json` and `tools/check_loomora.py` | Changed by ADR 0044. Old files fail validation. |
| Contracts of spec 005 (`ui-generate-nails.md`) and spec 007 (`ui-composition.md`) | Superseded by this spec. |
| Requirements document §2.2 (functional parity) | Wording of the nail screens. |

## Clarifications

No open question. The rules come from the prototype review and ADR 0044:

- All six fills stay available. The picture type limits the fills that cannot apply.
- Zones are shared only for zone-only fills.
- Motif and grid following the contours are picture dependent, because the geometry of the solid shape changes their nails.
- Files saved before this change are not converted.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Zone-only nails are shared (Priority: P1)

A person creates a zone on a support and fills it with an outline or a grid. The nails are stored in the zone. Another composition on the same support uses the zone, and its nails are the zone's nails shifted by the zone offset.

**Why this priority**: it is the base of the sharing. Without it, every nail set is a copy.

**Independent Test**: a zone with a grid fill and an offset is generated and saved. A second composition uses it. The two sets of nails match once the zone offset is applied.

**Acceptance Scenarios**:

1. **Given** support A and no picture, **When** the person chooses a new rectangle of 200 by 150 mm, a grid fill, generates the nails and saves, **Then** the zone stores its nails and the composition refers to the zone.
2. **Given** a zone stored with nails and an offset of 10 mm on x, **When** a second composition on the same support uses it, **Then** its nails are the stored nails shifted by 10 mm on x.
3. **Given** a zone used by two compositions, **When** the person deletes it, **Then** the deletion is refused and the refusal names both compositions.

### User Story 2 - Picture-dependent nails belong to one composition (Priority: P1)

A person chooses a photograph and the density fill. The nails are computed from the composition. Changing the brightness of the picture changes the nails, and the zone keeps its stored nails.

**Why this priority**: it is the case the prototype was built for, and it is where the storage rule matters most.

**Independent Test**: a photograph with a density fill is computed, the brightness is changed, and the computed nails change while the zone does not.

**Acceptance Scenarios**:

1. **Given** a photograph and the density fill, **When** the brightness changes, **Then** the nails of the composition change and no nail is written to the zone.
2. **Given** the same picture, settings and seed, **When** the nails are computed twice, **Then** the two sets are identical.
3. **Given** a saved composition with a density fill, **When** the project file is read, **Then** the file holds the fill settings and no list of nails for that fill.

### User Story 3 - The fills follow the picture type (Priority: P1)

A person chooses the picture type on the Images page. The Nails page offers only the fills that apply to that type.

**Why this priority**: a fill offered for a wrong picture type gives a refusal later, which is confusing.

**Acceptance Scenarios**:

1. **Given** a photograph, **When** the fill list is shown, **Then** motif and grid following the contours are disabled, with the reason "the picture is not solid shapes".
2. **Given** solid shapes, **When** the fill list is shown, **Then** all six fills are enabled.
3. **Given** no picture, **When** the fill list is shown, **Then** only outline and grid are enabled.
4. **Given** solid shapes with the motif fill chosen, **When** the picture is changed to a photograph, **Then** the fill goes back to outline and the page says so.

### User Story 4 - Refusals come with their reason (Priority: P2)

A person enters a value that cannot be computed. The page refuses it before the run and shows the reason beside the Generate button.

**Acceptance Scenarios**:

1. **Given** a number of nails of 4, **When** the person generates, **Then** the page refuses it with the range 5 to 100,000.
2. **Given** a minimum distance of 0 mm, **When** the person saves, **Then** the page refuses it with the reason.
3. **Given** a motif step outside the range of spec 010, **When** the person generates, **Then** the page refuses it with the reason that spec 010 defines.
4. **Given** a zone with no nail inside the shape, **When** the person generates, **Then** the page refuses it with the reason "no nail of the layout lies in the shape".

### User Story 5 - Compute path uses the nails of the composition (Priority: P2)

A person runs Compute path on a composition. For a picture-dependent fill, the path uses the nails computed from the composition as they are at that moment. For a zone-only fill, it uses the nails of the zone with the zone offset.

**Acceptance Scenarios**:

1. **Given** a composition with a density fill, **When** Compute path runs, **Then** the nails it uses are the same as the nails that Generate nails reports for that composition.
2. **Given** a composition with a grid fill, **When** Compute path runs, **Then** the nails it uses are the stored nails of the zone shifted by the zone offset.

### Edge Cases

- Changing the support resets the zone to a new zone.
- A picture-dependent fill finds no contour in the picture: the page refuses it with the reason, and nothing is stored.
- A count larger than the zone can hold: the report gives the number placed and the number missing, with the reason. This is the behaviour of spec 005.
- A circle zone with a diameter of 0 or less: refused.
- A zone deleted while a composition refers to it: refused, as in User Story 1.
- A file written before this change: its validation fails. No conversion is attempted.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The Nails page replaces the Nail layouts, Composition and Compute nails pages in the navigation. Those three pages are removed.
- **FR-002**: The wizard has five steps in this order: source, zone and picture, fill, options, generate. A step can be reached with its label. Back and Next move one step.
- **FR-003**: The stage shows the support, the picture as edited, the zone and the nails on every step. A shared zone is read only in the wizard.
- **FR-004**: The source step chooses a support, a zone of that support (a stored zone or a new zone) and a picture (photograph, solid shapes or none). The picture type comes from the Images page and is not edited on the Nails page.
- **FR-005**: A zone has a shape (rectangle, circle or a shape from a file), a size in millimetres, an offset x and y in millimetres (ADR 0038) and a minimum distance between nails.
- **FR-006**: Six fills are defined: outline, grid, motif (hatching or triangulation), along the contour of the picture, density, and grid following the contours.
- **FR-007**: The availability of a fill follows the picture type: outline and grid are always available; along the contour and density need a picture; motif and grid following the contours need solid shapes. An unavailable fill is disabled and shows its reason.
- **FR-008**: A zone-only fill (outline, grid) stores its nails in the zone when the nails are generated. Every composition that uses the zone shares them.
- **FR-009**: A picture-dependent fill (along the contour of the picture, density, motif, grid following the contours) is computed from its composition: the picture as edited, the zone offset, the fill settings and the seed. Its nails are not written to any stored zone.
- **FR-010**: A change to the picture or its adjustments changes the picture-dependent nails of that composition only. A change of the zone offset moves the zone nails of every composition on that zone and recomputes their picture-dependent nails. Stored zone nails keep their position relative to the zone.
- **FR-011**: The same inputs (picture, adjustments, zone, zone offset, fill, parameters and seed) give the same nails (ADR 0034).
- **FR-012**: The options are the number of nails (5 to 100,000, default 500), the nail diameter, and the minimum distance. Each fill adds only its own parameters: the density method (blue noise, Voronoi halftoning, Poisson disk sampling), the motif pattern and its parameters (spec 010), and the grid spacing for the grid and for the grid following the contours.
- **FR-013**: Generate nails computes the nails and shows a report with the number placed and, when it is lower, the number missing and its reason. For a zone-only fill, the nails are stored in the zone. For a picture-dependent fill, nothing is stored.
- **FR-014**: Save stores the zone when it is new or changed, the composition and the fill settings. It stores no list of nails for a picture-dependent fill.
- **FR-015**: A composition refers to one zone and at most one picture. A zone can be used by several compositions of the same support.
- **FR-016**: A zone used by at least one composition cannot be deleted. The refusal names the compositions that use it.
- **FR-017**: Nails imported from a file (CSV, TSV, JSON, SVG or DXF) create a zone with fixed nails. These nails are zone-only and are stored in the zone.
- **FR-018**: Compute path uses the nails of the composition as defined by FR-008 and FR-009.
- **FR-019**: Any value or fill that cannot run is refused before the run, and the reason is shown beside the Generate button.
- **FR-020**: Files saved before this change are not converted and are not guaranteed to open (ADR 0044). Their validation reports the rules they break.
- **FR-021**: The `.loomora` schema (`compute.schema.json`) and the check tool (`tools/check_loomora.py`) follow ADR 0044 in the same change.
- **FR-022**: The UI test scenarios, the automation ids and the accessible names of the Nails page replace those of the three removed pages in the same change.

### Key Entities *(include if feature involves data)*

- **Zone**: a shape on a support, with its size, its offset, its minimum distance and, when its fill reads only the zone, its nails. Shared by the compositions of its support.
- **Composition**: a zone, at most one picture with its adjustments and the settings of one fill. Its nails are computed for a picture-dependent fill.
- **Fill settings**: the fill, its parameters, the number of nails, the nail diameter, the minimum distance and the seed. Stored with the composition.
- **Picture**: the existing picture of the Images page, with its type (photograph or solid shapes). Not changed by this spec.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A person creates a composition with a picture-dependent fill in five steps or fewer, without leaving the page.
- **SC-002**: Every refusal listed in User Story 4 shows its reason beside the control that caused it, in 100% of the cases tested.
- **SC-003**: Two compositions that share a zone show the same zone nails, shifted by the zone offset, in 100% of the cases tested.
- **SC-004**: Changing the brightness of a picture changes the nails of its picture-dependent compositions only, and no stored zone changes.
- **SC-005**: One hundred runs with the same inputs give identical nails.
- **SC-006**: Deleting a zone used by a composition is refused in 100% of the cases tested.
- **SC-007**: No saved file holds a list of nails for a picture-dependent fill.

## Assumptions

- The owner decisions are those of ADR 0044. The prototype review of 2026-12-10 is their source.
- The motif fill depends on the Motif placement of spec 010, whose record ADR 0042 is still pending owner validation. The motif part of this spec waits for that validation or for a frozen contract from spec 010.
- Tests are written before the code, and they run only when the owner orders it (constitution, principle IV).
- The UI labels are in English, as in the application. The prototype labels are the reference.
- The time of each recomputation is not a blocking constraint for this release. It is measured before release (ADR 0044).
- The picture type is set on the Images page (ADR 0037). This spec does not change it.
- The format version stays 1.0, as in ADR 0035 and ADR 0038. Files that break the new rules fail validation.
