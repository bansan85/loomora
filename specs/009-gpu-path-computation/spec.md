# Feature Specification: GPU Path Computation

**Feature Branch**: `feat/gpu-compute` (worktree `../loomora-gpu-compute`)

**Created**: 2026-12-06

**Status**: Draft

**Input**: User description: "Now that the Compute path works on the CPU, implement the full GPU version (path computation, error computation, anything I forget?), in a dedicated worktree." Revised the same day: the whole iterative computation runs on the GPU, the preparation may stay on the CPU, results may differ from the CPU.

## Scope

Spec 006 delivered the path computation on the CPU only: the "Engine" choice of the Compute path page offers "GPU" but shows it disabled with its reason (006, FR-018). This feature makes "GPU" work. The iterative computation of the string path runs on the graphics processor, line after line, without the CPU in the loop. The CPU engine stays as the guaranteed fallback (requirements §2.4: two interchangeable engines, automatic selection, the person can force one).

**What runs on the GPU** (the iterative process of spec 006, one iteration per line of string):

| Stage | What the GPU does |
|---|---|
| Candidate geometry | For the current nail, builds every candidate segment to the other nails: tangent points, tangent length, arc around the current nail. |
| String budget | Checks which candidates fit in the string left. |
| Gain evaluation | Evaluates the error reduction of every candidate in parallel. |
| Selection | Picks the best candidate and records the step. |
| Residual update | Subtracts the string layer of the chosen line from the residual picture. |
| Error and stop conditions | Updates the residual error, checks the stop conditions of spec 006 and ends the loop. |

**What stays on the CPU** (all preparation, plus control):

- Everything done before the first line: the admissibility table, the image adjustments, the target picture, the mask, the spool and the parameters. The CPU sends the results to the GPU once.
- The control of the run: starting, Stop, progress display, Save computation.
- The drawing of the preview and of the thumbnail from the recorded steps, as in spec 006.

**Included**: the "GPU" and "Auto" choices of the Engine control working end to end on the Windows Modern UI, the automatic fallback to the CPU, and the comparison of the two engines.

**Not included**:

| What | Why |
|---|---|
| Moving the preparation stages to the GPU | Not needed: the owner's priority is the iterative loop. A later feature may move them. |
| Other algorithms (least squares, metaheuristics), vector mode, multi-spool | Still later features, as in spec 006. |
| Nail positioning (spec 005, singular points of spec 008) | A different computation. It stays on the CPU. |
| Other UIs (Legacy, Android, web, Linux, Apple, Windows MAUI) | Outside the proof of concept (as spec 006). The GPU engine is listed as not available there in requirements §2.3 and they keep the CPU engine. |
| Saving the state of an interrupted computation | Requirements §2.4: an interrupted computation restarts. |

## Clarifications

### Session 2026-12-06

- Q: Must the computation survive the loss of the graphics processor during a run (driver reset, device removed)? → A: No. The case is improbable, so it is not a requirement of this feature. A failure at start is still handled (FR-008).
- Q: Must the GPU engine give exactly the same sequence as the CPU engine? → A: No. The geometry and the string budget are computed on the GPU too, so results may differ. Differences are measured and reported to the owner, who decides afterwards whether a tolerance is needed.
- Q: Which stages must run on the GPU? → A: Only the iterative computation of the path. The preparation stages may stay on the CPU.
- Q: Which graphics technology? → A: Direct3D 12 only. The application is WinUI 3, so it runs only on Windows 10 and 11, which have Direct3D 12. A computer whose graphics card has no Direct3D 12 uses the CPU. No other graphics technology is used.
- Q: May the CPU exchange data with the GPU after each line? → A: No. The loop runs on the GPU. The CPU talks to it only once per batch of lines, for the progress and for Stop.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Compute on the GPU and get a good path, faster (Priority: P1)

A person with a supported graphics processor chooses "GPU" (or leaves "Auto") on the Compute path page, starts the computation and gets a valid path of the same quality as on the CPU, in much less time.

**Why this priority**: it is the feature. The speed-up is the only reason to have a second engine, and a valid path of the same quality is what makes it trustworthy.

**Independent Test**: on the reference project (circular frame, 250 nails, processed image, one spool), compute once with "CPU" and once with "GPU", then compare the two times, the two final errors and the two sequences.

**Acceptance Scenarios**:

1. **Given** a project whose inputs are valid and a usable graphics processor, **When** the person chooses "GPU" and presses "Start computation", **Then** the computation runs on the GPU, the page shows the lines, the string length and the residual error as for the CPU, and "Save computation" works as in spec 006.
2. **Given** the same project and parameters, **When** it is computed on the CPU and on the GPU, **Then** both results are valid (every step admissible, the residual error decreasing with each line), and the comparison report (User Story 4) lists, for each engine, the lines, the stop reason and the final error, and the first differing step if the sequences differ.
3. **Given** a computation saved after a GPU run, **When** the person opens the project later, the workshop or an export, **Then** the result behaves exactly like a CPU result.
4. **Given** the engine "Auto" and a usable graphics processor, **When** the computation starts, **Then** it runs on the GPU and the page says which engine is used.

---

### User Story 2 - Always have a working computation, with or without a GPU (Priority: P1)

A person without a usable graphics processor (old computer, remote session, driver too old, not enough video memory) still computes. The application picks the CPU by itself and says so. A person who forces "GPU" on such a computer is told why it cannot run.

**Why this priority**: the CPU engine is mandatory everywhere (requirements §2.4). The GPU engine must never make a computation impossible.

**Independent Test**: run the computation on a machine without a usable GPU (or with the GPU disabled for the test), with "Auto", "CPU" and "GPU" in turn.

**Acceptance Scenarios**:

1. **Given** no usable graphics processor, **When** the person opens the Compute path page, **Then** "GPU" is disabled with the reason, "Auto" and "CPU" are enabled, and the page says that the CPU will be used.
2. **Given** "Auto" and no usable graphics processor, **When** the person starts a computation, **Then** it runs on the CPU and the result is the one spec 006 gives.
3. **Given** a usable graphics processor that does not have enough video memory for the chosen resolution, **When** the person starts with "Auto", **Then** the computation goes on the CPU at the same resolution (FR-009) and the page tells that choice and why.

---

### User Story 3 - Stop, progress and errors behave as on the CPU (Priority: P2)

Everything the person relies on in spec 006 works the same on the GPU: progress while it runs, Stop within one second, parameters read-only during the run, one computation at a time, confirmation before closing.

**Why this priority**: a faster engine that behaves differently would be a regression in use.

**Independent Test**: start a GPU computation on the reference project, press Stop after about 500 lines, check the delay and that the saved result holds exactly the lines shown.

**Acceptance Scenarios**:

1. **Given** a running GPU computation, **When** the person presses "Stop", **Then** it ends within one second, the lines drawn so far are kept and "Save computation" saves exactly those lines.
2. **Given** a running GPU computation, **When** the person closes the application or the project, **Then** the confirmation of spec 006 FR-015 is asked and the GPU work is released when the computation stops.
3. **Given** every stop condition of 006 FR-005 (line limit, length limit, error threshold, no improvement), **When** each one is reached on the GPU, **Then** the computation stops with that reason.

---

### User Story 4 - Know which engine ran and see how the engines differ (Priority: P2)

The page and the saved result say which engine computed the path. A comparison battery runs both engines on a corpus of projects and reports the differences, so that the owner can judge them.

**Why this priority**: results may differ (Clarifications), so the differences must be visible, measured and kept under review.

**Independent Test**: run the comparison battery and read its report: one line per project with the two engines' times, lines and final errors, and "identical" or the first differing step.

**Acceptance Scenarios**:

1. **Given** a finished computation, **When** the person looks at the page, **Then** it shows the engine used ("CPU" or "GPU", and the graphics processor name for the GPU) and the time taken.
2. **Given** a saved result, **When** the person opens its parameters, **Then** the engine requested and the engine actually used are both shown.
3. **Given** the test corpus (reference project, light and dark supports, several nail counts, the three resolution levels, one spool), **When** the battery runs, **Then** it reports for each project whether the sequences are identical, and otherwise the first differing step and the difference of the final errors.

---

### Edge Cases

- Two or more graphics processors (laptop with integrated and discrete GPU): the application uses the high-performance one and shows its name. Choosing another one is not part of this feature.
- Very small computations (few nails, small picture): the GPU can be slower than the CPU because of start-up cost. "Auto" may choose the CPU below a size where the GPU does not pay off, and says so. "GPU" forced always uses the GPU.
- Ties between candidate segments with the same gain: resolved by a fixed rule (larger gain, then smaller nail index, then clockwise first), the rule of the CPU engine.
- Video memory too small even for the lowest resolution level: GPU refused with the memory reason, "Auto" falls back to the CPU.
- Computation already running on the GPU, second computation requested: refused, as spec 006 FR-019.
- Light copy, 3D frame, missing inputs: "Start computation" is disabled with the reasons of spec 006, whatever the engine.
- Run in a remote or virtual session with no GPU: handled as "no usable graphics processor".
- Windows ARM64 and Windows x64: both must work. Targets without a GPU engine keep the CPU engine and the "GPU" choice is disabled there with its reason.

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: The Engine choice MUST offer "Auto", "CPU" and "GPU". "GPU" MUST be enabled when a usable graphics processor is detected and disabled, with its reason, otherwise.
- **FR-002**: With "GPU", every stage of the "What runs on the GPU" table MUST run on the graphics processor, for every line of the computation. The preparation stages and the control stay on the CPU (Scope).
- **FR-003**: With "CPU", the computation MUST be the one of spec 006, unchanged.
- **FR-004**: With "Auto", the computation MUST use the GPU when it is usable and worth using, and the CPU otherwise. The page MUST say, before the run and after it, which engine is used and why.
- **FR-005**: The GPU engine MUST implement the algorithm and the stop conditions of spec 006. Its sequence MAY differ from the CPU sequence. Every GPU sequence MUST satisfy the admissibility rules of spec 006 FR-002, and its residual error MUST decrease with each line. The residual error is the sum of the squared residuals of spec 006 (research D1 of that spec). The error percentage shown on the page is the transmittance error and is not required to decrease with each line.
- **FR-006**: The loop over the lines MUST run on the GPU without the CPU waiting for the GPU after each line. The CPU MUST exchange with the GPU once per batch of lines, for the progress and for Stop. The batch MUST be sized so that the progress is shown at least every 250 ms and Stop takes effect within one second.
- **FR-007**: Two GPU runs with the same inputs on the same machine and driver MUST give identical sequences.
- **FR-008**: The progress (lines, string length, residual error), Stop (within one second), read-only parameters, one-computation-at-a-time rule, close confirmation and Save computation MUST behave as in spec 006 (FR-006, FR-007, FR-015, FR-016, FR-017, FR-019).
- **FR-009**: When the GPU cannot be used (no graphics processor, driver too old, error at start), the computation MUST fall back to the CPU with "Auto", and MUST be refused with a clear reason with a forced "GPU". No computation is started on a half-initialised GPU. When video memory is not enough for the chosen resolution level, "Auto" MUST fall back to the CPU, not to a lower resolution level, so that the resolution does not depend on the engine. A forced "GPU" MUST be refused with the memory reason. The result MUST store the resolution level actually used (006 FR-013).
- **FR-010**: The saved result MUST record the engine requested and the engine used (with the graphics processor name when the GPU ran), in the full-project parameters. A light copy keeps its current content.
- **FR-011**: The page MUST show the engine used, the graphics processor name when relevant, and the computation time, after the run.
- **FR-012**: The GPU engine MUST NOT change the project file format for projects that never use it: a project computed on the CPU is unchanged, and a project saved after a GPU run stays readable by an application without GPU support (the engine fields are ignored there, never an error).
- **FR-013**: The GPU engine MUST be compiled for the Windows Modern UI targets (x64 and ARM64) and available on x64. Its use on ARM64 is not verified in this feature (no ARM64 run target yet, as for the rest of the ARM64 build). Every other target keeps building and passing its tests without the GPU engine, the "GPU" choice is disabled there with its reason, and the engine is listed as not available in requirements §2.3 for each of them.
- **FR-014**: Every fallback to the CPU (no GPU, driver too old, memory) MUST be declared in the fallbacks list with the platforms that take it (project rule, FR-021 of spec 001), and MUST apply only to the case at fault.
- **FR-015**: The test battery MUST check every GPU result against the admissibility rules, MUST compare the two engines on a corpus that includes the reference project, light and dark supports, several nail counts and the three resolution levels, and MUST report the differences (Scope, User Story 4). It MUST include the stop conditions, Stop, and the no-GPU, driver-too-old and not-enough-memory paths. These tests run on machines without a GPU too, where the GPU-dependent ones are reported as not run, with the reason, never as passed.
- **FR-016**: The backend C API MUST stay additive: no change of the ABI version, no C++ type and no exception in the header. The UI holds no computation logic: it only chooses the engine and shows what the backend reports (constitution II).
- **FR-017**: A computation on any engine MUST leave no GPU resource allocated after it ends, is stopped, fails, or the application closes.

### Key Entities

- **Engine**: the means that runs a computation: CPU or GPU. Chosen by the person (Auto, CPU, GPU), resolved by the application to the engine actually used.
- **GPU capability report**: what the application knows about the graphics processor: usable or not, name, available video memory, the reason when unusable. Used to enable the choice and to explain fallbacks.
- **Computation run** (spec 006): gains the engine used, the graphics processor name, and the time taken.
- **Result** (spec 004, 006): gains the engine requested and the engine used in its parameters (full projects).
- **Engine comparison report**: the output of the test battery, one line per project: both engines' times, lines and final errors, and "identical" or the first differing step.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On the reference test bench (requirements §15.1.2) with a usable graphics processor, the reference computation (250 nails, standard resolution, up to 3,000 lines, which stops at 1,435 lines on the CPU) finishes at least 5 times faster on the GPU than on the CPU. The factor is a first target, to be confirmed or set by measurement in the plan.
- **SC-002**: In 100 % of the projects of the comparison corpus, the GPU result is valid (every step admissible, the residual error decreasing with each line) and the comparison report is complete. This feature sets no threshold on the difference between the engines: the owner reads the first report and may set one.
- **SC-003**: Every result computed on the GPU passes the same verification as a CPU result (spec 006 SC-002 and SC-003): all steps admissible, workshop and exports succeed.
- **SC-004**: Stop takes effect within one second in 100 % of the GPU tests, and the saved result holds exactly the lines shown (spec 006 SC-006).
- **SC-005**: On a machine with no usable graphics processor, a person can compute a path with "Auto" with no error and no extra step, in 100 % of the tests, and sees which engine ran.
- **SC-006**: In the failure tests (not enough video memory, driver too old, error at start), the application neither crashes nor freezes and the person gets a clear reason, in 100 % of the cases.
- **SC-007**: On the reference computation on a hardware GPU, the CPU waits for the GPU at most once per 10 lines.
- **SC-008**: A person can tell from the page, in under 10 seconds and without help, which engine ran a computation and why (checked by hand, not by the test battery).

## Assumptions

- The goal of the GPU engine is speed. It follows the same algorithm and the same stop conditions as spec 006, with the geometry in floating point on the GPU, so its sequence can differ from the CPU sequence (Clarifications). A large difference in quality is a defect of the GPU engine, reported to the owner and not accepted silently.
- Requirements §2.4 fixes the intent (two interchangeable engines, automatic selection, forced choice, CPU as guaranteed fallback). The technology of the GPU engine and its shader language are chosen in the plan, in line with the project's single C++11 backend rule (constitution I) and with the target list of FR-013. The planned library names in the requirements are historic (reading note of requirements §1).
- The proof of concept delivers the GPU engine on the Windows Modern UI only, as spec 006 did for the path computation. The other platforms are later.
- "Usable graphics processor" means one that supports what the engine needs. The minimum is decided in the plan and listed in the fallbacks.
- "Worth using" for "Auto" (Edge Cases) is a size threshold set by measurement in the plan. It starts at "always GPU when usable" if no useful threshold is found.
- The preparation (admissibility, image adjustments, target, mask) and the nail positioning of spec 005 stay on the CPU.
- The reference project, the comparison corpus and the reference test bench are supplied by the test battery of this feature. They are not part of the specification.
- Development follows the project's TDD rule: tests are written first (iterations 1 and 2 of the tasks) and run in the last two iterations, by the owner's instruction of 2026-12-06.
