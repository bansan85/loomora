# Feature Specification: Path Computation

**Feature Branch**: `006-path-computation`

**Created**: 2026-11-22

**Last updated**: 2026-11-25

**Status**: Draft

**Input**: User description: "Implement the path computation algorithm of spec 006 (the Start computation button of the Compute path page)"

## Scope

Spec 004 turned the Modern Windows prototype into a working application, but left the path computation algorithm disconnected: "Start computation" (with "Stop" and "Save computation") stays disabled, and a project gets its results from `.loomora` files produced elsewhere. Spec 005 connects the nail positioning algorithm and stores the computed nails as a nail layout of the frame. This feature connects the path computation: a person computes a string path for a prepared project, follows its progress, stops it when wanted, and saves it as a **result** that works like any other result (workshop, instructions, machine files, exports).

**Included**: the photographic computation (gradients and photographs, requirements §5.2) with the iterative greedy line search (§5.2, item 1), its inputs, its parameters, its progress, Stop and Save computation.

**Other UIs** (Legacy, Android, web, Linux, Apple, Windows MAUI) are outside the scope of this feature and of the proof of concept, which delivers the path computation on the Windows Modern UI only: the path computation is not available there and is listed as such in requirements §2.3 for each platform. They will be implemented in a later phase (owner decision of 2026-11-25).

**Not included (shown disabled with the reason, as spec 004 requires; never hidden):**

| Where | What stays disabled |
|---|---|
| Compute path | The "Algorithm" choices other than the greedy line search (least squares LSQR / NNLS, genetic and simulated annealing metaheuristics: requirements §5.2, items 2 and 3). The "Engine" choice GPU (requirements §3.6, planned) is shown disabled with its reason. |
| Compute path | The vector mode for solid shapes (hatching, triangulation, polygonal patterns, Eulerian path: §5.1). |
| Compute path | Multi-spool and multi-colour weaving, sequential and interleaved strategies (§7). |
| Supports | 3D frames and 3D supports (§3.6, planned). |
| Compute nails | Nail positioning stays as spec 005 defines it; this feature neither changes nor computes nails. |

## Clarifications

### Session 2026-11-22

- Q: Which backend targets must compile the path computation, besides Windows 11? → A: All backend targets: Windows 2000 (MinGW), macOS Mavericks (clang), Linux, Android, WebAssembly, iOS and recent macOS.
- Q: Must the computed steps be identical on every target, or only on each platform and toolchain? → A: On each platform and toolchain. Differences between targets are reported to the owner.
- Q: On macOS Mavericks, must the path computation only compile, or also pass its tests at run time? → A: Compile, and the unit tests run and pass in a Mavericks virtual machine. Performance is measured on the reference bench only.
- Q: Does the 10-second threshold of SC-001 also apply on the older targets (macOS Mavericks, Windows 2000), or only on the reference bench? → A: Only on the reference bench. Older targets are measured and reported without a threshold.
- Q: Which clang version must the C++11 port accept on macOS Mavericks? → A: clang 3.4 of Xcode 5.1 (shipped with Mavericks) with libc++. This is the floor: no C++14 or later language feature and no library function absent from that toolchain.
- Q: Must the C++11 port of Clipper2 give the same results as the official C++17 version on the test corpus? → A: Yes. The polygons and the vertex order are the same as in the official C++17 version; each coordinate may differ by up to 1 micrometre.
- Q: Should the C++11 port cover only the parts of Clipper2 the path computation uses, or the whole library? → A: The whole library, with the fewest possible changes to the upstream sources.
- Q: Which test corpus proves that the port matches the official version? → A: The official Clipper2 test suite plus the reference cases of the path computation.
- Q: When Clipper2 publishes a new version, is taking it over part of this specification? → A: No. The pinned version stays the reference here; each update is a separate specification that reuses the same test corpus.

### Session 2026-11-25

- Q: Which range has the contrast of the computation, and what does it do to the target image? → A: From -100 to 100, default 0, as stored in the project. 0 leaves the target unchanged; -100 turns it into an even mid-grey; +100 doubles the distance of each pixel from mid-grey (clamped to the full range).
- Q: Can a computation use several spools? → A: No. One spool per computation. "Start computation" is disabled, with the reason "Select one spool", when no spool or more than one is selected. Multi-spool weaving stays a later feature.
- Q: What happens when the spool is shorter than the maximum string length? → A: The run stops when the string reaches the spool's available length (stop reason: length limit). Nothing is refused, and the result records the length used.
- Q: Are the other user interfaces (Legacy, Android, web, Linux, Apple, Windows MAUI) part of this feature? → A: No. They will be implemented in a later phase; until then the path computation is shown as not available there and listed in requirements §2.3.
- Q: Is there a limit on the number of nails of a computation? → A: No fixed limit. The memory of the computer is the only limit: a computation that does not fit is refused with the memory message.
- Q: Which darkness rule applies to the target? → A: The rule of requirements §4.2: on a light support a dark string darkens, so darkness is 1 minus the luminance; on a dark support the target is inverted, once. Each support colour has its own test vectors.
- Q: Are the technical names of FR-020, FR-022 and FR-023 kept in the spec? → A: Yes, as requirements: the C++11 rule, the Clipper2 port and the Mavericks floor were decided by the owner. The two checklist items "No implementation details" stay unchecked as an accepted exception.
- Q: Must the computation apply the image adjustments of the image (brightness, contrast, gamma, blur, threshold, grayscale, invert, as stored in `compute.json`) to the target before the darkness rule? → A: Yes. The backend applies them when the job is created, as the editor does; the darkness rule of requirements §4.2 comes after. The automatic inversion for a dark support is applied once, in that rule. The `invert_mode` member is not read by this feature.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Compute a path and save it as a result (Priority: P1)

A person has a project with a frame, a nail layout, a processed image and a spool. They start the computation from the Compute path page, follow its progress, and save the result. The result then appears in the project's results, like a result loaded from a file.

**Why this priority**: it is the feature itself. Until it works, results can come only from files made elsewhere.

**Independent Test**: prepare a project with a circular frame, a 250-nail layout, a processed image and a spool; start a computation with a limit of 3,000 lines; wait for it to finish; save the result; save and close the project, reopen it; check that the result is listed, that every step follows the admissibility rules of FR-002, and that the workshop steps through it in the computed order.

**Acceptance Scenarios**:

1. **Given** a project whose inputs are valid, **When** the person presses "Start computation" and the computation stops by itself, **Then** the page shows the number of lines drawn, the string length used and the reason the computation stopped, and "Save computation" becomes available.
2. **Given** a finished computation, **When** the person presses "Save computation", **Then** a result is added to the project with its steps, its frame, layout, image, spool, parameters and thumbnail, and the project is marked as changed (it is written to the file by Save, as for any change).
3. **Given** a saved computed result, **When** the person opens the workshop, **Then** each step names the current nail, the next nail, the winding direction and the spool, in the order computed.
4. **Given** a running computation, **When** lines are added, **Then** the page shows the count of lines, the string length and the residual error shrinking with each line added, until the computation stops.

---

### User Story 2 - Know before starting what is missing (Priority: P1)

"Start computation" is enabled only when the inputs make a computation possible. Otherwise the page names what is missing or wrong.

**Why this priority**: without it, a person can start a computation that cannot run, or lose time on invalid values.

**Independent Test**: for each refusal case (no layout, too few nails, no processed image, 3D frame, light copy, invalid value, computation already running), open the Compute path page and check that "Start computation" is disabled with the matching reason, and that no computation starts through any control of the page.

**Acceptance Scenarios**:

1. **Given** a frame with no nail layout, or a layout with fewer than two nails, **When** the person opens the Compute path page, **Then** "Start computation" is disabled and the reason names the missing item.
2. **Given** no image, or an image without a processed target, **When** the person opens the page, **Then** "Start computation" is disabled and the reason says which image is missing.
3. **Given** a parameter edited to a value outside its allowed range, **When** the person leaves the field, **Then** the field shows the allowed range, the previous valid value is kept, and "Start computation" stays enabled only if all parameters are valid.
4. **Given** a light copy, or a 3D frame, **When** the person opens the page, **Then** "Start computation" is disabled with the reason of spec 004 (read-only light copy; 3D, planned).

---

### User Story 3 - Stop a computation and keep what it drew (Priority: P2)

A person sees that the path is good enough, or that it is taking too long, and stops the computation. The lines already drawn are kept, and the person decides whether to save them.

**Why this priority**: it gives the person control over a long computation, but the computation is useful without it.

**Independent Test**: start a computation on the reference project, press Stop after about 500 lines, check that the computation ends within one second, that the page shows 500-odd lines, that nothing is written to the project file until "Save computation" is pressed, and that the saved result holds exactly the lines shown.

**Acceptance Scenarios**:

1. **Given** a running computation, **When** the person presses "Stop", **Then** the computation ends within one second, the lines drawn so far are kept, and "Save computation" saves exactly those lines.
2. **Given** a stopped computation that has not been saved, **When** the person starts another computation, **Then** the application asks for confirmation before discarding the unsaved lines; cancel keeps them.
3. **Given** a running computation, **When** the person closes the application or the project, **Then** the application asks for confirmation; if the person confirms, the computation stops and nothing from it is saved.

---

### User Story 4 - Same inputs give the same result, and parameters are kept (Priority: P2)

A person computes again with the same project and parameters and expects the same path. The parameters used are kept with the result, so that the result can be explained and reproduced.

**Why this priority**: it makes results trustworthy and lets the test battery compare them, but a single good run is already useful.

**Independent Test**: compute the same project with the same parameters twice; compare the two sequences step by step; save a result in a full project and check that its parameters match the values shown when it was computed.

**Acceptance Scenarios**:

1. **Given** a project and parameters, **When** the person computes twice with the same inputs, **Then** the two sequences are identical, step by step.
2. **Given** a saved result in a full project, **When** the person opens its parameters, **Then** the values match those used for the computation, including the resolution level actually used.
3. **Given** a saved result, **When** the person changes the parameters on the page, **Then** the saved result keeps its original parameters and is not recomputed.

---

### Edge Cases

- No string can be drawn from the first nail (every other nail is blocked by an exclusion zone, the string thickness or the minimum step): the computation ends at once with the message "No string can be drawn with these nails and parameters"; nothing can be saved.
- The person stops before the first line is drawn: nothing can be saved, and the page says why (FR-017).
- The string length limit is reached before the line limit: the computation stops at the length limit and the reason says so.
- The line limit is reached before the string length limit: the computation stops at the line limit and the reason says so.
- No admissible segment reduces the residual error any more: the computation stops with the reason "no improvement".
- The memory of the computer is too small for the chosen resolution: the computation uses a lower resolution level automatically, says so before it runs, and stores the level actually used with the result.
- The memory is too small even for the lowest resolution level: nothing starts, the page says that there is not enough memory for this computation, and nothing is saved.
- Parameters are changed while a computation runs: the controls are read-only during the run; the new values apply to the next computation only.
- A second computation is requested while one runs: refused; only one computation runs at a time in the application.
- A frame, layout, image or spool is removed on another page while a computation runs: the dependents prompt of spec 004 asks for confirmation (FR-015); on confirmation the computation is stopped and nothing from it is saved.
- A saved result that depends on a layout or an image later removed: handled by spec 004 (listed and deleted only after confirmation).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: "Start computation" MUST run the photographic greedy line search on the frame, the nail layout, the processed target image and the spool chosen on the Compute path page, using the parameters stored in the project. The processed target image is the target of the image with its adjustments applied (see Assumptions).
- **FR-002**: The computation MUST draw only admissible segments. A segment joins two different nails of the layout; the two nails are at least the minimum step apart (requirements §3.4; the minimum step is the minimum distance of the layout, see Assumptions); the segment, widened by the string diameter, crosses no exclusion zone and no other nail; and the segment does not enter the inside of an inner contour (requirements §3.1).
- **FR-003**: Each step of the computed sequence MUST name the nail it leaves, the nail it reaches, the winding direction (clockwise or counter-clockwise, requirements §6.3) and the spool. The steps are stored in the order they were computed.
- **FR-004**: The first nail of the sequence is the first nail of the chosen layout, unless the person selects another nail on the page. A nail that is not in the chosen layout is refused.
- **FR-005**: The computation MUST stop at the first of these conditions: the number of lines reaches the line limit; the string used reaches the maximum string length; the residual error falls below the error threshold (a percentage of the error before the first line); no admissible segment reduces the residual error any more (safety stop).
- **FR-006**: While the computation runs, the page MUST show the number of lines drawn, the string length used, and the residual error (in percent of the error before the first line), updated as lines are added, and a Stop control.
- **FR-007**: "Stop" MUST end the computation within one second and keep the lines drawn so far. Nothing is written to the project until "Save computation" is pressed.
- **FR-008**: "Save computation" MUST add one result to the project, with its steps, its frame, layout, image and spool, its parameters (full project only, as spec 004 defines), the resolution level used, and a thumbnail of the drawn picture. The result has a name: non-empty, at most 256 bytes.
- **FR-009**: The saved result MUST be usable by the workshop, the instructions, the machine files and the exports exactly as a result loaded from a file (spec 004, User Story 5), and MUST NOT be recomputed when the project is opened or exported (spec 004, FR-016).
- **FR-010**: "Start computation" MUST be disabled, with the reason shown next to it, when a required input is missing (no layout, a layout with fewer than two nails, no image, no processed target, no spool or more than one spool), when a parameter is invalid, when the frame is 3D, when the project is a light copy, or when a computation is already running.
- **FR-011**: Every parameter (picture type, algorithm and its parameters, number of lines, maximum string length, error threshold, transparency, string diameter, contrast, resolution, engine, weaving strategy) MUST be validated before it is accepted. A value outside its allowed range MUST be refused with a message that states the allowed range, and the previous valid value MUST be kept.
- **FR-012**: The number of nails is not a separate parameter: the computation uses every nail of the chosen layout, and the page shows that count.
- **FR-013**: The resolution MUST default to one pixel per string diameter (requirements §6.1). The higher level (two pixels per string diameter) and the lower level (half a pixel per string diameter) MUST be selectable. If the memory is not enough for the chosen level, the computation MUST use a lower level, tell the person before it runs, and store the level actually used.
- **FR-014**: The same project and the same parameters MUST always produce the same sequence of steps on the same platform and toolchain. Differences between platforms or toolchains are reported to the owner.
- **FR-015**: Closing the application or the project, or removing the frame, layout, image or spool on another page, while a computation runs, MUST ask for confirmation. A confirmed action stops the computation and saves nothing from it.
- **FR-016**: The parameters MUST be read-only while a computation runs. A new value applies only to the next computation.
- **FR-017**: A computation that draws no line MUST NOT offer "Save computation", and the page MUST say why (no admissible segment, or stopped before the first line).
- **FR-018**: The "Algorithm" choice MUST offer the greedy line search only; the least-squares and metaheuristic algorithms and the vector picture type MUST be shown disabled with their reason. The "Engine" choice (auto, CPU, GPU) MUST run on the CPU in this feature: "auto" and "CPU" compute on the CPU, and "GPU" is shown disabled with its reason, as spec 004 requires.
- **FR-019**: Only one computation MUST run at a time in the application.
- **FR-020**: The path computation MUST compile and link on every backend target of the project, in C++11 only: Windows 2000 (MinGW), Linux, Android, WebAssembly, iOS and the latest macOS version run by the owner's virtual machine (still open: to be fixed in ADR 0027 at gate G5). A target that cannot build it blocks the merge (constitution, principle IX). The macOS Mavericks floor is refused for this spec (owner decision, 2026-11-27).
- **FR-021**: The unit tests of the path computation MUST run and pass with the reference vectors of FR-014 on each target of FR-020 where they can run; a target where they cannot run is recorded as not tested, with its reason. The macOS Mavericks test run is not required (refused for this spec, owner decision, 2026-11-27). Performance (SC-001) is not measured on these targets.
- **FR-022**: The polygon library of the path computation MUST be the C++11 port of Clipper2 from the owner's fork (bansan85/Clipper2), at a pinned commit. On the test corpus (the official Clipper2 test suite and the reference cases of the path computation), its results MUST match the official C++17 Clipper2 of the same upstream version: same polygons, same vertex order, each coordinate within 1 micrometre. Taking over a later upstream version is a separate specification that reuses this test corpus.
- **FR-023**: The port of Clipper2 covers the whole library and changes the upstream sources only where C++11 requires it (syntax, attributes, library calls). It MUST NOT change the algorithms, the integer coordinate type or the public interface used by the path computation.

### Key Entities *(include if feature involves data)*

- **Computation run**: state (ready, running, stopped, finished), lines drawn, string length used, residual error, resolution level used, reason of stop. Application data: it is kept in memory until saved as a result, never written to the project file on its own.
- **Result**: as spec 004 defines it (one frame, one layout, images, a spool selection, stored sequence of steps, thumbnail, parameters for full projects). This feature is the first way to create one inside the application.
- **Step**: one segment of the result: the nail it leaves, the nail it reaches, the winding direction and the spool.
- **Computation parameters**: the parameters of FR-011, stored in the project and kept with each saved result (full projects).
- **Nail layout**: as spec 002 and spec 005 define it. This feature reads it and never changes it.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On the reference test bench of the requirements (§15.1.2), a computation over a layout of 250 nails, at the standard resolution, of 3,000 lines or of the end of the search when it stops earlier, whichever comes first, finishes within 2 minutes (requirements §5.3). This threshold applies only to this bench; the other targets are measured and reported without a threshold. The 2-minute threshold replaces the earlier 10 seconds (decision of 2026-11-26, owner validation): the reference layout stops at 1,435 lines, and the current search takes about 60 seconds there.
- **SC-002**: In 100 % of the computed results of the test battery, every step satisfies the admissibility rules of FR-002, checked by an independent verification of the stored sequence.
- **SC-003**: In 100 % of the computed results, the workshop steps through the whole sequence and every export of spec 004 succeeds without error.
- **SC-004**: Two computations with the same project and parameters give identical sequences in 100 % of the repeated runs of the test battery, on each platform and toolchain.
- **SC-005**: On each reference test image, the residual error decreases with each line added, in 100 % of the runs.
- **SC-006**: Stop takes effect within one second in 100 % of the tests, and the saved result holds exactly the lines shown when Stop was pressed.
- **SC-007**: A person who knows the application can prepare a project with inputs and save a computed result, without help, in under 10 minutes (checked by hand, not by the test battery).

## Assumptions

- The only algorithm delivered is the iterative greedy line search of requirements §5.2 (priority P0). The least-squares and metaheuristic algorithms and the vector picture type are later features; their choices stay visible and disabled (FR-018).
- The minimum step between two nails of a segment is the minimum distance of the layout (`layouts.<lid>.min_distance_mm` in the official entry `compute.json`, ADR 0029: the single home of this value). Requirements §3.4 names the rule but no value; the owner may set another value later.
- The maximum string length is the page value, in metres. The string length of a run is capped by the spool's available length when that length is set: the run stops there (stop reason: length limit), and the result records the length actually used.
- The string diameter and transparency used by the computation are the page values; they start from the chosen spool's values.
- The computation works on one spool, that is one colour. Multi-spool and multi-colour weaving (requirements §7) is a later feature.
- Nail positions come from the chosen nail layout, however it was made (spec 005, spec 004 file, or any other source). The nail positioning algorithm is not part of this feature.
- The stopping criteria are those of FR-005; their order is set out in data-model.md. The default error threshold is 1 % of the error before the first line.
- The residual error is the squared difference between the target and the drawn picture, summed over the pixels of the mask; requirements §5.2 describes the step in words, and the exact measure is the one of the plan (research D1).
- The standard resolution, the higher and lower levels are those of requirements §6.1.
- The starting nail is the first nail of the layout unless the person selects another one (FR-004).
- Transparency (measured string opacity) is used as stored in the project; its effect on the target image follows requirements §4 and §3.5. Contrast is stored from -100 to 100, default 0; its effect is set out in the clarifications of 2026-11-25.
- The reference test images and the reference test project used by SC-001, SC-004 and SC-005 are supplied by the test battery of this feature; they are not part of the specification.
- Results are used as stored and are never recomputed on open or export (spec 004, FR-016).
- Determinism (FR-014) holds on each platform and toolchain. The same steps across the floor toolchains of the plan are checked; a difference is reported to the owner.
- The parameters are stored in the official entry `compute.json` (ADR 0029), with the member names and ranges of ADR 0025, 0026 and 0028 (`mode`, `line_count`, `strategy`, `engine`, and so on). The members this feature adds (`algorithm`, `max_length_m`, `error_threshold_pct`, `start_nail`) are decided by ADR 0026. Members this feature does not read (for example `fill_pattern`, `seed`, `compare_strategies`) are stored as the page sets them.
- There is no fixed limit on the number of nails; the memory of the computer is the only limit (FR-013, edge cases; decision of 2026-11-25). The memory estimate counts the canvas, the admissibility and the candidate heaps (upper bound). The allowed range of each parameter is the one of the page and of the project file (data-model.md, request table).
- The darkness of the target follows requirements §4.2: on a light support, darkness is 1 minus the luminance; on a dark support the target is inverted, once (decision of 2026-11-25). The image adjustments stored for the image in `compute.json` are applied to the target before this rule, as the editor applies them (decision of 2026-11-25).
- Dependencies: spec 002 (the `.loomora` format), spec 004 (project, Compute path page, results, read-only light copies, 3D rule), spec 005 (nail layouts), requirements §3.1, §3.4, §3.5, §5.2, §5.3, §6.1 to §6.3 and §10; the owner's Clipper2 fork (FR-022, FR-023) and nanoflann (ADR 0031, to be written).
