# Design: fixed nails, anchored nails and the String tab

- **Status**: draft, waiting for owner approval. [spec.md](spec.md) replaces the mixed nail sources of 6.2, 7.3 item 3 and 9 call 5: the owner chose exclusive sources on 2026-12-22.
- **Date**: 2026-12-22
- **Branch**: `claude/string-tab-design`
- **Records to add**: ADR 0046, `docs/implementation/adr/0046-strings-fixed-and-anchored-nails.md`

## 1. Intent

The Nails page mixes two kinds of nails.

- Fixed nails have positions set on the support. Example: 200 nails along a 15 cm circle, centred on a 20 cm square support. They do not depend on an image.
- Anchored nails follow an image (its outline, its tones). Their positions and their number are known only when the string is computed.

This change separates the two kinds and moves each one to the item it belongs to: fixed nails to the support, anchored nails to the image. The Nails page and the Compute path tab merge into one String tab. It holds the data of a computation, its parameters, and the run with a live result.

## 2. Goals

- The Support tab holds the shape of the support and its fixed nail sets.
- The Images tab holds the anchored nail rules of each image, and its customisation (rotation, mirror, tones, filters).
- The String tab holds the data of a computation (support, fixed nail set, image with its position and size, spools), its compute parameters, and the run with a live result.
- A String uses fixed nails, anchored nails, or both in one run.
- The `.loomora` format and the implementation documents describe the new model.

## 3. Non-goals

- Converting files saved before this change. As in ADR 0044, they are not guaranteed to open.
- Changing the nail placement rules. The same inputs keep giving the same nails (ADR 0034).
- Changing the path algorithms and the core path engines.
- The Legacy, MAUI and web UIs. The Nails page exists only in the WinUI 3 prototype today. The parity rule of CLAUDE.md applies when they are built.
- The nail plan PDF (spec 013). It reads the new nail sources, and its own design does not change here.

## 4. Anti-goals

- No stored anchored nails. They are recomputed from the image, its placement and the rules (ADR 0044 point 3).
- No application logic in a UI. The merge of the nail sets and the anchored placement run in the core.
- No public API change without listing it as breaking in the final report.

## 5. Constraints

- ADR 0035 defines the composition (support, layout, image, geometry, adjustments). The Nails page and Compute path use it today.
- ADR 0038 applies a nailing area offset to a layout. ADR 0044 limits the fills by image type and keeps image-dependent nails out of the file.
- The path request reads one layout or one composition (`core/src/path/request.cpp`, `read_request`). It also accepts an explicit `nails` list. The merged list of a String goes through that list, so the path engines do not change.
- The compute parameters of `compute_path` keep their members and rules (ADR 0025, 0026, 0028).
- Tests are written first and not run until the owner asks (CLAUDE.md, TDD).

## 6. Approaches

The owner chose these on 2026-12-22.

1. **Placement split.** The position and the size of the image are in the String, because they depend on the support. The rotation, the mirror, the tones and the filters are on the image.
2. **Mixed nail sources.** A String takes one fixed nail set of its support, the anchored nails of its image, or both.
3. **Anchored rules with a maximum.** The anchored nails are entered as rules with a maximum number of nails. The count is set at compute and never exceeds the maximum.

Considered and rejected:

- **Placement on the image only.** The position would belong to the image, for every support. The same image on two supports would need two images. The owner rejected it for the position and the size.
- **Exclusive sources.** A String would take fixed nails or anchored nails. A frame of fixed nails with an image inside would need two Strings that cannot be combined. The owner rejected it.
- **Compositions kept as the data unit.** The String would list compositions. The owner's list names the support, the image and the spools.

## 7. The parts

### 7.1 Support tab

The Support tab lists the supports of the project, as the Support page does today. The sub-tabs edit the selected support, and a String refers to one support by id.

- **Shape sub-tab.** The shape panel of the selected support, moved from the Support page (`SupportShape`, `ShapeConfigPanel`). Its data is the frame: outline, dimensions and surface. No format change.
- **Fixed nails sub-tab.** The fixed nail sets of the support, stored as layouts. The editor reuses the Nailing area of the Nails page: the nailing area shape with its sizes and offset, the number of nails, the diameter, the minimum distance, and the two fills "Stored in the nailing area" (Outline and Grid). The nails stay in the layout (`layout.json`, `nails.json`), as today.
- A fixed nail set used by a String is read only, as a stored nailing area is today.

### 7.2 Images tab

- **Anchored nails sub-tab.** Rules only. The image type limits the fills (ADR 0044 point 4).
  - The fill: Edge, Density, Motif or Grid following the contours (the four "Recomputed on use" fills).
  - The options of the chosen fill, as the Nailing area tab shows them today, with the nail diameter and the minimum distance.
  - The maximum number of nails, required. It is a cap: the run stops when the fill has no room left, so the count follows the image.
  - Only the rules are stored. No nail is stored. An image is saved with its rules: the + flow of the Images tab ends on the Anchored nails sub-tab. The image type must allow one of the four anchored fills (ADR 0044 point 4).
- **Customisation sub-tab.** The rotation, the mirror (horizontal and vertical), the tones (brightness, contrast, gamma) and the filters (blur, threshold, grayscale, invert). These are the settings the Image tab of the Nails page shows today. Reset all edits returns them to their defaults.

### 7.3 String tab

The String tab replaces the Nails page and the Compute path tab.

- **Data sub-tab.** The name, the support, the fixed nail set of the support (optional), the image (optional) with its position and its size, and the spools.
  - The position is measured in millimetres from the centre of the support. The size is a percentage. Both are set as the Image tab of the Nails page sets them today.
  - A String needs a nail source: a fixed nail set, or an image with anchored rules. Start stays off until it has one.
- **Parameters sub-tab.** The parameters of the Compute path tab, unchanged in their members and rules.
- **Run sub-tab.** Start, stop, save, and the live result of the Compute path tab.

Nail set of a run, computed by the core:

1. **Fixed nails.** The nails of the chosen fixed nail set, as stored.
2. **Anchored nails.** The image rules are applied to the image, rotated and mirrored by its customisation, and placed at the position and size of the String. The nails stay inside the support outline. The tones and filters give the grey raster, as the placement run does today. At most the maximum number of nails is placed.
3. **Merge.** The fixed nails come first, then the anchored nails, numbered from 0. The minimum distance applies across both sets. At compute, two nails closer than the larger minimum distance of their two sets make the run refuse, naming the two nail ids. Nothing is moved or dropped.
4. **Path.** The merged list is the `nails` member of the path request. `start_nail` refers to the merged list.

### 7.4 File format

- `compute.json`: the top-level `compositions` and `next_composition_id` become `strings` and `next_string_id`. The counter is 64-bit and never decreases (as ADR 0035 point 1).
- A string keeps `name`, `frame`, `layout` (optional, the fixed nail set), `image` (optional), `spools`, and `placement`. The placement holds `x_mm`, `y_mm`, `size_percent` and the crop window, as fractions of the image (ADR 0035 point 5).
- `images.<id>` gets `rotation_deg`, `flip_horizontal` and `flip_vertical`. Its tones and filters stay in `adjustments`.
- `images.<id>.anchored` holds the fill and its options, the members of `compositions.fill` today. `max_nails` replaces `count`. `seed` stays, because ADR 0034 needs it. The stored nails of an image-dependent fill are not part of the format (ADR 0044 point 5).
- `compute_path`: the member `composition` becomes `string`. The `frame`, `layout`, `image` and `spools` members are taken from the String, as ADR 0035 point 1 takes them from the composition.
- `layouts` keeps the fixed nail sets as they are.
- A String whose support, layout or image is missing is kept. It is reported with the warning `jobs.string_incomplete` (ADR 0035 point 3), and it cannot be computed.
- The format version stays 1.0 (ADR 0044 point 5). Files with the old members are not guaranteed to open.
- `compute.schema.json` and `project-format.md` §4.7 are updated. A file without strings keeps its bytes after a round trip (ADR 0035 test).

### 7.5 Core

- **Anchored placement.** The placement run (`loomora_placement_run`, `core/include/loomora_placement.h`) places the anchored nails. Its parameters follow `images.<id>.anchored`, and its outline is the support outline. It takes a cap, not a count: the run stops when the fill has no room left. The run takes a requested count today (`total` in its progress callback), so this is a core change, and the ADR 0034 tests change with it.
- **Merge.** A new function returns the merged nail list of a String. The validation, the run and the check use it. The name and the header are chosen by the builder, in `core/include/`.
- **Validation.** `loomora_jobs_validate` (`core/src/jobs/jobs.cpp`) checks the strings, the anchored rules, the rotation and the flips, and prunes the ids as today.
- **Path request.** The member `string` replaces `composition` in `read_request`. This breaks the request JSON, and the final report lists it.
- **Containment.** The fixed nails and the anchored nails are checked against the support outline. `loomora_composition_fit_check` does this today for a layout.
- **ABI.** The functions are additive. `LOOMORA_ABI_VERSION` stays 1 (ADR 0023).

### 7.6 Other records

- **ADR 0046** (new). It amends ADR 0035 (compositions become strings) and replaces points 1 and 5 of ADR 0044. Points 2 to 4 and 6 of ADR 0044 keep their force.
- **Spec 002.** `project-format.md` §4.7 and `compute.schema.json`.
- **Requirements.** `docs/requirements-specification.md` §2.2: the Nails page and the Compute path become the String tab. Support and Images gain their sub-tabs.
- **Specs 011 and 012.** They describe the old tabs. A note points to this spec. They stay as history.
- **Spec 013 (nail plan PDF).** It reads the fixed nail set and the merged list.
- **Spec folder.** `specs/014-string-tab/` holds the spec, the plan and the tasks. When implemented, it moves to `docs/implementation/specs/014-string-tab/` (CLAUDE.md).
- **UI tests.** `tests/ui/automation-ids.md` and the scenarios of the Nails and Compute path tabs (`tests/ui/scenarios/nails-*.json`, `compute-*.json`) are rewritten for the new tabs.

### 7.7 Tests, written first and not run

- **Jobs.** A String with dangling ids is kept and reported. `images.<id>.anchored` refuses a fill that the image type does not allow, and refuses a missing `max_nails`. The rotation and the flips are checked.
- **Placement.** Anchored nails never exceed `max_nails`, stop early when the fill has no room left, stay inside the outline, and repeat for the same inputs (ADR 0034).
- **Merge.** Fixed nails come first, the ids start at 0, and the minimum distance refusal names its field.
- **Path.** A request with `string` gives the same result as the same request with the explicit merged `nails`.
- **Format.** A file without strings keeps its bytes after a round trip. The schema accepts a valid String and refuses an invalid one.
- **UI.** Scenarios for Shape, Fixed nails, Anchored nails, Customisation, and the String data, parameters and run.

## 8. Risks

- Anchored placement runs on each compute. ADR 0044 asks for the time to be measured on large nail counts before release.
- Breaking changes: the request member `composition`, the `compute.json` members, and old files.

## 9. Calls made without asking

Each one can be changed at review.

1. Tones and filters belong to the image (Images > Customisation), not to the String.
2. The crop window belongs to the String placement, because it depends on the support.
3. The anchored nails are placed in the support outline with no offset. The placement of the image replaces the nailing area offset.
4. The merged list puts the fixed nails first, then the anchored nails.
5. The minimum distance also applies between the two sets. A conflict makes the run refuse, naming the two nail ids (7.3, item 3).
6. The spools move to the String Data sub-tab.
7. `compute_path` stays one object per project. It points to a String, as it points to a composition today.
8. Strings are named and saved, as compositions are today.
9. The format version stays 1.0, and old files are not converted.
10. Only the WinUI 3 prototype changes now.
11. The design folder is `specs/014-string-tab/`, because `specs/013` is taken by the nail plan PDF spec.
12. A support is one of the several supports of the project, as the Support list shows today. A String refers to one support by id.
13. An image is saved with its anchored rules (7.2).
