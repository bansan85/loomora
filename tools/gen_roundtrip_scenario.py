#!/usr/bin/env python
"""Generator of tests/ui/scenarios/roundtrip-matrix.json from tests/ui/matrix-values.json (spec 004, T095, T096).

The values file is written by tools/gen_field_matrix.py --write-values from the field matrix: it holds, per kind,
the matrix values the controls of the WinUI 3 application reach (and, for every field of the matrix, how it is
reached or why it is not). This module turns it into the scenario, so that the generator of the matrix and the
scenario share one values file and no value is written twice. It is called by tools/gen_ui_scenarios.py (which
writes and checks every generated scenario); it can also be run alone to print the scenario.

Parts of the scenario (every value typed through the controls, saved, restarted, reopened, read back through the
controls and compared in the saved file with the independent expected content, `expect_file` with `matrix:<kind>`):
  1 Project     the title with every text variant of the matrix, one project per variant
  2 Images      one image per name variant and the EXIF image, imported into a new project; the saved file is
                compared with matrix:images (case ui-images) and the checks image-fields and image-upright
  3 Supports    the matrix project: name of every support the controls can select, outline of the heart and the star
  4 Spools      the name of every spool, the length and diameter where no result depends on them
  5 Results     no step on Windows Modern: the Transfer page that lists the results is unavailable (requirements 2.3)
  6 Settings    every token of every setting, three rounds with a restart between them, absent from the project file
Nothing of compute.json is typed or compared (blocked, see "blocked" of the values file); Compute nails,
Compute path and Network are blocked too.

Standard library only.
"""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
VALUES = os.path.join(ROOT, "tests", "ui", "matrix-values.json")

OPEN_MS = 10000
SETTLE_MS = 800        # what a page needs after a save or a rename to refill its list before the next selection
MAX_ID = 4294967295
MAX_ID_FILE = 4294967294       # the identifier the matrix projects written by --build hold in place of MAX_ID
MATRIX = "matrix/matrix.loomora"
# manifest.export is written once the person chooses export settings, which these parts do not.
IGNORE_PROJECT = ["manifest.project_id", "manifest.created_at", "manifest.modified_at", "manifest.generator",
                  "manifest.extensions", "manifest.export"]
ORIENTATION_IMAGE = "images/exif-orientation-6.jpg"
ORIENTATION_NAME = "exif-orientation-6"
UPRIGHT_W, UPRIGHT_H = 16, 32       # the size of every image once its orientation is applied


def load_values(path=VALUES):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def image_files(values):
    """The image fixtures of the Images part, other than the orientation image."""
    return [p["file"] for p in values["images"]["images"]]


def file_id(item_id):
    return MAX_ID_FILE if item_id == MAX_ID else item_id


# The steps that open the matrix project and read its title. The matrix holds two warnings, so the report popup opens and is
# closed here: an open popup refuses the next dialog, a dependents question of a later save.
def open_matrix():
    # The report of the matrix (its two warnings) is checked and closed by the report check that follows the Open
    # (gen_ui_scenarios.with_report_checks, KNOWN_WARNINGS), so nothing closes it here.
    return [{"pick": MATRIX},
            {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": OPEN_MS}]


def save_and_restart():
    return [{"invoke": "project.save-button", "timeout_ms": OPEN_MS}, {"restart": True}]


# New over a saved project asks to be replaced: Create is armed before the press.
def new_over_saved():
    return [{"answer": "Create"}, {"invoke": "project.new-project-button"}]


def part_project(values):
    steps = []
    file_case = {"typical": "matrix"}
    for index, (case, title) in enumerate(values["project"]["titles"].items()):
        name = "project-%s.loomora" % case
        # the first project of the scenario starts with nothing open; each next one replaces a saved project
        new = [{"invoke": "project.new-project-button"}] if index == 0 else new_over_saved()
        steps += new + [{"set": values["project"]["title-box"], "value": title},
                  {"pick": name}, {"invoke": "project.save-as-button", "timeout_ms": OPEN_MS},
                  {"restart": True}, {"pick": name},
                  {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
                  {"expect": "project.title-box", "value": title, "timeout_ms": OPEN_MS},
                  {"expect_file": name, "check": "matrix:project", "case": file_case.get(case, case),
                   "ignore": IGNORE_PROJECT}]
    return steps


def part_images(values):
    lst = values["images"]["list"]
    imports = [(ORIENTATION_IMAGE, ORIENTATION_NAME)] + [(p["file"], p["name"]) for p in values["images"]["images"]]
    summary = "Solid shapes, 16 \u00d7 32 px"   # what the list shows for an image: type, size
    rows = [[name, summary] for _, name in imports]
    steps = new_over_saved() + [{"set": "project.title-box", "value": "Images"}, {"go": "shell.nav-images"}]
    for k, (path, name) in enumerate(imports):
        # "+" opens the editor of the new image on Source (spec 014 FR-010). Anchored nails shows no fill, as a new image has no set. The page
        # title closes the editor. The first image does not navigate (no first-run flow after an add).
        steps += [{"pick": path},
                  {"invoke": "images.import-image-button", "timeout_ms": OPEN_MS},
                  {"expect_enabled": "images.edit-name-box", "timeout_ms": OPEN_MS},
                  {"go": "images.tab-anchored"},
                  {"expect_enabled": "images.anchored-add-set-button", "timeout_ms": OPEN_MS},
                  {"expect_absent": "images.anchored-fill-combo"},
                  {"invoke": "shell.page-title-button"}]
        steps += [{"expect_list": lst, "rows": [[n, summary] for _, n in imports[:k + 1]]}]
    steps += [{"pick": "project-images.loomora"},
              {"invoke": "project.save-as-button", "timeout_ms": OPEN_MS}, {"restart": True},
              {"pick": "project-images.loomora"},
              {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
              {"expect": "project.title-box", "value": "Images", "timeout_ms": OPEN_MS},
              {"go": "shell.nav-images"}, {"expect_list": lst, "rows": rows}]
    # the size the images have once the orientation is applied (the stored 32 x 16 px image is 16 x 32 px upright)
    images = [{"name": name, "width_px": UPRIGHT_W, "height_px": UPRIGHT_H} for _, name in imports]
    # the expected content of the matrix:images check is the one of the values file: the two must stay the same
    assert images == [dict(e) for e in values["images"]["expected"]], "images.expected of the values file differs"
    steps += [{"expect_file": "project-images.loomora", "check": "validate"},
              {"expect_file": "project-images.loomora", "check": "matrix:images", "case": "ui-images"},
              {"expect_file": "project-images.loomora", "check": "image-fields", "images": images},
              {"expect_file": "project-images.loomora", "check": "image-upright"}]
    return steps


def scramble_shape(item):
    """The controls that give a support a shape other than the one of the matrix."""
    kind = item["controls"][0]["value"]
    if kind == "Heart":
        return [("shape.shape-combo", "Rectangle"), ("shape.width-number", 111), ("shape.height-number", 77)]
    return [("shape.shape-combo", "Regular polygon"), ("shape.sides-number", 7), ("shape.diameter-number", 111)]


def scrambled(kind, item):
    return "%s scrambled %s" % (kind, item["case"])


def open_from_row_menu(prefix, noun):
    """The way a row of the Spools or Supports list opens its editor: its "..." button (the identifier of the
    item is in the id of the button, so the name does not matter) and the Edit item of its menu. `noun` is "spool"
    or "support"."""
    return lambda item, name: [{"invoke": "%s.%s%d-actions-button" % (prefix, noun, file_id(item["id"]))},
                               {"invoke": "%s.edit-menu-item" % prefix}]


def edit_items(kind, open_item, name_box, save_steps, items, scramble_of, restore_of):
    """Every item is first set to other values (opened by its matrix name, in list order: an item whose name is
    the one of an earlier item is reached once that one has been renamed), then set to its matrix values (opened
    by the other name). `open_item(item, name)` gives the steps that open the editor of the item, listed under
    `name`; `scramble_of(item)` and `restore_of(item)` are lists of (control id, value) set between the opening and
    the name. `save_steps` are the steps that save the item and close its editor."""
    steps = []
    for item in items:
        steps += open_item(item, item["name"])
        steps += [{"set": i, "value": v} for i, v in scramble_of(item)]
        steps += [{"set": name_box, "value": scrambled(kind, item)}] + save_steps + [{"wait": SETTLE_MS}]
    for item in items:
        steps += open_item(item, scrambled(kind, item))
        steps += [{"set": i, "value": v} for i, v in restore_of(item)]
        steps += [{"set": name_box, "value": item["name"]}] + save_steps + [{"wait": SETTLE_MS}]
    return steps


def part_supports(values):
    f = values["frames"]
    steps = open_matrix() + [{"go": "shell.nav-supports"}]

    def scramble(item):
        # The heart keeps its outline: results depend on it (11 dependents), and a changed outline would ask the
        # dependents question, which no step answers. The heart is renamed only.
        if not item["shape_typed"] or item["controls"][0]["value"] == "Heart":
            return []
        return scramble_shape(item)

    def restore(item):
        return [(c["id"], c["value"]) for c in item["controls"]] if item["shape_typed"] else []
    # Fixed nails opens (it saves the support first), and the page title returns to the list (no fixed nail set is changed).
    save_support = [{"go": "supports.tab-fixed-nails"}, {"invoke": "shell.page-title-button", "timeout_ms": 10000}]
    steps += edit_items("Support", open_from_row_menu("supports", "support"), f["name-box"], save_support, f["items"], scramble,
                        restore)
    steps += save_and_restart() + open_matrix() + [{"go": "shell.nav-supports"}]
    for item in f["items"]:
        steps += open_from_row_menu("supports", "support")(item, item["name"])
        steps += [{"expect": f["name-box"], "value": item["name"]}]
        steps += [{"expect": c["id"], "value": c["value"]} for c in item["controls"]]
        steps += [{"invoke": "shell.page-title-button"}]
    steps += [{"expect_file": MATRIX, "check": "matrix:frames", "case": "matrix"},
              {"expect_file": MATRIX, "check": "matrix:layouts", "case": "matrix"},
              {"expect_file": MATRIX, "check": "matrix:nails", "case": "matrix"}]
    return steps


def part_spools(values):
    sp = values["spools"]
    steps = open_matrix() + [{"go": "shell.nav-spools"}]

    def scramble(item):
        out = []
        if "diameter_mm" in item:
            out.append((sp["diameter-number"], 0.2))
        if "length_m" in item:
            out.append((sp["length-number"], 10))
        return out

    def restore(item):
        out = []
        if "diameter_mm" in item:
            out.append((sp["diameter-number"], item["diameter_mm"]))
        if "length_m" in item:
            out.append((sp["length-number"], item["length_m"]))
        return out
    steps += edit_items("Spool", open_from_row_menu("spools", "spool"), sp["name-box"], [{"invoke": "spools.save-spool-button"}], sp["items"], scramble, restore)
    steps += save_and_restart() + open_matrix() + [{"go": "shell.nav-spools"}]
    for item in sp["items"]:
        if not item["read_back"]:
            continue
        steps += open_from_row_menu("spools", "spool")(item, item["name"])
        steps += [{"expect": sp["name-box"], "value": item["name"]}]
        if "diameter_mm" in item:
            steps += [{"expect": sp["diameter-number"], "value": item["diameter_mm"]}]
        if "length_m" in item:
            steps += [{"expect": sp["length-number"], "value": item["length_m"]}]
        steps += [{"invoke": "shell.page-title-button"}]
    steps += [{"expect_file": MATRIX, "check": "matrix:spools", "case": "matrix"}]
    return steps


def part_results(values):
    """No step: the results list with its rename and delete menu is on the Transfer page, which Windows Modern does
    not offer (requirements-specification.md section 2.3, line 143: Transfer section unavailable)."""
    return []


def part_settings(values):
    st = values["settings"]
    steps = [{"go": "shell.nav-settings"}, {"invoke": "settings.workshop-section"}]
    for rnd in st["rounds"]:
        for key, token in rnd.items():
            controls = st["controls"][key]
            if isinstance(controls, dict):
                steps += [{"set": controls[token], "value": True}]
            else:
                steps += [{"set": controls, "value": token}]
        steps += [{"restart": True}, {"go": "shell.nav-settings"}, {"invoke": "settings.workshop-section"}]
        for key, token in rnd.items():
            controls = st["controls"][key]
            if isinstance(controls, dict):
                steps += [{"expect": controls[token], "value": True}]
            else:
                steps += [{"expect": controls, "value": token}]
    steps += open_matrix() + [{"pick": "settings-check.loomora"},
                              {"invoke": "project.save-as-button", "timeout_ms": OPEN_MS}, {"wait": 2000},
                              {"expect_file": "settings-check.loomora", "check": "validate"},
                              {"expect_no_file": "settings.json"}]
    return steps


DESCRIPTION = (
    "Round trip of the field matrix through the controls, generated from tests/ui/matrix-values.json (written by "
    "tools/gen_field_matrix.py --write-values): every value is typed into its control, saved, the application is "
    "restarted, the file is opened again, the value is read back through the control and the saved file is compared "
    "with the independent expected content (expect_file matrix:<kind>). Part 1, Project page (T030): the title with "
    "every text variant of the matrix, one project per variant. Part 2, Images (T051, T095): an image with EXIF "
    "orientation 6 and one image per name variant of the matrix are imported into a new project, saved, reopened, "
    "the name and the size of every image are compared in the saved file (expect_file matrix:images, case ui-images) "
    "and the images are upright with no metadata in the file. Parts 3 and 4 (T051, T095), Supports and "
    "Spools: the matrix project (matrix/matrix.loomora) is opened and the fields the controls reach are set to "
    "their matrix values after being set to other values, then Save, restart, Open, expect each control and "
    "expect_file with matrix:<kind> on the file the application saved, so that every field the controls do not reach "
    "is checked kept as well. Part 5, results (T096): no step, the Transfer page that lists the results is unavailable on Windows Modern (requirements section 2.3). Part 6, Settings (T096): every token of every setting is chosen in "
    "three rounds with a restart between them and read back, and no settings.json is written next to a saved "
    "project. Nothing of compute.json is typed or compared, Compute nails and Compute path are not covered and "
    "Network has no field outside compute.json: see the blocked and fields members of the values file. Run it with a "
    "longer timeout than the default (timeout_s of this file gives it 1500 s)."
)

ASSUMPTIONS = [
    "pick paths are relative to the work directory, which is created empty per run",
    "New over a saved project opens its replace question, answered Create: the answer is armed before each New that follows a saved project (parts project and images). The first New of the scenario has no project open and asks nothing",
    "case on expect_file names the variant of the field matrix the produced file is compared with: matrix:project compares the entries of the project kind only (mimetype and manifest.json, without the members that summarize the other entries). Ignore lists the fields the application sets on its own and the Project page does not edit (the identifier, the two dates, the generator, the extensions), so the title is what is compared",
    "parts 3 and 4 open the matrix project instead of building one through the controls: the editor never allocates the identifiers 0 and 4294967295 that the matrix holds (cases min and max), and the matrix projects written by --build hold 4294967294 in place of 4294967295. The controls refuse the smallest and largest values of the format (a shape width under 10 mm, a spool diameter under 0.1 mm). The fields no control reaches are listed with their reason in the fields member of the values file and are checked kept by expect_file",
    "an item is edited only when the change removes no result (data-model.md of spec 002, Which changes count): the outline of the star support, which no result uses (the heart keeps its outline, its results depend on it), the names of supports and spools, the available length of the typical spool and the diameter and length of the spools that no result selects. A support, layout or spool geometry change that results depend on is the scenario dependents",
    "the controls are first set to values that differ from the matrix (a scrambled name, other sizes), the item is saved, then selected again by its scrambled name and set to the matrix values: a control that is not wired to its field leaves the scrambled value and fails the comparison with the matrix",
    "set on a list id selects the row whose name is the value and opens nothing. The editor of a row of the Supports and Spools lists is opened with the \"...\" button of the row (supports.support<N>-actions-button, spools.spool<N>-actions-button, N the identifier of the item) and supports.edit-menu-item or spools.edit-menu-item. The Save button of an editor stores the item in the session and shows the list again. The Back button is invoked only after a read",
    "the star of the matrix (5 points, 300 x 300 mm, inner radius 40 %) is typed as such. The file stores the parameters the application writes (shape, width_mm, height_mm and, for the star, points and inner_percent: no outer or inner diameter) and the polyline the backend shape module resolves from them (192 points for the heart, 10 for the star), compared with the independent values of the matrix",
    "a spool length is typed in meters. The name '  padded  text  ' keeps its leading and trailing spaces in the controls of the editors",
    "no dialog is expected from the editors: no step edits a field that removes a result, so an unexpected dependents dialog leaves the next step on a blocked page and fails it",
    "Images part: each import of the + button opens the editor of the new image on Source (spec 014 FR-010): Anchored nails shows no fill chosen (the default: the Fill list shows its placeholder Choose a fill), and the page title leaves the editor, which stores nothing. Each import returns to the Images list, and no other page opens",
    "Images part: Import image reads the image from the picker answer and adds it with the type and the mode that the detection gives (no dialog: they are fields of compute.json, not compared, and the person changes the type in the editor of the row). The image is named after the file without its extension, which is why the images of the name variants are files named after the matrix names (tools/gen_ui_scenarios.py --fixtures writes them). The size of the images (16 x 32 px after the orientation is applied, for the 32 x 16 px stored image) is read from the saved file by image-fields and image-upright, the page has no control that shows it",
    "matrix:images with the case ui-images (python tools/gen_field_matrix.py --check <file> --variant ui-images --kind images) compares the image.name, image.width_px and image.height_px of every images/<id>/image.json of the saved project with the images.expected member of tests/ui/matrix-values.json (written by --write-values: the EXIF image first, then one image per name variant of the matrix, each 16 x 32 px upright, in the order of the import) and names each field that differs in the failure (images/2/image.json: image.name: expected ..., got ...) and a different number of images. The images of the matrix are not the expected ones because each has its own size and mode, and the other fields of image.json are the application's own (image-upright and validate check them)",
    "image-fields is an expect_file check with an images member (the expected name, width_px and height_px of each image, in the order of the import): python tools/gen_ui_scenarios.py --check-image-fields <file> --images <json> compares image.name, image.width_px and image.height_px of every image.json of the saved project with it and names each field that differs (image.name: expected ..., got ...), so that the lossy-double scenario can tell which field was lost. The values come from the names of the images of tests/ui/matrix-values.json and from the 16 x 32 px upright size",
    "image-upright is an expect_file check: python tools/gen_ui_scenarios.py --check-upright <file> decodes every image of the saved project, expects image.json to say 16 x 32 px portrait, a target and a thumbnail that are white on top and black below, a source that is a PNG upright or a JPEG of 16 x 32 px with no orientation, and no EXIF, camera make, software or GPS bytes in any entry of the file",
    "Results part: no step, because the results list with the rename and delete menu is on the Transfer page and Windows Modern lists the Transfer section as unavailable (requirements-specification.md section 2.3, line 143). matrix:results is therefore not compared",
    "Settings part: a radio is chosen with set true and read back with expect true. The Workshop section is expanded with invoke before its controls are used. Voice and Language are disabled in this version and not typed",
]


def build(values=None):
    """(description, assumptions, files, steps) of the scenario."""
    values = values or load_values()
    files = [MATRIX, ORIENTATION_IMAGE] + image_files(values)
    steps = []
    for part in (part_project, part_images, part_supports, part_spools, part_results, part_settings):
        steps += part(values)
    return DESCRIPTION, ASSUMPTIONS, files, steps


if __name__ == "__main__":
    desc, assumptions, files, steps = build()
    print(json.dumps({"files": files, "steps": len(steps)}, ensure_ascii=False))
