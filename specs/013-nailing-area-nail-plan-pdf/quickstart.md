# Quickstart: Nailing area nail plan as PDF

A guide for the owner to check the feature end to end. Nothing here is run by the agent unless the owner asks (constitution IV).

## Prerequisites

- The Nails page of the project, with its six tabs, as in `master`.
- Windows 10 or later, with a PDF reader installed.
- A printer or a PDF printer, to check the 100 % print.
- A project with one support, one picture and a nailing area of a rectangle of 200 by 150 mm.

## Automated checks (on request)

1. Core tests for the export: `python tools/verify.py --changed`, or the Catch2 test cases tagged `[exports]` in `core/tests`.
2. UI scenario `nails-nailing-area-plan-pdf`: run with the Windows UI runner on the scenario file in `tests/ui/scenarios/`.

Expected: all tests pass. The scenario checks the disabled states, the file written, and the cancelled export.

## Manual check

1. Open the project and go to the Nails page.
2. On the Source tab, pick the support and the picture. On the Nailing area tab, pick the Rectangle shape in the Nailing area dropdown, with a width of 200 mm and a height of 150 mm.
3. On the Fill tab, pick the Grid fill. On the Options tab, set 500 nails.
4. On the Generate tab, type a name in the Name field, then press Generate nails. It saves the composition and runs the fill.
5. Save the project with the title-bar Save. Generate nails does not write the file. The plan is made from the saved file.
6. Go to the Nail positioning page, choose the layout Nailing area in the Nail layout box, press Nail plan, then press Export nail plan (PDF). Pick A4 and save as `plan.pdf`.
7. Open `plan.pdf` in a PDF reader.

Expected:

- The outline is a rectangle of 200 by 150 mm, and the crosshair is at its centre.
- Each nail is a circle with its number, numbered from its identifier (no label on a fresh composition).
- The sheets overlap by 10 mm and have a 5 mm margin.
- Printing at 100 % without fit-to-page gives a rectangle of 200 by 150 mm (measure with a ruler, within 0.5 mm).
- Exporting the same plan twice gives two identical files.

## Failure checks

- Choose a layout with no nails (a nailing area generated with a picture-dependent fill stores none): the command is disabled, and its help text says the layout has no nail.
- Generate nails on a new nailing area and do not save the project: the command is disabled, as the project has unsaved changes.
- Cancel the save dialog: no file is written, and the project is unchanged.
- Save to a read-only folder: the message gives the reason, what stayed unchanged and the next step.

## Positioning template

Open the Positioning page on a result. Export the template. The sheets show the nail numbers and the crosshair at the centre of the frame.
