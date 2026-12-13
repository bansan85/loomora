# Quickstart: Nails page interface (spec 012)

A manual validation guide for the owner. It runs the scenarios of spec.md on the WinUI 3 UI. No test is run by this document: the automated checks run only when the owner orders them (constitution IV).

## Prerequisites

- Windows 10 build 19041 or later, with the Modern UI built from this branch (Visual Studio, constitution IX).
- A project with two supports. Support A holds two stored zones (Zone 1 is a rectangle used by two compositions, Zone 2 is a circle used by one composition). Support B holds none.
- Two imported pictures: one photograph and one set of solid shapes. Their types are set on the Images page.

## Scenarios

Run each one in order. The expected result comes from the user stories of spec.md.

1. **Source dropdowns (User Story 1)**
   - Open the Zone dropdown on Support A. Expect New zone first, then Zone 1 and Zone 2, each with a thumbnail.
   - Pick Support B. Expect the zone to become New zone, and the Zone dropdown to list New zone only.
   - Open the Image dropdown. Expect No picture first, then both pictures, each with a thumbnail, its name and its type.

2. **Zone shapes (User Story 2)**
   - On Support A with New zone, open the Shape dropdown. Expect the twelve shapes in the order of the support picker.
   - Pick Circle. Expect one field, Diameter.
   - Check that CSV coordinates is disabled, with the reason that reading a CSV file is not available in this version.

3. **Picture edits (User Story 3)**
   - With No picture, open the Picture tab. Expect every picture control disabled.
   - Pick a picture. Click Rotate left. Expect the stage picture to turn and the rotation to read -90 degrees.
   - Move Brightness. Expect the stage picture to change while the slider moves.
   - Choose Circular in Crop to the support. Expect the picture on the stage to be cut to the disc.
   - Choose Reset all edits. Expect the position, orientation, size and adjustments to return to their defaults, and the crop and centring to keep their values.

4. **Fill dropdown (User Story 4)**
   - With a photograph, open the Fill dropdown. Expect Motif and Grid following the contours disabled, with the reason "Needs solid shapes".
   - With solid shapes, choose Motif. Change the picture to a photograph. Expect the fill to become Outline and the notice "Fill set to Outline. Motif needs solid shapes."

5. **Tabs (User Story 5)**
   - Open a new composition. Expect Zone enabled and the later tabs disabled.
   - Use Next to reach Generate. Use Back to return to Fill.
   - Generate nails, then change a value. Expect the report to clear and Save to be disabled.

6. **Stored zone (User Story 6)**
   - Pick Zone 1 on Support A and open the Zone tab. Expect no editable shape or size control, and a note that names Zone 1 and its two compositions.

7. **Name, rename and delete (User Story 7)**
   - Generate nails with an empty name. Expect Save disabled and the message that the name is missing.
   - Enter the name of another composition of the project. Expect Save refused with the message that the name is already used.
   - Enter a new name and save. Rename the composition, then delete it. Expect the list to show each change.

## Expected results when the checks are run

When the owner orders the automated checks, each scenario above has a matching UI scenario in `tests/ui/scenarios/`, and the core tests cover the twelve shapes, the circular fit and the composition name rule (plan.md, Structure Decision).
