# Cross-target builds with the GPU engine off (T020)

**Purpose**: Record the build of each target of the project with the GPU engine compiled out (`LOOMORA_GPU_ENGINE=OFF`).
Build only: no test, vector run or spike was executed.
**Branch**: `feat/gpu-compute-t020`, on top of `feat/gpu-compute`.

## How the builds were made

- Windows builds use the presets and build trees of the worktree (`build/`). The presets `host-msvc` and
  `host-msvc-arm64` default the engine to ON, so each one was configured again in its own tree
  (`build/t020-*`) with `-DLOOMORA_GPU_ENGINE=OFF`. The preset `host-clang` was configured with the option set
  to OFF explicitly.
- WSL builds (Ubuntu 24.04: gcc 13, mingw-w64, Emscripten) use trees under `~/loomora-build/t020-<target>`, with
  the toolchain file of each target and `-DLOOMORA_GPU_ENGINE=OFF`. The preset `host-gcc` has its tree inside the
  Windows checkout, so its values were used with the tree moved under `$HOME`.
- `tools/build.py` was not run: it writes the deliverable records into the docs submodule when that is checked
  out, and those records are evidence that needs the owner's approval. The `cmake` calls are the ones `build.py`
  makes for each target.
- The engine option of each configured tree was read from its `CMakeCache.txt` after the build: `OFF` everywhere.
- The warnings of every build log were counted: none in the C++ builds, the Emscripten builds print only
  toolchain deprecation messages (`WASM=0`, the fastcomp compiler).

## Targets built

| Target | Build | Result |
|---|---|---|
| Windows host, clang 23 + Ninja | preset `host-clang` (tree `build/host-clang`) | Built: core, tests, Win32 Legacy UI, CLI |
| Windows host, `verify.py` build check | `python tools/verify.py build --build-dir build/t020-verify` | Built: core and `loomora.exe` |
| Windows host, MSVC 2026 x64 | preset `host-msvc`, tree `build/t020-host-msvc` | Built: `loomora.dll`, core, tests |
| Windows host, MSVC 2026 ARM64 | preset `host-msvc-arm64`, tree `build/t020-host-msvc-arm64` | Built: `loomora.dll`, core |
| WSL, gcc 13 (host) | `~/loomora-build/t020-host-gcc` | Built: core, tests |
| WSL, `verify.py` build check | `python3 tools/verify.py build` (default tree under `$HOME`) | Built: core, GTK 3 and Xlib UIs |
| WSL, Linux Legacy (Xlib), x86_64 | `~/loomora-build/t020-linux-legacy-x86_64`, target `loomora_xlib` | Built |
| WSL, Linux Legacy (Xlib), i686 | `cmake/toolchains/linux-gcc-i686.cmake`, target `loomora_xlib` | Built |
| WSL, Linux Modern (gtkmm 3) | `-DLOOMORA_BUILD_LINUX_MODERN=ON`, target `loomora_gtk3` | Built |
| WSL, Windows 2000 (MinGW-w64 i686, win32 model) | `cmake/toolchains/mingw-w64-win2000-i686.cmake` | Not built, see below |
| WSL, Windows XP x64 (MinGW-w64 x86_64, win32 model) | `cmake/toolchains/mingw-w64-win-x86_64.cmake` | Not built, see below |
| WSL, WebAssembly | `cmake/toolchains/emscripten-wasm.cmake` (current emsdk) | Built, self-test not run |
| WSL, JavaScript | `cmake/toolchains/emscripten-js.cmake` (current emsdk) | Built, self-test not run |
| WSL, JavaScript, Emscripten 1.39.20 fastcomp | `cmake/toolchains/emscripten-js-fastcomp.cmake` | Built, self-test not run |
| Android Legacy, NDK r15c | `cmake/toolchains/android-ndk-r15c.cmake`, ABIs armeabi, armeabi-v7a, x86 (API 9) and arm64-v8a (API 21) | Built: one library and one self-test per ABI, APK packaged with `ui/legacy/android-views/build_apk.py` in `build/t020-android-legacy-apk/` |
| Android Modern, NDK 30 | `ui/modern/android-compose`, `gradlew --offline assembleRelease` | Built for armeabi-v7a, arm64-v8a, x86 and x86_64, unsigned (no keystore given) |

## Targets not built

| Target | Reason |
|---|---|
| Windows 2000 and Windows XP x64 (MinGW-w64, win32 model) | `core/src/c_api_path.cpp` does not compile: `<mutex>` fails below Windows Vista with this GCC 13 win32 model. Every source of `core/src/path/gpu/` compiles in those builds. See the open issue below. |
| Windows Modern (WinUI 3, `tools/build.py windows modern`) | Not part of the engine-off builds: the .NET publish belongs to T024. The `loomora.dll` of the engine-off tree is built. |
| Web Modern (`ui/modern/web-ts`) | Its `npm ci` and `tsc` steps download npm packages, and that was not run. The WebAssembly module of that build is the `web-wasm` build above. |
| macOS and iOS, Legacy and Modern | No macOS host with Xcode on this machine. |
| clang in WSL (preset `host-clang` on Linux) | clang is not installed in WSL. Nothing was installed. |
| Linux variants (GTK 3.10 floor, GTK 4, Xlib core font) | `verify.py --variants` runs on request only. |

## Fixes made in this task

1. `core/src/path/gpu/gpu_runtime.cpp`: `<mutex>` moved under `LOOMORA_HAS_GPU_ENGINE`. Without the engine it does
   not compile on the MinGW-w64 win32 model below Vista. Commit `063b0d7`.
2. `core/src/path/gpu/gpu_capability.hpp` and `core/src/path/gpu/engine_choice.cpp`: `std::to_string` replaced by
   `internal::decimal` (`core/src/internal/decimal.hpp`), which the Android NDK r15c gnustl needs. The text of
   every number is unchanged. Commit `f668c8e`.

## Open issue outside the scope of T020

`core/src/c_api_path.cpp` includes `<mutex>` and holds a `std::mutex` (lines 17 and 124). The same include and
mutex exist on master. A probe showed that a plain `#include <mutex>` fails with this GCC 13 win32 model at
`_WIN32_WINNT` 0x0500 and 0x0502, and compiles at 0x0600. The two MinGW builds stay blocked until the owner
chooses a fix: raise `_WIN32_WINNT` before the first standard header of that file, as
`core/src/path/admissibility.cpp` does (and extend the fallback `win32-threads-vista-winnt` of
`docs/implementation/validation/fallbacks.json`), or use a lock that the win32 model provides.

## Not verified

- No test was run. The tests of `core/tests/path/gpu_pure/` and `core/tests/path/gpu_off/` are compiled into
  `loomora_tests` by the host builds above, and the test executables were built but not executed.
- The engine-on code: only the `loomora` library target was built with `LOOMORA_GPU_ENGINE=ON` on MSVC x64, as a
  check of the edited files. The engine-on tests belong to T021 and T024.
- No binary built in this task was run: the Windows 2000 and XP x64 binaries do not exist yet, and the Android,
  Web and Linux binaries were built only.
- The Android Modern APK is unsigned.
