# Contract: Nails page (WinUI 3, Modern UI)

**Scope**: what the Nails page shows and how it is driven. The page holds no rule of placement or storage (constitution II): availability, refusals and storage come from the core (`contracts/nails-format.md`).

## 1. Place in the navigation

- One entry **Nails** in the Computation part, replacing **Nail layouts**, **Composition** and **Compute nails** (`Navigation.cs`, `ShellWindow.xaml`).
- Automation id prefix: `nails.` (`tests/ui/automation-ids.md`). The prefixes `layouts.`, `composition.` and `computenails.` are removed in the same change.

## 2. Screens

| Screen | Content |
|---|---|
| List | Compositions (name, support, zone, picture, fill, storage badge). Zones (name, support, offset, number of compositions using it). New item. |
| Wizard | Five steps as below, with the stage on every step. Back, Next, and the summary line. |

## 3. Wizard steps

| # | Label | Controls | Source of the rule |
|---|---|---|---|
| 1 | Source | Support (A, B). Zone (a stored zone of the support, or new). Picture (photograph, solid shapes, none). | Frame and layout entries. Picture type from the Images page, read only. |
| 2 | Zone and picture | For a new zone: shape, width (or diameter), height, offset x and y. For a stored zone: read only. Brightness of the picture when a picture is chosen. | Zone members (`contracts/nails-format.md`, section 3). |
| 3 | Fill | Six fills, each with its storage badge and, when disabled, its reason. Parameters of the chosen fill only. | Availability from the core (section 2 of `nails-format.md`). |
| 4 | Options | Number of nails (5 to 100,000), nail diameter, minimum distance. | Ranges from the core check. |
| 5 | Generate | Summary, storage note of the fill, Generate nails, Save. | Storage rule of `nails-format.md`, section 1. |

## 4. Storage badge

| Fill | Badge | Storage note shown in step 5 |
|---|---|---|
| outline, grid | **Stored in the zone** (shared) | The nails are stored in the zone and shared by every composition that uses it. |
| edge, density, motif, mesh with contours | **Recomputed on use** | The nails are recomputed when needed. Nothing is stored. The same inputs give the same nails. |

## 5. Behaviour rules

- A change of support resets the zone to a new zone.
- A change of picture to one that does not allow the chosen fill resets the fill to outline, and says so on the page.
- Generate nails shows the run report (placed, missing, reason). For a picture-dependent fill, the nails stay in memory.
- Save writes only what `nails-format.md` allows. A refused save shows the core's reason beside the button.

## 6. Accessibility

- Each control has an accessible name. A disabled fill has its reason as help text, read by the screen reader.
- The step rail is reachable with the keyboard, in the order of the steps (FR-002).

## 7. Compatibility

- The page does not read the nails of a picture-dependent fill from a layout (ADR 0044, point 6).
- Files written before this change open when they pass `nails-format.md`. Others show their validation report.
