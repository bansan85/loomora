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
  2 Images      one picture per name variant and the EXIF picture, imported into a new project; the saved file is
                compared with matrix:images (case ui-images) and the checks image-fields and image-upright
  3 Supports    the matrix project: name of every support the controls can select, outline of the heart and the star
  4 Layouts     the name of every layout the controls can select, read back with the nail count and the support
  5 Spools      the name of every spool, the length and diameter where no result depends on them
  6 Results     rename of the results of the matrix, delete of one
  7 Settings    every token of every setting, three rounds with a restart between them, absent from the project file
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
IGNORE_PROJECT = ["manifest.project_id", "manifest.created_at", "manifest.modified_at", "manifest.generator",
                  "manifest.extensions"]
ORIENTATION_PICTURE = "pictures/exif-orientation-6.jpg"
ORIENTATION_NAME = "exif-orientation-6"
UPRIGHT_W, UPRIGHT_H = 16, 32       # the size of every picture once its orientation is applied


def load_values(path=VALUES):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def picture_files(values):
    """The picture fixtures of the Images part, other than the orientation picture."""
    return [p["file"] for p in values["images"]["pictures"]]


def file_id(item_id):
    return MAX_ID_FILE if item_id == MAX_ID else item_id


# The steps that open the matrix project and read its title.
def open_matrix():
    return [{"go": "shell.nav-project"}, {"pick": MATRIX},
            {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
            {"expect": "project.title-box", "value": "Living room", "timeout_ms": OPEN_MS}]


def save_and_restart():
    return [{"go": "shell.nav-project"}, {"invoke": "project.save-button", "timeout_ms": OPEN_MS}, {"restart": True}]


def part_project(values):
    steps = []
    file_case = {"typical": "matrix"}
    first = True
    for case, title in values["project"]["titles"].items():
        name = "project-%s.loomora" % case
        steps += [{"go": "shell.nav-project"}] if first else []
        if first:
            steps += [{"invoke": "project.save-as-options-section"},
                      {"set": "project.full-profile-radio", "value": True},
                      {"set": "project.all-results-radio", "value": True}]
        first = False
        steps += [{"invoke": "project.new-project-button"},
                  {"set": values["project"]["title-box"], "value": title},
                  {"pick": name}, {"invoke": "project.save-as-button", "timeout_ms": OPEN_MS},
                  {"restart": True}, {"go": "shell.nav-project"}, {"pick": name},
                  {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
                  {"expect": "project.title-box", "value": title, "timeout_ms": OPEN_MS},
                  {"expect_file": name, "check": "matrix:project", "case": file_case.get(case, case),
                   "ignore": IGNORE_PROJECT}]
    return steps


def part_images(values):
    lst = values["images"]["list"]
    pictures = [(ORIENTATION_PICTURE, ORIENTATION_NAME)] + [(p["file"], p["name"]) for p in values["images"]["pictures"]]
    summary = "Solid shapes, Gray levels, 16 \u00d7 32 px"   # what the list shows for a picture: type, mode, size
    rows = [[name, summary] for _, name in pictures]
    steps = [{"go": "shell.nav-project"}, {"invoke": "project.new-project-button"},
             {"set": "project.title-box", "value": "Pictures"}, {"go": "shell.nav-images"}]
    for k, (path, name) in enumerate(pictures):
        steps += [{"pick": path},
                  {"invoke": "images.import-image-button", "timeout_ms": OPEN_MS},
                  {"expect_list": lst, "rows": [[n, summary] for _, n in pictures[:k + 1]]}]
    steps += [{"go": "shell.nav-project"}, {"pick": "project-pictures.loomora"},
              {"invoke": "project.save-as-button", "timeout_ms": OPEN_MS}, {"restart": True},
              {"go": "shell.nav-project"}, {"pick": "project-pictures.loomora"},
              {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
              {"expect": "project.title-box", "value": "Pictures", "timeout_ms": OPEN_MS},
              {"go": "shell.nav-images"}, {"expect_list": lst, "rows": rows}]
    # the size the pictures have once the orientation is applied (the stored 32 x 16 px picture is 16 x 32 px upright)
    images = [{"name": name, "width_px": UPRIGHT_W, "height_px": UPRIGHT_H} for _, name in pictures]
    # the expected content of the matrix:images check is the one of the values file: the two must stay the same
    assert images == [dict(e) for e in values["images"]["expected"]], "images.expected of the values file differs"
    steps += [{"expect_file": "project-pictures.loomora", "check": "validate"},
              {"expect_file": "project-pictures.loomora", "check": "matrix:images", "case": "ui-images"},
              {"expect_file": "project-pictures.loomora", "check": "image-fields", "images": images},
              {"expect_file": "project-pictures.loomora", "check": "image-upright"}]
    return steps


def scramble_shape(item):
    """The controls that give a support a shape other than the one of the matrix."""
    kind = item["controls"][0]["value"]
    if kind == "Heart":
        return [("shape.shape-combo", "Rectangle"), ("shape.width-number", 111), ("shape.height-number", 77)]
    return [("shape.shape-combo", "Regular polygon"), ("shape.sides-number", 7), ("shape.width-number", 111),
            ("shape.height-number", 77)]


def scrambled(kind, item):
    return "%s scrambled %s" % (kind, item["case"])


def select_by_name(listing):
    """The way a list row opens its editor: set on the list selects the row whose name is the value."""
    return lambda item, name: [{"set": listing, "value": name}]


def open_from_row_menu(prefix, noun):
    """The way a row of the Nail layouts or Spools list opens its editor: its "..." button (the identifier of the item is in
    the id of the button, so the name does not matter) and the Edit item of its menu. `noun` is "layout" or "spool"."""
    return lambda item, name: [{"invoke": "%s.%s%d-actions-button" % (prefix, noun, file_id(item["id"]))},
                               {"invoke": "%s.edit-menu-item" % prefix}]


def edit_items(kind, open_item, name_box, save, items, scramble_of, restore_of):
    """Every item is first set to other values (opened by its matrix name, in list order: an item whose name is
    the one of an earlier item is reached once that one has been renamed), then set to its matrix values (opened
    by the other name). `open_item(item, name)` gives the steps that open the editor of the item, listed under
    `name`; `scramble_of(item)` and `restore_of(item)` are lists of (control id, value) set between the opening and
    the name."""
    steps = []
    for item in items:
        steps += open_item(item, item["name"])
        steps += [{"set": i, "value": v} for i, v in scramble_of(item)]
        steps += [{"set": name_box, "value": scrambled(kind, item)}, {"invoke": save}, {"wait": SETTLE_MS}]
    for item in items:
        steps += open_item(item, scrambled(kind, item))
        steps += [{"set": i, "value": v} for i, v in restore_of(item)]
        steps += [{"set": name_box, "value": item["name"]}, {"invoke": save}, {"wait": SETTLE_MS}]
    return steps


def part_supports(values):
    f = values["frames"]
    steps = open_matrix() + [{"go": "shell.nav-supports"}]

    def scramble(item):
        return scramble_shape(item) if item["shape_typed"] else []

    def restore(item):
        return [(c["id"], c["value"]) for c in item["controls"]] if item["shape_typed"] else []
    steps += edit_items("Support", select_by_name(f["list"]), f["name-box"], "supports.save-support-button", f["items"], scramble,
                        restore)
    steps += save_and_restart() + open_matrix() + [{"go": "shell.nav-supports"}]
    for item in f["items"]:
        steps += [{"set": f["list"], "value": item["name"]}, {"expect": f["name-box"], "value": item["name"]}]
        steps += [{"expect": c["id"], "value": c["value"]} for c in item["controls"]]
        steps += [{"invoke": "supports.back-to-the-supports-button"}]
    steps += [{"expect_file": MATRIX, "check": "matrix:frames", "case": "matrix"}]
    return steps


def part_layouts(values):
    lay = values["layouts"]
    steps = open_matrix() + [{"go": "shell.nav-layouts"}]
    steps += edit_items("Layout", open_from_row_menu("layouts", "layout"), lay["name-box"], "layouts.save-layout-button", lay["items"],
                        lambda item: [], lambda item: [])
    steps += save_and_restart() + open_matrix() + [{"go": "shell.nav-layouts"}]
    for item in lay["items"]:
        if not item["read_back"]:
            continue
        steps += open_from_row_menu("layouts", "layout")(item, item["name"])
        steps += [{"expect": lay["name-box"], "value": item["name"]},
                  {"expect": lay["nail-count"], "contains": "%d nails in the" % item["nail_count"], "timeout_ms": 10000},
                  {"expect": lay["frame-combo"], "value": item["frame"]},
                  {"invoke": "layouts.back-to-the-nail-layouts-button"}]
    steps += [{"expect_file": MATRIX, "check": "matrix:layouts", "case": "matrix"},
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
    steps += edit_items("Spool", open_from_row_menu("spools", "spool"), sp["name-box"], "spools.save-spool-button", sp["items"], scramble, restore)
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
        steps += [{"invoke": "spools.back-to-the-spools-button"}]
    steps += [{"expect_file": MATRIX, "check": "matrix:spools", "case": "matrix"}]
    return steps


def result_rows(res, names, removed=None):
    """The rows the results list shows: the name and the facts of every result, in the order of the matrix; the
    names of `names` (result id -> name) replace the matrix names."""
    rows = []
    for r in res["rows"]:
        if r["id"] == removed:
            continue
        facts = "%d step%s, %d spool%s" % (r["steps"], "" if r["steps"] == 1 else "s", r["spools"],
                                            "" if r["spools"] == 1 else "s")
        row = [names.get(r["id"], r["name"]), facts]
        if r["three_d"]:
            row.append("3D, planned")
        rows.append(row)
    return rows


def rename(res, names, rid, new_name):
    """Rename through the menu of the row; the list is read until it shows the new name, which is also what lets
    the next menu open on the row the list rebuilt."""
    names[rid] = new_name
    return [{"invoke": "project.result%d-actions-button" % file_id(rid)},
            {"invoke": "result-menu.rename-menu-item"},
            {"set": "result-menu.new-name-box", "value": new_name},
            {"answer": "Rename"},
            {"expect_list": res["list"], "rows": result_rows(res, names), "timeout_ms": OPEN_MS},
            {"wait": SETTLE_MS}]


def part_results(values):
    res = values["results"]
    steps = open_matrix()
    names = {}
    steps += [{"go": "shell.nav-project"}, {"expect_list": res["list"], "rows": result_rows(res, names),
                                             "timeout_ms": OPEN_MS}]
    for item in res["renamed"]:
        steps += rename(res, names, item["id"], "Result scrambled %s" % item["case"])
        steps += rename(res, names, item["id"], item["name"])
    deleted = res["deleted"]
    steps += [{"invoke": "project.result%d-actions-button" % file_id(deleted["id"])},
              {"invoke": "result-menu.delete-menu-item"}, {"answer": "Delete"},
              {"expect_list": res["list"], "rows": result_rows(res, names, deleted["id"]), "timeout_ms": OPEN_MS}]
    steps += save_and_restart() + open_matrix()
    kept = [file_id(i) for i in res["all"] if i != deleted["id"]]
    steps += [{"expect_file": MATRIX, "check": "matrix:results", "case": "matrix", "results": sorted(kept)}]
    return steps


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
    "every text variant of the matrix, one project per variant. Part 2, Images (T051, T095): a picture with EXIF "
    "orientation 6 and one picture per name variant of the matrix are imported into a new project, saved, reopened, "
    "the name and the size of every image are compared in the saved file (expect_file matrix:images, case ui-images) "
    "and the pictures are upright with no metadata in the file. Parts 3 to 5 (T051, T095), Supports, Nail layouts and "
    "Spools: the matrix project (matrix/matrix.loomora) is opened and the fields the controls reach are set to "
    "their matrix values after being set to other values, then Save, restart, Open, expect each control and "
    "expect_file with matrix:<kind> on the file the application saved, so that every field the controls do not reach "
    "is checked kept as well. Part 6, results (T096): each result of the matrix that the menu of its row can rename is "
    "renamed to another name and back, one result is deleted, then Save, restart, Open and expect_file with "
    "matrix:results on the results that remain. Part 7, Settings (T096): every token of every setting is chosen in "
    "three rounds with a restart between them and read back, and no settings.json is written next to a saved "
    "project. Nothing of compute.json is typed or compared, Compute nails and Compute path are not covered and "
    "Network has no field outside compute.json: see the blocked and fields members of the values file. Run it with a "
    "longer timeout than the default (python tools/run_ui_tests.py --timeout 1500 roundtrip-matrix)."
)

ASSUMPTIONS = [
    "pick paths are relative to the work directory, which is created empty per run",
    "case on expect_file names the variant of the field matrix the produced file is compared with; matrix:project compares the entries of the project kind only (mimetype and manifest.json, without the members that summarize the other entries); ignore lists the fields the application sets on its own and the Project page does not edit (the identifier, the two dates, the generator, the extensions), so the title is what is compared",
    "parts 3 to 6 open the matrix project instead of building one through the controls: the editor never allocates the identifiers 0 and 4294967295 that the matrix holds (cases min and max), and the matrix projects written by --build hold 4294967294 in place of 4294967295 (the result menu id of the largest result is project.result4294967294-actions-button); the controls refuse the smallest and largest values of the format (a shape width under 10 mm, a spool diameter under 0.1 mm); the fields no control reaches are listed with their reason in the fields member of the values file and are checked kept by expect_file",
    "an item is edited only when the change removes no result (data-model.md of spec 002, Which changes count): the outline of heart and star supports that no layout uses, the names of supports, layouts and spools, the available length of the typical spool and the diameter and length of the spools that no result selects; a support, layout or spool geometry change that results depend on is the scenario dependents",
    "the controls are first set to values that differ from the matrix (a scrambled name, other sizes), the item is saved, then selected again by its scrambled name and set to the matrix values: a control that is not wired to its field leaves the scrambled value and fails the comparison with the matrix",
    "set on a list id selects the row whose name is the value, and a selected row of the Supports list opens its editor; a row of the Nail layouts and Spools lists does not: its editor is opened with the \"...\" button of the row (layouts.layout<N>-actions-button, spools.spool<N>-actions-button, N the identifier of the item) and layouts.edit-menu-item or spools.edit-menu-item; the Save button of an editor stores the item in the session and shows the list again; the Back button is invoked only after a read",
    "the star of the matrix (5 points, 300 x 300 mm, inner radius 40 % of the outer radius) is typed as such; the file stores the parameters the application writes (shape, width_mm, height_mm and, for the star, points and inner_percent: no outer or inner diameter) and the polyline the backend shape module resolves from them (192 points for the heart, 10 for the star), compared with the independent values of the matrix",
    "a spool length is typed in metres; the name '  padded  text  ' keeps its leading and trailing spaces in the controls of the editors",
    "no dialog is expected from the editors: no step edits a field that removes a result, so an unexpected dependents dialog leaves the next step on a blocked page and fails it",
    "Images part: Import image reads the picture from the picker answer and adds it with the type and the mode that the detection gives (no dialog: they are fields of compute.json, not compared, and the person changes them by clicking the row); the image is named after the file without its extension, which is why the pictures of the name variants are files named after the matrix names (tools/gen_ui_scenarios.py --fixtures writes them); the size of the pictures (16 x 32 px after the orientation is applied, for the 32 x 16 px stored picture) is read from the saved file by image-fields and image-upright, the page has no control that shows it",
    "matrix:images with the case ui-images (python tools/gen_field_matrix.py --check <file> --variant ui-images --kind images) compares the image.name, image.width_px and image.height_px of every images/<id>/image.json of the saved project with the images.expected member of tests/ui/matrix-values.json (written by --write-values: the EXIF picture first, then one picture per name variant of the matrix, each 16 x 32 px upright, in the order of the import) and names each field that differs in the failure (images/2/image.json: image.name: expected ..., got ...) and a different number of images; the images of the matrix are not the expected ones because each has its own size and mode, and the other fields of image.json are the application's own (image-upright and validate check them)",
    "image-fields is an expect_file check with an images member (the expected name, width_px and height_px of each image, in the order of the import): python tools/gen_ui_scenarios.py --check-image-fields <file> --images <json> compares image.name, image.width_px and image.height_px of every image.json of the saved project with it and names each field that differs (image.name: expected ..., got ...), so that the lossy-double scenario can tell which field was lost; the values come from the names of the pictures of tests/ui/matrix-values.json and from the 16 x 32 px upright size",
    "image-upright is an expect_file check: python tools/gen_ui_scenarios.py --check-upright <file> decodes every picture of the saved project, expects image.json to say 16 x 32 px portrait, a target and a thumbnail that are white on top and black below, a source that is a PNG upright or a JPEG of 16 x 32 px with no orientation, and no EXIF, camera make, software or GPS bytes in any entry of the file",
    "Results part: the menu items and the box of the rename dialog have the ids result-menu.rename-menu-item, result-menu.delete-menu-item and result-menu.new-name-box; the box is set while the dialog is open and the dialog is then answered, the confirmation of Delete is answered after the menu item is invoked; the rename dialog trims the name and refuses an empty one, so the results named '  padded  text  ' and '' are not renamed; the results on a 3D support have a disabled menu",
    "the results kind is compared with the results that remain after the delete (the results member of expect_file, the identifier of the largest result being the 4294967294 of the written file)",
    "Settings part: a radio is chosen with set true and read back with expect true; the Workshop section is expanded with invoke before its controls are used; Voice and Language are disabled in this version and not typed",
]


def build(values=None):
    """(description, assumptions, files, steps) of the scenario."""
    values = values or load_values()
    files = [MATRIX, ORIENTATION_PICTURE] + picture_files(values)
    steps = []
    for part in (part_project, part_images, part_supports, part_layouts, part_spools, part_results, part_settings):
        steps += part(values)
    return DESCRIPTION, ASSUMPTIONS, files, steps


if __name__ == "__main__":
    desc, assumptions, files, steps = build()
    print(json.dumps({"files": files, "steps": len(steps)}, ensure_ascii=False))
