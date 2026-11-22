# Contract: the test battery

## Two sets, one matrix

| Set | Runs | Where | Needs a display |
|---|---|---|---|
| Backend | Catch2 under ctest | `core/tests/`, built by the host presets and in WSL | no |
| UI | `--ui-test` scenarios through `tools/run_ui_tests.py` | WinUI executable | yes (skipped with a reason otherwise) |

Both use the **field matrix** (data-model.md): the same values, filled through the editor in the backend set, typed through the controls in the UI set. The expected content is produced by `tools/gen_field_matrix.py`, written in Python without the library, so the library is never compared with itself.

## Backend checks (one ctest name each)

| Check | Proves |
|---|---|
| `field_matrix.roundtrip` | every field of every kind: build, save, reload, compare; identifiers, order, labels, thumbnails, results' steps and flags, jobs, unknown `x-` entry |
| `field_matrix.export` | the same after each export: full and light, all results, one result, a subset; counts, `next_id`, order, kept project id; light holds none of the excluded entries |
| `field_matrix.edit_reload` | open for edit, change one field of each kind, save, reload: only that field differs; untouched entries keep their compressed bytes and SHA-256 |
| `field_matrix.resave_stable` | save twice with no change: same decompressed content, same id |
| `field_matrix.determinism` | same input and options give the same bytes on one platform and the same decompressed content across x64 and ARM64 |
| `field_matrix.save_then_edit` | open, edit, save, edit again, save again: the second save keeps the content of the first |
| `field_matrix.3d` | a 3D frame with a mesh, a 3D layout (3D nail fields) and a result that uses them survive reload, edit of another item, and every export (full, light, subset) unchanged |
| `field_matrix.reference_files` | the reference files from other architectures (including big-endian and 32-bit) load with the expected content |
| `field_matrix.invalid_corpus` | each invalid file is refused with the expected issue code; nothing is created |
| `field_matrix.use_mode_readonly` | open for use, read everything, workshop calls, exports: file bytes and modification time unchanged |
| `field_matrix.ids_never_reused` | remove then add: new ids are fresh, including across save and reload |
| `field_matrix.unknown_kept` | unknown fields and `x-` entries survive edit and full export, and are absent from light |
| `field_matrix.exif_stripped` | pictures with EXIF / GPS: absent from the file |
| `field_matrix.atomic_save` | failure at each stage (write, flush, replace, cancel): previous file complete, no temporary file left |
| `field_matrix.thresholds` | at and above each warning threshold: opens with a warning, never blocked; decompression bomb refused |
| `field_matrix.lossy_double` | for each field, a writer or reader that drops, truncates, reorders or rewrites that field makes the matrix fail and name `kind.field` (FR-043) |
| `jobs.*` | validation, ranges, pruning, light exclusion, round trip |
| `shape.*` | every shape: resolved polyline closed, finite, area and bounding box against independent values; parameter ranges |
| `image_ops.*` | each operation against reference pixels; determinism; thumbnail size and byte limits |
| `nails_io.*` | import of each format (valid, each kind of error with its line, empty, large); export of each format re-imports to the same nails |
| `exports.*` | PDF structure (pages, tiles, overlap, marks) checked by a small independent parser; text, CSV, G-code, SVG, machine JSON / CSV rebuilt from the sequence equal the stored sequence step by step |
| `workshop.*` | description of every step of the reference results in all three conventions; unweaving on known positions and on impossible input; progress store (atomic, corrupt, wrong ids) |
| `header.*` | each new header compiles as C89 and C++98 |
| `capi.*` | null pointers, capacity-too-small, failed call leaves handles unchanged |

## UI checks

The scenarios of [ui-test-mode.md](ui-test-mode.md). The UI set adds, beyond the backend set, what only the interface can break: a control not wired to its field, a field shown in the wrong unit, a list shown in the wrong order, a disabled control that can still be invoked, a prompt that does not appear, a status that is not announced, a page that keeps state after a refused open.

## What counts as passing

- Every line is PASS or an explained SKIP (no display, platform not built); a SKIP is printed in the `verify.py` summary and never counted as a pass.
- A failing line names the item kind and the field.
- `python tools/verify.py quick` runs the backend set (ctest), the file checks, and, on Windows with the Modern UI built, the UI set; it adds one line each for `field matrix` and `ui test windows modern`.

## Records

Results of a run go to `docs/implementation/validation/results/004-winui3-functional-ui/` only when they show something new; a re-run is a line in the verdict notes. No screenshot is stored.
