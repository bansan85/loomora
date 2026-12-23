# Feature Specification: Fixed nails, anchored nails and the String tab

**Feature Branch**: `claude/string-tab-design`, for the specification and the implementation, in the current checkout (owner, 2026-12-22). No other branch or worktree is created.

**Created**: 2026-12-22

**Status**: Draft

**Input**: User description, condensed from the owner's French request of 2026-12-22: "Je veux distinguer les clous à emplacement fixe (i.e. 200 clous le long d'un cercle de 15cm de diamètre au centre d'un support carré de 20 cm de côté) et des clous à emplacement variable (contour d'une image de type solid shape) : Support > Shape et Fixed nails (les 2 fills "Stored in the nailing area"), Images > Anchored nails (les 4 fills "Recomputed on use", règles seulement, nombre maxi de clous toujours saisi, positions et nombre déterminés au compute) et personnalisation de l'image (rotation, miroir), fusion de Nails et Compute path en String (données, paramètres, calcul en temps réel, position et taille de l'image), clous fixes et clous ancrés en ou exclusif, mise à jour du format .loomora et de la doc dans implementation."

**Design**: [design.md](design.md). This spec wins where the two differ. The owner chose exclusive nail sources on 2026-12-22: a support with fixed nails is never used with an image with anchored nails. The merge of the two nail sets and the distance check across them (design.md 6.2, 7.3 item 3, 9 call 5) are therefore dropped.

**Supersedes**: the interface of spec 012 (`specs/012-nails-page-interface/`) and the Compute path page of spec 011 (`docs/implementation/specs/011-nails-wizard/`). Their rules on fill availability, storage and refusals stay in force where this spec does not change them.

## Scope

Nails are of two kinds.

- **Fixed nails** have positions set on the support, whatever the image. Example: 200 nails along a circle of 15 cm diameter, centred on a square support of 20 cm side.
- **Anchored nails** follow an image, for example the outline of a solid-shapes image. Only their rules are entered. Their positions and their number are found when the string is computed.

Each kind moves to the item it depends on. Fixed nails go to the support, anchored nails go to the image. A support with fixed nails and an image with anchored nails are never used together. The Nails page and the Compute path page merge into one **String** tab, which holds the data of a computation, its parameters and the run with its live result.

**Included**: the Shape and Fixed nails sub-tabs of the Support tab, the Source, Customisation and Anchored nails sub-tabs of the Images tab, the new "+" flow of the Images tab, the String tab with its Data, Parameters and Run sub-tabs, the exclusive choice of the nail source, the placement of anchored nails at compute with a maximum number of nails, the `.loomora` format of the new model, the implementation documents (ADR, format contract, schema), the requirements document, the UI test scenarios and the automation ids of the changed pages.

**Not included**:

| What | Why |
|---|---|
| A support with fixed nails used with an image with anchored nails | Owner decision of 2026-12-22: the two sources are exclusive. |
| Conversion of files saved before this change | Owner rule since ADR 0044: old files are not converted and are not guaranteed to open. |
| New nail placement rules or new fills | The six fills keep their rules. The same inputs keep giving the same nails (ADR 0034). |
| Changes to the path algorithms and their parameters | The Parameters sub-tab shows the parameters of Compute path, unchanged. |
| Legacy, MAUI, web, Linux, Apple and Android UIs | The Nails and Compute path pages exist in the WinUI 3 prototype only. Each other UI follows in its own spec. They are listed as postponed in requirements §2.3. |
| Nail plan PDF (spec 013) | It exports a fixed nail set. Its own spec handles any change for anchored nails. |
| A preview of anchored nails before the computation | The owner set their positions and number at compute. |

**Impact on existing work** (to be rewritten in the same change):

| Item | Impact |
|---|---|
| WinUI 3 Nails page and Compute path page | Replaced by the String tab. Their navigation entries become one String entry. |
| WinUI 3 Supports page | Its editor gets the Shape and Fixed nails sub-tabs. |
| WinUI 3 Images page | Its editor gets the Source, Customisation and Anchored nails sub-tabs, and "+" opens the editor. |
| `.loomora` project format, `compute.json` entry | Compositions become Strings. Images gain their customisation and their anchored rules. |
| Format contract `project-format.md` §4.5 and §4.7, `compute.schema.json`, `result.schema.json`, format checker | Rewritten for the new model. A result of an anchored run stores its nails (FR-033). |
| ADR 0029, ADR 0035 and ADR 0044 | Amended by a new ADR (compositions become Strings with their own parameters, the single compute path object is removed, anchored rules move to the image, exclusive sources). |
| Core validation of the compute parameters, path request, nail placement run | Read Strings, apply the exclusive rule and place anchored nails with a maximum. Give the default lines and length of a String, and reset an anchored fill that a new image type forbids (FR-031). |
| Core removal of a support, a layout or an image, and its list of dependents | Also removes and lists the Strings that use the removed item (FR-043, FR-044). |
| `docs/requirements-specification.md` §2.2, §2.3, §9.1 and §12 | The Nails page and Compute path become the String tab. Support and Images gain their sub-tabs. |
| `tests/ui/automation-ids.md` and the scenarios of the Nails and Compute path pages | Rewritten for the new tabs. |
| Specs 011 and 012 | A note points to this spec. They stay as history. |

## Clarifications

### Session 2026-12-22

- Q: How does a saved result keep the nails of a String that uses anchored nails? → A: Option A. The result stores the nail positions of its run (FR-033).
- Q: Is the choice between fixed nails and anchored nails made on each String, or by the support and the image themselves? → A: By the items. A support with at least one fixed nail can never be selected or computed with an image that has anchored nails. The nails come from the support or from the image, never both (FR-020).
- Q: When a person adds an image with "+", what does the Anchored nails sub-tab start with? → A: Option C. Nothing is chosen. The person must pick a fill with its maximum, or "No anchored nails", before the image can be saved (FR-010, FR-014, FR-015).
- Q: What happens when an edit would create a forbidden pair in an existing String (a fixed nail set added to a support used with an image that has anchored rules, or anchored rules added to an image used on a support with fixed nails)? → A: Option A. The edit is refused, and the reason names the Strings involved. The project never holds a forbidden pair, and validation refuses a file that does (FR-007, FR-014a, FR-037).
- Q: What is the longest acceptable wait between Start and the first string drawn, for anchored nails with a maximum of 10,000? → A: Option A. 2 seconds or less (SC-009).
- Q: When the person deletes a support, a fixed nail set or an image that a String uses, is the deletion refused or allowed? → A: Deleting a support deletes the items linked to it. The person is asked to confirm first, and is told which linked items will also be deleted (FR-043, FR-044).
- Q (plan, 2026-12-22): Where do the compute parameters live, per project or per String? → A: Per String. Each String keeps its own parameters and result name, and the project-wide compute path object is removed (FR-024, FR-034).
- Q (analysis, 2026-12-22): Where do the default lines and length of a String and the reset of FR-016 run, both in the UI today? → A: In the core, with the anchored placement and the exclusive rule (constitution II, FR-031).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Put fixed nails on a support (Priority: P1)

A person opens a support. The Shape sub-tab holds the shape of the support, as the support editor does today. On the Fixed nails sub-tab the person creates a fixed nail set: a nailing area shape with its sizes and offset, the Outline or Grid fill, the number of nails, the nail diameter and the minimum distance. Generate stores the set with its nails on the support.

**Why this priority**: most string art pieces use a ring or a frame of nails at known positions. Every String with fixed nails needs a set.

**Independent Test**: create a square support of 200 mm side, open Fixed nails, create a Circle nailing area of 150 mm diameter at offset 0, choose Outline with 200 nails and generate. The stage shows 200 nails on the circle, centred on the square.

**Acceptance Scenarios**:

1. **Given** a new support, **When** the person opens the editor, **Then** it shows the Shape and Fixed nails sub-tabs, and Shape holds every control of today's support editor.
2. **Given** a square support of 200 mm side, **When** the person creates a Circle fixed nail set of 150 mm diameter, offset 0, Outline, 200 nails, and chooses Generate, **Then** the set is stored on the support with 200 nails on the circle, centred on the square.
3. **Given** the Fixed nails sub-tab, **When** the person opens the Fill dropdown, **Then** it lists only Outline and Grid.
4. **Given** a stored fixed nail set, **When** the person selects it, **Then** its shape, sizes, offset and options are read only, and the tab shows the Strings that use it.

---

### User Story 2 - Add an image with its anchored nail rules (Priority: P1)

A person clicks "+" on the Images tab and picks a file. The image is imported and its editor opens on the Anchored nails sub-tab, with nothing chosen. The person picks one of the four fills that follow the image and sets its options, the nail diameter, the minimum distance and the maximum number of nails, or picks "No anchored nails". No nail is placed here. Leaving the editor saves the image with that choice.

**Why this priority**: anchored nails are the second nail source. Without rules on the image, no String can use anchored nails.

**Independent Test**: import a solid-shapes image, check that the editor opens on Anchored nails, choose Edge with a maximum of 300 nails, leave the tab, reopen the image and check the rules.

**Acceptance Scenarios**:

1. **Given** the Images tab, **When** the person clicks "+" and picks a file, **Then** the image is imported and its editor opens on the Anchored nails sub-tab with no fill chosen.
2. **Given** a new image with no fill chosen, **When** the person leaves the editor, **Then** the editor stays open on Anchored nails with the reason, and the tab does not change.
3. **Given** a new image, **When** the person picks "No anchored nails" and leaves the editor, **Then** the image is saved with no anchored rules.
4. **Given** a solid-shapes image, **When** the person opens the Fill dropdown of Anchored nails, **Then** it lists "No anchored nails", then Edge, Density, Motif and Grid following the contours, all enabled.
5. **Given** a photograph, **When** the person opens the Fill dropdown of Anchored nails, **Then** Motif and Grid following the contours are disabled, each with its reason.
6. **Given** the Maximum number of nails field is empty or out of range, **When** the person leaves the editor, **Then** the editor stays open with the reason, and the tab does not change.
7. **Given** the person cancels the file picker, **When** the picker closes, **Then** no image is added and no editor opens.

---

### User Story 3 - Compute a String from fixed nails or anchored nails (Priority: P1)

A person opens the String tab and adds a String. On the Data sub-tab the person names it, picks the support and the image, places the image with its position and size on the stage, and picks the spools. A support with fixed nails gives the nails, and the person picks one of its fixed nail sets. A support with no fixed nail takes the anchored nails of an image that has anchored rules. The two are never combined. The Parameters sub-tab holds the compute parameters. On the Run sub-tab the person starts the computation and watches the result build up live.

**Why this priority**: this is the point of the product. It replaces the Nails page and the Compute path page in one place.

**Independent Test**: create one String on the support of User Story 1 with an image that has no anchored rules, and one String on a support with no fixed nail with the image of User Story 2. Start each and check the live result. Then try to pick the image of User Story 2 for the first String.

**Acceptance Scenarios**:

1. **Given** a support with fixed nail sets, **When** the person opens the Fixed nail set dropdown, **Then** it lists the fixed nail sets of that support only.
2. **Given** the chosen support has a fixed nail set, **When** the person opens the Image dropdown, **Then** every image with anchored rules is disabled, with the reason that the support has fixed nails.
3. **Given** the chosen image has anchored rules, **When** the person opens the Support dropdown, **Then** every support with a fixed nail set is disabled, with the reason that the image has anchored nails.
4. **Given** a support with no fixed nail and an image whose anchored maximum is 300, **When** the person starts the computation, **Then** at most 300 nails are placed inside the support outline and the live result uses them.
5. **Given** a support with fixed nail sets and no set chosen, **When** the person opens the Run sub-tab, **Then** Start is disabled and its reason names the missing set.
6. **Given** a computation running, **When** the person chooses Stop, **Then** the run stops and the result so far stays on screen. Save computation keeps it in the project.
7. **Given** the person drags the image on the Data stage or changes its size, **When** the drag ends, **Then** the position (mm from the centre of the support) and the size (percent) show the new values.

---

### User Story 4 - Customise an image (Priority: P2)

On the Customisation sub-tab of an image the person turns it, mirrors it, and changes its tones and filters. Every String that uses the image sees these settings.

**Why this priority**: the anchored fills and the path read the image as customised, so these settings change the nails and the result. They existed on the Nails page and must not be lost.

**Independent Test**: open an image, rotate it left, mirror it horizontally, raise the brightness, check the preview after each change, then choose Reset all edits.

**Acceptance Scenarios**:

1. **Given** an image at rotation 0, **When** the person clicks Rotate left, **Then** the preview turns 90 degrees to the left and the rotation reads -90 degrees.
2. **Given** an image with edits, **When** the person chooses Reset all edits, **Then** rotation, mirrors, tones and filters return to their defaults. The position and size of the image in each String do not change.
3. **Given** two Strings use the same image, **When** the person mirrors the image, **Then** both Strings show the mirrored image on their Data stage.

---

### User Story 5 - Save and reopen the project with the new model (Priority: P2)

A person saves the project and opens it again. The supports with their fixed nail sets, the images with their customisation and their anchored rules, and the Strings come back unchanged. A file that breaks the rules of the new model is refused with a reason.

**Why this priority**: the project file is the only store of the work. The format must carry every new item and refuse an invalid one.

**Independent Test**: build the project of User Stories 1 to 3, save it, reopen it and compare every value. Then edit the file so that one String combines a support with fixed nails and an image with anchored rules, and open it.

**Acceptance Scenarios**:

1. **Given** a project with two supports, three fixed nail sets, two images and three Strings, **When** the person saves and reopens it, **Then** every value comes back unchanged and no anchored nail position is stored in the compute parameters.
2. **Given** a file in which a String combines a support with a fixed nail set and an image with anchored rules, **When** the file is validated, **Then** it is refused with a reason naming that String.
3. **Given** a file whose String names an image that does not exist, **When** the file is validated, **Then** the String is kept with a warning and cannot be computed.

---

### Edge Cases

- The support of a String changes: the fixed nail set is cleared, because a set belongs to one support. A new support with exactly one fixed nail set gets that set selected.
- An edit on the Support or Images tab would pair fixed nails with anchored rules in an existing String: the edit is refused and the reason names the Strings (FR-007, FR-014a). The person first changes the support or the image of those Strings.
- The support has no fixed nail and the image has no anchored rules: the String has no nail source, Start is disabled, and the reason points to Support > Fixed nails and Images > Anchored nails.
- The type of an image changes and its anchored fill is no longer allowed: the core sets the fill to Edge (allowed for every image type) and the editor says so (FR-016).
- An anchored run finds fewer positions than the maximum: it places what fits, and the Run sub-tab shows the number placed over the maximum (FR-025).
- An anchored run places fewer nails than a path needs: the run is refused with a reason that names the image and its rules.
- The image is placed partly outside the support: anchored nails are placed only inside the support outline, and never in its exclusion zones.
- A new image whose anchored choice is still unset: Remove image on Source removes it and closes the editor. A project saved in that state stores the image with no anchored rules (FR-010).
- A support, fixed nail set or image used by a String is deleted: the confirmation lists the linked items deleted with it, and Cancel deletes nothing (FR-043, FR-044).
- A String name already used in the project is refused, as composition names are today.
- A fixed nail set name already used in the project is refused, as nailing area names are today.
- Leaving the Images editor from any sub-tab saves the image with its anchored choice (requirements §12, rule 1). A new image with no anchored choice, or with invalid rules, keeps its editor open with the reason (rule 4).
- Long names of supports, sets, images and Strings are shortened on screen. The full name stays in the accessible name.
- A window narrower than 960 px: the stage and the panel stack, and every sub-tab stays usable.

## Requirements *(mandatory)*

### Functional Requirements

**Navigation**

- **FR-001**: The Nails and Compute path entries of the navigation are replaced by one entry named String, at the place of Nails. When the first spool of the project is validated, the String tab opens on its list of Strings with no String started.
- **FR-002**: The editors of the Support, Images and String tabs show their sub-tabs as a tab bar. Every sub-tab of a saved item is reachable at once. The editor rules of requirements §12 (changing the tab saves, an invalid item keeps its editor open with the reason) apply to all three editors.

**Support tab**

- **FR-003**: The support editor has two sub-tabs in this order: Shape and Fixed nails. Shape holds every control of today's support editor (name, colour, shape and its sizes, nesting, support type, nail side, exclusion zones, Next and Remove support), in the same order.
- **FR-004**: Opening Fixed nails on a new support saves the support first. Next on Shape opens Fixed nails in the same way. A support that cannot be saved stays on Shape with the reason.
- **FR-005**: Fixed nails lists the fixed nail sets of the support, then New fixed nail set. A support with no set shows no field until + starts one. A new set takes a name, one of the eleven nailing area shapes of the support picker (CSV coordinates disabled with today's reason), its sizes and details, and its offset in mm, as the Nailing area tab of spec 012 does (FR-007, FR-008, FR-008a).
- **FR-006**: The Fill dropdown of Fixed nails lists Outline and Grid, the two fills stored in the nailing area. Grid shows its grid spacing. The Nails block holds the maximum number of nails (5 to 100,000, default 500), the nail diameter and the minimum distance.
- **FR-007**: Generate on Fixed nails stores the set and its nails on the support. The nails lie inside the nailing area, and a nailing area that does not fit the support is refused with the reason, as today. Generate is also refused while a String uses the support with an image that has anchored rules, and the reason names those Strings (FR-020).
- **FR-008**: A stored fixed nail set is read only while a String uses it, and the tab then names those Strings. A set that no String uses stays editable, and Generate computes its nails again. OK stores the changes of the set and returns to the supports, and − deletes it. A fixed nail set name is unique in the project.

**Images tab**

- **FR-009**: The image editor has three sub-tabs in this order: Source, Customisation and Anchored nails. Source holds today's editor controls (name, Replace image and image type) and Remove image, which removes the image after the confirmation of FR-044.
- **FR-010**: "+" imports an image through the file picker, then opens its editor on the Anchored nails sub-tab, with no fill chosen. The editor can be left only once the person picks a fill or "No anchored nails" (FR-014). Leaving the editor before that keeps it open on Anchored nails with the reason (requirements §12, rule 4). The reason names the way out: pick a choice, or Remove image on Source, which removes the new image and closes the editor. The image file is added to the project at import, and saving the project does not consult the open editor, as for every editor today: a project saved in that state stores the image with no anchored rules. This replaces rule 5 of requirements §12, under which "+" opened no editor.
- **FR-011**: Customisation holds three groups, collapsed by default: Orientation (Rotate left, Rotate right, Mirror horizontal, Mirror vertical, Rotation from -180 to 180 degrees), Tone (Brightness, Contrast, Gamma) and Filters (Blur, Threshold, Grayscale, Invert). Ranges and defaults are those of spec 012 FR-011, FR-012 and FR-015. Reset all edits sits outside the groups and restores these settings only.
- **FR-012**: Customisation shows a preview of the image as customised. Each control updates the preview while it is dragged.
- **FR-013**: Anchored nails holds the anchored rules of the image: the fill, the options of that fill, the nail diameter, the minimum distance and the maximum number of nails. The rules are optional, and an image has anchored nails when it has rules. No nail is placed and no nail is stored on this sub-tab.
- **FR-014**: The Fill dropdown of Anchored nails lists "No anchored nails" first, then Edge, Density, Motif and Grid following the contours, the four fills recomputed on use. "No anchored nails" removes the rules of the image and hides the fields of FR-013. The image type limits them as ADR 0044 point 4 does: a photograph allows Edge and Density, solid shapes allow all four. A disabled fill shows its reason. The options of each fill are those of the Nailing area tab of spec 012 (FR-020).
- **FR-014a**: While a String uses the image on a support with a fixed nail set, the four fills are disabled and the reason names those Strings. "No anchored nails" stays available (FR-020).
- **FR-015**: The maximum number of nails is required in every set of anchored rules, from 5 to 100,000, default 500. Picking a fill fills its options, the diameter, the minimum distance and the maximum with their defaults.
- **FR-016**: When an image type change makes its anchored fill unavailable, the core sets the fill to Edge with the Edge defaults (the values a person gets when picking Edge, FR-015) and keeps the maximum, the seed, the nail diameter and the minimum distance. The editor shows "Fill set to Edge. [fill name] [reason]."

**String tab**

- **FR-017**: The String tab lists the Strings of the project with a "+" button. Its introduction is the one of today's Compute path page. A String has a name, unique in the project, with Rename and Delete.
- **FR-018**: The String editor has three sub-tabs in this order: Data, Parameters and Run.
- **FR-019**: Data holds the name, the Support dropdown, the Fixed nail set dropdown, the Image dropdown, the image position and size, and the spools. When the project has exactly one support or exactly one image, a new String selects it, unless FR-020 forbids it.
- **FR-020**: Fixed nails and anchored nails are mutually exclusive. A support with at least one fixed nail set can never be selected or computed with an image that has anchored rules. While the chosen support has a fixed nail set, the Image dropdown disables every image with anchored rules, with the reason. While the chosen image has anchored rules, the Support dropdown disables every support with a fixed nail set, with the reason. The nails follow from the two items: a support with fixed nail sets gives the nails of the chosen set, and one must be chosen. A support with none takes the anchored nails of the image. The Fixed nail set dropdown is disabled and empty when the support has none, and selects the set when the support has exactly one.
- **FR-021**: Every String has an image. When the support gives the nails, the image is the target of the path. When the image gives anchored nails, it is also their source.
- **FR-022**: The image position is in mm from the centre of the support, and the size is a percentage (10 to 300, default 100). They are set with fields, with the handles of the image outline on the Data stage, or with the + and - keys, as the Image tab of the Nails page sets them today. Reset position and size returns them to 0, 0 and 100.
- **FR-023**: The Data stage draws the support outline, the image as customised and placed, and the nails of the chosen fixed nail set. Anchored nails are not drawn before the run. The stage keeps the rulers, zoom and panning of today's Nails stage.
- **FR-024**: Parameters holds every compute parameter of today's Compute path page, with the same members, ranges, defaults and rules. Each String keeps its own parameters, and a new String starts with the defaults. Its default maximum string length and number of lines follow today's Compute path rules, and the core computes them (FR-031). The spools stay chosen on Data (FR-019). For Anchored nails, whose extent is known only at compute, the number of lines uses the smaller side of the support's bounding box in place of the extent of the nails.
- **FR-025**: Run holds the result name, Start, Stop, Save computation, the progress, the live preview with its layer slider and the residual contrast gauge of today's Compute path page. For a String that uses anchored nails, it also shows the number of nails placed over the maximum once the placement ends.
- **FR-026**: Start is enabled only when the String is complete: name, support, image, at least one spool, valid parameters, and a nail source (a chosen fixed nail set, or an image with anchored rules on a support with no fixed nail). When disabled, its reason names the first missing item.
- **FR-027**: Start saves the String through the core check, then runs. A refused save stops the run and shows the reason.

**Anchored placement at compute**

- **FR-028**: At each run of a String that uses anchored nails, the nails are placed from the image as customised, at the position and size of the String, with the anchored rules of the image. They lie inside the support outline and outside its exclusion zones. The count never exceeds the maximum, and the run places fewer nails when no further position respects the minimum distance.
- **FR-029**: The same image, customisation, placement, rules and support give the same anchored nails at every run (ADR 0034).
- **FR-030**: An anchored run that places too few nails for a path is refused with a reason naming the image.
- **FR-031**: The placement of anchored nails, the exclusive rule, the default lines and length of a String (FR-024) and the reset of an anchored fill that a new image type forbids (FR-016) run in the shared core used by every interface. A UI holds none of these rules.

**Results**

- **FR-032**: A saved result records the String it was computed with, so that a later edit of the String, its support, its fixed nail set or its image never changes the saved result (replaces the composition snapshot of ADR 0035 point 6).
- **FR-033**: For a String that uses anchored nails, a saved result stores the nail positions of its run. The Workshop, Nail positioning and Path export pages read these nails from the result, and never place them again. A result of a String that uses fixed nails keeps reading its fixed nail set, as today.

**Deletion**

- **FR-043**: Deleting a support also deletes the items linked to it: its fixed nail sets, the Strings that use it, and the results computed on it. A confirmation first lists by name every item that will be deleted with the support. Cancel deletes nothing.
- **FR-044**: Deleting a fixed nail set or an image follows the rule of FR-043: the Strings that use it and the results computed with it are deleted after the same confirmation. Deleting a String alone keeps its saved results, because each result records what it was computed with (FR-032, FR-033).

**File format and documents**

- **FR-034**: The project file stores the Strings in place of the compositions, each with its name, support, fixed nail set (only when the support has fixed nails), image, placement (position, size, and the crop window of today's composition) and spools. The Strings counter never decreases. Each String also stores its compute parameters and its result name. The project-wide compute path object is removed.
- **FR-035**: The project file stores on each image its customisation (rotation, mirrors, tones, filters) and its anchored rules (fill, fill options, nail diameter, minimum distance, maximum number of nails, seed). No anchored nail position is stored with the compute parameters.
- **FR-036**: Fixed nail sets stay stored with their nails, as nailing areas are stored today.
- **FR-037**: Validation refuses, each with a reason naming the item: a String whose support has a fixed nail set and whose image has anchored rules, a String that names a fixed nail set of another support, an anchored fill the image type does not allow, a missing or out-of-range maximum number of nails, and out-of-range customisation values. A String whose support, fixed nail set or image is missing, or whose nail source is missing (no set named on a support with fixed nails, or neither fixed nails nor anchored rules), is kept with a warning and cannot be computed (ADR 0035 point 3).
- **FR-038**: A file without Strings keeps its bytes after a read and a write. The format version stays 1.0, and files saved before this change are not converted.
- **FR-039**: The implementation documents describe the new model in the same change: a new ADR amending ADR 0029, ADR 0035 and ADR 0044, the format contract `project-format.md` §4.5 and §4.7, the JSON schemas, and the requirements document §2.2, §2.3, §9.1 and §12.

**Platform and tests**

- **FR-040**: This feature builds the WinUI 3 UI only. The other UIs are listed as postponed in requirements §2.3 with their phase.
- **FR-041**: Each new or moved control has an automation id and an accessible name, listed in `tests/ui/automation-ids.md`. The ids of the removed Nails and Compute path pages are removed in the same change.
- **FR-042**: UI test scenarios cover the Shape and Fixed nails sub-tabs, the Source, Customisation and Anchored nails sub-tabs, the "+" flow of the Images tab, the Data, Parameters and Run sub-tabs, the exclusive nail source, and the deletion confirmations of FR-043 and FR-044.

### Key Entities *(include if feature involves data)*

- **Support**: the board, with its shape. Unchanged, plus its fixed nail sets.
- **Fixed nail set**: a stored nailing area of one support with its nails, made by the Outline or Grid fill. The core calls it a layout. It has a name unique in the project, a nailing area shape, sizes, offset, nail diameter and minimum distance.
- **Image**: an imported file with its name and type, plus its customisation and its optional anchored rules.
- **Customisation**: the rotation, mirrors, tones and filters of an image. Shared by every String that uses the image.
- **Anchored rules**: the fill (Edge, Density, Motif or Grid following the contours), its options, the nail diameter, the minimum distance, the maximum number of nails and the seed of an image. They hold no nail.
- **Anchored nails**: the nails placed from the anchored rules at each run. Never stored with the compute parameters.
- **String**: a named computation input: one support, one image with its position and size, one fixed nail set when the support has fixed nails, its spools and its compute parameters. Its nails come from that set, or from the anchored rules of the image when the support has no fixed nail. A support with fixed nails and an image with anchored rules are never combined. It replaces the composition.
- **Result**: a saved computation. It records the String it was computed with (FR-032), and the nail positions of its run when the String uses Anchored nails (FR-033).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A person builds the reference project (square support of 200 mm side, 200 fixed nails on a 150 mm circle at the centre, one image, one spool) and starts a computation by visiting the Support, Images and String tabs once each.
- **SC-002**: In 100% of the anchored runs tested, the number of anchored nails is at most the maximum of the image, and every anchored nail lies inside the support outline and outside its exclusion zones.
- **SC-003**: In 100% of the repeated runs tested with the same inputs, the anchored nails are identical.
- **SC-004**: In 100% of the cases tested, a support with fixed nails is never combined with an image with anchored rules: the UI offers no way to do it and validation refuses a file that does.
- **SC-005**: In 100% of the projects tested, saving and reopening gives back every support, fixed nail set, image customisation, anchored rule and String unchanged.
- **SC-006**: Every parameter of today's Compute path page is present on the Parameters sub-tab, with the same range and default.
- **SC-007**: In 100% of the cases tested, every control of the new sub-tabs has an accessible name, and every disabled control shows its reason.
- **SC-008**: In 100% of the cases tested, editing an image, its rules or a String after saving a result leaves that result's nails and path unchanged.
- **SC-009**: For a String that uses anchored nails with a maximum of 10,000, the first string is drawn 2 seconds or less after Start, on the Windows 10 x64 machine of the reference test bench (requirements §15.1.2). The core benchmark measures the path job, from its creation to its first step (research R11). The core check and the target build that the UI runs before the job are outside that measure.

## Assumptions

- The sub-tabs are named Shape and Fixed nails (owner), Source, Customisation and Anchored nails (Anchored nails by the owner, the others chosen here), and Data, Parameters and Run (chosen here). The tab is named String (owner).
- Every String needs an image, because the path needs a target. Compositions with no image existed only to generate nails, which Fixed nails now does.
- The anchored nails are placed in the support outline with no nailing area offset. The image position and size of the String set where they fall.
- The tones and filters belong to the image (Images > Customisation), because the user asked for the customisation settings of Nails > Image there. Only the position and size move to the String.
- The crop window of today's composition moves to the String placement with no UI change.
- Spools are chosen on the Data sub-tab, as Compute path chooses them today. The opacity of the first spool stays on Parameters.
- The format version stays 1.0 and old files are not converted, as the owner decided for ADR 0035, 0038 and 0044.
- The time of the anchored placement is measured against SC-009 before release, which gives ADR 0044 its threshold. The image size of the measurement is chosen by the plan.
- The cascade of FR-043 also applies to fixed nail sets and images (FR-044). The owner stated it for supports, and the same rule keeps the project free of Strings that point to a deleted item. Today a nailing area used by a composition cannot be deleted. FR-044 replaces that refusal.
- The Nail positioning page keeps exporting fixed nail sets. For an anchored String it reads the nails stored in the result (FR-033).
