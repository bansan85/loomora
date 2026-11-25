# Spec 005: algorithm flow of the nail generation

This document describes the computation path of each option of the Compute nails page, from [spec.md](spec.md) and [research.md](research.md). The R numbers (R5, R6, …) refer to `research.md`.

**Status**: this flow is a **recommendation, not a binding requirement**. An implementation may follow another order of steps, provided it meets the functional requirements (FR) and the success criteria (SC) of the spec.

**Legend**
- ⚠: point still to confirm at the spike (see "Points to confirm" at the end). Two remain: the minimum angle value and Triangle's callback name.
- Diamonds are decisions; rectangles are processing steps.
- The diagrams are Mermaid; they render in any Markdown viewer that supports Mermaid (GitHub, VS Code with an extension).

---

## 1. Overview

Every generation takes the same input and then follows one of the four placements. Each placement ends with the same finalisation step (section 9).

```mermaid
flowchart TD
    A["Generate nails button"] --> B{"Parameters valid?<br/>(FR-002, data-model section 1)"}
    B -- "no" --> E1["Message naming the field<br/>no computation, no layout"]
    B -- "yes" --> C["Input: outline, exclusions,<br/>adjusted picture as luminance, parameters"]
    C --> D{"Placement?"}
    D -- "outline" --> O["Evenly along the outline<br/>section 3"]
    D -- "edge" --> G["Strong edges of the picture<br/>section 4"]
    D -- "density" --> Dn["Denser where darker<br/>section 5"]
    D -- "mesh" --> M{"Structure?"}
    M -- "adaptive_grid" --> MA["Adaptive grid<br/>section 6"]
    M -- "delaunay_triangulation" --> MD["Delaunay mesh refined by Triangle<br/>section 7"]
    O --> F["Common finalisation<br/>section 9"]
    G --> F
    Dn --> F
    MA --> F
    MD --> F
```

## 2. Interface and computation sequence

The computation runs on a worker thread. A stop request is signalled by the progress function, which returns a non-zero value.

```mermaid
sequenceDiagram
    participant U as User
    participant P as Compute nails page
    participant W as Worker thread
    participant B as Placement backend
    participant E as Project editor

    U->>P: Generate nails
    P->>B: parameter check
    alt invalid parameters
        B-->>P: LOOMORA_ERR_INVALID_ITEM + field name
        P-->>U: message naming the field, nothing created
    else valid parameters
        P->>W: start loomora_placement_run
        W->>B: computation (input, progress function)
        loop every 1,000 attempts
            B-->>W: progress (done, total)
            W-->>P: progress bar
        end
        alt stop requested
            P->>B: the progress function returns a non-zero value
            B-->>W: LOOMORA_ERR_CANCELLED, no result
            W-->>P: "Stopped. No nail created."
        else computation finished
            B-->>W: handle and report
            W->>B: read nails and report
            W->>E: loomora_editor_add_layout(name, nails)
            E-->>P: layout created, project modified
        end
    end
```

---

## 3. Option "Evenly along the outline"

Placement without a picture. Nails are at equal distance along the outline, and along the exclusion contours when that box is ticked. Reference: R5.

```mermaid
flowchart TD
    A["Chosen contours:<br/>outer, exclusions if ticked"] --> B["Length L of each contour"]
    B --> C["Share of the count n between contours<br/>proportional to L, largest remainder"]
    C --> D["Cap per contour:<br/>n_z = min(n_z, floor(L_z / d_min))"]
    D --> E["Nail k at arc length (k + 0.5) · L_z / n_z<br/>from the first vertex"]
    E --> F["Position by interpolation<br/>on the segment"]
    F --> G{"Euclidean distance ≥ d_min<br/>to every accepted nail?"}
    G -- "yes" --> H["Nail accepted<br/>rounded to 0.001 mm"]
    G -- "no" --> I["Nail dropped<br/>reason: min_distance"]
    H --> J{"Nails left?"}
    I --> J
    J -- "yes" --> E
    J -- "no" --> K["Output: kind 1 (outer)<br/>or kind 2 (exclusion)"]
```

---

## 4. Option "Along the strong edges of the image"

Edges are detected on the adjusted picture. Nails sit on the contour, with more of them where strong edges reach the contour. Reference: R6. No random draw: the seed is not used.

```mermaid
flowchart TD
    A["Adjusted picture<br/>8-bit luminance"] --> B["Separable Gaussian blur<br/>[1 4 6 4 1], shift 8"]
    B --> C["Sobel gradients gx, gy"]
    C --> D["Edge strength m = min(255, (abs(gx) + abs(gy)) >> 2)"]
    D --> E{"Detector?"}
    E -- "sobel" --> VS{"low ≤ high?"}
    VS -- "no" --> X
    VS -- "yes" --> S["Weight = m if m ≥ 16, else 0<br/>thresholds not used"]
    E -- "canny" --> V{"low ≤ high?"}
    V -- "no" --> X["Refused: field edge.high_threshold<br/>no computation"]
    V -- "yes" --> NM["Non-maximum suppression<br/>4 sectors, integer comparisons"]
    NM --> HY["Hysteresis: strong if m ≥ high,<br/>weak if m ≥ low and linked to a strong one"]
    HY --> W["Weight = m on the retained edges"]
    S --> P["Contour sampled every 0.25 mm<br/>w(s) = max of m within 2 px"]
    W --> P
    P --> Q["Mass ρe(s) = 0.1 + w(s)/255"]
    Q --> R["Nail k at the quantile (k + 0.5)/n<br/>of the cumulated mass"]
    R --> T["Distance check d_min<br/>then finalisation"]
```

---

## 5. Option "Denser where the image is darker"

### 5a. Density field shared by the three methods

```mermaid
flowchart TD
    A["Adjusted picture"] --> B["Darkness d = 1 − Y/255"]
    B --> C["Working grid ≤ 1024 px<br/>(box filter)"]
    C --> D["ρ(p) = (1 − s) + s · d(p)<br/>s = density / 100, floor 0.02"]
    D --> E{"ρ zero everywhere?<br/>(white picture at 100 %)"}
    E -- "yes" --> F["ρ = 1 everywhere<br/>reason: no_detail"]
    E -- "no" --> G["Field kept"]
    F --> H{"Method?"}
    G --> H
```

### 5b. The three interior methods

```mermaid
flowchart TD
    H{"Method?"} -- "blue_noise" --> BN["Best candidate (R7)<br/>16 draws following ρ by inverse CDF"]
    BN --> BN2["Candidate rejected if closer than d_min to a nail"]
    BN2 --> BN3["Among the survivors,<br/>keep the one farthest from its nearest nail"]
    H -- "poisson_disk_sampling" --> PO["Bridson with variable radius (R7)<br/>r(p) = d_min · clamp(√(ρmax / ρ), 1, 4)<br/>30 candidates per active nail"]
    H -- "voronoi_halftoning" --> VO["N sites drawn following ρ<br/>Lloyd 10 iterations weighted by ρ<br/>nearest site found through the grid"]
    VO --> VD["Conflicting sites dropped<br/>in index order<br/>reason: min_distance"]
    VD --> OUT["Interior nails"]
    BN3 --> ACC{"Requested count reached?"}
    PO --> ACC
    ACC -- "yes" --> OUT
    ACC -- "no" --> ECH{"50 consecutive failures?"}
    ECH -- "no" --> TIR["Next draw"]
    TIR --> H
    ECH -- "yes" --> NR["Stop, reason: no_room"]
    NR --> OUT
```

### 5c. Contours selected in the density placement

```mermaid
flowchart LR
    A["Selected contour"] --> B["Quantiles of ρ along the contour<br/>(same method as edges)"]
    B --> C["Contour nails"]
    D["Selected interior"] --> E["Interior nails (5b)"]
    C --> F["Share of n between zones<br/>by mass: ∫ρ ds or Σ ρ · area,<br/>largest remainder"]
    E --> F
```

---

## 6. Option "Adaptive grid"

A square grid of step `s` over the bounding box of the frame. A cell is split into four when its mean edge strength exceeds 16. Reference: R8.

```mermaid
flowchart TD
    A["Square grid of step s<br/>over the frame bounding box"] --> B["Mean edge strength m̄ per cell"]
    B --> C{"m̄ > 16?"}
    C -- "yes" --> D["Cell split into four<br/>(step s/2)"]
    C -- "no" --> E["Cell kept"]
    D --> F["Cell vertices"]
    E --> F
    F --> G["Duplicates removed"]
    G --> H{"Vertex inside the support<br/>and outside the exclusions?"}
    H -- "no" --> X["Vertex dropped"]
    H -- "yes" --> I["Candidate nail"]
    I --> J{"Count ≤ requested?"}
    J -- "no" --> K["Step s increased by 2 %<br/>new pass"]
    K --> A
    J -- "yes" --> L{"Distance ≥ d_min<br/>(row by row order)?"}
    L -- "no" --> M["Vertex dropped<br/>reason: min_distance"]
    L -- "yes" --> N["Output: kind 3"]
    M --> N
```

---

## 7. Option "Delaunay triangulation" (refined by Triangle)

The triangles are an intermediate: only the final vertices are nails. Reference: R8 and R15. Library: Triangle, downloaded at build time.

```mermaid
flowchart TD
    A["Initial points by Poisson disk, spacing s<br/>outside the exclusions (R8)"] --> B["Initial Delaunay triangulation<br/>(Triangle, C, 2D)"]
    B --> C["Target size h(p) = s / √ρ(p), cap 4 s"]
    C --> D{"Triangle to refine?<br/>edge > h(p) or minimum angle < 20° ⚠"}
    D -- "yes" --> E["Insert the circumcentre<br/>size criterion supplied by callback (T002)"]
    E --> B2["Retriangulation"]
    B2 --> D
    D -- "no" --> F["Vertices = candidate nails<br/>triangles not kept"]
    F --> G{"Count ≤ requested?"}
    G -- "no" --> H["Step s increased by 2 %<br/>new pass"]
    H --> A
    G -- "yes" --> I{"No edge shorter than s<br/>(FR-011)"}
    I -- "no" --> IX["Vertex dropped<br/>reason: min_distance"]
    I -- "yes" --> J["Output: kind 3"]
    IX --> J
```

Triangle link: the size callback and the error path must be checked before the code (spike T002 and T003 in `tasks.md`). No copy of Triangle is stored in the repository.

---

## 8. Share and caps (common rule)

Rule used for every zone and every contour. Reference: R5, R7.

```mermaid
flowchart LR
    A["Mass of each zone<br/>contour: ∫ρ ds (or length if ρ = 1)<br/>interior: Σ ρ · area"] --> B["Quota = n × mass / total mass"]
    B --> C["Integer part, then the remainders<br/>in decreasing order, ties by index"]
    C --> D["Cap per zone:<br/>floor(L / d_min) for a contour<br/>interior: no numeric cap, stop rule gives no_room<br/>leftover nails not moved to another zone"]
    D --> E["Number of nails per zone"]
```

---

## 9. Common finalisation

```mermaid
flowchart TD
    A["Nails in millimetres"] --> B["Rounded to 0.001 mm<br/>before any distance check"]
    B --> C["loomora_nail records<br/>id from 1 to N, kind 1, 2 or 3, flags 0"]
    C --> D["JSON report<br/>requested, placed, reason,<br/>effective_spacing_mm, placed_per_zone"]
    D --> E["Layout created:<br/>name = computed_name, same frame"]
    E --> F["min_distance_mm and nail_diameter_mm copied<br/>into the layouts entry of compute.json for the new layout"]
    F --> G["Project modified; written on save"]
```

---

## 10. Summary table of the options

| Option | Picture required | Random (seed) | Allowed zones | Possible reasons | Reference |
|---|---|---|---|---|---|
| Evenly along the outline | no | no | Outer, exclusions | `no_zone`, `min_distance` | R5, section 3 |
| Along the strong edges | yes | no | Outer, exclusions | `no_edge`, `min_distance` | R6, section 4 |
| Denser where darker, blue noise | yes | yes | Outer, exclusions, interior | `no_detail`, `no_room`, `min_distance` | R7, sections 5a, 5b, 5c |
| Denser where darker, Poisson | yes | yes | Outer, exclusions, interior | `no_detail`, `no_room`, `min_distance` | R7, sections 5a, 5b, 5c |
| Denser where darker, Voronoi | yes | yes | Outer, exclusions, interior | `no_detail`, `min_distance` | R7, sections 5a, 5b, 5c |
| Mesh, adaptive grid | yes | no | Interior only | `min_distance`, `no_room` | R8, section 6 |
| Mesh, Delaunay | yes | yes | Interior only | `min_distance` | R8, R15, section 7 |

**Libraries.** Sections 3, 4, 5 and 6 use no external library: the outline walk, the Gaussian, Sobel, Canny and hysteresis, the three samplers, the Lloyd relaxation (nearest site through the spatial grid) and the adaptive grid are all written in the backend. Only section 7 (Delaunay refinement) uses Triangle.

---

## Points to confirm (status after the owner's request of 2026-11-22)

1. **Sampling method of the initial points** (section 7): settled. Poisson disk (Bridson), constant radius `s`, over the support minus the exclusions (research R8).
2. **Minimum angle of the refinement** (section 7): 20° (research R8). To confirm at the spike (T002), because the value is the usual one of Triangle's `-q` option, not yet checked in its source.
3. **Minimum edge length** (section 7): settled by FR-011 ("No edge of the triangulation is shorter than the grid spacing"). A vertex that would break it is dropped and counted with reason `min_distance` (decision of 2026-11-22).
4. **Exact name of Triangle's size callback** and behaviour of its error path: to verify in the spike (T002, T003).
5. **Cap per zone in the density placement** (section 8): settled. A contour is capped at `floor(L / d_min)`; the interior has no numeric cap and ends with reason `no_room`; nails left over by a zone are not moved to another zone (research R7).
