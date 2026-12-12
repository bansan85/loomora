# Nails preview benchmark (spec 012, T008)

Measured on 2026-12-12 on commit 4c7ae2d8 of master. The branch `feat/nails-page-bench` points to the same commit.

## Goal

A slider step redraws the stage in at most 100 ms on a preview of at most 512 pixels on the longer side (plan.md, Performance Goals, and research.md R5).

The benchmark measures the core part of a slider step: `loomora_image_adjust` and `loomora_image_crop_rotate` on the 512 pixel copy. The thumbnail step makes that copy once per picture, so it is not part of a slider step. It is reported for information.

**Result: goal met.** The two steps of a slider step take 22.844 ms together at the median, about 23 % of the 100 ms budget.

## Environment

- Machine: Intel Core i5-8300H, 4 cores, 8 logical processors, 2.30 GHz, 23.8 GB RAM.
- OS: Windows 11 Pro, version 10.0.26300.
- Toolchain: clang 23.1.1 (LLVM 23) with Ninja 1.12.1, CMake 4.4.0.
- Build type: Release. The program prints `build: optimised (NDEBUG defined)`.

Build commands, run in the worktree `C:\r\loomora-nails-bench`:

```
cmake -S C:/r/loomora-nails-bench -B C:/r/loomora-nails-bench/build-bench -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build-bench --target loomora_bench_nails_preview --config Release -j 8
build-bench/core/tests/loomora_bench_nails_preview.exe
```

The build had no compiler warning.

## Input

A fixed 4096 by 4096 pixel RGBA picture. The preview copy has a longest side of 512 pixels.

- Adjust: brightness 10, contrast 20, gamma 1.2, blur 2 pixels, threshold 128, grayscale and threshold on.
- Crop and rotate: rotation 30 degrees, circle mask, whole rotated canvas (crop 0, 0, 0, 0).

## Results

Median of 20 timed runs per step. Each step is timed around its C API call only.

| Step | Median (ms) |
|------|-------------|
| `loomora_image_thumbnail`, 4096 to 512 pixels (once per picture) | 23.812 |
| `loomora_image_adjust` on the 512 pixel copy (slider step) | 19.475 |
| `loomora_image_crop_rotate` on the 512 pixel copy (slider step) | 3.369 |

The slider step total is 22.844 ms. With the thumbnail step included, the total is 46.656 ms, which is still under 100 ms.

## Limits

- One process run, with 20 timed runs per step. No repeated process run was made, so the spread between process runs is not known.
- The measurement covers the core only. The redraw of the WinUI stage (XAML, bitmap conversion, composition) is not measured.
- The background load of the machine was not controlled.
- The benchmark used the clang build. The MSVC build used by the Windows host job (`host-msvc`) was not measured.
- The benchmark checks the returned byte count of each run, not the pixel values.
