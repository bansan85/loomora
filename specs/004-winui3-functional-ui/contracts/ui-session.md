# Contract: UI session and pages

The UI calls the backend only through `ProjectSession` and the services below. A page never calls `Native` directly and holds no rule of the project (principle II).

## Session commands

| Command | Backend call | Behaviour |
|---|---|---|
| New | `loomora_editor_create` (id from 16 OS random bytes, UTC time) | asks to save unsaved changes first |
| Open | `loomora_project_open_path` (+ `loomora_editor_open_path` for a full project, on first edit) | worker thread, progress, cancel; the report is shown; a refused file changes nothing |
| Validate a file | `loomora_validate_path` | report only; the current project is untouched |
| Save | `loomora_editor_save_path` | atomic; disabled for a read-only project and with no changes; warnings shown after success |
| Save as / Export | `loomora_editor_save_path` or `loomora_project_export_path` | profile, result subset, path; never overwrites the open file with a light copy |
| Close / quit | none | unsaved-changes prompt (save, discard, cancel) |
| Open from system | command line, drop, second launch | same as Open |

Time is read by the UI (`modified_at`, UTC, `YYYY-MM-DDTHH:MM:SSZ`); the library reads no clock.

## Pages

"Reads" and "writes" are backend calls through the session; every page is read-only when the project is light.

| Page | Reads | Writes | Disabled controls |
|---|---|---|---|
| Project | manifest, counts, report | title; New, Open, Save, Save as, Export, Validate | none |
| Images | image items, thumbnails, jobs adjustments | `add_image` / `replace_image`, jobs | none |
| Supports | frame items (a 3D frame is listed read-only, "3D, planned") | `shape_*`, `add_frame` / `replace_item`, exclusions, order, dependents (2D frames only) | the 3D support choice and every action on a 3D frame (planned, labelled) |
| Nail layouts | layouts, nails by range | `add_layout`, `replace_layout_nails`, `layout_set_label`, `nails_import`, jobs layout parameters | none |
| Spools | spools | `add_spool` / `replace_item` / `remove_item`, order, palettes | none |
| Network | jobs `network` | jobs `network` (always `local`) | "A remote server", address, Connect, Disconnect, Encryption |
| Compute nails | jobs `compute_nails` | jobs `compute_nails` | **Generate nails** |
| Compute path | jobs `compute_path`, images, previews | jobs `compute_path` | **Start computation** (and Stop, Save computation) |
| Workshop | results, `workshop_describe`, progress store | `progress_save`, unweave | the **Voice** mode (speech recognition) |
| Nail positioning | results, layouts | `export_pdf_template`, `nails_export`, printing | the whole **Augmented reality** group |
| Path export | results | `export_instructions`, `export_machine` | none |
| Transfer | none | none | **the whole section** (navigation item unavailable, cannot be opened) |
| Settings | settings file | settings file, file association (explicit command; says whether registered) | the **Voice** option (narration) and the **Language** option |

Results are listed, opened, renamed and deleted from the Workshop and Project pages (rename through `replace_item`; delete through `remove_item` after confirmation).

## Disabled features (one table, nine rows)

| Id | Control | Reason shown |
|---|---|---|
| `network.remote` | Network: "A remote server" and its controls | Remote computation is not available in this version. |
| `nails.generate` | Compute nails: Generate nails | The nail positioning algorithms are not available in this version. |
| `compute.start` | Compute path: Start computation | The path computation algorithms are not available in this version. |
| `positioning.ar` | Nail positioning: Augmented reality group | Augmented reality placement is not available in this version. |
| `transfer` | Transfer section | Transfer to a phone or a machine is not available in this version. |
| `support.3d` | Supports: 3D support choice and actions on a 3D frame | 3D supports are planned and not available in this version. |
| `workshop.voice-mode` | Workshop: Voice mode | Speech recognition is not available in this version. |
| `settings.voice` | Settings: Voice option | Spoken narration is not available in this version. |
| `settings.language` | Settings: Language option | Only English is available in this version. |

Results, layouts and frames that depend on a 3D frame are listed read-only and are not offered to the workshop or the exports. Each is: disabled (not hidden), named for assistive technology with the reason as help text, unreachable by activation (mouse, keyboard, automation invoke), listed under Settings > Features not available here from this one table.

## Services (system, no project logic)

| Service | Role |
|---|---|
| Pictures | decode PNG, JPEG, WebP to RGBA8; encode PNG for the target and thumbnail; keep the original bytes as source |
| Pickers | open, save, folder and printer pickers (window handle supplied) |
| Printing | PDF to the chosen printer through the shell (research D7) |
| Clock and random | UTC time and 16 random bytes |
| FileAssociation | register and check `.loomora` for the current user |
| AppData | settings file, recent list, progress folder path (progress itself is the backend's) |

## Error display

An error is a message with the reason (from the report or the status code), what was left unchanged, and the next step; it is announced politely; a failed operation never leaves the session half changed.

## Run-time fallbacks (per case, declared in `fallbacks.json`)

| Id | Case | Effect | Everywhere else |
|---|---|---|---|
| `webp-import` | no WebP decoder in the imaging API (Windows 10 1809 without the extension) | the WebP choice of the import picker is disabled with its reason | WebP imports |
| `print-direct` | no PDF handler installed | "Print" is disabled with its reason | "Print" works; "Export PDF" always works |
