# Quickstart: Nails page interface (spec 012)

A manual validation guide for the owner. It runs the scenarios of spec.md on the WinUI 3 UI. No test is run by this document: the automated checks run only when the owner orders them (constitution IV).

## Prerequisites

- Windows 10 build 19041 or later, with the Modern UI built from this branch (Visual Studio, constitution IX).
- A project with two supports. Support A holds two stored nailing areas (Nailing area 1 is a rectangle used by two compositions, Nailing area 2 is a circle used by one composition). Support B holds none.
- Two imported images: one photograph and one set of solid shapes. Their types are set on the Images page.

## Scenarios

Run each one in order. The expected result comes from the user stories of spec.md.

1. **Source dropdowns (User Story 1)**
   - Pick Support A on the Source tab. On the Nailing area tab, open the Nailing area dropdown. Expect New nailing area first, then Nailing area 1 and Nailing area 2, each with a thumbnail, a separator, and the eleven shapes.
   - Pick Support B on the Source tab. Expect the nailing area to become New nailing area, and the Nailing area dropdown to list New nailing area and the shapes, with no stored nailing area.
   - Open the Image dropdown. Expect No image first, then both images, each with a thumbnail, its name and its type.
   - On a project with one support and one image (for example the basic reference, `tests/ui/fixtures/refgen/basic.loomora`, written by `python tools/gen_ui_scenarios.py --fixtures --refgen`), open a new composition. Expect the Support dropdown to show that support and the Image dropdown to show that image, each with its thumbnail.

2. **Nailing area shapes (User Story 2)**
   - On Support A with New nailing area, open the Nailing area dropdown on the Nailing area tab. Expect the eleven shapes after the separator, in the order of the support picker.
   - Pick Circle. Expect one field, Diameter.
   - Pick Clover. Expect Width, Height, Petals and Petal width, as on the Supports page (FR-008a). Set Petals to 5.
   - Pick Nailing area 1 and then Circle. Expect a new nailing area of the circle shape, and Nailing area 1 is not chosen.
   - Check that CSV coordinates is disabled, with the reason that reading a CSV file is not available in this version.

3. **Image edits (User Story 3)**
   - With No image, open the Image tab. Expect the groups Position and size, Orientation, Tone and Filters to be collapsed, and Reset all edits to show outside them. Open each group: expect every image control disabled.
   - Pick an image on the Source tab. On the Image tab, open Orientation and click Rotate left. Expect the stage image to turn and the rotation to read -90 degrees.
   - Move Brightness. Expect the stage image to change while the slider moves.
   - Choose Reset all edits. Expect the position, orientation, size and adjustments to return to their defaults.

4. **Fill dropdown (User Story 4)**
   - With a photograph, open the Fill dropdown on the Nailing area tab. Expect Motif and Grid following the contours disabled, with the reason "Needs solid shapes".
   - With solid shapes, choose Motif. On the Source tab, change the Image to a photograph. Expect the fill to become Outline and the notice "Fill set to Outline. Motif needs solid shapes."

5. **Tabs (User Story 5)**
   - Open a new composition. Expect Image enabled and the later tabs disabled.
   - On Source and Image, expect the nailing area outline on the stage.
   - Use Next to reach Nailing area. Use Back to return to Image.
   - Press Generate, then change a value. Expect the report to clear, and the stage to stop showing the nails of the run.

6. **Stored nailing area (User Story 6)**
   - Pick Nailing area 1 on Support A and open the Nailing area tab. Expect no editable shape or size control, and a note that names Nailing area 1 and its two compositions.

7. **Name, rename and delete (User Story 7)**
   - On Source, clear the name. On Nailing area, press Generate. Expect no run and the message that the name is missing.
   - On Source, enter the name of another composition of the project. On Nailing area, press Generate. Expect the run refused with the message that the name is already used.
   - On Source, enter a new name, then press Generate on Nailing area, which saves the composition. Rename the composition, then delete it, both on Nailing area. Expect the list to show each change.

## Expected results when the checks are run

When the owner orders the automated checks, each scenario above has a matching UI scenario in `tests/ui/scenarios/`, and the core tests cover the eleven shapes and the composition name rule (plan.md, Structure Decision).
