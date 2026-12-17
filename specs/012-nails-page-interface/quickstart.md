# Quickstart: Nails page interface (spec 012)

A manual validation guide for the owner. It runs the scenarios of spec.md on the WinUI 3 UI. No test is run by this document: the automated checks run only when the owner orders them (constitution IV).

## Prerequisites

- Windows 10 build 19041 or later, with the Modern UI built from this branch (Visual Studio, constitution IX).
- A project with two supports. Support A holds two stored zones (Zone 1 is a rectangle used by two compositions, Zone 2 is a circle used by one composition). Support B holds none.
- Two imported pictures: one photograph and one set of solid shapes. Their types are set on the Images page.

## Scenarios

Run each one in order. The expected result comes from the user stories of spec.md.

1. **Source dropdowns (User Story 1)**
   - Pick Support A on the Source tab. On the Zone tab, open the Zone dropdown. Expect New zone first, then Zone 1 and Zone 2, each with a thumbnail, a separator, and the eleven shapes.
   - Pick Support B on the Source tab. Expect the zone to become New zone, and the Zone dropdown to list New zone and the shapes, with no stored zone.
   - Open the Image dropdown. Expect No picture first, then both pictures, each with a thumbnail, its name and its type.

2. **Zone shapes (User Story 2)**
   - On Support A with New zone, open the Zone dropdown on the Zone tab. Expect the eleven shapes after the separator, in the order of the support picker.
   - Pick Circle. Expect one field, Diameter.
   - Pick Zone 1 and then Circle. Expect a new zone of the circle shape, and Zone 1 no longer chosen.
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
   - Open a new composition. Expect Picture enabled and the later tabs disabled.
   - Use Next to reach Generate. Use Back to return to Options.
   - Generate nails, then change a value. Expect the report to clear, and the stage to stop showing the nails of the run.

6. **Stored zone (User Story 6)**
   - Pick Zone 1 on Support A and open the Zone tab. Expect no editable shape or size control, and a note that names Zone 1 and its two compositions.

7. **Name, rename and delete (User Story 7)**
   - Clear the name, then press Generate nails. Expect no run and the message that the name is missing.
   - Enter the name of another composition of the project, then press Generate nails. Expect the run refused with the message that the name is already used.
   - Enter a new name and press Generate nails, which saves the composition. Rename the composition, then delete it. Expect the list to show each change.

## Expected results when the checks are run

When the owner orders the automated checks, each scenario above has a matching UI scenario in `tests/ui/scenarios/`, and the core tests cover the eleven shapes, the circular fit and the composition name rule (plan.md, Structure Decision).
