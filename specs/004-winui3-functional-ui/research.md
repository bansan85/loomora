# Research: WinUI 3 Functional Interface

All unknowns of the Technical Context are resolved below. Each decision has its rationale and the alternatives evaluated.

## D1 - Where the application logic lives

- **Decision**: in the C++11 backend, behind additive C API functions; the UI keeps presentation and system services only.
- **Rationale**: constitution principles I and II; functional parity of every UI (§2.2.1) needs one implementation; the logic is testable without a display, which is what makes the test battery cheap and reliable. The prototype already holds some logic in C# (`ShapeOutline`, `WorkshopUnweave`, `ImageEdit` maths): it moves.
- **Alternatives**: logic in C# now, move later (rejected: duplicated work, `check_ui_logic.py` fails, risk that parity never happens); a managed library shared by C# UIs only (rejected: not usable by the other UIs).

## D2 - Picture decode and encode

- **Decision**: the UI decodes and encodes with the Windows imaging API (system service) and hands the backend raw RGBA8 buffers for the pixel operations, and encoded bytes (original source, PNG target, PNG thumbnail) to the existing `loomora_editor_add_image`, which already strips metadata.
- **Rationale**: PNG, JPEG and WebP codecs are not in the backend and ADR 0022 limits its dependencies; decoding is a platform service, not application logic; the pixel maths (brightness, contrast, gamma, blur, grayscale, threshold, inversion, crop, rotation, thumbnail scaling, type detection) are in the backend and so identical on every UI.
- **Alternatives**: vendor stb / libwebp in the backend (rejected: new third-party code, WebP encoder size, outside ADR 0022); do the maths with the Windows imaging effects (rejected: not reproducible across UIs, no tests without a display).
- **The backend never decodes a pixel**: `core/src/format/codec/image_meta.cpp` checks the container signature and structure, strips metadata by copying the allowed segments byte for byte (APP1 Exif is dropped, so the EXIF orientation is lost in the backend by design), reads the size of a PNG from its IHDR, and checks thumbnail limits. Orientation must therefore be applied by each UI before it hands over the buffers.
- **Per-UI capability (assessment, not yet verified on each platform)**:

| UI | System decoder | Formats | EXIF orientation | Gap and decision needed |
|---|---|---|---|---|
| Windows Modern (WinUI 3) | Windows Imaging Component | PNG, JPEG, WebP with the Windows extension (1809) | applied by the decoder (implemented) | `webp-import` fallback already declared |
| Windows MAUI | same API through WinUI | as WinUI | to check | verify when the MAUI UI is built |
| Windows Legacy (Win32, floor Windows 2000) | WIC, probably absent on Windows 2000 (to check) | none guaranteed | to check | no system decoder: fallback or import disabled and listed in §2.3 |
| Linux GTK3 (Modern) | gdk-pixbuf (WebP only with its loader) | PNG, JPEG, WebP if the loader is installed | `gdk_pixbuf_apply_embedded_orientation` | WebP fallback if the loader is missing |
| Linux Xlib (Legacy) | none in Xlib | depends on libpng and libjpeg | to write | a system library becomes a dependency: validate on CentOS 5 and 6 |
| macOS (AppKit, SwiftUI) | ImageIO (`CGImageSource`) | PNG, JPEG, WebP by OS version (to check) | `kCGImagePropertyOrientation` | WebP by OS version |
| iOS (UIKit, SwiftUI) | ImageIO or UIImage | PNG, JPEG, WebP from iOS 14 (to check) | `UIImage` orientation | WebP by OS version |
| Android (Views, Compose) | BitmapFactory, ExifInterface | PNG, JPEG, WebP from API 14 | ExifInterface | Android 2.3 (API 9) has no WebP: fallback |
| Web (TypeScript, modern) | `createImageBitmap` or `<img>` | PNG, JPEG, WebP | applied by the browser (to check on the targets) | none expected |
| Web Legacy (Firefox 10) | none sufficient | no WebP; canvas does not apply the orientation | not applied | fallback or import disabled and listed in §2.3 |

- **Rule**: every UI offers the same features (CLAUDE.md). A gap is either a per-case fallback declared in `docs/implementation/validation/fallbacks.json`, or a function disabled explicitly and listed in §2.3. Each row above is an assessment from the platform APIs, to be confirmed by a run on the platform before its UI is built.

## D3 - Where the compute parameters are stored

The project must keep the parameters of the Compute nails and Compute path pages and the per-image adjustments even when no result exists (FR-022, FR-034). The format has `settings.json` only per result, and only in full profile.

- **Decision (recommended, option A)**: one extension entry `x-loomora/jobs.json` in the project (spec 002 already reserves `x-<namespace>/` entries: kept and copied on rewrite, ignored by readers that do not know them), written through a new `loomora_editor_set_extension`, read through the existing `loomora_project_read_entry`. No format version change. Dropped from `light` exports (extension entries are kept in a full export only). Changing it removes no result. A backend `jobs` module validates and normalises it (unknown ids pruned on save).
- **Rationale**: no change to the byte-level contract or the independent checker; every reader that ignores `x-` entries keeps working; round trip by other tools preserves it.
- **Alternatives**: (B) raise the format to 1.1 with a first-class `jobs.json` (cleaner, but a contract change, new schema, new checker rules, owner approval and an ADR on spec 002); (C) keep parameters in application data keyed by project id (rejected: lost when the file moves, violates "everything the person created is in the file", FR-007).
- **Decided by the owner on 2026-11-22**: option A. An ADR records it (T003).

## D4 - Opening for edit versus for use

- **Decision**: `loomora_project_open_path` (reader, validation report, no write) for every open; a second handle `loomora_editor_open_path` is created lazily for a full project when the person first edits. A `light` project is read-only (the editor refuses it with `LOOMORA_ERR_READ_ONLY_PROJECT`, shown as the reason).
- **Rationale**: spec 002 contract; guarantees FR-004 (use mode never touches the file); items not touched keep their compressed bytes and SHA-256 on save.
- **Alternatives**: always open the editor (rejected: could look like a write path for use mode).

## D5 - Time, random bytes, threads

- **Decision**: the UI supplies the UTC time (`modified_at`) and 16 random bytes (OS random source) at creation; every long call (open, validate, save, export, exports of files) runs on a worker thread with the C progress and cancel callback and posts progress to the UI thread.
- **Rationale**: spec 002 contract (library reads no clock and no random source); FR-012 and SC-004.
- **Alternatives**: calling on the UI thread (rejected: freezes on 5,000,000 steps).

## D6 - File association and activation

- **Decision**: the application is unpackaged, so the per-user registration (`HKCU\Software\Classes`, extension `.loomora`, MIME `application/vnd.loomora+zip`, open command with `"%1"`) is written by an explicit "Register `.loomora` files" command in Settings, and checked at startup. The path in the command line (or a file drop on the window) opens the project. A second launch with a path forwards it to the running instance (single-instance redirection of Windows App SDK).
- **Rationale**: FR-014; unpackaged apps have no manifest-based association.
- **Alternatives**: silent registration at every start (rejected: changes the user's system without asking); MSIX packaging (rejected: changes the deployment model of the project).

## D7 - Printing

- **Decision**: the backend produces the PDF bytes; the UI saves them to a temporary file under the application data folder and asks the system to print it to the chosen printer with the shell `printto` verb; when no PDF handler is installed, the UI says so and offers "Export PDF" instead.
- **Rationale**: Windows App SDK 2.6.5 has no PDF print API; rendering the PDF to bitmaps to print would add a rendering path to test.
- **Alternatives**: render with `Windows.Data.Pdf` and print the bitmaps (kept as a later improvement; only worth it if the `printto` trial fails on the reference machines).

## D8 - Own PDF writer

- **Decision**: a small PDF 1.4 writer in the backend (vector paths, text with the 14 standard fonts, optional embedded PNG thumbnail through FlateDecode, one page per tile), deterministic output.
- **Rationale**: tiled template with scale, overlap, registration marks and A4 / A3 pages needs only lines, circles and text; no new dependency (D1 constraint).
- **Alternatives**: third-party PDF library (rejected, ADR 0022).

## D9 - Workshop state, progress and the unweaving search

- **Decision**: backend `workshop` module: `step description` (current nail label, next nail, direction in the chosen convention, active spool, progress) from the stored sequence; the unweaving search; a progress store as a small atomic file per (project id, result id) in a folder the UI passes in. Bookmarks are in the same record. The file format is documented in the contracts; it is not part of `.loomora`.
- **Rationale**: spec 002 and §10.2 (progress is application data keyed by the two identifiers); the UI-independent store will be reused by the server and Bluetooth later.
- **Alternatives**: store in C# application settings (rejected: logic in the UI, not reused, not testable without a display).

## D10 - Settings and recent projects

- **Decision**: a JSON file in the application data folder, owned by the UI (`Session/AppData`): theme, winding convention, workshop accessibility options, recent projects (path, title, last opened). Corrupt or missing file means defaults. Atomic write (temp file then replace).
- **Rationale**: presentation preferences, not project logic; the winding convention is passed to the backend per call, so the backend stays stateless.
- **Alternatives**: `ApplicationData.LocalSettings` (rejected: needs package identity for unpackaged apps in some configurations, harder to test).

## D11 - How the UI is tested (FR-040)

- **Decision**: an in-process `--ui-test <scenario.json>` mode. The application starts a real main window, a runner finds controls by `AutomationProperties.AutomationId`, acts through the automation peers (invoke, value, toggle, selection), waits for idle, and reads values back through the same peers. It prints one result line per check and exits 0 or 1. Scenarios are JSON, so the same expectations can be compared with the files by `tools/check_loomora.py`.
- **Rationale**: no third-party package (principle X: Python standard library; the existing trial drivers use `uiautomation`, which is tooling, not verification); it tests real controls and their accessibility names at once; same pattern as the existing `--validate-project` probe modes. It needs an interactive desktop, so it is skipped with a message on a headless host.
- **Alternatives**: external UI Automation driver in Python (rejected: third-party package, slower, fragile focus handling); unit tests of view models only (rejected: does not test the controls, FR-040); WinAppDriver (rejected: not maintained).

## D12 - The field matrix

- **Decision**: a generator that fills every field of every kind with representative, extreme and non-ASCII values (data-model.md lists them), produces the project through the editor, saves, reloads, exports every profile and subset and compares field by field; an independent expected-content file is produced by `tools/gen_field_matrix.py` (Python, no library) so the check does not compare the library with itself. The UI battery uses the same matrix values typed through the controls. FR-043: the harness is also run against a lossy double (a writer that drops one field per run, for every field), and must fail each time and name the field.
- **Rationale**: SC-001, SC-009, FR-038 to FR-043.
- **Alternatives**: hand-written tests per kind (rejected: easy to forget a field, no proof of completeness).

## D13 - Disabled features

- **Decision**: nine features, each with a stable id (`network.remote`, `nails.generate`, `compute.start`, `positioning.ar`, `transfer`, `support.3d`, `workshop.voice-mode`, `settings.voice`, `settings.language`), a reason string and a location. They are disabled controls (not hidden, not collapsed), listed in Settings from one table in the UI; the Transfer item uses an unavailable navigation state that cannot be selected and is read by Narrator as unavailable with its reason.
- **Rationale**: FR-031 to FR-033; one table avoids drift between the places.
- **Alternatives**: hide them (rejected by the spec).

## D14 - Large projects

- **Decision**: lists and previews read nails and steps in blocks through the existing range functions (`loomora_layout_read_nails`, `loomora_result_read_steps`), virtualise the lists, and never copy the 5,000,000 steps into managed memory; exports and the workshop read ranges.
- **Rationale**: SC-004 and 32-bit style memory discipline of the format.
- **Alternatives**: load everything (rejected: memory, freeze).

## D15 - Prototype code reuse

- **Decision**: pages, dialogs, `Notice`, navigation, previews, `StageCanvas`, `NailPicture`, spool icons and the editor window stay (they are presentation); `SampleData`, `ProjectState` (replaced by the session), and the logic classes named in D1 are removed. Notices for "not connected" are removed from every working page (FR-030) and kept only for errors and confirmations.
- **Rationale**: the owner reviewed the interface; the change must not redraw it.

## D16 - Fallbacks that remain (principle III)

- **Decision**: two run-time, per-case fallbacks, each declared in `docs/implementation/validation/fallbacks.json` and listed in §2.3: **WebP import** (the Pictures service asks the imaging API whether a WebP decoder exists; where it does not, which is Windows 10 1809 without the extension, only the WebP choice is disabled with its reason) and **direct printing** (the Printing service checks for a PDF handler; where none exists, only "Print" is disabled; "Export PDF" stays). Speech recognition and narration are scope decisions, not fallbacks.
- **Rationale**: the project rule "apply a fallback only to the problematic case, use the modern version everywhere else", and principle III.
- **Alternatives**: disable WebP or printing for everyone (rejected by the rule); no declaration (rejected by principle III).

## D17 - 3D frames, speech and Narrator

- **Decision** (owner, 2026-11-22): 3D controls, the workshop Voice mode and the Voice option are visible and disabled. A 3D frame found in a file is kept intact by the backend (the editor already stores 3D frames and meshes); the UI lists it read-only ("3D, planned") with its layouts and results and offers none of them to the workshop or the exports. Accessible names and announcements stay (they are how the UI tests find controls); a manual Narrator pass is not required.
- **Rationale**: no 3D rendering, no speech engine, and no screen-reader pass to build or verify in this feature, while the file stays lossless.
- **Alternatives**: hide the options (rejected: spec 003 and the owner want them visible).
