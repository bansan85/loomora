# Contract: compute_nails (job JSON) - spec 008

Changes to the `compute_nails` member of a job in the `.loomora` project file. The C API signatures of existing functions are unchanged; one additive function (the Otsu default, T017d) is added; `LOOMORA_ABI_VERSION` stays 1.

## Writing

- The member `targets` is no longer written.
- `edge.black_white_threshold` is written for the singular-point placement: the value set in the UI, an integer from 0 to 255 (default: the Otsu value computed by the core, through `loomora_placement_default_threshold`).
- Other members are written as before.

## Reading

- A file that holds `targets` still opens. The member is accepted, its value is ignored, and it is not written at the next save.
- No refusal is raised for `targets`, whatever its value (the rule "interior only for density and mesh" is removed with the member).
- A file without `targets` opens; no default is added to the job.
- `edge.black_white_threshold` is required when written: the singular-point placement always writes it. When it is absent (an older file), the file opens and the reader uses the Otsu default of the picture. A value outside 0 to 255 is refused. It is used only for Photographs and ignored for Solid shapes.

## Placement report

- New reason `no_singular` ("no singular point found"), returned when the picture has no shape outline (a uniform picture), for the edge placement.
- The other reasons are unchanged.

## Placement names

- `edge` keeps its name in the file: the stored placement name does not change. An older file of this placement may omit `edge.black_white_threshold`; the Otsu default is then used (see Reading).
- The UI label is "Along the singular points of the image" (owner decision 4B; spec Assumptions); the stored name does not change.
