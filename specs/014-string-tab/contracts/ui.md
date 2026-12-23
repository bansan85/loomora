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
| SelectorBarItem Shape | `supports.tab-shape` | Today's editor controls, unchanged ids, with the stage `supports.stage` in place of the preview `supports.support-preview-canvas`. Next (`supports.next-button`) replaces OK: it saves the support and opens Fixed nails, as that sub-tab does. Shape and Fixed nails share that one stage and its layout: the rail of fields beside it or under it on a narrow page. Shape draws the support alone, Fixed nails adds the nailing area and the nails of the chosen set |
| SelectorBarItem Fixed nails | `supports.tab-fixed-nails` | Opening it on a new support saves the support first (spec FR-004) |
| Fixed nail set dropdown, + and − | `supports.fixed-set-combo`, `supports.fixed-add-set-button`, `supports.fixed-remove-set-button` | The layouts of the support, then New fixed nail set while a new set is made. Empty when the support has no set: + is then the main action, and no field is shown until it starts a set. + starts a new set, − deletes the chosen set and runs the dependents dialog (section 5) |
| Name | `supports.fixed-set-name-box` | Unique in the project |
| Nailing area ComboBox | `supports.fixed-area-combo` | The eleven shapes, CSV disabled with its reason |
| Size, details, offset fields | `supports.fixed-area-<field>` | As the Nailing area tab of spec 012. The pointer sets them too on the stage of an editable set: a press inside the box of the nailing area moves it, and the eight handles of the box resize it, as the image of the String tab |
| Fill ComboBox | `supports.fixed-fill-combo` | Outline, Grid |
| Maximum number of nails, Diameter, Minimum distance | `supports.fixed-count-number`, `supports.fixed-diameter-number`, `supports.fixed-min-distance-number` | Ranges of data-model.md |
| Generate | `supports.fixed-generate-button` | `loomora_placement_run`, then `loomora_editor_add_layout`. Disabled with the reason when `frames.<id>.blocked_by` is not empty (`loomora_jobs_nail_sources`) |
| OK | `supports.fixed-ok-button` | Stores what changed in the set shown, then returns to the supports: its name, its position, and its nails computed again when its shape, its sizes, its fill or its options changed. A set that a String uses can change its name only, and a new set that was not touched is not created |

A stored set is read only while a String uses it, with a note naming those Strings. A set that no String uses stays editable.

## 3. Images tab: sub-tabs and the "+" flow

| Control | Automation id | Rule |
|---|---|---|
| SelectorBar | `images.subtabs` | Source, Customisation, Anchored nails |
| SelectorBarItem Source | `images.tab-source` | Today's editor controls, unchanged ids |
| Remove image (Source) | `images.remove-image-button` | `loomora_editor_remove_item` through the dependents dialog (section 5), then the list. Enabled unless the page is busy, also for a new image with no anchored choice |
| Image type (Source) | existing id | `loomora_jobs_set_image_type`, then `loomora_jobs_validate`. A `jobs.fill_reset` warning shows "Fill set to Edge. [fill name] [reason]." on Anchored nails (spec FR-016) |
| SelectorBarItem Customisation | `images.tab-customisation` | Groups Orientation, Tone, Filters, collapsed by default |
| SelectorBarItem Anchored nails | `images.tab-anchored` | "+" opens the editor here (spec FR-010) |
| Orientation, Tone, Filters groups | `images.orientation-section`, `images.tone-section`, `images.filters-section` | The controls of spec 012 FR-011 and FR-015, with the prefix `images.` (for example `images.rotate-left-button`, `images.brightness-slider`) |
| Customisation preview | `images.customisation-preview` | `loomora_image_crop_rotate` and `loomora_image_adjust` on a copy of at most 512 pixels (spec 012 research R5) |
| Reset all edits | `images.reset-edits-button` | Rotation, mirrors, tones and filters only |
| Anchored Fill ComboBox | `images.anchored-fill-combo` | "No anchored nails", Edge, Density, Motif, Grid following the contours. Empty after "+". A fill the image type forbids is disabled with its reason. The four fills are disabled with a reason naming the Strings when `images.<id>.blocked_by` is not empty |
| Fill options | `images.anchored-<option>` | The sub-options of spec 012 FR-020 |
| Nail diameter, Minimum distance, Maximum number of nails | `images.anchored-diameter-number`, `images.anchored-min-distance-number`, `images.anchored-max-number` | Maximum required, 5 to 100,000, default 500 |

Leaving the editor stores the image record of compute.json through `loomora_jobs_validate`. A refusal keeps the editor open with the reason (requirements §12, rule 4).

While a new image has no anchored choice, leaving the editor is refused with a reason that names the way out: a choice, or Remove image on Source. Saving the project does not consult the open editor, as today, so a project saved in that state stores the image with no anchored rules (spec FR-010).

## 4. String tab

**List**: introduction with `overview-strings.svg` (`string.intro-image`), "+" (`string.add-button`), the list of Strings (`string.string-list`).

| Sub-tab | Control | Automation id | Rule |
|---|---|---|---|
| (bar) | SelectorBar | `string.subtabs` | Data, Parameters, Run |
| Data | Name | `string.name-box` | Unique in the project |
| Data | Support ComboBox | `string.support-combo` | A support with fixed nails is disabled while the chosen image has anchored rules, reason "This support has fixed nails. The image has anchored nails." |
| Data | Fixed nail set ComboBox | `string.fixed-set-combo` | The layouts of the support. Disabled and empty when the support has none. Selects the set when the support has exactly one. Cleared when the support changes |
| Data | Image ComboBox | `string.image-combo` | An image with anchored rules is disabled while the chosen support has fixed nails, reason "This image has anchored nails. The support has fixed nails." |
| Data | Image x, Image y, Size | `string.image-x-number`, `string.image-y-number`, `string.size-slider` | Millimetres from the centre of the support, percent 10 to 300. Stored as `placement` (research R6) |
| Data | Reset position and size | `string.reset-placement-button` | 0, 0, 100 |
| Data | Spools | `string.spool-list` | Multiple selection |
| Data | Stage | `string.stage` | Support outline, image, nails of the fixed set. No anchored nail before the run. Rulers, zoom (wheel around the pointer, buttons), pan (drag of the empty area), image handles and the + and - keys, as today's Nails stage (spec FR-022, FR-023) |
| Parameters | The Expanders of today's `ParamsPanel` | `string.<parameter>` (today's `compute.<parameter>` ids renamed) | Stored in `strings.<id>.compute`. A String that holds no line count or maximum length shows the values of `loomora_jobs_string_defaults` (c-api.md section 7.1) |
| Run | Result name | `string.result-name-box` | `compute.result_name` |
| Run | Start, Stop, Save computation | `string.start-button`, `string.stop-button`, `string.save-result-button` | Start: `loomora_jobs_validate` then `loomora_path_job_create` with `string`. Disabled with the reason of the first missing item (spec FR-026) |
| Run | Progress, preview, layer slider, residual gauge | `string.progress-panel`, `string.path-stage`, `string.layer-slider`, `string.residual-gauge` | As today's Compute path page |
| Run | Anchored nails placed | `string.anchored-count-text` | Anchored nails only, once the placement ends: "Anchored nails placed: <n> of <max>", n from `loomora_path_job_nail_count` (spec FR-025) |

The dropdown rules use `loomora_jobs_nail_sources` only. The UI does not decide the pairing itself.

## 5. Dependents dialog

`Session/DependentsDialog.cs`: one `ContentDialog` for a removal.

| Control | Automation id | Rule |
|---|---|---|
| Title | existing id | "Remove <kind> "<name>"?" |
| Item list | existing id | One line per item of `loomora_editor_dependents`: `Fixed nail set "<name>"`, `String "<name>"`, `Result "<name>"` |
| Primary button | existing id | "Remove all". Cancel is the default button and removes nothing |

The support editor shows only this dialog. Its separate "Remove support?" dialog is deleted (research R9).
