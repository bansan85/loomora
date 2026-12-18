# Contract: Nail template with numbers and outline

**Scope**: the C function that writes the nail template and the nail plan, the change of `loomora_export_pdf_template`, and the command of the Nail positioning page. The header is `core/include/loomora_export.h`. The contract is additive: `LOOMORA_ABI_VERSION` stays 1.

## 1. C API

```c
/* The input of loomora_export_nail_template. The caller owns every array and every string. */
typedef struct {
    const loomora_nail *nails;     /* nail_count records: id, x, y, diameter (mm, placement frame) */
    const char *const *labels;     /* NULL, or nail_count entries: a NUL-terminated UTF-8 label, or NULL */
    size_t nail_count;
    const char *shape_json;        /* NULL: the frame box of the options. Else the nailing area parameters
                                      (loomora_shape_resolve), and the sheets follow its outline */
    const char *nailing_area_name;         /* NULL: no name in the caption. Else UTF-8, printed in the caption */
} loomora_nail_template_input;

/* Writes a PDF 1.4 document of the tiled nail template. Options as loomora_export_pdf_template. With
   shape_json set, width_mm and height_mm are not read and scale_percent must be 100. Returns 0. */
LOOMORA_API int32_t loomora_export_nail_template(const loomora_pdf_template_options *options,
                                                 const loomora_nail_template_input *input,
                                                 loomora_sink_fn sink, void *user,
                                                 loomora_progress_fn cb);
```

### Behaviour

- Every nail is drawn as a circle of its diameter, at its position, with its number (data-model.md, section 3).
- The crosshair is drawn at the origin of the box, on each sheet that holds it.
- The registration marks, the overlap bands and the caption follow the existing template.
- The output is deterministic: the same input gives the same bytes.
- The sheets are written to `sink` in order, as in `loomora_export_pdf_template`.

### Errors

| Code | When |
|------|------|
| `LOOMORA_ERR_INVALID` | NULL options, input or sink. `nail_count` above 0 with NULL `nails`. An option out of range. More than 10,000 sheets. `scale_percent` not 100 with a shape. |
| `LOOMORA_ERR_INVALID_ITEM` | A non-finite position or a negative diameter. A label that is not UTF-8 or is longer than 64 bytes. A shape refused by `loomora_shape_resolve` (the code and field of the resolver are kept). |
| `LOOMORA_ERR_CANCELLED` | The sink or the progress callback stops the export |
| `LOOMORA_ERR_NO_MEMORY` | Memory runs out |
| `LOOMORA_ERR_INTERNAL` | Any other failure |

The bytes already handed to the sink are not taken back: the caller discards them (as today).

### Changed function

`loomora_export_pdf_template` keeps its signature. It writes the same document as `loomora_export_nail_template` with no labels and no shape (both use the same writer), so its output gains the numbers (identifiers) and the crosshair. This is an output change, documented here and in the requirements §8.1. Its tests change with it.

## 2. Nail positioning command (WinUI 3)

| Item | Value |
|------|-------|
| Opening | `positioning.nail-plan-button` (Button, "Nail plan") in the overview, next to Nail template. Its view holds the paper, the command and the status text |
| Automation id | `positioning.export-plan-button` (Button) |
| Help text when disabled | the reason: "The layout chosen above has no nail to draw on the plan." when the layout has no nails, else the reason of the session (no project, not saved, unsaved changes, an operation running) |
| Paper combo | `positioning.plan-paper-combo` (ComboBox, items A4 and A3, A4 by default) |
| Label | Export nail plan (PDF) |
| Enabled | when the layout the page exports from has stored nails and the project can be exported. No name is needed. |
| Paper choice | A4 (default) or A3, before the save dialog |
| Save | the partial-file save of `PrintExport.cs`. The destination is replaced only on success |
| Cancel | stops the export. No file is written, and the project is unchanged |
| Status text | `positioning.export-plan-status-text` (TextBlock): a live region. Polite for progress, success and a cancel, Assertive for a refusal or a failure. It gives the reason, what stayed unchanged and the next step |
| Errors | shown with the reason, what stayed unchanged and the next step (spec 004, FR-037) |

The page reads the nails of the layout (`CompositionStage.ReadNailsAsync`), their labels (`StoredNailLabels`, which calls `loomora_layout_nail_label`) and the shape of its nailing area (`ProjectSession.NailingAreaShapeJsonAsync`: the stored shape of the layout, as `SupportStore.ShapeJson` writes it). A layout with no stored shape gives no plan, and the status text says so. The labels are `NULL` for a nail without one. The page passes the layout as the `NailSource` of the export and the `NailingAreaPlan` (nails, labels, shape JSON, layout name) to `ExportNailingAreaPlanAsync`, which refuses the export as the other nail exports do. It passes margin 5 mm and overlap 10 mm in the options, and scale 100.

## 3. Positioning template

The Positioning page calls `loomora_export_nail_template` with the labels of its layout and no shape, so the sheets show the labels. Its options are the paper, the overlap and the margin (`positioning.tiling-paper-size-combo`, `positioning.overlap-in-millimetres-box`, `positioning.margin-box`). The page has no scale control.
