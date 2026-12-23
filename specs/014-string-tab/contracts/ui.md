# Contract: WinUI 3 interface of the Support, Images and String tabs (spec 014)

**Scope**: the tabs and sub-tabs, their main controls with automation ids, and the core call behind each. The UI holds no rule of placement, exclusivity, deletion, default lines and length, or fill reset (constitution II, spec FR-031). The rules come from the core ([c-api.md](c-api.md)). Every id below goes into `tests/ui/automation-ids.md`. The ids of the Nails section (`nails.`) and of the Compute path section (`compute.`) are deleted in the same change, and the controls they named move here with new ids.

**Replaces**: spec 012 contract `contracts/nails-page.md` and the Compute path section of `tests/ui/automation-ids.md`.

## 1. Navigation

| Control | Automation id | Rule |
|---|---|---|
| NavigationViewItem "String" (tag `string`, under Computation) | `shell.nav-string` | Replaces `shell.nav-nails` and `shell.nav-compute` |

The first-run flow opens the String list after the first spool (`FirstRunFlow.SectionAfter`, `Prototype/Navigation.cs:45-57`). Every editor below is an `IEditorTab`: a navigation change saves it, and a sub-tab change inside it saves nothing.

## 2. Support tab: sub-tabs

| Control | Automation id | Rule |
|---|---|---|
| SelectorBar | `supports.subtabs` | Shape, then Fixed nails |
| SelectorBarItem Shape | `supports.tab-shape` | Today's editor controls, unchanged ids |
| SelectorBarItem Fixed nails | `supports.tab-fixed-nails` | Opening it on a new support saves the support first (spec FR-004) |
| Fixed nail set list | `supports.fixed-set-list` | The layouts of the support, then New fixed nail set |
| Name | `supports.fixed-set-name-box` | Unique in the project |
| Nailing area ComboBox | `supports.fixed-area-combo` | The eleven shapes, CSV disabled with its reason. Each item has the id `supports.fixed-shape-<shape>`, the shape name with `_` written as `-` (`supports.fixed-shape-free` for CSV coordinates) |
| Shape panel, size, details, offset fields | `supports.fixed-area-shape-panel`, `supports.fixed-area-<field>` | The shape panel of the Nailing area tab of spec 012 with the prefix `supports.fixed-area-`. `<field>` is each of its fields |
| Fill ComboBox | `supports.fixed-fill-combo` | Outline, Grid. Each item has the id `supports.fixed-fill-<fill>`, `<fill>` being `outline` or `grid` |
| Number of nails, Nail diameter, Minimum distance | `supports.fixed-count-number`, `supports.fixed-diameter-number`, `supports.fixed-min-distance-number` | Ranges of data-model.md |
| Grid spacing | `supports.fixed-grid-spacing-number` | Shown for the Grid fill only |
| Stage of the set | `supports.fixed-stage` | The stage of the set, with the nailing area and the nails of the set |
| Generate | `supports.fixed-generate-button` | `loomora_placement_run`, then `loomora_editor_add_layout`. Disabled with the reason when `frames.<id>.blocked_by` is not empty (`loomora_jobs_nail_sources`) |
| Rename, Delete | `supports.fixed-rename-button`, `supports.fixed-delete-button` | Delete runs the dependents dialog (section 5) |
| Note of a stored set | `supports.fixed-set-note-text` | Names the Strings that use the set |
| Fixed nails panel | `supports.fixed-nails-panel` | The content of the Fixed nails sub-tab |
| Refusal | `supports.fixed-refusal-text` | Assertive live region: the reason of a refused value or of a refused Generate, beside the control that caused it |
| Generate reason | `supports.fixed-generate-reason-text` | The reason Generate is disabled |
| Generate report | `supports.fixed-report-text` | Polite live region: the nails placed and missing by Generate, with the reason |

A stored set is read only. Its disabled controls show the reason "This set is stored, so it is read only."

## 3. Images tab: sub-tabs and the "+" flow

| Control | Automation id | Rule |
|---|---|---|
| SelectorBar | `images.subtabs` | Source, Customisation, Anchored nails |
| SelectorBarItem Source | `images.tab-source` | Today's editor controls, unchanged ids |
| Remove image (Source) | `images.remove-image-button` | `loomora_editor_remove_item` through the dependents dialog (section 5), then the list. Enabled unless the page is busy, also for a new image with no anchored choice |
| Image type (Source) | existing id | `loomora_jobs_set_image_type`, then `loomora_jobs_validate`. A `jobs.fill_reset` warning shows "Fill set to Edge. [fill name] [reason]." on Anchored nails (spec FR-016). The notice is a text with no automation id yet (the code sets none), so a scenario cannot read it |
| Back | `images.back-to-the-images-button` | Leaves the editor. For a new image with an anchored choice, it saves the image, as OK does (requirements §12, item 5). For an existing image, it stores nothing |
| SelectorBarItem Customisation | `images.tab-customisation` | Groups Orientation, Tone, Filters, collapsed by default |
| SelectorBarItem Anchored nails | `images.tab-anchored` | "+" opens the editor here (spec FR-010) |
| Orientation, Tone, Filters groups | `images.orientation-section`, `images.tone-section`, `images.filters-section` | The controls of spec 012 FR-011 and FR-015, with the prefix `images.` (for example `images.rotate-left-button`, `images.brightness-slider`) |
| Customisation preview | `images.customisation-preview` | `loomora_image_crop_rotate` and `loomora_image_adjust` on a copy of at most 512 pixels (spec 012 research R5) |
| Reset all edits | `images.reset-edits-button` | Rotation, mirrors, tones and filters only |
| Anchored Fill ComboBox | `images.anchored-fill-combo` | "No anchored nails", Edge, Density, Motif, Grid following the contours. Empty after "+". A fill the image type forbids is disabled with its reason. The four fills are disabled with a reason naming the Strings when `images.<id>.blocked_by` is not empty |
| Density method | `images.anchored-density-radio`, `images.anchored-density-blue-noise-radio`, `images.anchored-density-voronoi-radio`, `images.anchored-density-poisson-radio` | The Density fill's methods: Blue noise, Voronoi halftoning, Poisson disk sampling |
| Motif pattern | `images.anchored-motif-radio`, `images.anchored-motif-hatching-radio`, `images.anchored-motif-triangulation-radio` | The Motif fill's patterns: Hatching, Triangulation |
| Motif step, Grid spacing | `images.anchored-motif-step-number`, `images.anchored-grid-spacing-number` | Number boxes in millimetres: the Motif step and the Grid spacing |
| Other fill options | `images.anchored-<option>` | The sub-options of spec 012 FR-020, as listed in tests/ui/automation-ids.md |
| Nail diameter, Minimum distance, Maximum number of nails | `images.anchored-diameter-number`, `images.anchored-min-distance-number`, `images.anchored-max-number` | Maximum required, 5 to 100,000, default 500 |

Leaving the editor stores the image record of compute.json through `loomora_jobs_validate`. A refusal keeps the editor open with the reason (requirements §12, rule 4).

While a new image has no anchored choice, leaving the editor is refused with a reason that names the way out: a choice, or Remove image on Source. Saving the project does not consult the open editor, as today, so a project saved in that state stores the image with no anchored rules (spec FR-010).

## 4. String tab

**List**: introduction with `overview-strings.svg` (`string.intro-image`), "+" (`string.add-button`) opens the editor on a new String, the list of Strings (`string.string-list`). Rename and Delete (`string.rename-button`, `string.delete-button`) act on the selected row, and are enabled while no editor is open. Rename asks for the new name in a dialog, and the core checks it. Delete keeps the saved results of the String (spec FR-044).

| Sub-tab | Control | Automation id | Rule |
|---|---|---|---|
| (bar) | SelectorBar | `string.subtabs` | Data, Parameters, Run |
| (bar) | SelectorBarItem Data, Parameters, Run | `string.tab-data`, `string.tab-parameters`, `string.tab-run` | The items of `string.subtabs`, in this order |
| (editor) | Back arrow | `string.back-to-the-strings-button` | Returns to the list whatever the sub-tab. The String is saved first |
| (page) | Message | `string.refusal-text` | Assertive live region: the reason of a refused action on the page |
| Data | Name | `string.name-box` | Unique in the project |
| Data | Support ComboBox | `string.support-combo` | A support with fixed nails is disabled while the chosen image has anchored rules, reason "This support has fixed nails. The image has anchored nails." |
| Data | Fixed nail set ComboBox | `string.fixed-set-combo` | The layouts of the support. Disabled and empty when the support has none. Selects the set when the support has exactly one. Cleared when the support changes |
| Data | Image ComboBox | `string.image-combo` | Each entry shows the image name, then its type: "Portrait, Photograph" (spec 012 FR-006). An image with anchored rules is disabled while the chosen support has fixed nails, reason "This image has anchored nails. The support has fixed nails." |
| Data | Image x, Image y, Size | `string.image-x-number`, `string.image-y-number`, `string.size-slider` | Millimetres from the centre of the support, percent 10 to 300. Stored as `placement` (research R6) |
| Data | Reset position and size | `string.reset-placement-button` | 0, 0, 100 |
| Data | Spools | `string.spool-list` | Multiple selection. A new String selects no spool (spec FR-019, FR-024) |
| Data | Stage | `string.stage` | Support outline, image, nails of the fixed set. No anchored nail before the run. Rulers, zoom (wheel around the pointer, buttons), pan (drag of the empty area), image handles and the + and - keys, as today's Nails stage (spec FR-022, FR-023) |
| Parameters | The Expanders of today's `ParamsPanel` | `string.<parameter>` (today's `compute.<parameter>` ids renamed) | Stored in `strings.<id>.compute`. A String that holds no line count or maximum length shows the values of `loomora_jobs_string_defaults` (c-api.md section 7.1), which come from its first spool |
| Run | Result name | `string.result-name-box` | `compute.result_name` |
| Run | Start, Stop, Save computation | `string.start-button`, `string.stop-button`, `string.save-result-button` | Start saves the String (`loomora_jobs_validate`), validates it (`loomora_path_validate` on its request), then runs (`loomora_path_job_create` with `string`). Enabled from the saved String: `loomora_path_validate` on its request, and the page's own `Problem()`. Disabled with the reason of the first missing item (spec FR-026). Unsaved edits are checked when Start is pressed (spec FR-027) |
| Run | Progress, preview, layer slider, residual gauge | `string.progress-panel`, `string.compute-progress`, `string.path-stage`, `string.layer-slider`, `string.residual-gauge` | As today's Compute path page |
| Run | Children of the stage | `string.path-strings`, `string.support-fill` | Children of `string.path-stage`: the strings of the job (their name carries the colour, the opacity and the lines shown) and the support background (layout mode only) |
| Run | Anchored nails placed | `string.anchored-count-text` | Anchored nails only, once the placement ends: "Anchored nails placed: <n> of <max>", n from `loomora_path_job_nail_count` (spec FR-025) |

The dropdown rules use `loomora_jobs_nail_sources` only. The UI does not decide the pairing itself.

## 5. Dependents dialog

`Session/DependentsDialog.cs`: one `ContentDialog` for a removal.

| Control | Automation id | Rule |
|---|---|---|
| Title | existing id | "Remove <kind> "<name>"?" |
| Item list | `dependents.results-list` | One line per item of `loomora_editor_dependents`: `Fixed nail set "<name>"`, `String "<name>"`, `Result "<name>"` |
| Primary button | existing id | "Remove all". Cancel is the default button and removes nothing |

The list has the id `dependents.results-list`. Its accessible name is "Items that will be removed", and its text reads "<description>. These will be removed with it:".

A question refused because another dialog is open shows the notice "Close the open dialog first, then save again." in the page's message area, so the person knows why the save did nothing.

The support editor shows only this dialog. Its separate "Remove support?" dialog is deleted (research R9).
