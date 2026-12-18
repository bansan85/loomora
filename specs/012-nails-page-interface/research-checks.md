# Research checks for spec 012

Read-only checks of research R9 (items 1 to 3), of R6, and of check 5 of task T001. The code of commit `e09c644a` on branch `feat/nails-page-research` was read. Nothing was built, run or edited. Paths are relative to the worktree root. Line numbers are those of that commit.

## 1. Where the fit enters the placement (R9.1)

**Answer.** The placement reads no fit today, so the `fit` key is new.

- `core/include/loomora_placement.h`, lines 34 to 46: `loomora_placement_input` has no fit member.
- `core/src/c_api_placement.cpp`, lines 124 to 131 (`params_of`): the parameters arrive in `params_json` and are read by `lp::parse_params`.
- `core/src/placement/params.cpp`, line 180 (`parse_params`), line 42 (`optional`), lines 212 to 215 (the token check of `picture_type`, the model for `fit`). `parse_params` refuses no unknown member, so an older caller keeps working.
- `core/src/c_api_placement.cpp`, lines 206 to 246 (`geometry_of`), with the raster copy at lines 236 to 243.
- `loomora_placement_run`, lines 837 to 843: `parse_params`, `picture_rule`, `name_rule`, `geometry_of`, then `lp::place` (line 843). `loomora_placement_validate` runs the same steps at lines 796 to 801. `loomora_placement_check` runs the parameter steps only (lines 766 to 770).
- The raster consumers come after `geometry_of`: `core/src/placement/placement.cpp`, line 127 (density), and lines 421 to 453 (`place_singular`: Otsu at line 431, tracing at line 433, edge map at line 453).

**Recommendation of the spec and research.** An additive input key. **Choice:** an optional member of `params_json`, read in `parse_params` with the values `circular` and `rectangular`. An invalid value is refused through `token_in` with the field `fit`. The mask is applied once to `geometry.raster`, after `geometry_of` and before `lp::place`. A new member of `loomora_placement_input` is not used, because a struct passed by pointer changes size, and a caller built against the old header would pass a shorter struct.

**Point for T005.** The masked pixels need a luma value. A luma of 255 gives darkness 0 (`core/src/placement/raster.cpp`, line 54) and is not solid, since solid pixels are those below 128 (`core/include/loomora_placement.h`, line 97). The Otsu threshold of a photograph is computed over the whole raster (`placement.cpp`, line 431), so the masked pixels move that threshold. T005 must decide whether to accept this.

## 2. Disabled look of SelectorBarItem (R9.2)

**Answer.** The default template greys a disabled tab: the text and icon take the disabled foreground, the background stays transparent, and a selected tab keeps its pill in the disabled fill. This was read from the package. Nothing was rendered.

- Package: `C:\Users\legar\.nuget\packages\microsoft.windowsappsdk.winui\2.6.5\lib\native\Microsoft.UI\Themes\generic.xaml`. The copy under `lib\net6.0-windows10.0.17763.0\Microsoft.WinUI\Themes\` is identical (checked with `cmp`). The version matches the pin of `ui/modern/windows-winui3/Loomora.WinUI.csproj`, line 81.
- Default style `DefaultSelectorBarItemStyle`, line 23061, with its template at line 23075.
- `DisabledStates` group, line 23171. Its `Disabled` state, lines 23174 to 23188:
  - container background: `SelectorBarItemBackgroundDisabled`, transparent (line 23178).
  - icon and text foreground: `SelectorBarItemForegroundDisabled` (lines 23181 and 23184).
  - selection pill fill: `SelectorBarItemDisabledPillFill` (lines 23186 to 23187).
- Values per theme dictionary:
  - Default dictionary (the dark theme, white text): foreground `TextFillColorDisabledBrush`, `#5DFFFFFF` (lines 2842, 2109 and 2027). Pill `AccentFillColorDisabledBrush`, `#28FFFFFF` (lines 2832, 2146 and 2057).
  - Light dictionary: foreground `TextFillColorDisabledBrush`, `#5C000000` (lines 8571, 7835 and 7753). Pill `AccentFillColorDisabledBrush`, `#37000000` (lines 8561, 7872 and 7783).
  - HighContrast dictionary: foreground `SystemColorGrayTextColor` (line 5698). Pill `AccentFillColorDisabledBrush`, a system colour (lines 5688 and 4938).

In the default themes the disabled text has an alpha of about 36 percent. The disabled tab stays in place and is not hidden.

## 3. Meaning of `geometry.zoom` (R9.3)

**Answer.** Yes. `geometry.zoom` is the picture size in percent, where 100 is the picture at its box size. The schema gives no unit: `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json`, lines 186 to 190 (a number, minimum 5, maximum 2000). The unit is set by the UI and checked by the core:

- `ui/modern/windows-winui3/Prototype/CompositionGeometry.cs`, line 6: `ZoomPercent: 5 to 2000`.
- `ui/modern/windows-winui3/Prototype/JobStage.xaml.cs`, lines 316 to 317 and 490 to 493: the shown size is the box size times `zoom / 100`.
- `JobStage.xaml.cs`, lines 1409 to 1416: the rail slider writes `Zoom`. Lines 1446 to 1447 hold the limits 5 and 2000.
- `ui/modern/windows-winui3/Prototype/ImageEditPipeline.cs`, line 217: `scale = fit * edit.Zoom / 100.0`.
- `core/src/jobs/jobs.cpp`, line 474: the core checks the range only.

The Size range of the Nails page (10 to 300) lies inside the schema range (5 to 2000), so the schema needs no change.

**Caveat for the Size control.** Zoom does not change the picture that the placement receives. `ImageEditPipeline.cs`, lines 70 to 71 and 97 to 99, say that the zoom and the pan are already inside the crop frame. `tools/gen_composition_placements.py` stores `zoom_percent` at line 281 and never reads it again. The effect of zoom reaches the placement through the crop, which `GeometryOf` (`JobStage.xaml.cs`, lines 486 to 493) computes from the shown size. The Nails page must therefore write `zoom` and `crop` from the same edit, or the two members disagree.

## 4. Nailing area names on the read path (R6)

**Answer.** No. The read path checks the length of a layout name in bytes and nothing else. No code compares nailing area names on read or on write. The only nailing area name comparison is the placement name rule.

- Read: `core/src/format/project_reader.cpp`, line 895, calls `model::check_layout`. That function checks the name with `check_length` (`core/src/format/model/layout.cpp`, lines 89 to 90, and `core/src/format/model/common.cpp`, lines 129 to 133). The limit is 256 bytes (`core/src/format/model/common.hpp`, line 31). An empty name is accepted on read.
- Write: `core/src/format/project_editor.cpp`, lines 312, 333 and 989, call the same check. There is no uniqueness check there.
- `core/src/format/validate/validator.cpp`, lines 213 to 247, checks references only.
- The only uniqueness check of nailing area names is `name_rule` in `core/src/c_api_placement.cpp`, lines 152 to 177. It compares the names of the layouts of one frame: the condition is at line 175, and the refusal `computed_name` at line 176. It runs in check, validate and run.

Consequence: the read path needs no change for the nailing area rule. A file that already holds the same nailing area name on two supports is not refused when it is opened. Research R6 leaves that case out of scope.

## 5. `loomora_jobs_validate` and the composition name (T001 check 5)

**Answer.** `loomora_jobs_validate` is a thin C binding in `core/src/c_api_jobs.cpp` (lines 90 to 116). It calls `loomora::jobs::validate` (`c_api_jobs.cpp`, line 98), which is defined in `core/src/jobs/jobs.cpp` at line 892. The function does not read the compute.json stored in the editor. It reads the text it is given and the item ids of the editor (`ids_of`, `c_api_jobs.cpp`, lines 43 to 65). Those ids hold no composition names.

The name of a composition is read as follows:

- `check_compositions` (`jobs.cpp`, lines 572 to 593) walks the `compositions` object, keyed by canonical id.
- `check_composition` (line 552) calls `text_in(required(c, "name", path), join(path, "name"), 256)` at line 554.
- `text_in` (lines 215 to 221) measures `GetStringLength()`, which is a byte count. The format's rule for composition names is the same byte count (see the conflicts below).
- `str_of` (line 222) gives the name. The duplicate check (lines 582 to 585) refuses with the code `jobs.value` and the message `the name is already used by <path of the other composition>`.

The existing test `core/tests/jobs/test_jobs.cpp`, lines 1471 to 1488, already covers the byte rule (`utf8_e(128)`, 256 bytes, accepted at line 1477, and `utf8_e(129)`, 258 bytes, refused in the list at line 1478) and the duplicate name (lines 1483 to 1487). The refusal field of a composition is written as `compositions.1.name` (line 1481).

## Conflicts for T002 and T006

Each item gives the question, the recommendation of the spec or research, and the choice taken under rule 6 of the brief.

### A. Unit of the composition name length (needs the owner's decision)

- Question: is the 256 limit of a composition name counted in bytes (the format) or in Unicode characters (the spec)?
- Spec: "At most 256 characters" (`specs/012-nails-page-interface/data-model.md`, line 28), and T002 and T006 count code points, "not bytes".
- Format: the description of `compute.schema.json` (line 4) says that the reader checks "the byte length of computed_name, result_name and the composition name (UTF-8 bytes, as the other names)", and that "A schema maxLength counts characters and only bounds the byte length". The nailing area name, the computed name (`core/src/placement/params.cpp`, line 24) and the layout names (`core/src/format/model/common.hpp`, line 31) are all bytes.
- Options:
  1. Characters (Recommended by the spec, and the choice taken for this check). Count code points in `text_in` for the name. Change line 4 of the schema description. Names of up to 1024 bytes would then be stored, above the 256 byte limit that the format states today.
  2. Bytes. Keep the format rule. Change the T002 cases to bytes, change T006, and change the wording of data-model.md line 28 to "at most 256 bytes of UTF-8". No format change, and the existing test stays valid.
  3. Characters in the check only, with the schema description unchanged. This contradicts the rule that the schema documents. Not advised.
- My technical view: option 2 keeps the project consistent, since every other name uses bytes. Option 1 needs the owner's confirmation before T006 changes `jobs.cpp`.

### B. Code and field of a duplicate composition name

- Spec (T006): the code `composition.duplicate_name`, the field `name`, and "additive".
- Code today: `jobs.value`, with the message `compositions.<id>.name: the name is already used by compositions.<other id>` (`core/src/jobs/jobs.cpp`, lines 582 to 585).
- Field: the field of every composition refusal is the path `compositions.<id>.name`, as the existing test expects (`test_jobs.cpp`, line 1481). The choice is the path, which still names the member `name`.
- Code choice (Recommended by the spec): the new code `composition.duplicate_name`. The stable code of this case then changes from `jobs.value` to `composition.duplicate_name`. Report codes are stable identifiers (`core/src/format/report.hpp`, line 30), so a caller that matches `jobs.value` for duplicates stops matching. The change is therefore not additive. T006 must report it, and the owner must confirm it.

### C. Existing test to change (T006)

- `core/tests/jobs/test_jobs.cpp`, line 1478, lists `utf8_e(129)` as a refused name. That is 129 characters, which is valid under the character rule. Under option 1 the case must change. Under option 2 it stays. Either way the change is a modified test and must be listed in the final report under section 8 of the brief.
- The duplicate test (lines 1483 to 1487) checks only the status and the text of the message, so the code change of B does not break it.

### D. Correction to the wording of T006

T006 says that the check "reads only the compute.json of the editor it is given". The check reads the text given to `loomora_jobs_validate` and the item ids of the editor. It does not read the stored compute.json. The duplicate check sees the compositions of the text given, so the UI must send the whole compute.json. `loomora_editor_set_compute` stores that text as a whole. A name used in another project file is accepted, because another file is never read.

## Not verified

- Nothing was built, run or edited, as the brief requires.
- The disabled look of check 2 is read from the template and the brushes. It was not rendered.
- The `cmp` of the two generic.xaml copies compares the content only.
