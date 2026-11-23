# Feature Specification: WinUI 3 Functional Interface

**Feature Branch**: `feat/winui3-functional-ui`

**Created**: 2026-11-22

**Status**: Draft

**Input**: User description: "I now want a fully functional WinUI 3 UI, except for: Network > "A remote server"; the nail positioning algorithm ("Generate nails" button disabled) and the path computation algorithm ("Start computation" disabled); "Nail positioning" > "Augmented reality" must be disabled; the "Transfer" tab must also be disabled. Special attention must be given to the import / export of the .loomora format. A battery of tests must check that everything is correctly saved / loaded, in the backend and in the UI."

## Scope

Spec 003 produced a prototype of the Modern Windows interface: every screen and control, no real action. This feature turns that prototype into a **working application**: every control that is not listed as an exception below reads, changes or writes the real project, and the project is a real `.loomora` file (§9.1 of the requirements, byte-level contract in spec 002).

Because the two computation algorithms are not connected, a project gets its **results** (string paths) from `.loomora` files produced elsewhere (another computer, a later version, a reference file). Everything that works on results (workshop, instructions, machine files, export) must therefore work on a result that was loaded from a file.

**Not connected in this feature (shown, disabled, with the reason; never hidden):**

| Where | What is disabled |
|---|---|
| Network | The choice "A remote server", with its address, Connect / Disconnect and encryption controls. "This device" is the only choice and is always selected. |
| Compute nails | The "Generate nails" button (nail positioning algorithms). |
| Compute path | The "Start computation" button (path computation algorithms), and with it "Stop" and "Save computation". Its parameters stay editable and saved. |
| Nail positioning | The whole "Augmented reality" group (marker sheet export and placement session). |
| Transfer | The whole section (local server, pairing, Bluetooth). Its navigation item stays visible and cannot be opened. |
| Supports | The 3D support choice, and every action on a 3D frame (see below). |
| Workshop | The "Voice" mode (speech recognition). |
| Settings | The "Voice" option of the workshop (spoken narration of the nails). |
| Settings | The "Language" option (the interface has English texts only; no translation exists yet). |

Other UIs (Legacy, Android, web, Linux, Apple) are out of scope. 3D supports stay a planned feature (§3.6, P2): their controls stay visible, marked "planned" and disabled. A 3D frame found in a file is **kept intact** through open, save and export, shown in its list as read-only ("3D, planned"), and everything that depends on it (its layouts, its results) is listed and kept but cannot be edited, previewed, woven or exported in this version. Speech recognition, spoken narration and the choice of language are not implemented either: their options stay visible and disabled. Screen-reader support (accessible names, announcements) is kept, but a manual pass with Narrator is not part of this feature's checks.

## Clarifications

### Session 2026-11-22

- Q: Are speech recognition (workshop Voice mode), spoken narration (Voice option) and 3D frames implemented now? → A: No. Their options stay visible and disabled, with a reason; a 3D frame in a file is kept intact.
- Q: Where are the compute parameters stored? → A: In the extension entry `x-loomora/jobs.json` (option A of the plan), with an ADR; no format change.
- Q: What does the Language setting do while the interface has no translation? → A: It stays visible and disabled (English only); it is not stored.
- Q: Do the small fixes of the third analysis apply (task order, parallel markers, scope wording, plan wording, ADR 0024 note)? → A: Yes, all of them.
- Q: Do the recommendations of the analysis of 2026-11-22 apply? → A: Yes, all of them (fallbacks declared for WebP and printing, read-only on every page, error display everywhere, reference test bench, explicit file-association command, test-only lossy double, split tasks).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Save a project and get exactly the same project back (Priority: P1)

A person builds a project (title, images, supports, nail layouts, spools), saves it, closes the application, and opens the file later. Everything they entered is there, unchanged.

**Why this priority**: losing or silently altering the person's work is the worst failure of the application; every other story depends on a reliable file.

**Independent Test**: build a project that uses every editable field of every kind of item, save it, open the saved file in a fresh session, and compare each item and each field with what was entered.

**Acceptance Scenarios**:

1. **Given** a new project with a title, two images, a circular support with one exclusion zone, a layout of 200 nails with some custom labels, and three spools, **When** the person saves it and opens the file, **Then** every value (names, colours, opacity, diameters, nail coordinates and labels, zone parameters, image adjustments, order of items) is identical to what was entered.
2. **Given** a saved project, **When** the person saves again without changing anything, **Then** the file keeps the same identifier and content and only the modification time changes.
3. **Given** a save that fails midway (disk full, file locked), **When** the person looks at the previous file, **Then** the previous file is complete and still opens.
4. **Given** unsaved changes, **When** the person closes the project, opens another or quits, **Then** the application asks to save, discard or cancel, and cancel changes nothing.

---

### User Story 2 - Open any valid `.loomora` file and know why a bad one is refused (Priority: P1)

A person opens a `.loomora` file (double-click, "Open", or drag and drop): from this application, another platform, or a reference file. A valid file opens and shows all its content. An invalid or suspicious file is refused with a clear report and nothing is changed.

**Why this priority**: the format is the exchange point with every other platform; the application must read what others write.

**Independent Test**: open each file of the reference set (produced on other architectures) and each file of the invalid corpus; compare the displayed content with the expected one, and the report with the expected issues.

**Acceptance Scenarios**:

1. **Given** a valid full project with several frames, layouts, images, spools and results, **When** the person opens it, **Then** every item is listed on its page with all its fields, and every result is available to the workshop and the exports.
2. **Given** a `light` project, **When** it is opened, **Then** it is read-only: editing controls and Save are disabled with a reason, and the workshop, instructions and machine exports work.
3. **Given** a corrupted, truncated, tampered (wrong checksum), absolute-path, duplicated-name or decompression-bomb file, **When** the person opens it, **Then** the application shows the list of issues, opens nothing, and leaves the current project untouched.
4. **Given** a file written by a newer minor version with unknown fields or unknown `x-` entries, **When** it is opened and saved, **Then** the unknown content is kept.
5. **Given** a file whose major version is newer than the application reads, **When** it is opened, **Then** the refusal names the required version.
6. **Given** a very large project above the warning thresholds, **When** it is opened or saved, **Then** a warning is shown and nothing is blocked; a progress indication is shown and the window stays responsive.
7. **Given** a menu command "Validate a file", **When** the person chooses a file, **Then** the report lists errors and warnings without opening the file as the project.

---

### User Story 3 - Export a project as a full or light file, with all or some results (Priority: P1)

A person exports the project, choosing the profile (full or light) and the results to keep, to share it or to put it on a small device.

**Why this priority**: sharing is the purpose of the format; the export must be exact and must never expose data the profile excludes.

**Independent Test**: export every combination of profile and result subset, validate each export, and compare its content with the expected subset.

**Acceptance Scenarios**:

1. **Given** a project with three results, **When** the person exports the light profile with two of them, **Then** the file holds those two results and exactly the frames, layouts, images and spools they use, keeps the project identifier, has no source or target images, no computation parameters and is read-only.
2. **Given** a full export, **When** it is opened, **Then** it is editable and holds the source and target images and the computation parameters.
3. **Given** images carrying location or camera metadata, **When** the project is saved or exported, **Then** the metadata is not in the file.
4. **Given** the same project and options exported twice, **When** the two files are compared, **Then** their decompressed content is identical.
5. **Given** an export, **When** it is opened in the application, **Then** it validates without error (open, export, validate round trip is lossless).

---

### User Story 4 - Prepare the inputs: images, supports, nail layouts, spools (Priority: P1)

A person imports a picture, crops and adjusts it, picks the support shape and its zones, defines nails by hand or by import, and defines the spools and palette. Each choice is kept in the project and shown back on its page and in its previews.

**Why this priority**: these pages are the content of a project; without them there is nothing to save, export or weave.

**Independent Test**: for each page, perform each action once on a new project, save, reopen, and check the page and its preview.

**Acceptance Scenarios**:

1. **Given** a PNG, JPEG or WebP picture, **When** the person imports it, **Then** it appears in the project with its detected type, suggested mode and a thumbnail; a file that is not a readable picture is refused with a message.
2. **Given** an imported picture, **When** the person crops, rotates and adjusts brightness, contrast, gamma, blur, grayscale, threshold and inversion, **Then** the preview and the stored target image follow, and the source picture is kept unchanged.
3. **Given** a support shape of any listed type and its parameters, **When** the person edits them, **Then** the outline and the resolved polyline stored in the project match the preview.
4. **Given** a layout, **When** the person adds, moves, relabels, removes or lists nails, or imports a CSV, TSV, JSON, SVG or DXF table, **Then** the layout holds exactly those nails; invalid rows are reported with their line and nothing is half-imported.
5. **Given** the spools page, **When** the person adds, edits, reorders or removes a spool or chooses a palette (up to 12 colours), **Then** each spool keeps its name, colour, opacity, diameter and available length; colours always have a text name.
6. **Given** an input used by results, **When** the person modifies or removes it, **Then** the application lists the results that depend on it and asks for confirmation before deleting them; cancel changes nothing.

---

### User Story 5 - Use loaded results: workshop, instructions, machine files, nail files (Priority: P1)

A person opens a project that holds results and weaves from it, prints instructions, exports machine files and nail files.

**Why this priority**: this is what the person does with a finished project, and it is the only way to exercise results while computation is disconnected.

**Independent Test**: open a project with a known result; step through the whole workshop and compare each announced nail, spool and direction with the result; export each file kind and compare its content with the result.

**Acceptance Scenarios**:

1. **Given** a result, **When** the person opens the workshop, **Then** each step shows the current nail (with its label), the next nail, the winding direction in the chosen convention and the active spool, in the order of the stored sequence.
2. **Given** a person who stops at step 1,200, **When** they quit and reopen the same project and result, **Then** the workshop resumes at step 1,200, and the project file is byte-identical and keeps its modification time.
3. **Given** the "I am lost" wizard, **When** the person gives the last nails they remember, **Then** it finds the position or reports that it cannot.
4. **Given** a result, **When** the person exports the PDF template (scale, tiling, overlap, registration marks), the manual instructions (text, CSV, illustrated sheet with the safety margin) or a machine / nail file (CSV, JSON, DXF, SVG, G-code), **Then** each file is written and its content matches the nails and steps of the result.
5. **Given** a result computed elsewhere, **When** it is shown, **Then** its stored path is used as is and never recomputed.

---

### User Story 6 - See clearly what is not available (Priority: P1)

A person sees the unconnected features (the nine rows of the Scope table) as disabled controls with a reason in place, and nothing that would run them can be triggered.

**Why this priority**: a disabled feature that looks active, or a hidden one, misleads the person.

**Independent Test**: visit each of the places of the Scope table; each control is disabled, has an accessible name and a visible reason; keyboard and screen reader cannot activate it; Settings > Features not available here lists them.

**Acceptance Scenarios**:

1. **Given** the Network page, **When** it is shown, **Then** "This device" is selected, "A remote server" is disabled with its reason, and its address and encryption controls are disabled.
2. **Given** the Compute nails and Compute path pages, **When** they are shown, **Then** "Generate nails" and "Start computation" are disabled with their reason while every parameter stays editable and is saved in the project.
3. **Given** the Nail positioning page, **When** it is shown, **Then** the template and nail files work and the Augmented reality group is disabled.
4. **Given** the Supports page, the Workshop page and Settings, **When** they are shown, **Then** the 3D support choice, the Voice mode, the Voice option and the Language option are visible, marked, disabled with their reason, and cannot be activated; a 3D frame in an opened file is listed as read-only and kept on save.
4. **Given** the navigation pane, **When** the person looks at Transfer, **Then** it is visible, marked as unavailable, and cannot be opened.

---

### User Story 7 - Settings and recent projects persist (Priority: P2)

Theme, winding-direction convention, workshop accessibility options and the list of recent projects are kept between runs, outside the project file.

**Independent Test**: change each setting, restart, check it; open two projects and check the recent list; check that no setting is written into a project file.

**Acceptance Scenarios**:

1. **Given** a changed setting, **When** the application restarts, **Then** the setting is applied before the first window is shown.
2. **Given** a recent project that no longer exists, **When** the person selects it, **Then** a message says so and offers to remove it from the list.

---

### User Story 8 - Trust the format: a test battery covers save and load in the backend and in the UI (Priority: P1)

The team can run one command and know, for each kind of item and each field, that what is saved is what is loaded again, in the library and through the interface.

**Why this priority**: this is the explicit requirement of the request: special attention to `.loomora` import / export.

**Independent Test**: run the verification command; it reports one line per check and fails when any field of any item is lost, altered or reordered.

**Acceptance Scenarios**:

1. **Given** a project generated with every kind of item and every optional field filled, **When** the battery saves, reloads and compares it in the backend, **Then** every field matches.
2. **Given** the same project driven through the interface (the controls of each page), **When** the battery saves and reloads it, **Then** the values read back through the interface match the values entered.
3. **Given** a field that is deliberately dropped by a test double, **When** the battery runs, **Then** it fails and names the item kind and the field.
4. **Given** the reference files produced on other architectures and the invalid corpus, **When** the battery runs, **Then** every reference file loads with the expected content and every invalid file is refused with the expected issue.

## Edge Cases

- A project that holds a 3D frame, its layouts and results: opened, listed read-only, never altered; Save and export carry it unchanged; its results are not offered to the workshop or the exports.
- A picture with EXIF orientation: shown and stored upright; metadata not stored.
- The application closed while a save is running: the previous file stays complete and no temporary file is left; the close waits for the save or the person cancels it.
- The same project and result open in two workshop windows: each step write is atomic; the last writer wins; no partial write.
- WebP import on a system without a WebP decoder (Windows 10 1809 without the extension): the WebP choice is disabled with its reason; PNG and JPEG work.
- Printing on a machine with no PDF handler: "Print" is disabled with its reason; "Export PDF" works.
- Opening a file that is open in another instance, read-only, on a network drive, or on a removed device: a message, the current project untouched.
- Saving to a path that is not writable, or when the disk is full: a message; the previous file is complete.
- Names and labels with non-ASCII text, emoji, very long text, leading / trailing spaces, or characters Windows forbids in file names (the title is not the file name).
- A layout with non-contiguous nail identifiers, duplicate labels, or nails at the very edge of the frame (tolerance).
- A project with zero results, zero images, one frame and no layout (valid).
- A result whose sequence uses several spools, a rotation change at each nail, or the escape spool index.
- Deleting an item then adding another: the new identifier is never one used before in this project.
- Very large layouts (100,000 nails) and sequences (5,000,000 steps): the window stays responsive; memory stays bounded.
- A picture with EXIF orientation: shown and stored upright; metadata not stored.
- A project saved by this application on one architecture and opened on the other (x64, ARM64): same content.
- Closing the application during a save: the previous file stays complete.
- Opening the same project in the workshop in two windows: progress is not corrupted (last writer wins on a step, never a partial write).
- Windows narrower than 500 epx, largest text size, high contrast: the working controls stay reachable and readable.

## Requirements *(mandatory)*

### Functional Requirements

**Project file**

- **FR-001**: The application MUST create, open, save, save as, close and export projects in the `.loomora` format of spec 002, with the commands of the Project page.
- **FR-002**: Saving MUST be atomic: the previous file stays complete until the new one is fully written; a failed save MUST report the reason and keep the previous file.
- **FR-003**: Opening MUST validate the file with the mandatory checks of §9.1 and show every issue (errors refuse the file; warnings do not). A refused file MUST NOT change the current project.
- **FR-004**: Opening a project for use (workshop, instructions, exports) MUST NOT change a byte of the file nor its modification time.
- **FR-005**: A `light` project MUST open read-only: every editing control of every page (project title, images, supports, layouts, spools, compute parameters, network choice, result rename and delete) and Save are disabled with a reason; saving a changed copy is done through Save as / Export.
- **FR-006**: Export MUST offer the profile (full or light) and a subset of results; the file MUST hold the chosen results and exactly the frames, layouts, images and spools they use, and keep the project identifier.
- **FR-007**: Every field of every kind of item (project title and identifier, frames, layouts, nails, images, spools, results, thumbnails) that the interface shows or edits MUST be saved and loaded back without loss, change of value, or change of order.
- **FR-008**: Identifiers MUST never be reused within a project; the display order of each kind MUST be saved.
- **FR-009**: Unknown fields and unknown `x-` entries of an opened file MUST be kept on save and export.
- **FR-010**: Image metadata (location, camera, EXIF) MUST never be written to a file.
- **FR-011**: Unsaved changes MUST be tracked and the person MUST be asked (save, discard, cancel) before they would be lost.
- **FR-012**: Opening, saving and exporting large projects MUST show progress and keep the window responsive; warnings at the thresholds of §9.1 MUST NOT block.
- **FR-013**: A 3D frame, its mesh, its layouts and the results that refer to it MUST be carried through open, save and export unchanged. They are listed read-only and marked "3D, planned"; no 3D control works, and the 3D support choice is visible and disabled with its reason.
- **FR-014**: The application MUST offer to register itself as the handler of `.loomora` files for the current user (an explicit command in Settings, never silent) and MUST say whether it is registered; opening a file from the system (double-click, "Open with", drag and drop, a second launch with a path) MUST open it as the project.
- **FR-015**: "Validate a file" MUST be available from the interface and report errors and warnings for a file without opening it as the project.
- **FR-016**: A result MUST be used as stored and MUST NOT be recomputed on opening or on export.
- **FR-017**: Modifying or removing a frame, layout, image or spool MUST list the results that depend on it and delete them only after confirmation.

**Working pages**

- **FR-018**: Images: import PNG, JPEG and WebP; crop (circular or rectangular) and rotate; adjust brightness, contrast, gamma, blur, grayscale, threshold and inversion; show the detected type and suggested mode; keep the source unchanged and store the processed target.
- **FR-019**: Supports: choose and edit every listed outer shape and its parameters; add, order and remove exclusion zones; store the parameters and the resolved outline.
- **FR-020**: Nail layouts: set the number, minimum distance and diameter; add, move, relabel, remove and list nails; import CSV, TSV, JSON, SVG and DXF; reject invalid rows with their position and import nothing from a table that has an error.
- **FR-021**: Spools: add, edit, reorder and remove spools; choose palettes (CMYK, grayscale, custom up to 12); choose the weaving strategy.
- **FR-022**: Compute path: every parameter (mode, nail count, line count, transparency, string diameter, contrast, resolution, engine) MUST be editable, validated and saved in the project, also while "Start computation" and "Generate nails" are disabled, so that a later version or another tool can use them.
- **FR-023**: Results: list, rename, delete (with confirmation) and open results of the project; each shows its frame, layout, images, spools, step count and thumbnail.
- **FR-024**: Workshop: step through a result in manual and automatic modes (the voice mode is visible and disabled) with the stored sequence, pace, bookmarks, repeat, previous, and the "I am lost" wizard; every audio cue has a visual alternative.
- **FR-025**: Workshop progress and bookmarks MUST be stored outside the project file, keyed by the project identifier and the result identifier, and survive restarts.
- **FR-026**: Nail positioning: export the PDF template (scale, tiling on A4 / A3, overlap, registration marks, direct printing) and the nail files (CSV, JSON, DXF, SVG, drilling G-code).
- **FR-027**: Path export: text and CSV instructions, illustrated sheet with the safety margin, and machine files (weaving G-code, structured SVG, machine JSON, machine CSV), each rebuilt from the stored sequence without loss.
- **FR-028**: Settings: theme, winding-direction convention and workshop accessibility options MUST be applied at once and kept between runs, outside any project file; the Language option is visible and disabled (English only).
- **FR-029**: The application MUST remember recent projects and handle missing ones.
- **FR-030**: The prototype's sample data and "not connected" notices MUST be removed from every working page; no page shows data that is not the project's.

**Unconnected features**

- **FR-031**: Every feature of the Scope table MUST be visible, disabled, named for assistive technology, and show their reason in place; none MUST be hidden or silently inert.
- **FR-032**: The Network choice "This device" MUST be the only selectable choice and MUST be saved.
- **FR-033**: Settings > Features not available here MUST list every feature of the Scope table with its reason.
- **FR-034**: A capability that depends on the system and is missing on a given system MUST be disabled for that case only, with its reason, and declared as a fallback with the platforms that take it: WebP import where the system has no WebP decoder (Windows 10 1809), and direct printing where no PDF handler is installed. The modern path is used everywhere else.

**Accessibility and quality** (kept from spec 003)

- **FR-035**: Every working control MUST be operable by keyboard, have an accessible name, and announce status changes (progress, errors, saved, refused) to screen readers; colours MUST come with a text label.
- **FR-036**: The three themes (system, light, dark) and high contrast MUST work on every page; texts follow the system text size; the layout adapts down to 500 epx.
- **FR-037**: Every error (open, validate, save, export, import of a picture or of a nail table, print, workshop file) MUST be shown as a message with the reason, what stayed unchanged and the next step, and announced to screen readers; no error leaves the project in a half-changed state.

**Test battery**

- **FR-038**: A backend test set MUST, for each kind of item, fill every field (including optional ones, empty values, extreme values and non-ASCII text), save, reload and compare field by field, then export every profile and subset and compare again.
- **FR-039**: The backend set MUST also cover: the reference files from other architectures, the invalid corpus (each file refused with its expected issue), unknown fields and `x-` entries kept, identifiers never reused, deterministic output, unchanged bytes in use mode, interrupted save, and large projects at the thresholds.
- **FR-040**: A UI test set MUST drive the pages (not the library alone): for each page, perform every action, save, reopen, and compare the values read back through the controls with the values entered; it MUST also cover open / validate / export commands, read-only light projects, confirmation before deleting dependent results, unsaved-changes prompts, and the nine disabled features.
- **FR-041**: Workshop tests MUST check that progress is stored outside the file and that the file is unchanged afterwards.
- **FR-042**: The test sets MUST be part of the project's standard verification command, report one line per check, and fail on any lost, altered or reordered field, naming the item kind and the field.
- **FR-043**: A test of the test: a deliberately lossy writer or reader MUST make the battery fail, to prove the comparison is not vacuous.

### Key Entities

- **Project**: identifier, title, creation and modification times, profile, ordered items of each kind, never-reused identifier counters, unknown extensions.
- **Frame (support)**: name, kind, dimensions, background, outline and exclusion zones (parameters and resolved polyline); may be 3D (kept, shown read-only).
- **Nail layout**: belongs to a frame; nails with identifier, position, diameter, kind and label.
- **Image**: name, colour mode, shape, dimensions, source (full only), processed target (full only), thumbnail, adjustments.
- **Spool**: name, colour, opacity, diameter, available length, material, domain.
- **Result**: refers to one frame, one layout, images and a spool selection; stored sequence of steps; thumbnail; parameters (full only).
- **Workshop progress**: current step and bookmarks per project and result; application data, never in the file.
- **Application settings**: theme, winding convention, accessibility options, recent projects; application data.
- **Issue report**: ordered list of errors and warnings, each with a severity, a location in the file and a message.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: 100 % of the fields of every kind of item survive a save and reload unchanged (0 lost, altered or reordered fields), measured by the backend battery and by the UI battery.
- **SC-002**: 100 % of the reference files load with the expected content, and 100 % of the invalid corpus is refused with the expected issue and no change to the current project.
- **SC-003**: 100 % of the export combinations (2 profiles × all results, a subset, one result) validate without error and hold exactly the expected items.
- **SC-004**: A project of the usual size (200 nails, 3,000 steps, 3 images) opens, saves and exports in under 3 seconds on the reference test bench of §15.1.2 of the requirements (Windows 11 x64); the largest tested project (100,000 nails, 5,000,000 steps) keeps the window responsive (no freeze over 1 second) and finishes without error.
- **SC-005** (checked by hand, not by the battery): A person can create a project, add an image, a support, a layout and a spool, save it, close the application, reopen it and find everything, in under 10 minutes without help.
- **SC-006**: After a full workshop session on a result, the project file is byte-identical and keeps its modification time, and closing then reopening resumes at the same step 100 % of the time.
- **SC-007**: Each of the nine unconnected features of the Scope table is disabled and explained in place, and 0 of them can be triggered by mouse, keyboard or assistive technology.
- **SC-008**: Every working control is reachable by keyboard alone, has an accessible name and announces its status changes (automated check), and keeps the contrast ratios of §12.1 in light, dark and high-contrast themes.
- **SC-009**: The deliberately lossy writer or reader of FR-043 makes the verification command fail 100 % of the time.
- **SC-010**: The verification command runs both test sets and reports one line per check; a failing check names the item kind and the field.

## Assumptions

- The Modern Windows UI (`ui/modern/windows-winui3/`), x64 and ARM64, is the only UI concerned; the backend library is shared and its public interface may be extended where a working page needs it (for example reading and writing the fields the pages edit).
- The result of the two unconnected algorithms is supplied by files made elsewhere; this feature adds no computation of nails or paths.
- The whole Augmented reality group is disabled, including the marker sheet export (it is only useful with a placement session).
- 3D supports stay planned (§3.6, P2), by the owner's decision of 2026-11-22: options stay visible and disabled; a 3D frame in a file is carried through open, save and export without change (FR-013).
- Printing, PDF, DXF, SVG, G-code and CSV exports use the formats already listed in §8; no new format is introduced.
- Speech recognition (workshop Voice mode) and spoken narration (Voice option) are not implemented in this feature, by the owner's decision of 2026-11-22; their options stay visible and disabled, and manual and automatic modes are the only working modes. The Narrator screen-reader pass is not required either: accessible names and announcements stay, and are checked by the automated `a11y-names` scenario.
- Application data (settings, recent projects, workshop progress) lives in the user's own application data folder; it is not synchronised.
- Interface texts are in English in this feature, and the Language option is visible and disabled until translations exist (§11), by the owner's validation of 2026-11-22.
- The existing rules apply: sample data is removed, screenshots are not committed without the owner's approval, and the standard verification command is the proof of any branch.
- The storage of compute parameters (option A: the extension entry `x-loomora/jobs.json`, no format change) is decided by the owner on 2026-11-22; an ADR records it.
- Tests are in scope for this feature, replacing the "no tests" decision of the prototype (spec 003), because the interface now has logic.
- This spec is written in `specs/` while it is implemented, and moves to `docs/implementation/specs/004-winui3-functional-ui/` when finished.
