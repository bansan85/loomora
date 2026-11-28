# Contract: compute_nails (job JSON) - spec 008

Changes to the `compute_nails` member of a job in the `.loomora` project file. The C API signatures are unchanged; `LOOMORA_ABI_VERSION` stays 1.

## Writing

- The member `targets` is no longer written.
- Other members are written as before.

## Reading

- A file that holds `targets` still opens. The member is accepted, its value is ignored, and it is not written at the next save.
- No refusal is raised for `targets`, whatever its value (the rule "interior only for density and mesh" is removed with the member).
- A file without `targets` opens; no default is added to the job.

## Placement report

- New reason `no_singular` ("no singular point found"), returned when the picture gives no candidate for the edge placement.
- The other reasons are unchanged.

## Placement names

- `edge` keeps its name in the file: the stored placement name does not change, so existing files open unchanged.
- The UI label "Along the strong edges of the image" is kept (spec Assumptions).
