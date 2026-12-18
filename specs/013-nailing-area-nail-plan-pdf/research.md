# Research: Nailing area nail plan as PDF

Each decision answers one question of the Technical Context of [plan.md](plan.md).

## R1: Where the PDF is built

**Decision**: the core builds the PDF, in the existing template writer (`core/src/exports/pdf_template.cpp` over `pdf_writer.cpp`).

**Rationale**: one rule for the layout, the numbers and the marks, shared by every UI (constitution II, and the requirements §2.2 rule that each rule is written once). The writer already produces a PDF 1.4 file with the marks, the tiling, the captions and the Flate streams, and it is deterministic.

**Alternatives considered**: drawing in each UI (rejected: the rule would be written in several places and the 1:1 scale would depend on the printer driver). A third-party PDF library (rejected: a new dependency for a few drawing operators, see constitution and the dependency rule).

## R2: Source of the nailing area outline

**Decision**: the UI passes the nailing area's shape parameters as JSON, the same text it passes to placement in the `shape` member. The core resolves the outline with `loomora_shape_resolve`, then converts it to the placement frame.

**Rationale**: `loomora_shape_resolve` returns points in y-down order, centred at the origin (`core/src/shape/shape.hpp`). The placement frame is y-up. The conversion already exists in the placement code (`core/src/placement/params.cpp`), and reusing it keeps the outline and the nails in one frame. The UI never computes geometry.

**Alternatives considered**: the UI passes the outline points (rejected: the UI would convert y and resolve shapes, which breaks constitution II). The UI passes the points already converted (same problem).

## R3: Source of the number of each nail

**Decision**: the number is the label of the nail when it has one, otherwise its identifier. The label comes from `loomora_layout_nail_label` for nails read from a stored layout. Nails from a placement run have no label and use their identifier (1 to N, generation order).

**Rationale**: the format defines the label as "the number displayed on the template and in the player, if it differs from `id`" (requirements §9, `nails.json`). This gives the number the instructions show. Placement output has no labels: `loomora_placement_read` writes ids 1 to N in generation order.

**Alternatives considered**: always the identifier (rejected: the plan would not match labelled instructions). A new numbering 1 to N in stored order (rejected by the owner, spec 013 Clarifications).

**Decided by the owner**: the nails that a picture-dependent fill computes are numbered with the identifiers of their run. The string playback uses the same numbers.

## R4: API shape and compatibility

**Decision**: add one function, `loomora_export_nail_template`, with one input struct (`loomora_nail_template_input`). `loomora_export_pdf_template` keeps its signature and is implemented as a call of the new function with no labels and no outline. Its output gains the numbers (identifiers) and the crosshair.

**Rationale**: the constitution requires additive changes while `LOOMORA_ABI_VERSION` stays 1 (constitution II). A new input struct avoids a long parameter list, as the guidelines ask for functions with more than four parameters. Keeping the old function gives C callers the same signature.

**Alternatives considered**: add fields to `loomora_pdf_template_options` (rejected: the labels are per-nail text and the outline is a list of points, so the options struct is the wrong place). A flag to turn the numbers on (rejected: spec 013, FR-020, says the marks are always drawn).

## R5: Drawing the numbers and the crosshair

**Decision**: each number is drawn in Helvetica at 6 pt, starting 0.5 mm to the right of the circle and centred vertically on it. The crosshair is the existing `Content::cross` at the origin of the box (the centre of the frame or of the outline's bounding box). The outline is a new `Content::polygon`, a closed path of `m l ... h S`.

**Rationale**: the writer has `text`, `cross` and `circle`. Helvetica digits all have the same width (556 units of 1000), so numbers of identifiers need no width table. Labels may contain letters, whose widths differ. The plan accepts a small overlap risk for labels (plan.md, risk 3) and does not add a width table in this version.

**Alternatives considered**: centre the number in the circle (rejected: small nails cannot hold a number legibly). A width table for every letter (rejected: more code for a rare case).

## R6: Caption and nailing area name

**Decision**: the caption of a nail plan starts with the nailing area name, then the scale, the overlap, the tile number, the column and the row. The writer prints characters outside printable ASCII as `?`.

**Rationale**: spec 013, FR-011 and the assumptions. The existing caption code already wraps lines and checks the room, so the name is one more caption line.

## R7: Save, cancel and failure

**Decision**: the UI reuses the partial-file save of `PrintExport.cs`: the bytes go to a partial file, which replaces the destination only when the export succeeds. Cancel uses the operation of the session that `PrintExport.cs` already uses.

**Rationale**: spec 013, FR-015 to FR-017 and SC-006 match the existing behaviour of the Positioning template export. Reusing it avoids a second save path.

## R8: Where the nails come from on the Nails page

**Decision**: the export reads the state that the Nails page already holds after a successful Generate nails. `NailsPage.Fills.cs` (`GenerateAsync`) keeps the run nails in `_runNails`, with their identifiers and positions, and sets `_generated`. The export command reads `_runNails`, and it needs no name and no save.

**Rationale**: spec 013, FR-002. A picture-dependent fill keeps its nails in memory only (spec 011), so the page is the holder of its nails before Save. A nailing-area-only fill stores its nails in the nailing area, and the page reads the labels of the stored layout for them (`loomora_layout_nail_label`).

**Alternatives considered**: a new core call that recomputes the nails for the export (rejected: a second run could differ from the nails on screen, and the composition would run twice).
