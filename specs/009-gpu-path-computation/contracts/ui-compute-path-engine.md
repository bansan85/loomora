# Contract: Compute path page, engine control (WinUI 3)

Additive to `docs/implementation/specs/006-path-computation/contracts/ui-compute-path.md`. The page holds no computation rule (constitution II). It shows what the backend reports.

## Engine control

| Item | State |
|---|---|
| `Auto` | Always enabled. Default. |
| `CPU` | Always enabled. |
| `GPU` | Enabled when `loomora_path_gpu_info` says `usable`. Otherwise disabled and the report's `reason` is its tooltip and the text under the control. |

- When the page opens, it calls `loomora_path_gpu_info(0, ...)` on a worker thread. Until the answer comes, `GPU` is disabled with the text "Checking the graphics card...".
- The three items keep the `AutomationId` pattern of the page (`compute.engine-combo`), and `EngineText` (`compute.engine-text`) is the live region of the page.

## Text before the run (`EngineText`)

| Engine requested | GPU usable | Text |
|---|---|---|
| Auto | yes | `Engine: GPU (<adapter>, <api>).` |
| Auto | no | `Engine: CPU. <reason>` |
| CPU | any | `Engine: CPU.` |
| GPU | yes | `Engine: GPU (<adapter>, <api>).` |
| GPU | no | Not selectable. |

`<api>` is `Direct3D 12` or `Direct3D 11`. The person does not choose it.

## Text after the run

`Engine: <GPU (adapter, api) or CPU>, <time>.` The time is `elapsed_ms` of `loomora_path_job_engine`, shown in seconds with one decimal below one minute, else minutes and seconds. For Auto on the CPU the reason follows.

## Failure at Start

A `LOOMORA_ERR_INVALID_ITEM` or `LOOMORA_ERR_NO_MEMORY` whose message starts with `engine: ` is shown under the engine control. "Start computation" stays enabled when another engine would work. Nothing starts.

## Saved result

The result's parameters view shows `Engine requested` and `Engine used` (with the adapter name and the Direct3D version for the GPU), read from the settings object.

## Automation

New automation ids: `compute.engine-text` keeps its id, content changes. No other id is added. The UI scenarios generator (`tools/gen_ui_scenarios.py`) gets four engine cases: GPU usable, GPU unusable, Auto on CPU, forced GPU refused.
