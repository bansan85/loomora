# Loomora — Functional and Technical Requirements Document (V6, consolidated)

Universal String Art software (the art of stretched string).

| | |
|---|---|
| Version | V6.8 — image import with a minimal edit, editing window for each job (§4), inputs and computation separated in the interface (§12); V6.7 — augmented-reality nail placement (§8.4, Annex B); V6.6 — `.loomora` format rewritten from spec 002 (Annex B); V6.5 was the update after the phase 0 probe (changes and sources in Annex B); V6.4 was the consolidation of versions V1 to V5 (Gemini export "String Art Requirements Document") + the decisions of §16.1; native interface per platform, themes, non-flat supports (3D, meshes) |
| Date | 2026-12-11 (V6.8, with specs 007 and 011 added without a version bump; V6.7: 2026-11-20; V6.6: 2026-11-17; V6.5: 2026-11-15; V6.4: 2026-11-11) |
| Status | Draft to be validated; the phase 0 probe settled only the points listed in Annex B, **every other technical choice stays provisional until the phase 0 PoC (§15.1)**; points still open in §16.2 |
| Convention | **[P0]** essential · **[P1]** major · **[P2]** optional / V2 of the product. Unmarked: P1. |

Reading notes:
- The words "must" / "may" are normative: *must* = requirement, *may* = option.
- Items marked **[Proposal]** were not explicitly requested; they fill a gap noticed during the consolidation and are to be validated.
- Annex A traces each user request to its section; Annex B is the revision history.
- **Backend language (since 2026-11-12, ADR 0001)**: the backend is one C++11 code base behind a handwritten C API. Rust, Cargo, `cbindgen` and UniFFI are abandoned. Where this document still names a Rust crate or tool (`rayon`, `wgpu`, `axum`, `tokio`, `btleplug`, `fluent-rs`, `gtk-rs`, `wasm-bindgen`, `parry3d`, the `loomora-*` crate names…), read the role it plays (parallel CPU engine, GPU compute, embedded server, BLE, persistence, translation, geometry); the C++ library for each role is chosen when the feature is built, and the phase 0 probe tried none of them.

---

## 1. Introduction

### 1.1 Context
String Art consists of reproducing an image by stretching a continuous string (or several strings of different colors) between nails driven into a physical support (circle, rectangle, free shape, possibly with nails inside).

### 1.2 Objective
Loomora automatically turns a digital image (photo, logo, illustration, silhouette) into an optimized path of string segments, then provides:
- a nail placement template (1:1 PDF, machine export);
- a step-by-step weaving guide, manual, automatic or voice-driven, with error recovery;
- exports usable by digital machines (CNC, plotters, robots).

### 1.3 Target users
- Creators, craftspeople, makers, digital artists.
- FabLabs and users of plotters, CNC machines, robots.
- General public (computer-assisted creative hobby).

---

## 2. Platforms, architecture and degradation

### 2.1 Target matrix **[P0]**

| Platform | Architecture | Backend toolchain | Minimum / constraints |
|---|---|---|---|
| Windows | x86_64 | MSVC (`loomora.dll` called from C#, spike S8) | **Windows 10 version 1809+** (build 17763, the minimum of WinUI 3 on the Windows App SDK); WinUI 3 UI, framework-dependent (the .NET Desktop Runtime and the Windows App Runtime must be installed) |
| Windows | **ARM64** | MSVC (ARM64 `loomora.dll`) | Full native support (Surface, Copilot+, Snapdragon X); WinUI 3 UI |
| Windows **legacy** | x86 (Windows 2000 and later), x86_64 (XP x64 and later) | MinGW-w64 GCC, cross-compiled from WSL (ADR 0012) | **Windows 2000 minimum** (validated on build 2195 without service pack, §2.1.2); plain **Win32** UI, no MFC (ADR 0009); restricted features (§2.1.2) |
| macOS | ARM64 + x86_64 | To be chosen (spikes S2 and S7 open) | macOS 11+, Universal 2 binary (the spec 001 target macOS 10.6 is untried: no trial yet) |
| Linux | x86_64 + AArch64 (AArch64 outside the probe scope) | The C++11 compiler and CMake of the target machine: binaries are built on the machine that runs them (ADR 0007) | **Legacy UI (Xlib)**: any distribution with a C++11 compiler, CMake and the libX11 development files; the lowest userland tried is CentOS 5.11 (manylinux1 image, glibc 2.5). **Modern UI (gtkmm)**: GTK 3.10 API as the floor (§2.2.1). Plain executables: no AppImage, no Flatpak |
| Android | armeabi (ARMv5TE), ARMv7, ARM64, x86, x86_64 | Legacy UI: NDK r15c driven by a CMake toolchain file (ADR 0016); Modern UI: a current NDK with the Android Gradle plugin | **Legacy UI: minSdk = API 9 (Android 2.3)**, built for API 9 and run on API 16 (ADR 0016); **Modern UI: minSdk = API 24 (Android 7.0)**, native Kotlin UI (the pinned Compose and AndroidX libraries need API 23, spike S8); targetSdk according to the Google Play requirement at the time of publication (§2.2) |
| iOS / iPadOS | ARM64 | To be chosen (spikes S2 and S7 open) | **iOS 15.0 minimum**, with functional restrictions if an API is missing (the spec 001 target iOS 5 is untried: no trial yet); native SwiftUI UI (§2.2) |
| Web (PWA) **[P2, in scope]** | WebAssembly; JavaScript for the browsers without WebAssembly | Emscripten 7.0.0 (WebAssembly path); Emscripten 1.39.20 fastcomp (JavaScript path, ADR 0017) | Chrome, Safari, Firefox with WebAssembly: dedicated TypeScript web UI (Modern), bound to the WebAssembly engine; Legacy page in ECMAScript 3 JavaScript, down to Firefox 10.0 on Windows 2000 through the JavaScript path; Internet Explorer up to 9 is dropped; Safari is covered by inference (ADR 0017); CPU engine only, no GPU engine (§2.3); engine in Web Workers; OPFS / IndexedDB storage; no embedded server and no BLE on Safari (the browser is a client of a Loomora server) |

Guiding principle: target the oldest devices accepted by the stores. **It is acceptable to disable features** on those devices (§2.3) rather than raise the floor.

#### 2.1.1 Extended architectures ("as many architectures as possible")
Support is organized in tiers, according to the availability of a C++11 compiler and of the platform libraries (the backend no longer depends on a Rust toolchain) and of the platform's native UI toolkit. The list must be revalidated when a target is added.

| Tier | Deliverable | Architectures |
|---|---|---|
| **A** | Complete packaged application (native UI); not confirmed for any platform as a packaged application: the phase 0 probe built plain executables only (V20, validation report) | The table in §2.1 |
| **B** | Complete application if the UI toolkit exists on the target (WinUI 3, GTK), otherwise tier C | Windows x86 32-bit (WinUI 3 or Win32 Legacy UI); Linux x86 32-bit; **Linux ARM 32-bit** (ARMv7, ARMv6); Linux RISC-V 64; **Linux PowerPC 64 little-endian** |
| **C** | CPU engine + CLI + embedded server; the UI is the PWA served to a local or remote browser (§9.2) | **Linux PowerPC 32-bit and 64-bit big-endian**; s390x; LoongArch64; FreeBSD; other targets with a C++11 compiler |

Cross-cutting constraints:
- **32-bit**: never assume `size_t` or `long` = 64 bits; addressable memory budget of 2 to 4 GB; 64-bit atomics through a portable layer.
- **Big-endian**: all serialization (files, BLE, database) is explicitly little-endian; CI tests under emulation (QEMU).
- **SIMD**: a portable scalar path is mandatory; NEON, SSE / AVX, AltiVec / VSX are optional optimizations.
- **GPU**: absent or unsupported on these targets → CPU engine.
- **Outside the probe scope** (owner decision 2026-11-15): PowerPC, MIPS, Itanium, Linux AArch64, Linux ARM 32-bit and RISC-V stay in the targets of this document, but the phase 0 probe does not build or test them (spec 001 Clarifications 2026-11-12).
- "Best-effort" support outside tier A, with CI building and testing the engine on every declared target that a GitHub-hosted runner can run; the other targets (old systems, virtual machines, emulators) are local runs recorded in the validation records (ADR 0018).

#### 2.1.2 Windows legacy (Windows 2000 and later) — Win32 UI

Windows has **two UIs**: **WinUI 3** (modern) and a plain **Win32** UI (Windows 2000-compatible). They rely on the same backend and the same `.loomora` files.

- **Win32 scope**: Windows 2000 and later, x86 (the i686 executable runs on Windows 2000 to 11) and x64 (the x86_64 executable, Windows XP x64 and later), ADR 0009. The same executable also runs on Windows 10 and 11; the user can choose WinUI 3 or Win32 there. The floor system validated is Windows 2000 build 2195 without service pack, in a virtual machine (SP4 itself was not run; spike S1 rests on an inference accepted by the owner). Windows XP is covered by inference from Windows 2000, no XP system was run (go / no-go of §15.1.5).
- **Language and toolchain**: C++11 on the plain Win32 API (`CreateWindowEx` and the standard controls), no MFC; the UI layer is thin and free of business logic, and calls the backend through its C API (ADR 0001). It is built with MinGW-w64 GCC cross-compiled from WSL, like the backend (ADR 0012): no MSVC toolset that compiles C++11 targets Windows 2000, and recent Visual Studio no longer targets XP. A Windows function newer than Windows 2000 is looked up at run time and skipped when absent, each skip being a declared fallback (ADR 0009, ADR 0004).
- **Toolchain risk lifted**: Rust is abandoned (ADR 0001), so the major risk of an unofficial Rust toolchain for XP no longer exists; the question became whether a C++11 Win32 executable runs on the old system, answered on Windows 2000 (spike S1).
- **Features explicitly disabled on XP** (§2.3; not exercised by the probe, which has none of these functions):
  - GPU (CPU engine only); 2 GB of addressable memory, hence reduced resolution (§6.1).
  - Bluetooth Low Energy (absent from XP): transfer by file or local HTTP.
  - Modern HTTPS / TLS (TLS 1.2 absent by default): the embedded server stays on HTTP on the local network; no mDNS, pairing by QR or IP address.
  - Simplified embedded server (`std::net` + threads): the modern asynchronous I/O used by `tokio` does not exist on XP.
  - Voice: SAPI 5 if installed, otherwise the feature is disabled (decision 16.1 no. 4).
  - No PWA and no embedded webview.
  - Recorded by the trials on Windows 2000: no DPI awareness and no dark theme (§2.3).
- **Drawing and themes**: plain GDI for path drawing; GDI+ is an optional improvement, looked up at run time and skipped on systems without it (a plain-GDI path always exists); light / dark themes drawn by the application (Win32 *owner-draw*); high contrast follows the Windows contrast scheme.
- **Security**: Windows 2000 and XP are no longer maintained by Microsoft. The application displays an end-of-life warning (shown on Windows 2000) and exposes nothing outside the local network.

### 2.2 Technical stack
- **Backend entirely in strict C++11** (`-std=c++11 -pedantic-errors`): one code base behind a handwritten C API (`core/include/loomora.h`, valid as C89); exceptions never cross that boundary (ADR 0001, spike S6). Rust is abandoned. The backend is always compiled as C++11 whatever the UI uses; Legacy UIs are written in C++11, Modern UIs may use up to C++17 (ADR 0011).
- A feature **may be reimplemented several times depending on the platform** (audio, Bluetooth, printing, speech recognition…), but universal methods should be preferred when they exist.
- **User interface: native on each platform** (decision 16.1 no. 1). Tauri and webviews are ruled out for installed applications; only the PWA is a web UI. Each platform has **two UIs on the same backend**: a Legacy UI for the oldest systems (features may be disabled, §2.3) and a Modern UI (ADR 0008).

#### 2.2.1 UI per platform

| Platform | UI technology | Remarks |
|---|---|---|
| Android | Modern: Kotlin, Jetpack Compose (API 24+); Legacy: Java views with JNI glue (API 9 to 23) | Compose and AndroidX need API 23, the Modern floor is 24 (spike S8); ADR 0008, ADR 0016 |
| iOS / iPadOS | SwiftUI (Swift); Legacy: Objective-C (UIKit), decided in ADR 0008, not built | iOS 15; occasional UIKit if a SwiftUI API is missing |
| macOS | SwiftUI, module shared with iOS / iPadOS; Legacy: Objective-C (AppKit), decided in ADR 0008, not built | Occasional AppKit |
| Windows (x86, x64, ARM64) | WinUI 3 (C#, Windows App SDK) | Modern UI; Windows 10 version 1809+; calls the backend C API through `LibraryImport`, no C++/CLI (ADR 0008) |
| Windows 2000 and later (x86, x64) | Win32 (C++11, MinGW-w64) | Legacy UI (§2.1.2), no MFC (ADR 0009); thin layer over the backend's C API |
| Linux | Modern: gtkmm (C++, CMake) on GTK 3 with the 3.10 API as the floor, GTK 4 with gtkmm-4.0 as a build option; Legacy: Xlib with Xft (C++11, CMake) | Plain executables built on the target machine, no libadwaita, no Flatpak, no AppImage (§16.1 no. 9; ADR 0005, 0006, 0007, 0010) |
| Web (PWA) | Modern: TypeScript + lightweight web framework, engine in WebAssembly; Legacy: ECMAScript 3 JavaScript page, engine in WebAssembly or compiled to JavaScript | Same application model as the other UIs (ADR 0017) |
| Tier C (§2.1.1) | CLI + web UI served by the embedded server (§9.2) | |

Principles:
- **Thin UIs, zero business logic.** States, use cases and view-models live in the C++11 backend, whose only interface is the handwritten C API `core/include/loomora.h` (ADR 0001, ADR 0008): header and static library for the C++ and Objective-C UIs (Win32, Xlib, gtkmm), a module map for Swift, `LibraryImport` for C# (WinUI 3), JNI glue for Java and Kotlin, Emscripten exports for the web.
- **Functional parity.** This document is the single specification. Common acceptance scenarios are run on every UI. A function missing from a platform is disabled explicitly (§2.3), never silently. The Support tab (Shape, Fixed nails), the Images tab (Source, Customisation, Anchored nails) and the String tab (Data, Parameters, Run) of §12 have the same sub-tabs, controls and dropdowns in every UI that offers them (spec 012 and spec 014).
- **Backend modules shared by the UIs.** The project format (`core/src/format`), the compute parameters (`core/src/jobs`, ADR 0025), the shapes (`core/src/shape`), the image operations (`core/src/image_ops`), the nail import (`core/src/nails_io`), the exports (`core/src/exports`) and the workshop (`core/src/workshop`) are backend modules; every UI reaches them through the C API (`core/include/`), so each rule is written once.
- **Path drawing.** The core provides primitives (polylines, nails, colors, opacity) that each UI draws with its native canvas (Compose Canvas, SwiftUI Canvas / Metal, Direct2D / Win2D, Cairo / GL, Canvas 2D / WebGL). A shared `wgpu` rendering on a native surface (`loomora-render3d`) is adopted for the 3D view (§3.6.7) **[P2]**.
- **System services** (Bluetooth, voice / TTS, printing, sharing, files, notifications): implemented natively by each UI behind interfaces defined in the backend (callbacks across the C API: mechanism to be defined, not tried by the probe). On desktop, Bluetooth may go through a cross-platform BLE library.
- **Texts**: provided by the core (§11), to keep a single translation source.

### 2.3 Graceful degradation (old systems and devices: Windows 2000, Android API 9–25, 32-bit, 1–2 GB of RAM)
- GPU acceleration disabled automatically; strict fallback to the CPU engine.
- Simulation canvas resolution reduced (§6.1).
- Advanced offline speech recognition disabled, with fallback to the manual and automatic (timer) modes. Speech synthesis remains in use if the system provides it.
- Upfront memory allocation to avoid fragmentation; buffers that can be shrunk dynamically (tiled cache or temporary downsampling during computation).
- No instruction newer than ARMv7 is required in the 32-bit fallback binary.
- Augmented-reality nail placement (§8.4) disabled where there is no camera or no permission, and on a Legacy UI until a trial proves it; the PDF template (§8.1) stays available.

**Disabled features recorded by the phase 0 trials** (each is a declared fallback, `validation/fallbacks.json`; the reasons are in the verdicts):

| Platform (UI) | Disabled feature | Reason |
|---|---|---|
| Windows 2000 (Legacy) | DPI awareness | `user32.dll` does not export `SetProcessDPIAware`; the window is drawn at 96 DPI |
| Windows 2000 (Legacy) | Dark theme | No `AppsUseLightTheme` setting on this system; system colours are used |
| Linux, CentOS 5.11 and 6.10, Ubuntu 24.04, i686 (Legacy) | Missing glyph | A code point that no installed font has is drawn as an empty box (the CentOS images have no CJK and no emoji font) |
| Linux, CentOS 5.11 and 6.10, Ubuntu 24.04, i686 (Legacy) | Text shaping and bidirectional layout | Not implemented, by decision: logical order, left to right, isolated Arabic forms, ZWJ sequences drawn as components |
| Linux, Ubuntu 24.04 and i686 (Legacy) | Glyph substitution | Core-font path, taken only when libXft and fontconfig are missing at build time or switched off at run time (not the path of the builds tried): a character the core font cannot draw is drawn as `?` |
| Android 7.0 (Modern) | High contrast through `UiModeManager.getContrast()` | The call needs API 34; below it the standard Material 3 light or dark scheme is used |
| Web, Firefox 10 (Legacy) | Peak memory | Firefox 10 has no `performance.memory` |
| All platforms (Legacy and Modern UIs) | Turning off the registration marks of the PDF template (§8.1) | The C API has no option to turn them off in this version: the marks are always drawn, so the Positioning page's registration-marks checkbox is always checked and disabled, with this reason as its help text |

**Disabled in the Windows Modern UI (WinUI 3, spec 004)**: each feature is shown disabled, never hidden, with its reason as help text, and is listed under Settings > Features not available here. The list is the one table of `ui/modern/windows-winui3/Session/Unavailable.cs`.

| Platform (UI) | Disabled feature | Reason |
|---|---|---|
| Windows Modern (WinUI 3) | Network section (§9.2) | Network computation is not available in this version. |
| Windows Modern (WinUI 3) | Network: "A remote server" and its controls (§9.2) | Remote computation is not available in this version. |
| Windows Modern (WinUI 3) | Nail positioning: Augmented reality group (§8.4) | Augmented reality placement is not available in this version. |
| Windows Modern (WinUI 3) | Transfer section (§9.2, §9.3) | Transfer to a phone or a machine is not available in this version. |
| Windows Modern (WinUI 3) | Supports: 3D support choice (not offered by Add support) and actions on a 3D frame (§3.6) | 3D supports are planned and not available in this version. Add support offers 2D supports only. |
| Windows Modern (WinUI 3) | Supports: Choose CSV file for the CSV coordinates shape (§3.3) | CSV coordinates supports are not available in this version. |
| Windows Modern (WinUI 3) | Supports: Exclusion zones of a support (§3.1) | Not implemented. The section is disabled in the support editor and shows the note (not implemented). |
| Windows Modern (WinUI 3) | Support, Fixed nails: CSV coordinates nailing area shape (§12) | Reading a CSV file is not available in this version. |
| Windows Modern (WinUI 3) | Workshop: Voice mode (§10.1) | Speech recognition is not available in this version. |
| Windows Modern (WinUI 3) | Settings: Voice option (§10.1) | Spoken narration is not available in this version. |
| Windows Modern (WinUI 3) | Settings: Language option (§11) | Only English is available in this version. |
| Windows Modern (WinUI 3) | Home: Quick tour | The quick tour will come in a later version. Postponed to a later phase. |
| Windows Modern (WinUI 3) | Home: Long tour | The long tour will come in a later version. Postponed to a later phase. |

**Windows ARM64, not tested** (spec 006): the WinUI 3 build for ARM64 is not run in this spec. The path computation and the Modern UI are validated on one 64-bit processor (x64), the scope rule of 2026-11-15, so the ARM64 rows of §2.1 and §15 stay `not_tested` and are not failures. ARM64 is not delivered in spec 006.

The Windows Modern UI also takes two run-time fallbacks, each declared in `docs/implementation/validation/fallbacks.json` (FR-034 of spec 004). Each disables one choice only; the rest of the UI is unchanged.

| Platform (UI) | Disabled choice | Reason |
|---|---|---|
| Windows Modern (WinUI 3), Windows 10 1809 without the WebP extension | WebP import (§4.1, §4.3); PNG and JPEG import stay | The imaging API has no WebP decoder on that system. |
| Windows Modern (WinUI 3), machine with no PDF handler | "Print" command (§8.1); "Export PDF" stays | No PDF handler is installed, so the print verb has nothing to run. |

**Path computation not available on the other platforms** (spec 006, owner decision of 2026-11-25): the proof of concept delivers the path computation (§5, the greedy line search of §5.2, FR-018 of spec 006) on the Windows Modern UI only. On each platform below, "Start" is shown disabled with its reason, and the phase is the one in which the platform's UI is delivered (§15).

| Platform (UI) | Disabled feature | Reason | Phase |
|---|---|---|---|
| Windows legacy (Win32, Windows 2000 and later) | Path computation: Start (§5) | The Win32 UI is not part of the proof of concept. | Phase 7 (Win32 Legacy UI) |
| Linux (Legacy, Xlib; Modern, GTK) | Path computation: Start (§5) | The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| macOS, iOS and iPadOS (Apple) | Path computation: Start (§5) | The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| Android (Legacy and Modern) | Path computation: Start (§5) | The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| Windows MAUI (Modern) | Path computation: Start (§5) | The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| Web (PWA) | Path computation: Start (§5) | The UI is not part of the proof of concept. | Phase 7 (PWA / WebAssembly delivery) |

**GPU engine of the path computation not available on the other platforms** (spec 009, owner decision of 2026-12-06): the GPU engine is for the Windows Modern UI (WinUI 3) only, where it uses Direct3D 12 (§2.4, ADR 0041). On each platform below the path computation is not available (table above), so its GPU engine is not available either, and the phase is the one in which the platform's UI is delivered (§15).

| Platform (UI) | Disabled feature | Reason | Phase |
|---|---|---|---|
| Windows legacy (Win32, Windows 2000 and later) | GPU engine of the path computation (§2.4) | The GPU engine is for the Windows Modern UI only (spec 009). The Win32 UI is not part of the proof of concept. | Phase 7 (Win32 Legacy UI) |
| Linux (Legacy, Xlib, and Modern, GTK) | GPU engine of the path computation (§2.4) | The GPU engine is for the Windows Modern UI only (spec 009). The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| macOS, iOS and iPadOS (Apple) | GPU engine of the path computation (§2.4) | The GPU engine is for the Windows Modern UI only (spec 009). The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| Android (Legacy and Modern) | GPU engine of the path computation (§2.4) | The GPU engine is for the Windows Modern UI only (spec 009). The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| Windows MAUI (Modern) | GPU engine of the path computation (§2.4) | The GPU engine is for the Windows Modern UI only (spec 009). The UI is not part of the proof of concept. | Phase 3 (deployment of the UIs on all target platforms) |
| Web (PWA) | GPU engine of the path computation (§2.4) | The GPU engine is for the Windows Modern UI only (spec 009). The UI is not part of the proof of concept. | Phase 7 (PWA / WebAssembly delivery) |

**Support, Images and String tabs postponed on the other UIs** (spec 007, FR-036, owner decision of 2026-11-27, spec 011, spec 012 and spec 014): the Fixed nails sub-tab of the Support tab, the Customisation and Anchored nails sub-tabs of the Images tab, and the String tab (§12) are delivered on the Windows Modern UI (WinUI 3) only. The Nails page and the Compute path page of spec 011 and spec 012 are replaced by the String tab. Until a UI is specified, it keeps its current behaviour. The phase of each UI is the one that §15 gives its platform.

| Platform (UI) | Postponed feature | Reason | Phase |
|---|---|---|---|
| Windows legacy (Win32, Windows 2000 and later) | Support (Fixed nails), Images (Customisation and Anchored nails), String tab (§12) | Specified for the WinUI 3 UI only (spec 007, FR-036, spec 011, spec 012 and spec 014). | Phase 7 (Win32 Legacy UI) |
| Linux (Legacy, Xlib; Modern, GTK) | Support (Fixed nails), Images (Customisation and Anchored nails), String tab (§12) | Specified for the WinUI 3 UI only (spec 007, FR-036, spec 011, spec 012 and spec 014). | Phase 3 (deployment of the UIs on all target platforms) |
| macOS, iOS and iPadOS (Apple) | Support (Fixed nails), Images (Customisation and Anchored nails), String tab (§12) | Specified for the WinUI 3 UI only (spec 007, FR-036, spec 011, spec 012 and spec 014). | Phase 3 (deployment of the UIs on all target platforms) |
| Android (Legacy and Modern) | Support (Fixed nails), Images (Customisation and Anchored nails), String tab (§12) | Specified for the WinUI 3 UI only (spec 007, FR-036, spec 011, spec 012 and spec 014). | Phase 3 (deployment of the UIs on all target platforms) |
| Windows MAUI (Modern) | Support (Fixed nails), Images (Customisation and Anchored nails), String tab (§12) | Specified for the WinUI 3 UI only (spec 007, FR-036, spec 011, spec 012 and spec 014). | Phase 3 (deployment of the UIs on all target platforms) |
| Web (PWA) | Support (Fixed nails), Images (Customisation and Anchored nails), String tab (§12) | Specified for the WinUI 3 UI only (spec 007, FR-036, spec 011, spec 012 and spec 014). | Phase 7 (PWA / WebAssembly delivery) |

**Motif fill postponed on the other UIs** (spec 010, spec 011, spec 012 and spec 014): the motif fill of the Anchored nails sub-tab of the Images tab (§12) is delivered on the Windows Modern UI (WinUI 3) only. The other UIs do not offer it yet, and the phase is to be set by the owner.

| Platform (UI) | Postponed feature | Reason | Phase |
|---|---|---|---|
| Windows legacy (Win32, Windows 2000 and later) | Images, Anchored nails: motif fill (§12) | Specified for the WinUI 3 UI only (spec 010, spec 011, spec 012 and spec 014). | To be set by the owner |
| Linux (Legacy, Xlib, and Modern, GTK) | Images, Anchored nails: motif fill (§12) | Specified for the WinUI 3 UI only (spec 010, spec 011, spec 012 and spec 014). | To be set by the owner |
| macOS, iOS and iPadOS (Apple) | Images, Anchored nails: motif fill (§12) | Specified for the WinUI 3 UI only (spec 010, spec 011, spec 012 and spec 014). | To be set by the owner |
| Android (Legacy and Modern) | Images, Anchored nails: motif fill (§12) | Specified for the WinUI 3 UI only (spec 010, spec 011, spec 012 and spec 014). | To be set by the owner |
| Windows MAUI (Modern) | Images, Anchored nails: motif fill (§12) | Specified for the WinUI 3 UI only (spec 010, spec 011, spec 012 and spec 014). | To be set by the owner |
| Web (PWA) | Images, Anchored nails: motif fill (§12) | Specified for the WinUI 3 UI only (spec 010, spec 011, spec 012 and spec 014). | To be set by the owner |

**Spool opacity postponed on the Linux, Android and Legacy UIs**: the opacity of a spool (§9.1, from 0.001 to 1) is set on the Parameters sub-tab of the String tab of the Windows Modern UI (WinUI 3) only, and is not yet editable on those interfaces; postponed, phase to be set by the owner.

### 2.4 Compute engines: CPU and GPU **[P0]**
Two engines behind one computation interface. The user chooses Auto, CPU or GPU. Auto uses the GPU when a usable GPU is detected and the computation fits in its memory, and the CPU otherwise. A forced GPU is refused, with its reason, when the GPU cannot run the computation. The GPU engine follows the owner decisions of 2026-12-06 (spec 009, ADR 0041).

```mermaid
flowchart TD
    J[Path computation job] --> E{Engine chosen}
    E -->|CPU| C["CPU engine: reference and fallback"]
    E -->|"Auto or GPU"| U{"GPU usable and memory enough"}
    U -->|yes| G["GPU engine: Direct3D 12, HLSL shader model 5.1"]
    U -->|"no, Auto"| C
    U -->|"no, GPU"| R[Refused with the reason]
    G --> L["Whole line loop on the GPU, one exchange per batch"]
```

- **CPU engine** (universal, mandatory everywhere, the reference and the fallback): `rayon` parallelization of the evaluation of candidate segments. Portable SIMD (NEON on ARM64, SSE2/AVX on x86_64).
- **GPU engine** (Windows Modern UI on Windows 10 and 11 only, §2.3): Direct3D 12 with HLSL compute shaders. The whole iterative loop runs on the GPU, geometry and string budget included, and the preparation stays on the CPU. The CPU exchanges with the GPU once per batch of lines, for progress and Stop, and does not wait for the GPU line by line.
- **Run-time loading**: `d3d12.dll`, `dxgi.dll` and `d3dcompiler_47.dll` are loaded at run time from the Windows system folder. A missing DLL, adapter or Direct3D 12 device makes the GPU unusable, with a reason, and the CPU engine runs the computation.
- **Results**: the GPU results may differ from the CPU results. They are reviewed after the run.
- **Tests**: the test battery compares the two engines on a common corpus, reports the differences, and checks every GPU result against the admissibility rules.
- **No saving of the computation state**: if interrupted, the computation is restarted. Only the weaving progress is persistent (§10.2).

---

## 3. Physical support and nails

### 3.1 Topology: shape within a shape **[P0]**
The nails form a shape (outer contour). One or more **interior exclusion shapes** can be added to it:

- Weaving domain: `Ω = Ω_ext \ ⋃ Ω_int_k`. The space between the outer contour and each inner contour is filled with string; **the inside of an inner contour stays free of string**.
- Nails can be placed on the outer boundary `∂Ω_ext`, on the inner boundaries `∂Ω_int` (to outline the negative shape) and inside the domain (§3.4).
- **Visibility constraint**: two nails A and B can be connected only if the segment AB, widened by the string thickness, crosses no exclusion zone **and no other nail** (nail radius + string radius). Pre-filtering by a boolean visibility matrix or BVH acceleration.

```
┌──────────────────────────────────────────┐
│              OUTER CONTOUR               │
│   •   •   •   •   •   •   •   •   •   •  │
│  •      \   /   \   /   \   /        •   │
│  •       X   ┌──────────┐   X        •   │
│  •      / \  │ EXCLUSION │  / \       •   │
│  •          │ (0 string)│            •   │
│   •   •   •  └──────────┘ •   •   •   •  │
└──────────────────────────────────────────┘
```

### 3.2 Predefined shapes **[P0 for circle and rectangle]**
Each shape is parameterizable (real dimensions in cm/mm, ratio) and can be used as an outer contour **or** as a negative interior mask.

| Shape | Parameters |
|---|---|
| Circle, ellipse | Radii |
| Rectangle / square | Width, height, optional rounded corners |
| Regular polygon | N sides, n = 3 to 50 |
| **Heart** | `x = 16 sin³t`, `y = 13 cos t − 5 cos 2t − 2 cos 3t − cos 4t` |
| **Drop / teardrop** | `x = sin t · sinᵐ(t/2)`, `y = −cos t`: the tip at the top, the round end at the bottom. m = 0.5 to 50 |
| **Star** | N points (4 to 50), inner radius r and outer radius R |
| Clover / rosette | Number of petals n = 3 to 20 (token `clover`). Every petal boundary is made of circle arcs that pass through the centre. Optional width of a petal at half its length (1 to 100 % of the radius). The exact construction is in `core/include/loomora_shape.h` |
| Crescent moon | Boolean difference of two offset circles |
| CSV coordinates | Closed polyline in mm read from a CSV file (x, y), converted to a boundary polygon |

In the support editor, a new support is named after its shape (its name and its size, for instance "Circle 200 mm" or "Rectangle 200 × 120 mm"). The name follows the shape until the person types another one. A new support is white (#FFFFFF) by default. The editor draws the support on a stage, at scale with millimetre rulers, filled with its colour and with the same solid outline. The stage can be zoomed and moved, and it is read only: the fields set the support. The fields stand in a rail beside the stage, or under it on a narrow window. Each label stands above its field, a single field takes the width of the rail, and the two fields of a pair (the width and the height, the X and the Y of a zone) share it in halves. The exclusion zones are not drawn: their shape and position are set in their fields.

### 3.3 Import of supports and nails **[P0]**
- **Tabular nail import** (CSV / TSV / JSON): `id: u32`, `x_mm: f64`, `y_mm: f64`, `diameter_mm: f64`, `type` (`boundary` / `interior`).
- **Vector import** (SVG, DXF) to extract a contour or drilling points.
- A free shape can be defined by any set of nail coordinates.

### 3.4 Automatic nail generation **[P1]**
Computation of the ideal nail locations, on the contour **and inside** the image, using three methods:
1. **Singular points** (*Along the contour of the shape*): one nail on each singular point of the image, wherever it lies in the layout (outer contour, exclusion contours or inside). For a solid shape, the singular points are the corners and the curvature extrema of its outline; for a photograph, they are the corners and crossings of the edges found by Canny or Sobel. When there are fewer singular points than nails, the remaining nails are spread along the outline of the shape by equal arc length.
2. **Ink density** (blue noise, Voronoi halftoning, Poisson disk sampling): the darker or the richer in detail an area is, the higher the nail density.
3. **Adaptive grid / Delaunay triangulation**: structured internal mesh.

Constraints:
- Minimum nail-to-nail distance configurable in mm (e.g. 5 mm) so as not to split the support.
- Uniform distribution on a circle: θᵢ = 2πi/N; regular spacing along the sides of a rectangle.
- Adjustable number of nails (100 to 500 as standard, 200–288 typical; extensible range).
- **Minimum step between two consecutive nails** in the path (connecting two adjacent nails is forbidden).

### 3.5 Nail and string parameters
- Nail diameter (per nail if imported), string diameter, measured string opacity, color.
- Estimated maximum string length (m) and maximum number of lines (typ. 2,000 to 5,000) as stopping criteria.

### 3.6 Non-flat supports (3D) **[P2]**

The support can be a three-dimensional surface or volume, **convex or concave**: cylinder, sphere, cone, torus, box, lampshade, cage, scanned object… The planar support (§3.1) is the special case z = 0.

Priorities: the complete feature is **[P2]**, after the MVP. However, the **data model and the 3D-ready interfaces are [P0] from phase 1** (§3.6.1), to avoid having to redo everything.

#### 3.6.1 Geometric model **[P0 for the types and interfaces]**
- **Coordinate system**: right-handed, in millimeters (§9.1). Points are (x, y, z); z = 0 for a planar support.
- **Support surface**: triangle mesh, canonical internal representation whatever the origin (import, primitive, construction).
- **Dimension-independent interfaces**: "does segment AB meet an obstacle?" (§3.1), "what are the tangents between two nails?" (§6.2), "which pixels does a segment cover?" (§5.2). 2D and 3D are two implementations of these interfaces.
- **Support type** (`body`):

| Value | Meaning | Required mesh |
|---|---|---|
| `solid` | Solid volume: the interior is inaccessible, the string can only be outside. | Closed (watertight) |
| `shell` | Thin wall (lampshade, shell, bowl): interior and exterior are accessible but separated by the wall, which the string crosses only through the mesh openings. | Closed or open, oriented normals |
| `guide` | Reference surface only: it does not obstruct the string; it is used to place the nails and project the image (cage, openwork structure). | Any |

- **Orientation**: normals point to the outside. For an open mesh, the side the normals point to is the outside.
- **Convex / concave**: no assumption is made; the software analyzes the shape (convex hull, curvature) and reports the consequences (§3.6.6).

#### 3.6.2 Entering the surface mesh **[P2]**

| Method | Detail |
|---|---|
| **Mesh file import** | STL (binary and ASCII), OBJ first; PLY, 3MF, glTF / GLB afterwards. CAD formats (STEP, IGES) are not imported directly: prior conversion to a mesh (§17). On import: unit (mm, cm, inch, m), scale, vertical axis orientation, origin, mirror. |
| **Tabular import** | Vertices (`id, x_mm, y_mm, z_mm`) and triangles (`a, b, c`) as CSV / JSON: the 3D equivalent of the nail import (§3.3). |
| **Parametric primitives** | Box, cylinder, cone and truncated cone, sphere, ellipsoid, torus, capsule, pyramid; dimensions in mm and mesh resolution. |
| **Extrusion of a 2D shape** | Any shape from the library (§3.2) or an SVG, over a given height, with optional draft. |
| **Revolution of a 2D profile** | Profile drawn or imported (polyline, SVG) rotated around an axis: vase, lampshade, spinning top. |
| **Boolean operations** | Union, difference, intersection between primitives and extrusions, to obtain composite concave shapes. |
| **Scanned object** | Via PLY / OBJ import of a photogrammetry or scanner mesh. A point cloud alone is not supported (§17). |

**Mesh preparation and checking** in the application:
- Transformations: scale, rotation, translation, mirror, recentering.
- Repair: normal flipping, consistent orientation, vertex welding, removal of degenerate and duplicate triangles, hole filling.
- Simplification (decimation) with error control; cutting by a plane.
- Check report: watertight or not, manifold, self-intersections, volume, bounding box, triangle count.
- No manual vertex editing: out of scope, use an external tool.

**Limits**: 5,000,000 triangles importable; above 500,000, simplification is offered; lower thresholds on limited devices (§2.3).

#### 3.6.3 Nails in 3D **[P2]**
- Each nail has: a position (x, y, z), an **axis** (unit vector from the base to the tip), a length protruding from the surface, a diameter, a **side** (`exterior`: the nail protrudes toward the outside of the surface; `interior`: toward the inside) and, optionally, its attachment to the surface (triangle and barycentric coordinates) so that editing follows the surface. A "free" nail (independent rod) is allowed.
- **Nails can be on both sides** of the same mesh, inside and outside.
- Default axis: surface normal; configurable inclination, globally or per region.
- **Tabular import**: `id, x_mm, y_mm, z_mm, ax, ay, az, diameter_mm, length_mm, side, kind`.
- **Automatic generation on the surface**:
  - Poisson disk on the surface, with a minimum 3D distance in mm;
  - sharp edges (dihedral angle threshold);
  - density driven by the projected image (§3.6.5) or by curvature;
  - regular grid on primitives (cylinder: columns × rows; sphere: parallels and meridians);
  - selection of regions to fill or to exclude, and choice of the side(s).
- **Constraints**: minimum 3D distance between nails; minimum distance between nails located on either side of a thin wall; nail length less than the space available behind the surface.

#### 3.6.4 String in 3D: domain, admissibility, tangents **[P2]**
**String domain**, chosen per spool: `exterior`, `interior` or `both`.

| Support type | `exterior` | `interior` | `both` |
|---|---|---|---|
| `solid` | Yes: around the object | Impossible | Equivalent to `exterior` |
| `shell` | Yes: outside the wall | Yes: inside the cavity | Yes; each segment stays on one side only (opaque wall), except through the openings |
| `guide` | Not applicable: no obstacle | Not applicable | Not applicable |

**A segment AB is admissible if:**
1. it crosses neither the support material (outside the mesh openings) nor another nail (cylinder of radius nail radius + string radius);
2. it stays entirely within the allowed domain;
3. its length is less than or equal to the set maximum;
4. its **inclination relative to the nails** is limited: the angle between the segment and the plane perpendicular to the nail axis stays below θmax (default 30°), otherwise the string slides toward the tip or the base.

**Consequences of shapes** (computed, never assumed):
- *Convex, nails and string outside*: every chord between two points of the surface crosses the solid. Only segments between the tips of sufficiently long nails or near edges remain admissible. The diagnosis (§3.6.6) announces this.
- *Convex, nails and string inside (shell)*: all chords are admissible, this is the favorable case.
- *Concave*: some chords leave the volume (interior string) or cross a protrusion (exterior string); they are discarded by the intersection test.

**Method**: segment-mesh intersection by BVH; domain membership by *winding number* for a closed mesh, or by the side of the normal at the first hit point for an open mesh.

**3D tangents**: a nail is a cylinder with an arbitrary axis. The tangents between two non-parallel cylinders have no simple closed form: numerical solution (Newton) for each of the four CW / CCW combinations, with the length of the winding arcs.

**Pass levels**: each pass has a height along the nail (string stack). Nail capacity = usable length / string diameter. The weaving order fixes the stacking, and the instruction gives the level (low / middle / high or a value in mm). The level is added to `sequence.bin` (§9.1).

#### 3.6.5 Target image and error function **[P2]**
- **Projection views** (basic method): one or more cameras (position, orientation, orthographic by default), each with its target image and weight. The error is the sum of the per-view errors. Each view rasterizes the visible strings, occluded by the support material (`solid`, `shell`) or not (`guide`).
- **Mapping**: planar, cylindrical or spherical projection of the image onto the surface, so that a cylinder or a sphere carries the image all around.
- **Resolution**: rule of §6.1 applied to each view (1 px = 1 string diameter at the scale of the object, orthographic views).
- **Engines**: the greedy algorithm (§5.2) works on the graph of admissible segments; the coverage of a segment is the set of its pixels in each view (CPU or GPU computation). For LSQR / NNLS, the per-view matrices are stacked. Multi-color (§7) is unchanged, and the domain may be specific to each spool.
- The vector modes (§5.1) on developable surfaces are deferred (§17).

#### 3.6.6 Diagnostics and design assistance **[P2]**
- Automatic analysis: watertightness, global convexity, concave regions.
- **Heat map** of the number of admissible segments per nail; warning if a nail has fewer than N admissible neighbors; estimate of the total number of admissible segments.
- Recommendations: run the string inside, lengthen the nails, add nails on the opposite face.
- Display of the admissible segments of a selected nail.

#### 3.6.7 3D visualization and workshop **[P2]**
- **Interactive 3D view**: rotation, zoom, section cut; solid, wireframe or transparent mesh; nails with their axis and side; strings woven in 3D; current and next nails highlighted; "from the nail" view.
- **Shared rendering** `wgpu` (`loomora-render3d`) in a native surface of each UI: Android `SurfaceView`, iOS and macOS Metal layer, WinUI `SwapChainPanel`, GTK `GLArea`, web WebGPU with WebGL2 fallback. Software wireframe fallback without GPU.
- **Player**: nail number, CW / CCW direction seen from the tip, pass level, side (interior, exterior, face), and a 3D view that follows the current nail. 3D clock reference: 12 o'clock = projection of the world +Y onto the plane perpendicular to the nail axis (+X if the axis is parallel to Y), seen from the tip.
- **Unweaving** (§10.3): logic unchanged; the side and the level can resolve ambiguities.

#### 3.6.8 Exports and templates **[P2]**
- 3D nail list (CSV / JSON: `x_mm, y_mm, z_mm, ax, ay, az, length_mm, side`); mesh with nails as STL / OBJ.
- **Placement template**: for developable surfaces (cylinder, cone, extrusions), an unfolded pattern as a 1:1 PDF with markers and tiling (§8.1); for the others, the coordinates of each nail (cylindrical, spherical or Cartesian from reference marks) and dimensioned orthographic views.
- Machine JSON (§8.3): additional fields `level` and `side`, 3D positions.

#### 3.6.9 Degradation and performance
- The precomputation of the admissibility matrix (N²/2 segment-mesh tests by BVH) is parallelized on CPU / GPU, with pruning by distance, angle and bounding boxes. The numerical targets will be set by benchmark (phases 1 and 8).
- Limited devices: automatic mesh simplification, wireframe 3D view without GPU.
- **Windows 2000 and XP (Win32 Legacy UI)**: CPU computation and export, 100,000-triangle cap, basic software wireframe 3D view.

---

## 4. Image handling **[P0]**

### 4.1 Import **[P0]**

- The images page imports images and lists them. Its editor changes the name, the type and the file of one image; the row menu removes it.
- Import of PNG, JPG, WebP (other formats if possible).
- Before the definitive import, a dedicated window offers a minimal edit: rotation by quarter turns, mirror (horizontal and vertical), zoom and a free or square crop, with a reset. Cancelling the window imports nothing; confirming adds the edited image to the project. The imported image is the edited one; no later edit changes it.
- **Image type detection** (100% opaque black/white flat areas vs. photo with shades) at import, to suggest the type and the suitable computation mode (§5). The images page changes the type only; the mode is the one detected at import, or the one detected for a replaced image.
- Images never leave the device by default (§13).

### 4.2 Editing the image **[P0]**

- The image is edited on its Customisation sub-tab of the Images tab (§12), outside any String. It offers the rotation and the mirrors, plus the settings that adapt the image to the wish of the person:
  - adjustments: brightness, contrast, gamma curve (to emphasize key dark areas), light Gaussian blur (noise), grayscale conversion, thresholding;
  - automatic grayscale inversion: a dark string on a light support darkens; the error target image is therefore the inverse of the visual image (depending on the support color).
- The image settings belong to the image, not to a String. Every String that uses the image shares them, and they are stored with the image in the project (§9.1). They never change the imported image.
- The position, the size and the crop window of the image on the support belong to the String (§12, Data sub-tab).

### 4.3 Decoding and orientation per platform **[P0]**

- The backend never decodes a pixel. `core/src/format/codec/image_meta.cpp` checks the container structure (PNG chunks, JPEG markers, WebP RIFF), strips the metadata (SC-009) by copying the allowed segments byte for byte, reads the size of a PNG from its header, and checks the thumbnail limits. The EXIF segment is dropped by design, so the EXIF orientation is lost in the backend: each UI must apply it before it hands over the pixels.
- Decoding and encoding are the platform's system service (research D2 of spec 004). The UI decodes the image, applies the orientation, and passes the backend raw RGBA8 buffers for the pixel operations and PNG or original bytes for storage (§4.1).
- A stored source is upright: the image is straightened by the UI, so no reader needs to know the orientation tag.
- Capability per UI (an assessment from the platform APIs, not yet confirmed on each platform; each row is confirmed by a run before its UI is built):

| UI | System decoder | PNG, JPEG, WebP | EXIF orientation | Gap and decision |
|---|---|---|---|---|
| Windows Modern (WinUI 3) | Windows Imaging Component | WebP with the Windows extension (1809) | applied by the decoder | `webp-import` fallback declared |
| Windows MAUI | same API through WinUI | as WinUI | to check | check when the UI is built |
| Windows Legacy (Win32, Windows 2000 floor) | WIC, probably absent on Windows 2000 (to check) | not guaranteed | to check | no system decoder: fallback, or import disabled and listed in §2.3 |
| Linux GTK3 (Modern) | gdk-pixbuf | WebP only if its loader is installed | `gdk_pixbuf_apply_embedded_orientation` | WebP fallback if the loader is missing |
| Linux Xlib (Legacy) | none in Xlib | depends on libpng and libjpeg | to write | a system library becomes a dependency: validate on CentOS 5 and 6 |
| macOS (AppKit, SwiftUI) | ImageIO (`CGImageSource`) | PNG, JPEG; WebP by OS version (to check) | `kCGImagePropertyOrientation` | WebP by OS version |
| iOS (UIKit, SwiftUI) | ImageIO or UIImage | PNG, JPEG; WebP from iOS 14 (to check) | `UIImage` orientation | WebP by OS version |
| Android (Views, Compose) | BitmapFactory, ExifInterface | PNG, JPEG; WebP from API 14 | ExifInterface | Android 2.3 (API 9) has no WebP: fallback |
| Web (TypeScript, modern) | `createImageBitmap` or `<img>` | PNG, JPEG, WebP | applied by the browser (to check on the targets) | none expected |
| Web Legacy (Firefox 10) | none sufficient | no WebP; canvas does not apply the orientation | not applied | fallback, or import disabled and listed in §2.3 |

- Rule: every UI offers the same features (§2.2.1). A gap is either a per-case fallback declared in `docs/implementation/validation/fallbacks.json`, or a function disabled explicitly and listed in §2.3.

---

## 5. Path computation engines

Several computation modes to choose from, suited to the image type.

### 5.1 Vector mode / solid shapes (100% opaque black and white) **[P1]**
For logos, typefaces, icons, silhouettes. The user **selects the fill pattern**:
- **Hatching / parallel lines**: angle θ and spacing step.
- **Triangulation (constrained Delaunay)**: the string weaves a network of triangles between the contour nails.
- **Polygonal patterns**: squares, diamonds, honeycomb, generated inside the vectorized masks.
- **Eulerian continuous path (Chinese postman problem)**: route optimized to draw the edges without cutting the string.

### 5.2 Photographic mode / gradients **[P0 for the greedy algorithm]**
1. **Iterative greedy (Greedy Line Search)** — fast and robust:
   1. Initialize the error matrix from the target image (virtual canvas).
   2. From the current nail, test all admissible nails (non-adjacent, visible, valid tangents).
   3. Compute the error reduction (sum of the intensities of the pixels covered by the segment).
   4. Choose the segment that maximizes similarity to the target.
   5. Subtract the string intensity along the segment in the error matrix.
   6. Repeat until the line / length limit or an error threshold is reached.
2. **Regularized least squares (LSQR / NNLS)**: system `A·x ≈ b` (b = vectorized image, A = matrix of possible segments, x = pass coefficients). More homogeneous rendering, avoids the local saturation of the greedy algorithm. The resulting coefficients are then discretized into a continuous path.
3. **Metaheuristics (genetic algorithm, simulated annealing)**: mutation of populations of paths (adding, removing, inverting chords); suited to an elegant path with few lines.
4. Open architecture: the algorithm interface must allow other generic algorithms to be added.

### 5.3 Target performance
Computing 3,000 lines for 250 nails must not exceed 5 to 10 s on a modern consumer processor (CPU backend, standard resolution).

---

## 6. Physical modeling

### 6.1 Simulation resolution **[P0]**
The computation canvas depends on the string diameter.

- **Standard recommendation: 1 pixel = 1 string diameter.** `N_pixels = ⌈D_support / e_string⌉`.
  - Example: 500 mm support, 0.2 mm string → 2,500 × 2,500 px; 600 mm support → 3,000 × 3,000 px.
- Fewer than 1 px per string causes overlap errors (staircase, aliasing).
- **High quality (optional)**: 2 px per string (sub-pixel), memory ×4.
- **Low-memory fallback** (API 21, < 2 GB of RAM): 0.5 px per string (e.g. 1,250 × 1,250 px), memory ÷4.
- The engine selects the level according to the available RAM and can degrade it automatically.

### 6.2 Passing around the nail: tangents **[P0]**
The string does not go through the nail axis but around it.

- Model: nail = cylinder of radius `R_nail`; effective winding radius `R_eff = R_nail + R_string`.
- For each pair (A, B) of effective radii `R_A`, `R_B`, the algorithm computes **4 tangents**: 2 external (same direction of rotation at both nails) and 2 crossed internal ones (opposite directions).
- The choice of the tangent depends on the arrival angle from the previous nail (string continuity, tension, avoiding the string slipping off at sharp angles).
- The length of each segment is computed on the actual tangents, including the winding arc around the nails.

### 6.3 Winding direction: universal reference frame **[P0]**
"Right / left" is ambiguous depending on the approach direction. The internal model is therefore **the physical direction of rotation of the string around the nail**:
- **CW** (clockwise) or **CCW** (counterclockwise).

**Convention**: the direction is read **from the nail tip, looking toward its base** (in 2D, the nail axis points toward the viewer: this is the front view; in 3D, it is the nail axis, §3.6). Each instruction is expressed as: `nail A [CW|CCW] → nail B [CW|CCW]`. The tangent types are therefore `CW→CW`, `CCW→CCW` (external), `CW→CCW`, `CCW→CW` (internal).

Projection for the user (interface and voice), selectable in the preferences:
1. **Relative to the direction of travel** (vector `u = AB/‖AB‖`): "go around on the right / left".
2. **Absolute on the nail dial** (clock or cardinal points): the string arrives from the left → "pass over the top (12 o'clock)"; arrives from the bottom → "pass on the right (3 o'clock)".
3. **Technical**: CW / CCW display with a pictogram.

Voice prompts adapt their vocabulary so that they are immediately understandable by the operator facing their board.

---

## 7. Multi-spool (multi-color)

### 7.1 Palettes
- CMYK, grayscale (black, charcoal, light gray, white), or a custom palette of up to **12 string colors** (HEX/RGB code, measured opacity).
- Black/white or colored support.
- **Windows Modern UI (WinUI 3), owner decision of 2026-12-03**: the Spools tab offers no palette (CMYK, grayscale or custom). The person adds each spool with its own name and colour, up to 12 spools. A new spool is named Spool and is black, with an opacity of 0.1, a diameter of 0.1 mm and a length of 1000 m by default. The diameter spin buttons step by 0.1 mm.

### 7.2 Weaving strategies **[P2 for multi-color; both strategies are required]**

| Strategy | Principle | Advantages | Disadvantages |
|---|---|---|---|
| **Sequential** (spool by spool) | Color A is woven entirely, then B, then C, then D | Only one string change per color | The last colors strongly mask the first ones; optical blends are more rigid |
| **Interleaved** (optimal color at each step) | At each iteration, all colors are evaluated; the segment with the best colorimetric gain is applied | Clearly superior rendering and gradients | Requires juggling between strings or frequently tying / cutting |

The rendering differs significantly between the two: the user must be able to **compare the simulations** before choosing. Each instruction carries a spool identifier.

**Windows Modern UI (WinUI 3), owner decision of 2026-12-03**: the Parameters sub-tab of the String tab and the Spools tab offer a weaving strategy choice only when several spools are chosen. With one spool the path is computed sequentially. With several spools both strategies are offered:
- **Sequential**: the spools are woven one after the other, in the order of the list. Each spool is woven until its budget is used (its available length, capped by `max_length_m`), or the error threshold or the line count is reached. The next spool then starts at the nail where the previous one ended.
- **Interleaved**: at each line, the candidate segment with the largest error reduction is taken among the spools that still have length. Each spool continues from its own last nail. A spool not yet used starts at the nail where the last segment ended. A tie goes to the spool earlier in the list.

---

## 8. Exports and printing

### 8.1 PDF nail template **[P0]**
- **Nail plan** of a nailing area (Nail positioning page, §12): **1:1** scale (actual size), vector, on A4 or A3 sheets. It prints at actual size when the print dialog is set to 100 % or to no scaling.
- Each nail is a circle of its diameter at its position, with its **number**: its label when it has one (§9.1), else its identifier. The manual instructions (§8.2) show the same number. The plan does not renumber the nails. The numbers read upright in portrait orientation.
- The nailing area **outline** and a **centring crosshair** at the centre of the nailing area's bounding box are drawn on the sheets.
- Customizable **scale factor** of the Positioning template: a zoom in % or a forced target dimension, with or without enlargement. The nail plan has no scale factor.
- **Positioning template**: its nails carry the numbers of the nail plan, and its centring crosshair is drawn on each sheet whose printable area holds the centre of the frame's bounding box. No option turns the numbers or the crosshair off in this version.
- **Tiled printing (tiling)**: automatic splitting across several A4 / A3 sheets with overlap, and a print margin identical on the four edges (0 to 50 mm, default 5 mm) and cross-shaped registration marks at the four corners of the printable area of each sheet. The nail plan uses an overlap of 10 mm between neighbouring sheets and a margin of 5 mm. Each sheet of the nail plan has a caption with the nailing area name, the tile number, the column and the row. A nail in an overlap band is drawn on each sheet that shows its area, with the same number.
- **Direct printing** to the system printers: Windows spooler, macOS/CUPS, Android Print, AirPrint. Where no PDF handler is installed, the Windows Modern UI disables the Print command and keeps Export PDF (§2.3).
- **AR marker sheet** **[P2]**: the four fiducial markers of the augmented-reality placement, 1:1, with their coordinates (§8.4.2).

### 8.2 Manual instructions
- Text / CSV list: `12 → 154 → 3 → 89 …` with winding direction and spool.
- **Illustrated PDF data sheet**: path diagram, total string length per color (with a 10% safety margin), number of passes per nail (mechanical saturation), number of lines, project parameters.

### 8.3 Exports for digital machines **[P2]**
**Nail list export** (positions, for automated drilling or nail insertion) and **path export**:

| Format | Content | Use |
|---|---|---|
| **Nails CSV / JSON** | `id, x_mm, y_mm, diameter_mm, type` (3D: + `z_mm, ax, ay, az, length_mm, side`, §3.6.8) | Drilling / nailing machines, import into other software |
| **Nails DXF / SVG (circles)** | One point or circle per nail at 1:1 scale | Laser cutters (pre-drilling), CAD |
| **Drilling G-code** | Drilling cycle at each nail, configurable feed rates | CNC milling machines |
| **Weaving G-code** (`.gcode`, `.nc`) | XY(Z) tangent points, `F` speeds, head orientation according to CW/CCW, `E`/`W` string payout and tension axis | Winding heads, CNC, modified 3D printers |
| **Structured SVG** | Continuous 1:1 polyline, metadata and one layer per spool (`layer_spool_1`…) | Plotters (AxiDraw), lasers |
| **Machine JSON / CSV** | See schema below | Robots, controllers (PLC), API |

Machine JSON schema (fields `from_side` / `to_side` ∈ `CW` / `CCW`):
```json
[
  {
    "step": 1,
    "from_nail": 12, "from_side": "CW",
    "to_nail": 87,   "to_side": "CCW",
    "spool_id": 0,
    "length_mm": 412.35
  }
]
```

### 8.4 Augmented-reality nail placement **[P2]**

The camera of a phone, tablet or computer shows, over the real support, where each nail goes, so the nails are driven without a printed template. It complements the PDF template (§8.1), which stays the reference and the fallback. Two ways to find the position of the support (§8.4.1, §8.4.2) feed one placement session (§8.4.3).

**Common principles**
- **Input**: the nail layout of the project (§3.3, §3.4; in 3D §3.6.3) in the coordinate system of the frame, in mm. **Output**: the nails drawn at real scale over the camera image, each as a cylinder with its real diameter and protruding length, along its axis (in 3D, §3.6.3; z = 0 and normal axis for a flat support).
- Both ways produce the same thing: a **pose**, the position and orientation of the camera in the coordinate system of the frame, with a quality estimate (residual error in mm). Everything after the pose (drawing, session, verification) is shared.
- **Where the code lives**: detection and pose estimation work on grayscale camera frames and camera intrinsics and are written once in the C++11 backend (module `loomora-ar`, §14). Each UI only captures the frames and draws the overlay with its native tools. A system AR framework (ARKit, ARCore) **may** supply the camera intrinsics and the motion tracking between two detections where it exists; the application never depends on it (universal method first, §2.2).
- **Camera calibration** **[Proposal]**: the intrinsics come from the system when it gives them, otherwise from the camera metadata (focal length, sensor size) and are refined from the markers or the contour in view.
- **Flat support first**: modes A and B are required for a flat frame (§3.1). Non-flat supports (§3.6): mode B only, with markers at known 3D coordinates (§8.4.2); mode A is not provided (§17).
- **Privacy** (§13): the frames are analysed on the device, never stored and never sent.

#### 8.4.1 Mode A — film the shape

1. The user films the support with the whole frame in view, moving slowly.
2. **Detection**: edge detection (§3.4) and extraction of the closed contours; the interior contours of the layout (exclusion shapes, §3.1) are used when visible.
3. **Matching**: each candidate contour is compared with the outline of the frame in the project, **at its real size** (the dimensions in mm are known); the best match, if any, gives the pose.
4. **Verification** before any nail is shown:
   - the outline of the frame is drawn over the real contour and the user **confirms** it;
   - the dimensions measured on the image are compared with the expected dimensions; beyond a tolerance, the application warns that the object may not be this frame (**[Proposal]** default 3 %, to be set by trial);
   - the residual error is displayed; above the tolerance of §8.4.3 the nails are not shown.
5. **Symmetric shapes**: a circle, a square or a regular polygon looks the same after a rotation, so the contour alone does not give the orientation. The user then **taps the reference** (nail 1 or the "top" of the layout) and the application checks it against the layout (§6.3: universal reference frame).
6. **Conditions**: a closed contour with enough contrast against its background (the application reports a lack of contrast) and an even lighting; a frame partly hidden by the hands is tracked from the previous pose.

#### 8.4.2 Mode B — four markers

The four markers are the "reference marks" of the layout, and the application defines them:
- **Type**: four **square fiducial markers with a binary code** (ArUco-type dictionary), with the **identifiers 0 to 3**, so that each one is recognised and the orientation is never ambiguous. The dictionary and the detection library are chosen when the feature is built (§16.2 no. 15).
- **Marker sheet**: the application exports them as a 1:1 PDF (§8.1) to print and cut out, with their side (default 40 mm, configurable), their identifiers and their coordinates (x, y, z) in the frame coordinate system.
- **Layout**: by default the four markers sit on the corners of a rectangle centred on the frame (centring crosshair of §8.1), its size being the bounding box of the layout plus a margin (default 30 mm), on the surface that carries the frame (board, wall, table). The user may choose another rectangle or other positions and enters the coordinates; the application always displays the expected distances between the markers (sides and diagonals) for checking the placement with a tape measure. **The positions are the weak point**: an error in the placement of a marker moves every nail by the same amount, so a placement tolerance of 1 mm is asked **[Proposal]**.
- **Pose**: the 4 corners of each marker give 16 image points of known position, enough for a flat or a 3D pose with a redundancy: the residual error checks the placement of the markers and the printing scale. A pose can be computed from fewer than four visible markers, with a lower quality.
- **Non-flat supports** (§3.6): the markers are given 3D coordinates; they need not be coplanar. Hidden nails are drawn behind the mesh of a `solid` or `shell` support (occlusion by the mesh, §3.6.1) **[P2]**.

#### 8.4.3 Placement session

- **Display**: the nails still to drive are drawn in 3D over the image, the current nail highlighted with its number (§3.3, §6.3 numbering) and its depth marker (base on the surface, tip), the nails already driven dimmed. Option: only the next N nails, or only a region, to keep the image readable.
- **Order**: by increasing number, or by a sweep of the support (nearest neighbour) to limit hand movements; the user can jump to any nail.
- **Real time**: the overlay follows the camera at the display rate of the device; the analysis runs off the UI thread (§13). Where the tracking is lost, the overlay disappears and the application re-detects the frame (mode A) or the markers (mode B) without losing the progress.
- **Confirmation and undo**: the user confirms each nail by touch, key, volume button or voice, in the same way as the Player (§10.1; voice through the system APIs only). A step back is always possible.
- **Persistence**: the progress is application data, not stored in the `.loomora` file, keyed by the project and the nail layout, written at each confirmation as in §10.2.
- **Accuracy**: the estimated pose error in mm is always displayed, with a warning when the camera is too oblique or too far. The overlay is hidden when the error exceeds the tolerance (**[Proposal]** default 2 mm). The numerical targets (error, frame rate, distance) are set by benchmark on real devices; none is promised before.
- **Check on the real support**: every nail position on the overlay is displayed with its coordinates (x, y in mm) and its distance to the two nearest nails already driven, so that the user can measure with a ruler when in doubt.

**Platforms and degradation**
- The UIs offering it have **the same screens and the same behaviour** (§2.2.1); only the layout adapts to the device. Camera capture: CameraX or Camera2 (Android, API 24+, ARCore when present), AVFoundation and ARKit (iOS, iPadOS), the system camera APIs of the desktop platforms (webcam, tablet), `getUserMedia` with the detection in WebAssembly (PWA, WebXR optional).
- A function a platform cannot provide is **disabled explicitly**, with its reason, and listed in §2.3: no camera, no permission, Legacy UI on which no trial proved it. The PDF template (§8.1) always remains.
- The Windows Modern UI does not offer the augmented-reality group in this version: it is disabled, with its reason, and listed in §2.3.
- Limited devices (§2.3): lower analysis resolution and rate, mode B (cheaper) proposed first; no GPU is required.

---

## 9. Path exchange, server and Bluetooth

A path computed on a powerful machine (PC, Mac, Linux, server) must be importable on a workshop terminal (phone, tablet, controller).

### 9.1 `.loomora` project and path format **[P1]** (validated, decision 16.5; rewritten 2026-11-17 from spec 002)

The byte-level specification is `docs/implementation/specs/002-loomora-file-format/contracts/project-format.md`; this section states the requirements and the structure. Where the two differ, the contract wins.

**Principles**
- A **project** file: one self-describing archive that holds everything the person created: **several frames** (2D and 3D side by side), **several nail layouts** per frame, **several source images**, **several spools** and **several results** (string paths). One format for the file (import / export / sharing), the network (§9.2), Bluetooth (§9.3) and the PWA.
- Self-describing, versioned, verifiable, readable without Loomora (JSON in a ZIP archive).
- Architecture-independent: UTF-8 text, **explicit little-endian** binary (no "native" serialization: cf. big-endian PowerPC, §2.1.1). The writer is deterministic: the same project and options give the same bytes on one platform, and the same file structure and decompressed content on every architecture (FR-004 of spec 002; the compressed bytes of deflated entries may differ between platforms).
- The path is **stored, not recomputed** on import: the results of a computation may differ slightly from one architecture to another (§13).
- The file is changed **only by the application's edit mode**, on an explicit save (atomic: the previous file stays complete until the new one is). **Use mode** (select a result and weave) only reads it. The file holds **no weaving progress** and nothing the application changes while the person weaves: progress is **application data** outside the file, keyed by the project identifier and the result identifier (§10.2).
- When a support, a fixed nail set or an image is deleted, the results computed with it are deleted too, after the person confirms. When a spool is modified, the results that use it are deleted, after the person confirms. Editing a String, a support, a fixed nail set or an image never changes a saved result, because each result keeps the String it was computed with. Identifiers are stable and **never reused** in a project, so application data of a deleted result can never attach itself to another one.

**Container**
- ZIP archive (PKWARE APPNOTE 6.3; methods *stored* and *deflate* only; ZIP64 when needed), extension `.loomora`, MIME type `application/vnd.loomora+zip`. First entry `mimetype`, stored, at offset 0.
- Strict reader: relative UTF-8 entry names without `..`, `.`, empty component, `\`, drive letter or control character; no duplicate name after ASCII case folding; no symbolic link, device or socket; entries that do not overlap; no encryption.
- File association in each OS (double-click, "Open with", Android / iOS share sheet, drag and drop, PWA *File Handling*).

**Geometric convention (common to the whole file)**
- Unit: millimeter. Origin: center of the support's bounding box. X to the right, Y up; Z toward the viewer (right-handed coordinate system); z = 0 for a planar support.
- **Front** view (the viewer's side of the artwork). **CW / CCW** (§6.3) are defined in this coordinate system, seen from the nail tip (in 2D, the nail axis points toward the viewer: front view). A "mirror" export is an explicit processing step, never implicit.

**Archive entries** (one folder per item, so that adding, removing or replacing an item does not rewrite the others; `<fid>`, `<lid>`, `<iid>`, `<rid>` are the decimal identifiers of the frame, layout, image and result)

| Entry | Req. | Content |
|---|---|---|
| `mimetype` | yes | `application/vnd.loomora+zip` |
| `manifest.json` | yes | See below |
| `spools.json` | yes | The spools (strings) of the project |
| `frames/<fid>/frame.json` | per frame | Frame: name, kind (`2d` / `3d`), dimensions, background color, outline and exclusion zones (type, parameters **and** resolved polyline), surface and body (§3.6.1, §3.6.2) |
| `frames/<fid>/mesh.bin` | 3D frame with a mesh | Support mesh (§3.6) |
| `frames/<fid>/mesh-source.<ext>` | no (full only) | Original mesh file |
| `frames/<fid>/layouts/<lid>/layout.json`, `nails.json` | per layout | A nail layout of the frame: its description and the list of nails |
| `images/<iid>/image.json` | per image | Image description (name, color mode, shape, dimensions) |
| `images/<iid>/source.<ext>`, `target.png` | no (full only) | Source image, processed target image |
| `images/<iid>/thumb.png` | yes | Thumbnail |
| `results/<rid>/result.json`, `sequence.bin`, `thumb.png` | per result | A result: the frame, the layout or the nails, the image or images (3D: the views, §3.6.5) and the spools it uses, its weaving sequence and its thumbnail |
| `results/<rid>/settings.json` | no (full only) | Computation parameters for reproducibility (algorithm, seed, resolution, preprocessing, engine versions); not interpreted |
| `compute.json` | no (full and light) | The compute parameters of the project (spec 004, ADR 0029, which replaces `x-loomora/jobs.json` of ADR 0025): see below |
| `x-<namespace>/…` | no | Third-party extension entries: kept and copied on rewrite; `x-loomora/` is reserved for the product |

A result refers to **one frame, one layout of that frame or the nails of an anchored run, one or more images and a selection of spools**; the spool numbers of its `sequence.bin` are indices into that selection.

**`manifest.json`**
- `format`: `{ "name": "loomora", "major": 1, "minor": 0 }`; `min_reader`: minimum reader version.
- `project_id` (UUID v4, stable across exports), `title`, `created_at`, `modified_at` (UTC, ISO 8601).
- `generator`: application, version, platform, architecture.
- `profile`: `full` | `light` (see below); `editable` (false for `light`).
- `counts`: number of frames, layouts, images, spools, results; `next_id`: the next identifier of each kind (it only increases); `order`: the display order of each kind.
- `entries`: for each entry except `mimetype` and `manifest.json`, the uncompressed `size` and the `sha256`.
- `required_features`: list of features the reader must handle (empty for a planar project; derived from the content: `surface_mesh`, `string_levels`, `multi_view_target`, §3.6); a reader that does not handle one rejects the file and names it.
- `extensions`: free object with keys prefixed by a namespace (ignored by readers that do not know it).

**`spools.json`** — an object `{ "spools": [ … ] }` whose array holds `{ id, name, color, opacity, diameter_mm, available_length_mm?, material?, domain? }` (`domain`: `exterior` | `interior` | `both`, §3.6.4).

The opacity of a spool is from 0.001 to 1 (a new spool starts at 0.1, see §7.1) and is set on the Parameters sub-tab of the String tab of the Windows Modern UI (WinUI 3).

**`nails.json`** (one per layout) — an object `{ "nails": [ … ] }` whose array holds `{ id, x, y, diameter, kind, label? }`; a 3D nail adds `z`, `axis`, `length`, `side`, `face` (§3.6.3):
- `id`: unique u32 within the layout, not necessarily contiguous;
- `kind`: `boundary` | `exclusion_boundary` | `interior`;
- `label`: number displayed on the template and in the player, if it differs from `id`;
- `axis`: unit vector base → tip (default: toward the viewer); `length`: length protruding from the surface; `side`: `exterior` | `interior`; `face`: attachment triangle and barycentric coordinates.

**`mesh.bin`** (non-flat supports, §3.6; little-endian) — header (`"LMMS"`, version, flags), vertex and triangle counts, positions (f32, mm), triangle indices (u32), optional normals and UVs, then a CRC32 per 1 MiB block so that ranges can be read and verified. `frame.json` carries the `body`, the flags (watertight, manifold, counts), the name and fingerprint of the original file and the optional parametric construction (primitive, extrusion, revolution, booleans) so that the frame can be edited; the original file may be attached as `mesh-source.<ext>`.

**`result.json`**: id, name, creation time, `frame`, then `layout` (a fixed nail set) or `nails` (the nail positions of an anchored run, in the form of a layout `nails.json`), the `images` used (3D: each with its view: position, target, up, orthographic or perspective projection, size and weight, §3.6.5), the `spools` used with the string length of each, the step count, whether levels are present, the `string` it was computed with (a snapshot that is never edited after the save), the thumbnail and the settings. For an anchored run, the Workshop, the Nail positioning page and the path exports read the nails from the result and never place them again.

**`sequence.bin`** (little-endian)
```
"LMSQ" | version u8 | header flags u8 (bit 0: levels present) | count (varint LEB128) | records… | CRC32 u32
record: nail_id (varint) | flags u8 | level u8 (if header bit 0; pass height, 0 = base, §3.6.4)
flags: bit 0      = rotation at this nail (0 = CW, 1 = CCW)
       bits 1–2   = type (0 segment, 1 start, 2 end, 3 reserved)
       bits 3–7   = spool index (0–30 into the result's spool selection; 31 = escape, followed by a varint)
```
Semantics: the records are in weaving order.
- `start`: the spool's string is attached to the nail (knot).
- `segment`: the spool's string goes from the nail of its previous record to `nail_id`, with the winding direction indicated at `nail_id`; the rotation at the starting nail is that of the previous record of this spool. The tangent type (CW→CW, CCW→CCW, CW→CCW, CCW→CW) is deduced from it.
- `end`: the string is cut / fixed at this nail.

The step list of the machine JSON (§8.3) can be reconstructed losslessly from this encoding. About 3 bytes per step (≈ 15 KB for 5,000 steps), which suits Bluetooth.

**`compute.json`: the compute parameters** (ADR 0029, which replaces the extension entry `x-loomora/jobs.json` of ADR 0025). The parameters that the Strings, the images and the layouts need even when no result exists are kept in this official entry, at the root of the archive, in the `full` and `light` profiles, so the format version does not change. Its members, closed lists and ranges are those of ADR 0025, 0026, 0028 and 0033, and its official schema is `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json` (contract §4.7); they are not repeated here. Every top-level member but `version` is optional. When `compute_nails` is present, its `count` and `seed` are required (ADR 0033), and its `image` is required for the `edge`, `density` and `mesh` placements and optional for `outline`. Each entry of the `layouts` member has a `min_distance_mm` greater than 0 and at most 1000. A value out of range, a token outside its list or a missing required member is refused with `LOOMORA_ERR_INVALID_ITEM`, and the message names the field. An identifier that names no item is pruned with a warning, never an error. Changing the entry removes no result: it is not an input of a stored result.

**Strings in `compute.json`** (ADR 0046, spec 014, replaces the compositions of ADR 0035). A String is the computation input of the project. The entry holds the object `strings`, keyed by the decimal identifier of each String as `layouts` and `images` are, with `next_string_id`, a counter that never decreases and is bounded at 2^32 (compatible with 32-bit and 64-bit platforms, as ADR 0030). A String names one support (`frame`), one image (`image`) and its spools, and one nail layout of that support (`layout`) only when the support has fixed nails. It holds its name, its `placement` (the position and size of the image on the support, and the crop window) and its `compute` object: the compute parameters and the result name, which are the members of the former `compute_path` other than its frame, layout, image and spools. An identifier is never reused in the project. The `compositions`, `next_composition_id` and `compute_path` members are removed, and files saved with them are not converted.

**Images in `compute.json`** (ADR 0046, ADR 0048). Each image record holds its `adjustments` (tones and filters) and its `geometry` (rotation, kept as typed in [-180, 180], and the horizontal and vertical mirrors). It holds no anchored nails. An image has zero or more anchored nail sets, each stored as an item of the image with its name. The rules of a set are in `compute.json` under `anchored`, keyed by the set id, and hold the fill (`placement`: `edge`, `density`, `mesh` for the grid following the contours, or `motif`, as the image type allows), `max_nails` (required, from 5 to 100,000), `seed`, `min_distance_mm`, `nail_diameter_mm` and the object of the chosen fill. Every String that uses the set shares these settings. No anchored nail position is stored, because the nails are placed at each run.

Validation refuses a String whose support has fixed nails and that uses an anchored nail set (`string.nail_source_conflict`). It also refuses a String that names both a fixed nail set and an anchored nail set. A String with a missing support, layout or image, or with no nail source, is kept with the warning `jobs.string_incomplete` and cannot be computed (ADR 0035 point 3).

**Everything typed in the editor is kept.** Every value that a person enters in the editor is stored in the `.loomora` file and read back when the project opens (ADR 0049). The exceptions are the view options (show area, show nails, enlarge nails, zoom and rulers), the derived values (the height in cm, the warning icon and the anchored preview), and the application settings (the file `settings.json` of the application data folder, §10.2).

**No weaving progress in the file.** There is no `progress.json` and no field for the position or the string consumed. The step is kept by the application (§10.2), keyed by `project_id` and the result identifier. The bookmarks are the member `bookmarks` of `result.json` (ADR 0049), so adding or removing one changes the file at the next save. Opening a project in use mode never changes a byte of it, nor its modification time.

**Export profiles and result subsets**
- `full`: everything, including the source and target images, the mesh source and the parameters. Only a `full` project can be edited.
- `light`: without the source and target images, `settings.json`, the mesh source, the mesh UVs and the third-party extension entries (`x-<namespace>/`, other than the official `compute.json`), and **read-only**; used for Bluetooth and small terminals. The mesh geometry (positions, indices, normals) keeps identical values; thumbnails and `compute.json` are kept.
- Both profiles can be exported with **a subset of the results**: the file then holds the chosen results and exactly the frames, layouts, images and spools they use; `project_id` is kept.
- The EXIF / GPS metadata of embedded images is **always stripped**.

**Versioning**
- *Minor* (added optional fields, entries or enumeration values): a reader ignores unknown fields and keeps unknown entries when rewriting.
- *Major* (any other change): an old reader rejects the file with an explicit message (`min_reader`). A recent reader can read all previous majors.

**Mandatory validation on import** (the reader reports every issue; the project is valid only without error)
- Container checks; `sha256` of every entry and CRC32 (ZIP, `sequence.bin`, `mesh.bin` blocks); JSON schemas; unique identifiers per kind and valid references between entries (a layout belongs to the frame of its result, every spool of a sequence is in the result's selection); finite numbers; nails within the frame (tolerance); nails of a sequence exist in its layout; warning if the minimum nail-to-nail distance is not respected.
- **No hard limit** on the number of elements or on the size: nothing is refused for being large. Above thresholds (starting values: 100,000 nails per layout, 5,000,000 steps per result, 5,000,000 triangles per mesh, 256 MiB decompressed, 1,000 items per kind) a **warning** is shown on opening and on saving, and never blocks. A file is refused only for an abnormal decompression ratio (a *decompression bomb*) or when an allocation or a write fails, with a defined error and nothing damaged. Reading is streamed, so memory stays bounded on 32-bit and 1–2 GB machines.
- Rejection of absolute paths, `..` and symbolic links (*zip-slip*); no executable content.
- `loomora validate <file>` command (CLI, Windows, Linux and macOS hosts), also available as a probe mode of every UI.

**Mapping to transports**
- **File**: system save / open / share; PWA: *File System Access*, download, *Web Share Target*.
- **HTTP** (§9.2): `GET /project/<token>/export.loomora?profile=light|full&results=<ids>` (resumable via `Range`); the `results` parameter selects the results to export (all by default). No route carries progress into a project file.
- **BLE** (§9.3): `light` profile of one or several results sent as a series of entries (name, size, content) with a CRC32 per block, then verification of the `sha256` of each entry against the manifest; the receiver rebuilds a local `.loomora`.
- **QR code**: contains only the pairing link, never the project.

**Tests**: reference files produced on each architecture and read back on the others (including big-endian and 32-bit), byte-identical output of the writer, lossless round trip (open, export, validate), a corpus of invalid files, reader fuzzing, and an independent checker written without the library.

### 9.2 Embedded web server **[P1]**
- The software includes a micro HTTP / WebSocket server (Rust: `axum`/`tokio`), with no external dependency; its implementation is part of Loomora.
- It can also run **headless on a server** (CLI binary) to compute remotely.
- **QR code pairing**: URL `http://<IP>:<PORT>/project/<TOKEN>`; the phone scans it and loads the project (all of it, or the results the person chooses: `export.loomora?results=…`, §9.1) into its persistent local cache. mDNS / Zeroconf discovery.
- **Bidirectional** synchronization: weaving progress is reported in real time from the phone to the PC (WebSocket). Progress is **application data** keyed by the project identifier and the result identifier, never part of the `.loomora` file; its messages and its merge rules are specified with the application data, not with the file format.
- Security: limited-use access token, listening on the local network by default, optional TLS for remote access.
- **Privacy**: remote computation is an explicit option. The image is sent only to a server chosen and operated by the user, with their consent, never to a third-party service by default.

### 9.3 Bluetooth Low Energy **[P1]**
For workshops without a local network or for direct machine control. `btleplug` on desktop; native bridges CoreBluetooth (iOS/macOS) and Android BLE.

Custom GATT profile (proprietary 128-bit UUIDs to be generated; **do not** use the reserved 16-bit SIG space):
- **Metadata** (Read): project ID, the results of the project (identifier, number of nails of its layout, number of steps, spool colors).
- **Sequence transfer** (Write / Notify): the `light` profile of the chosen result or results, as blocks fragmented according to the negotiated MTU, **CRC32 per block**, resume on missing block.
- **Tracking / control** (Read / Write / Notify): project and result identifiers, current step, play/pause, winding direction, confirmation acknowledgments. The step is application data (§10.2), not written into the project.

---

## 10. Weaving workshop (Player)

### 10.1 Display and scrolling modes **[P1]**
Full-screen interface for smartphone / tablet, large type: current nail, next nail, winding direction (projections of §6.3), active spool, progress.

Three scrolling modes:
1. **Manual**: touch, keyboard keys (arrows, space), Android / iOS volume buttons.
2. **Automatic**: adjustable pace (e.g. 1 instruction every 3 to 10 s) with an optional pace beep.
3. **Voice (hands-free)**: keywords "Next", "Repeat", "Previous"; speech synthesis (TTS) in the application language ("Nail 84 on the right"). Recognition and synthesis go **exclusively through the system APIs** (no embedded engine). If the API is absent or unavailable offline, recognition is disabled and the application falls back to manual / automatic; synthesis alone may remain.

**Step back** in case of a handling error, in all modes.

### 10.2 Strict progress persistence **[P0]**
- **Synchronous and atomic** write (a temporary file, then replaced) at each step.
- Data kept per result: project ID, **result ID**, index of the active instruction, current spool and string length consumed. The progress is **application data**: one small file in the application data folder, keyed by the project identifier (`project_id`) and the result identifier of the manifest, and is **never written into the `.loomora` file** (§9.1). Opening a project and weaving never changes it. Each result of a project has its own progress.
- Bookmarks are kept in the project, per result (§9.1).
- The workshop **mode** (manual, automatic or voice) and **pace** (an integer from 3 to 10 seconds per nail) are kept in the application settings file `settings.json` as `workshop_mode` and `workshop_pace`. A missing or out-of-range value gives the default: manual mode and 5 seconds per nail. The export choices of a light project are kept in the application settings file `settings.json` as `export_choices`, stored per project file path (the key is the full path, case-folded on Windows). They are written only when the person changes a choice. The project file is not written for them.
- Identifiers of deleted results are never reused (§9.1): the progress of a result that no longer exists in the file can be detected and never attaches itself to another result.
- Abrupt shutdown, memory purge, battery shutdown: reopening on the last validated step, without loss.
- The image computation is not saved (§2.4).

### 10.3 Resynchronization / unweaving **[P1]**
When the user no longer knows where they are:

1. They activate "I am lost". The application asks them to **undo the string of the last nail touched** and to enter its number.
2. If this nail appears only once in the recent window of instructions, the position is realigned.
3. Otherwise (frequent ambiguity in dense areas), it asks them to undo a 2nd nail, then a 3rd if necessary.
4. Search for the **reverse** subsequence `(… Z → Y → X)` in the instruction list to find the step index unambiguously; the CW / CCW direction may be requested to resolve a residual ambiguity.
5. Safe resume at step N−k.

**Multi-spool:**
- Sequential mode: the search is restricted to the instruction range of the current color.
- Interleaved mode: the user indicates the color of the string being undone; the algorithm filters the corresponding subsequence and **warns if another spool was crossed or blocked on top**.

---

## 11. Internationalization **[P0 for the architecture]**

The application must be translatable into **any language**.
- Decoupled format: Project Fluent (`fluent-rs`) or JSON / gettext PO; complex plurals and genders handled.
- Language files (`fr.ftl`, `en.ftl`, `es.ftl`, `de.ftl`, `zh.ftl`, `ar.ftl`…) in the assets, extensible by the community **without recompilation**.
- **Import of a custom language pack** from the settings.
- Languages shipped at a minimum: French, English.
- **Single source of texts**: the strings come from the core (`loomora-i18n`) for all native UIs, with no translation resources specific to each platform, so that language packs (community or imported) work everywhere without recompilation. Only the labels required by the stores and the systems (application name, permission texts) are translated in the native resources.
- **RTL**: dynamic layout mirroring (Arabic, Hebrew, Farsi).
- **Fonts** with full Unicode coverage (Noto Sans): Latin, Cyrillic, Greek, Arabic, Devanagari, CJK, technical symbols.
- **Multilingual TTS**: synchronizes with the chosen language and selects the matching system voice.
- The direction instructions (§6.3) are localized (dial, right/left).

---

## 12. Interface and user flow

```
1. Inputs               2. Computation        3. Fabrication         4. Tracking
 - Images (import,      - String: support,    - PDF/CNC export  →    - Player
   customisation,         image, spools,      - Printing             - Persistence
   anchored nails)        parameters          - BLE/QR transfer      - Unweaving
 - Supports, exclusions - Run: CPU/GPU        - AR nail placing
   and fixed nails        engine, live
 - Spools                 preview  →
```

The inputs (images with their anchored nail sets, supports with their fixed nail sets, spools) are data only: they are entered once and reused by any number of Strings. A String combines them and generates the string path. A fixed nail set is always used with the support it belongs to.

**Windows Modern UI (WinUI 3), editors of the Supports, Images, String and Spools tabs**: the "+" button of each tab opens the editor of one element.

1. Changing the tab while an editor is open saves the element (an edit) or adds it (a new element), then changes the tab.
2. Coming back to the tab shows the editor of that element again.
3. Clicking the tab already selected saves the element or adds it, then shows the list of the tab.
4. An element that cannot be saved (invalid input) keeps its editor open with the input, and the tab does not change. The reason is shown.
5. On the Images tab, "+" imports an image through the file picker and opens its editor on the Source sub-tab. The image file is added to the project at import, and the new image has no anchored nail set until the person adds one, and a new set has no rules until a fill is picked. If the person cancels the file picker, no image is added and no editor opens.

**Windows Modern UI (WinUI 3), Supports list**: the list opens with a short introduction: what a support is for, its image (the exploded view of `ui/assets/exploded-view/overview-support.svg`) and a pointer to the "+" button. It is shown above the list only, not in the editor.

**Windows Modern UI (WinUI 3), Supports, Images, String and Spools**: each tab opens with a short introduction, the same kind as the Supports list: a text and the exploded view of its layer. Images, String and Spools show it above their list only. The images are `ui/assets/exploded-view/overview-image.svg`, `overview-strings.svg` and `overview-spool.svg`. `overview-nails.svg` is no longer shown.

**Windows Modern UI (WinUI 3), Images list warnings**: a row of the Images list shows a warning button, placed before its "…" button, when its image has an issue. The issues are: a Solid shape image with no anchored nail set ("No anchored nail set. A String that uses this image needs one."), and an anchored nail set with no fill (`Anchored nail set "<name>" has no fill.`). A warning is advisory and refuses nothing. The tooltip of the button lists the issues, and a click, Enter or Space opens them in full in a flyout. The button is named Warning for the image. The warnings follow the anchored sets and the type of the image as they change. The sets are read from the project editor: the page opens it when the Images tab is shown for a full project. A light project has no editor, so its list shows no set warning.

**Windows Modern UI (WinUI 3), introduction images**: when the tab of Supports, Images, String or Spools opens, the highlighted layer of its introduction image blinks three times, each cycle 0.5 s, between the blue layer and the same picture with no highlighted layer (`ui/assets/exploded-view/overview-plain.svg`). The rest of the picture does not change. No blink when the system animations are off (Windows Settings, Accessibility, Animation effects).

**Windows Modern UI (WinUI 3), Supports editor**: the editor has the sub-tabs Shape and Fixed nails, in this order. Every sub-tab of a saved support is reachable at once. Both sub-tabs share one stage of the support, which belongs to the whole editor, with the rail of their fields beside it, or under it on a narrow window. The default window (1216 x 780 px) keeps the rail beside the stage at 100% display scale only: at 125%, the window is too narrow and the rail goes under the stage. The sub-tabs stand above the rail they switch. On Shape the stage draws the support alone, and on Fixed nails it adds the nailing area and the nails of the chosen set. Each sub-tab opens with a short text that says what to do. On Fixed nails, it says that the sub-tab is optional and sets the nails whose position does not depend on the image, that the nails can be set with the image instead. Shape holds the name, the colour, the shape and its sizes, the nesting, the support type, the nail side and the exclusion zones. The colour keeps the letter case it was typed in. The exclusion zones are stored on each change, although their section stays disabled. The name of a support is the description of its shape, such as Circle 200 mm, and it follows the shape until the person types a name. The + of the list opens the shape catalogue, and a click on a shape creates the support at once with the default values of that shape, then opens its editor. On Shape, a valid value is stored on commit, by Enter or when the field loses focus. A refused value is not stored, and its reason shows in the message bar of the editor. A text that is not a number is refused with its field reason ("<label>: must be a number"). The editor has no Next, no Finish and no removal: the page title returns to the list, and a support is removed only from the menu of its row in the list. Fixed nails shows the fixed nail sets of the support in a dropdown, with + to start a new set and − to delete the chosen set. The sub-tab opens on the first set. A support with no set shows the dropdown empty, with + as the main action, in the accent colour. The dropdown stays enabled with or without a set, except while a store of the support is pending: + lists the new set at once, selects it and selects its name. The dropdown is editable, so the name is typed in it. A blank name falls back to the description of the nailing area, such as Circle 70 mm, which follows the shape until a name is typed. The offset is not part of the description. The name is stored on Enter or when the dropdown loses focus, and a name that another set uses is refused. A new set takes one of the nailing area shapes of the support picker (CSV coordinates are disabled with their reason), its sizes and offset, a fill, the maximum number of nails (a whole number from 5 to 100,000, default 500), the nail diameter and the minimum distance, which is measured between nail centres (1 cm by default). Every placement of the product, whether a fixed nail set on Supports or the anchored nails of an image on Images, keeps each nail centre at least the minimum distance from the edge of the support, measured on the support before the nailing area cuts it, with no exemption for nails on the nailing area outline. The preview of the anchored nails of an image is the one exception, because it has no support (see the Images editor). The fields of a set stand in three blocks that open one at a time, the first open when a set is chosen: Layout (the shape, the fill, the placement and the check box Combine with outline when the fill is Interior), Size and position (the grid spacing when the fill is Interior, the sizes and the options of the shape, and the position) and Nails (the maximum number of nails, the diameter and the minimum distance). Every control of the Fixed nails rail takes the width of the rail, and X and Y, the position of the nailing area, share one row in halves. Each nailing area shape has a thumbnail that keeps the proportions of the shape, and each fill has an icon. The thumbnails draw the outline of the nailing area as the stage does, dashed in the nailing area colour, with no fill, the colour of the nails in the fill icons. One constant of the UI holds that colour. The nails in the fill icons are drawn at twice their size, so the nails on the outline stay visible. The fill is Outline or Interior, the two fills stored with the nailing area. Interior shows the check box Combine with outline, checked for a new set, which adds the nails of the nailing area outline, and the Placement choice, Delaunay or Grid, Delaunay for a new set. The grid spacing shows with the Interior fill. On the stage, the nailing area of an editable set shows its box with eight handles, as the image of the String tab: a press inside the box moves the area, and a handle resizes it (a corner moves two edges, the middle of an edge one, and a shape with one size keeps its ratio). Its sizes and its position go to the fields, to 0.1 mm. The Fixed nails preview has three view check boxes under the stage: Show fixed nail area and Show nails, checked by default, which show or hide the nailing area and the nails, and Enlarge nails, checked by default, which draws each nail at least 5 px across, at any zoom. Cleared, Enlarge nails draws each nail at its real size. The view check boxes are shown on the Fixed nails sub-tab only, and they are not stored with the project. The zone where no nail fits, the part of the nailing area inside the support and closer than the minimum distance to its outline, is drawn in red over the nailing area and hidden with it. A fixed set stores its values on each change, even when the run that follows is refused: the fill, the placement, Combine with outline, the grid spacing, the minimum distance, the nail diameter, the maximum number of nails, the nailing area shape and its sizes, and the offset X and Y. A new set is stored at once, when + makes it, before its first run. The nails are computed at once, with no button: a change of the nailing area, its offset, the fill, its placement, Combine with outline, the grid spacing, the nail diameter, the minimum distance or the maximum number of nails runs the placement and stores its nails on the set. Selecting a stored set runs nothing. A run is refused with its reason when the nailing area does not fit the support, or while a String uses the support with an anchored nail set of an image, and the reason names those Strings. A set that a String uses is read only, and a note names those Strings. A set that no String uses stays editable. A run that a newer change has made stale is dropped, and a refused run keeps the nails of the last successful run. The report of a fixed nail run has the form given for the Images editor. A save waits for the latest run to end. Adding a support opens no other tab: its editor opens, and the other tabs are reached from the tab list. The Supports, Images, Spools and String pages show their sub-windows (the picker and the editor of Supports, the editors of Images, Spools and String) in the header of the window: the page title, then ">" and the name of the sub-window. The title is greyed while a sub-window is shown, and a click on it returns the page to its main window: there is no back button under the title. On the String tab, the fixed nails stay with their support and the anchored nails with their image: the stage moves the image only, and no nail moves on its own.

**Windows Modern UI (WinUI 3), Images editor**: the editor has the sub-tabs Source, Customisation and Anchored nails, in this order. The image as customised stays on the left of the window on every sub-tab, as the stage of the supports does, and each sub-tab opens with a short text that says what to do. Source holds the name, Replace image and the image type. Removal is in the row menu of the list, and asks for the deletion confirmation described below. Customisation holds three groups, collapsed by default and one open at a time: Orientation (Rotate left, Rotate right, Mirror horizontal, Mirror vertical and a rotation from -180 to 180 degrees, kept as typed, so -180 stays -180), Tone (Brightness, Contrast and Gamma) and Filters (Blur, Threshold, Grayscale and Invert). Reset all edits sits outside the groups and restores these settings only. The position and size of the image in each String do not change. The stage shows the image as customised in its frame, at the width in centimetres, with the zoom and the millimetre rulers of the support stage: the zoom buttons, a wheel zoom around the pointer, a drag that moves the view, and a reset. The rulers are centred on the frame, whose centre is 0 mm. Under the stage, on the Anchored nails sub-tab only, two check boxes are checked by default and are not stored. Show nails shows or hides the nails. Enlarge nails draws each nail at least 5 px across at any zoom, as the supports do, and when it is cleared each nail is drawn at its real diameter. The frame of the image, with its picture in it, is always shown. Each control updates the image as it is dragged. Anchored nails holds the named anchored nail sets of the image. A dropdown lists the sets by name. The name is typed in the dropdown and must be unique in the image. + adds a set named Anchored nails, with the lowest free number, and selects it. − deletes the chosen set, after a dialog lists the Strings it removes. A note names the Strings that use the chosen set. The Width (cm) box, 10 cm by default, is indicative only: it gives a first estimate of the nail positions, because the final positions are set when the image is placed in the support and its size is final. The width is kept when the image is renamed, replaced or changed in colour. The height beside it follows the image as customised and is read only. The Fill dropdown of the chosen set lists only the fills that the image type allows: solid shapes take Edge, Motif and Grid following the contours, a mesh that follows the contours of the image, and a photograph takes Edge and Density. Density is for photographs only. While a String uses the chosen set, its fills are disabled and the reason names those Strings. Every option of every fill and motif is kept, so choosing another fill and back restores the values typed. The rules of a set (the maximum number of nails, the minimum distance, the nail diameter and the seed) are kept when the fill changes. The defaults (500 nails, 10 mm minimum distance, 1 mm diameter) apply only to the first fill of a set. A picked fill opens the Nails group, open by default. Nails is the last group of the sub-tab for every fill, below the options of the fill. It holds the nail diameter, the minimum distance and the maximum number of nails, which is required: a whole number from 5 to 100,000, default 500. A decimal is a value that is not valid, refused as the other values are. A minimum distance above the motif step, the grid spacing or the cell size of a polygonal pattern is refused with its reason, and the stored minimum distance stays the old one. The options of the fill sit in a group named after the fill, above the Nails group and collapsed by default: Edge with its detector and its thresholds (whole numbers from 0 to 255), Density with its method and its percent, Motif with its pattern and its step, and Grid following the contours with its grid spacing. Opening one of the two groups closes the other. A run carries only the chosen pattern. The values of the other patterns stay stored. The fills are recomputed on use and nothing is stored, so the same inputs give the same nails. While the sub-tab shows a fill, a real-time preview draws its nails on the stage, computed from the image as customised at the width in centimetres, with no support and no String. The nails are drawn at their diameter (at least 5 px across with Enlarge nails), so they grow and shrink with the zoom, as the nails of a support do. The frame of the preview is not a support: the minimum distance applies between nails only, the frame border keeps no nail away, and every nail still lies inside the frame. A run that cannot start, or that is refused, shows its reason under the stage. A completed run reports its result under the stage in the same form for every fill: "N of M nails created." when every nail was created, and "N of M nails created: <reason>." otherwise, where M is the number of nails requested. The name of the run is not shown. Each change is stored as its control commits it, with no OK button. A value that is not valid is not stored: its reason is shown and the control keeps the value. A save is refused when an anchored value is invalid, and the reason is shown. Changing the sub-tab keeps the editor open with that reason. A change of image type that resets the fill opens Anchored nails with a notice. Adding an image opens its editor on Source, and no other tab opens after the add. An image with no set has no anchored nails.

**Image type change**: when a new image type makes the fill of an anchored nail set unavailable, the core sets that fill to Edge. The Edge settings are the Edge defaults unless the set already stores them. The other settings of the set are kept: the maximum number of nails, the seed, the nail diameter, the minimum distance and the settings of the other fills. The editor shows, for each reset set, the message "Fill of "<set>" set to Edge.", followed by its reason.

**Anchored nail set fills**: the Fill dropdown of an anchored set has no entry for no fill. Its fills are listed in this order: Edge, Density, Motif and Grid following the contours, each one only where the image type allows it. Until a fill is picked, a new set has no rules (point 5 above), and its Fill dropdown shows the placeholder "Choose a fill". A set keeps its rules until the set is removed, and removing the set removes them. The rules of a set and their defaults are those of the Images editor, above.

**Windows Modern UI (WinUI 3), String tab**: the list shows the Strings of the project, with a "+" button and a short introduction above the list (`overview-strings.svg`). A String has a name, unique in the project, with Rename and Delete. When the first spool of the project is validated, the String tab opens on its list with no String started. The editor has the sub-tabs Data, Parameters and Run, in this order.

**Data** holds the name, the Support dropdown, the Fixed nail set dropdown, the Image dropdown, the position and size of the image, the Anchored nail set dropdown, which lists the sets of the chosen image, and the spools. The fixed nail set is cleared when the support changes, and a support with exactly one fixed nail set selects it. That dropdown is disabled and empty when the support has no fixed nail set, and its placeholder gives the reason. While the image has anchored nail sets, it is disabled, and its placeholder gives the reason. When the project has exactly one support or exactly one image, a new String selects it, unless the exclusive rule below forbids it. The position is in millimetres from the centre of the support, and the size is a percentage from 10 to 300, default 100. The fields Image x, Image y and Size, the handles of the image outline and the + and - keys set them. Reset position and size returns them to 0, 0 and 100. The stage draws the support outline, the image as customised and placed, and the nails of the chosen fixed nail set. Anchored nails are not drawn before the run. The stage has the millimetre rulers of the support editor, and it can be zoomed (mouse wheel around the pointer, or buttons) and moved (drag of the empty area). The wheel zooms the whole scene, rulers included, and never changes the size of the image. The outline of the image is drawn in its own colour, clearly apart from the colour of the support outline in the light and the dark themes.

**Parameters** holds every compute parameter of the path computation, with the same members, ranges, defaults and rules. Each String keeps its own parameters, and the opacity of the first spool is set here. A new String selects no spool. Its default maximum string length is that of its first spool, shown once a spool is chosen on Data. Its number of lines is the spool length over the smaller side of the extent of the nails of its fixed nail set, rounded to the nearest line and at least 1, and left empty when that side is 0. For a String that uses anchored nails, the extent of the nails is known only at the run, so the smaller side of the bounding box of the support takes its place. The core computes these defaults. The start nail is one of these parameters. With an anchored nail set, a String has no start nail: its box is cleared and disabled, and the cleared value is not restored when a fixed nail set is chosen again. A fixed nail set or no set keeps the typed value in the box.

**Run** holds the result name, the run button, the status of the run, and the live preview with its layer slider. The run button reads Start when no run is in progress, and Stop while one is. Start is enabled only when the String is complete: it has a name, a support, an image, at least one spool, valid parameters and a nail source. When Start is disabled, its reason names the first missing item. Start saves the String through the core check and then runs. A refused save does not start the run, and it shows the reason. Stop ends the run. A run that completes is saved to the project as a result, under the result name, without a question. A stopped run is not saved: its lines stay on screen, and the status says so. A new Start then asks before it discards them. For a String that uses anchored nails, Run shows the number of nails placed over the maximum once the placement ends, as "Nails placed: n of max". When fewer positions than the maximum fit, the run places what fits. A run that places too few nails for a path is refused with a reason naming the image.

**Nail sources** are exclusive, by owner decision of 2026-12-22. A String takes its nails from one source only: a fixed nail set of its support, or an anchored nail set of its image, chosen on the String tab. So it has one set of nails and one minimum distance check. The merge of two nail sets, with a distance check across them, is therefore not built. While the chosen support has a fixed nail set, the Image dropdown disables every image with anchored nail sets, and the anchored nail set dropdown is disabled. While the chosen image has anchored nail sets, the Fixed nail set dropdown is disabled. The Support dropdown disables every support with a fixed nail set when the chosen image has anchored nail sets. Each disabled entry shows its reason. When the String names neither a fixed nail set nor an anchored nail set, it has no nail source. Start is then disabled, and its reason points to Support, Fixed nails and to Images, Anchored nails.

**Core rules**: the exclusive rule, the placement of anchored nails, the default maximum string length and number of lines of a String, and the fill reset of an image type change run in the shared core. No UI holds them (§2.2).

**Anchored nails** are placed at each run from the image as customised, at the position and size of the String, with the rules of the anchored nail set that the String chooses. They lie inside the support outline and outside its exclusion zones. The count never exceeds the maximum of the set, and a run places fewer nails when no further position respects the minimum distance. The same image, customisation, placement, rules and support give the same nails at every run (ADR 0034).

**Results and deletion**: a result records the String it was computed with, so that an edit of the String, its support, its fixed nail set or its image never changes it (§9.1). Removing a support, a fixed nail set or an image asks for one confirmation. The confirmation lists by name the fixed nail sets, Strings and results that the removal deletes too, and Cancel deletes nothing. Deleting a String alone keeps its saved results.

The Nail positioning page has a **Nail plan** view with the **Export nail plan (PDF)** command for the nailing area of the layout the page exports from. When the command is disabled, its help text gives the reason. The paper size, A4 by default or A3, is chosen before the save dialog asks for the file name and location. The plan is described in §8.1. The status text is a live region: progress and success are announced politely, and a refusal or a failure assertively, with the reason, what stayed unchanged and the next step. The export is specified in spec 013 (`specs/013-nailing-area-nail-plan-pdf/`).

**Windows Modern UI (WinUI 3), export choices**: the Transfer, Nail positioning and Path export pages store their choices in the project, in the member `export` of `manifest.json` (ADR 0049), and read them back when the project opens, with the defaults of each page when a member is absent. The Transfer page keeps the profile (full or light), the results (all or selected) and the checked results. A checked result that the project no longer has is dropped. Transfer itself is not available in this version (§2.3), but its choices are kept. The Nail positioning page keeps the template (paper, output, printer, margin and overlap), the nail file (format and feed rate) and the paper of the nail plan. The Path export page keeps the safety margin and the feed rate. Each change is written at once. A value that the system forces, such as the PDF output when no PDF program or printer is available, is not written. **Note, open point for the owner**: a light project is read-only and has no editor, so its export choices are kept for the session only and are not written to the file.

Main editing screen ("split screen"):
- **Left**: source image and processed target image.
- **Center**: dynamic real-time visualization of the path, layer-by-layer rendering simulation, residual contrast gauge.
- **Right**: parameter sliders (number of nails, number of lines, string transparency / diameter, contrast…).

On small screens, the panels become tabs. Accessibility: dynamic font sizes, native screen readers of each platform, themes (§12.1).

### 12.1 Display themes **[P1]**

All UIs offer three themes: **light**, **dark** and **high contrast**, along with the "follow the system" option (default).
- Semantic **design tokens** (colors, spacing, radii, font sizes) defined once in a source file, then generated for each platform (Compose, SwiftUI, XAML, GTK CSS, web CSS).
- **Light and dark**: text contrast ≥ 4.5:1 and UI elements ≥ 3:1 (WCAG AA).
- **High contrast**: text ≥ 7:1 (AAA), UI elements and focus indicators ≥ 4.5:1, crisp borders, no information conveyed by transparency or gradient. Automatic activation if the system requests high contrast (Windows contrast themes, iOS / macOS "Increase Contrast", Android high-contrast text, GTK HighContrast theme), with manual choice possible.
- **Never color alone**: CW / CCW direction, spools and states are also indicated by a pictogram or text.
- **Theme-independent preview**: the support background and the string colors are those of the project (§3.5, §7), the nails of the job are opaque grey discs (#808080) of the nail radius, drawn under the strings, and only the frame around the preview and the support outline follow the theme.
- **Support outline**: every drawing of a support uses this one outline: the Supports list, the Supports editor, and the Data stage and thumbnails of the String tab. It is a solid line, 2 px wide, in the accent blue of the theme where that blue reads on the support colour. Otherwise it is black or white, whichever reads on that colour. One definition keeps the drawings from diverging.
- **Player**: optional pure black background in dark mode (OLED screens, dimly lit workshop), large fonts.
- **PDF and printing**: always black on white, independent of the theme.
- The choice is remembered. CI: automatic verification of the contrast ratios on the tokens and screenshots of each screen in the three themes.

---

## 13. Non-functional requirements

- **100% offline** by default: no image or data is sent to a third party; GDPR compliance. Network exchanges (§9) are local or to a server chosen by the user.
- **Performance**: §5.3; UI fluidity (computation off the UI thread).
- **Memory**: §2.3 and §6.1.
- **Reliability**: weaving persistence (§10.2), atomic writing of projects.
- **Portability**: §2.1; equivalent results across platforms (non-regression tests, fixed seed). Bit-for-bit identity is **not** guaranteed (FMA, SIMD, order of floating-point operations); this is why the path is stored in the file and not recomputed (§9.1).
- **Technical validation**: each choice is validated by the phase 0 PoC (§15.1); the PoC is kept as a non-regression test on the old platforms.
- **Quality**: unit tests (geometry, tangents, resynchronization), CPU/GPU comparison, CLI tool for batch processing and tests.
- **Licenses**: compliance with the licenses of the dependencies and fonts.

---

## 14. Software architecture (modules)

There is no Cargo workspace (ADR 0001, ADR 0010). The backend is one C++11 library (`core/`, the static library `libloomora.a`, built with CMake) behind a handwritten C API; each UI is a separate project under `ui/legacy/<platform>` or `ui/modern/<platform>` and holds no logic; glue without logic (JNI, Emscripten exports) is in `bridge/`, toolchain files in `cmake/toolchains/`, host tools in `tools/`. The tree below is the functional breakdown still wanted for the backend: each `loomora-*` entry becomes a module of `core/`, or a library it links, when its feature is built. Today the backend only computes the probe (greeting, end-of-life test, probe record).

```
loomora/
├── crates/
│   ├── loomora-core/         # Geometry (2D and 3D: §3.6), shapes, masks, CW/CCW tangents, data models (no_std friendly)
│   ├── loomora-mesh/         # Meshes: import (STL, OBJ…), checking, repair, BVH, interior / exterior, primitives, extrusion, revolution, booleans
│   ├── loomora-render3d/     # 3D view (wgpu) and software fallback
│   ├── loomora-engine-cpu/   # CPU algorithms (rayon, SIMD): greedy, LSQR/NNLS, metaheuristics, fills
│   ├── loomora-engine-gpu/   # Compute shaders (wgpu, WGSL, naga)
│   ├── loomora-machine/      # G-code, SVG, DXF, machine JSON/CSV, nail export
│   ├── loomora-pdf/          # 1:1 PDF templates, tiling, data sheet, printing
│   ├── loomora-ar/           # Camera frames: contour and marker detection, pose estimation, nail projection (§8.4); capture and drawing stay in the UIs
│   ├── loomora-net/          # HTTP/WebSocket server (axum, tokio), QR, BLE (btleplug)
│   ├── loomora-storage/      # Atomic file persistence (.loomora file, progress of §10.2)
│   ├── loomora-app/          # States, use cases, view-models, UI-independent; system service interfaces
│   ├── loomora-ffi/          # Glue without logic: JNI (Android), `LibraryImport` declarations (C#); today `bridge/` and the UI projects
│   ├── loomora-capi/         # Handwritten stable C API `loomora.h` (C89), the only boundary; today `core/include/`
│   ├── loomora-wasm/         # WebAssembly and JavaScript exports for the PWA (Emscripten); today `bridge/wasm/`
│   └── loomora-i18n/         # fluent, unic-langid, language packs
├── ui/
│   ├── legacy/               # windows-win32, linux-xlib, android-views, web (macOS, iOS: Objective-C, not built)
│   └── modern/               # windows-winui3, linux-gtk3 (gtkmm), android-compose, web-ts (macOS, iOS: SwiftUI, not built)
└── cli/                      # Batch computation, headless server, tests (not built)
```

Indicative libraries (Rust crate names, historic: see the reading note on the backend language): `nalgebra` or `glam`, `geo`, `lyon_geom`, `image`, `rayon`, `wgpu`, `naga`, `axum`, `tokio`, `btleplug`, `fluent`, `uniffi`, `wasm-bindgen`, `gtk4`, `parry3d` (BVH, intersections), `stl_io`, `tobj`, `ply-rs`, `gltf`.

---

## 15. Planning and provisional milestones

0. **Phase 0 — Technical validation and PoC [blocking]**: verify each technical choice against the support requirements for old systems, through an end-to-end PoC on all targets (§15.1). No subsequent phase starts before milestone G0.
1. **Phase 1 — Proof of concept**: greedy algorithm in CLI on a 200-nail circle; performance measurements; geometry types and 3D-ready interfaces (§3.6.1).
2. **Phase 2 — MVP**: interface on the pilot platforms (§16.2), live preview, parameters, list export, 1:1 PDF template, tangents and winding direction.
3. **Phase 3 — Workshop**: manual / automatic / voice player, persistence, unweaving; deployment of the UIs on all target platforms; light / dark / high-contrast themes.
4. **Phase 4 — Advanced geometries**: predefined shapes, nested shapes, interior nails and automatic placement, nail import, vector mode.
5. **Phase 5 — Advanced engines**: GPU backend, LSQR/NNLS, metaheuristics.
6. **Phase 6 — Exchange and machines**: server, QR, BLE, CNC / G-code exports, PDF tiling.
7. **Phase 7 — Multi-color, full i18n, PWA**: multiple spools, language packs, RTL; PWA / WebAssembly delivery; tier B and C architectures; Win32 Legacy UI (Windows 2000 and later).
8. **Phase 8 — Non-flat supports (3D)**: mesh import and primitives, checking and repair; 3D nails; string domain and admissibility (BVH); 3D tangents and pass levels; multi-view projection; 3D view; 3D player; exports and templates.

### 15.1 Phase 0 — Technical validation and PoC

**Objective**: confirm, through experiment, that the technical choices (Rust, FFI, native UIs, GPU, atomic file writes, server, Bluetooth, voice, WebAssembly, 3D…) hold up on the **oldest targeted systems**, and decide, before any substantial development, what is kept, restricted or abandoned.

#### 15.1.1 Method
1. **Inventory**: each technical choice in the document is a hypothesis to validate, listed in the matrix of §15.1.4 with a measurable success criterion and a fallback.
2. **Test bench** (§15.1.2): reference environments, old and recent.
3. **Single end-to-end PoC** (§15.1.3), run identically on each target.
4. **Measurements**: build, execution, time, memory, results compared with reference data.
5. **Decision**: each hypothesis is classified **OK**, **OK with restrictions**, **KO**; the KOs trigger the planned fallback or a revision of the document.
6. **Traceability**: a decision log (ADR) and a validation report are versioned; the requirements document is updated (tiers A / B / C of §2.1.1, decisions of §16, disabled features of §2.3).

#### 15.1.2 Reference test bench

| Family | Environments |
|---|---|
| Android | API 21 emulator limited to 1 GB of RAM (armv7 and x86); one old, low-end real device; devices of the intermediate APIs (26 to 28, 34) and of the most recent level |
| iOS | One real device on iOS 15; one recent device |
| Windows | Virtual machine and real machine on **Windows XP SP3** (x86); Windows 10 x64; Windows 11 ARM64 |
| macOS | macOS 11 (Intel) and a recent Apple Silicon Mac |
| Linux | Ubuntu 20.04 and Debian 11 (x64); ARM 32-bit ARMv6 and ARMv7 (Raspberry Pi type); AArch64; PowerPC 32-bit and 64-bit big-endian (QEMU emulation, real hardware if available) |
| Web | Recent and old Chrome, Firefox and Safari; iOS Safari |
| Peripherals | A real printer (1:1 scale, tiling); a Bluetooth Low Energy device; a local network |

#### 15.1.3 "Hello Loomora" PoC (identical on all targets)
The PoC exercises, on each target, the whole technical chain with fixed reference data:
1. Load an embedded test image; compute with the **greedy** algorithm a 1,000-line path on 200 nails (circle), **CPU** engine; on the targets that allow it, repeat with the **GPU** engine and compare.
2. Write then read back a **`.loomora`** file (§9.1); compare byte by byte with the reference file produced on another architecture, including a **big-endian** one.
3. Save the progress with an **atomic write** at each step, then kill the process abruptly and verify the resume.
4. Display the path in the platform's **native view** (5,000 segments) with the three themes (light, dark, high contrast).
5. Speak "Nail 84, clockwise" with the **system speech synthesis**; attempt recognition of "Next" (or cleanly note its absence).
6. Generate a **1:1 PDF template** and print it; measure the scale with calipers.
7. Transfer the file between two devices by **local HTTP** (QR) and by **Bluetooth Low Energy** where available.
8. For 3D: load a 100,000-triangle mesh, display the 3D view, compute the admissibility matrix for 500 nails.
9. Display Arabic, Hindi and Chinese text, and switch to RTL.

Each step produces a success or failure result and measurements (time, peak memory, binary size).

**Phase 0 as run (specification 001, 2026-11-12 to 2026-11-15).** The PoC was reduced to a deliberately minimal probe: a text field and the greeting `Bonjour ` + text computed by the backend. Steps 1 to 9 above were not run, and the hypotheses that need them stay "not covered". Scope rule (owner decision 2026-11-15): the Legacy UI is validated on the lowest testable system of each family, the Modern UI on one system and one 64-bit processor; success there stands for the range, rows not run stay `not_tested` and are not failures. macOS and iOS are pending (no trial). The test bench of §15.1.2 was reduced accordingly: a Windows 2000 build 2195 virtual machine (instead of XP SP3), Windows 11 x64, Android API 16 (Legacy) and API 24 (Modern) emulators, the CentOS 5.11 userland (manylinux1 image) and Ubuntu 24.04, Firefox 10.0 on Windows 2000 and Chrome 157.

#### 15.1.4 Matrix of hypotheses to validate

| # | Choice to validate | Old targets concerned | Success criterion | Fallback on failure |
|---|---|---|---|---|
| V1 | **Rust toolchain** | Windows XP, Android API 21 (ARMv7, x86), Linux ARMv6 / ARMv7, PowerPC 32 / 64-bit, macOS 11, iOS 15 | Build and execution of the PoC and of the core tests | XP: version abandoned or thin client; others: downgrade to tier C or target withdrawal |
| V2 | **CPU engine performance** | API 21 (1 GB), ARM 32-bit, PowerPC, XP | §5.3 target reached on a modern machine; time measured and no memory overrun on the old ones | Resolution at 0.5 px, fewer lines, offloaded computation (server or file) |
| V3 | **Memory on 32-bit** | XP, ARM 32-bit, API 21 | Peak under the budget (e.g. 512 MB out of 1 GB) at standard and reduced resolution | Reduced resolution, tile processing |
| V4 | **Cross-architecture consistency** | All, including big-endian | `.loomora` read back identically; equivalent paths within the documented tolerance | The file is authoritative; wider tolerance |
| V5 | **GPU backend (`wgpu`)** | API 21–23 (OpenGL ES), API ≥ 24 (Vulkan), Windows ARM64 (DirectX 12), macOS / iOS (Metal), Linux | Reliable detection; compute shader executed; result equivalent to the CPU | CPU only on the target, automatic disabling |
| V6 | **FFI bridges** | Kotlin (UniFFI, API 21), Swift (iOS 15), C# (WinUI 3 x86 / x64 / ARM64), C (`cbindgen`, MFC / XP), Rust (GTK), WebAssembly | Round-trip calls with large volumes, callbacks, errors and threads; acceptable binary size | Hand-written JNI and C API; UniFFI abandoned on the target |
| V7 | **Android API 21 UI** | Jetpack Compose or Views | Smooth 5,000-segment path on 1 GB; themes; RTL | Views; simplified rendering |
| V8 | **iOS 15 UI** | SwiftUI | Same; light, dark and contrast themes | Occasional UIKit |
| V9 | **Windows UI** | WinUI 3 (minimum Windows version to be set); MFC on XP (`v141_xp`) | Preview screen, list, dialog boxes, printing; themes drawn on XP | MFC only, or abandon XP |
| V10 | **Linux UI** | GTK 4 versus Slint on Ubuntu 20.04, Debian 11, ARM 32-bit; Flatpak and AppImage | Starts; Arabic, CJK and RTL correct; high contrast | Slint, or tier C (web UI) |
| V11 | **Atomic persistence** | All, including XP, ARM 32-bit and big-endian | Synchronous write at each nail; survives abrupt shutdown and power cut; acceptable latency on slow storage | Home-made append-only journal |
| V12 | **Embedded server and QR** | XP (without `tokio`), Android client (cleartext HTTP, API ≥ 28), iOS (local network) | PC → phone transfer with resume (`Range`) | File transfer only |
| V13 | **Bluetooth Low Energy** | Android API 21, iOS 15, Windows 10, macOS 11, Linux (BlueZ); XP excluded | Transfer of 15 to 40 KB with CRC, negotiated MTU and resume | BLE removed; file and HTTP |
| V14 | **System voice** | Android API 21, iOS 15, Windows (SAPI from XP to 11), macOS, Linux | Multilingual synthesis and recognition of 3 words; absence handled by clean disabling | Synthesis only |
| V15 | **i18n, RTL and fonts** | All native UIs, XP | Arabic, Hindi and Chinese text rendered correctly; RTL; language pack imported without recompiling; acceptable application size | System fonts; per-platform packs |
| V16 | **Printing and PDF** | XP (GDI), Android Print, AirPrint, CUPS | 1:1 template at the measured scale; correct tiling | PDF export only |
| V17 | **PWA / WebAssembly** | Recent and old browsers, iOS Safari | Working Wasm engine (threads, SIMD); acceptable performance; OPFS storage; memory limits respected | Single-threaded Wasm; offloaded computation |
| V18 | **3D** | BVH on 32-bit, API 21, XP; `wgpu` surfaces in `SurfaceView`, `SwapChainPanel`, `GLArea` | 100,000 triangles and 500 nails: admissibility matrix in acceptable time; smooth 3D view | Heavy simplification; software wireframe view |
| V19 | **Themes and contrast** | All | Contrast ratios verified automatically; system high contrast detected | Manual choice |
| V20 | **Distribution and signing** | Play (16 KB pages, `targetSdk`), App Store, macOS notarization, Flatpak / AppImage, XP installer and accepted signature | One installable package per platform | Packaging adaptation |

Reading after the probe (rows keep their numbers; the text as worded is also in `validation/hypotheses.json`): V6, V7, V9, V10, V15, V17 and V19 are *OK with restrictions* (partly covered) for the part the probe exercised, the other thirteen are *not covered by this probe*. V1 as worded is void (Rust is abandoned, ADR 0001): it is read as the C++11 toolchain (spikes S1 and S6). In V6 the bridges are the handwritten C API (header, JNI, `LibraryImport`, Emscripten exports), not UniFFI or `cbindgen`; in V9 the Windows legacy UI is Win32, not MFC; in V10 the Linux UIs are gtkmm on GTK 3.10 (GTK 4 an option) and Xlib, not GTK 4 against Slint; "XP" in the Windows entries is read as Windows 2000, the floor validated (XP is covered by inference).

#### 15.1.5 Milestone G0 and deliverables
- **Deliverables**: validation report (matrix of §15.1.4 filled in: OK, OK with restrictions, KO), decision log (ADR), versioned reference dataset, reproducible test bench, PoC kept as a non-regression baseline.
- **Update of the requirements document**: tiers A / B / C (§2.1.1) reclassified, decisions of §16 confirmed or revised, features disabled per platform (§2.3) specified.
- **Milestone G0 (move to phase 1)**: all hypotheses for the tier A platforms are validated, and the go / no-go decision is made for **Windows XP (V1, V9)**. The tier B and C targets can continue in parallel, their decision having to be made before phase 7.
- **Status of G0 (2026-11-15)**: each of the 20 hypotheses is now covered, partly covered, or explicitly marked not covered by the owner. Partly covered (OK with restrictions): V6, V7, V9, V10, V15, V17, V19. Not covered because the feature is not implemented yet in the probe, to be validated when it is built: V2, V3, V4, V5, V11, V12, V13, V14, V16, V18, V20. Not applicable: V1 (Rust dropped, ADR 0001; the C++11 toolchain is covered by V6, V9, V10 and the spikes). Not covered, pending Apple hardware: V8. G0 itself is not declared reached: that stays the owner's decision.
- **Go / no-go for the old Windows systems** (2026-11-15): Windows 2000 is *go* (OK with restrictions, verdict `windows-2000-x86-legacy`); Windows XP is *go by inference*, no XP system was run (spec Clarifications 2026-11-15).

---

## 16. Decisions

### 16.1 Settled

These decisions remain **provisional** until they are validated by the phase 0 PoC (§15.1).

| # | Item | Decision |
|---|---|---|
| 1 | UI | **Native UI per platform**, two per platform (Legacy and Modern, ADR 0008): Kotlin and Java views (Android), SwiftUI and Objective-C (iOS, iPadOS, macOS; not built), PWA / WebAssembly (web); Windows: WinUI 3 + Win32 (no. 8); Linux: see no. 9. **Tauri ruled out** (§2.2) |
| 2 | Minimum iOS | **iOS 15.0**, with possible functional restrictions on missing APIs (the spec 001 target iOS 5 is untried until a trial; owner decision 2026-11-15) |
| 3 | Persistence | **Atomic file writes**: the `.loomora` file (§9.1) and the progress file of the application data (§10.2), each written to a temporary file that then replaces the old one. No database engine. |
| 4 | Speech recognition | **System API only**; feature disabled if it is absent (§10.1) |
| 5 | `.loomora` format | Validated; specified in §9.1 (rewritten 2026-11-17 from spec 002): a **project** of several frames (2D and 3D), layouts, images, spools and results; **no weaving progress in the file** (application data, §10.2); **no hard limit** on elements or size (warnings above thresholds, refusal only for an abnormal decompression ratio or a failed allocation or write); `light` and `full` profiles; export of a subset of results |
| 6 | PWA / WebAssembly | **In scope** (P2) |
| 7 | Architectures | **As many as possible**, including Linux ARM 32-bit and PowerPC; tiers A / B / C (§2.1.1). PowerPC, MIPS, Itanium, Linux AArch64, ARM 32-bit and RISC-V are outside the probe scope (not built or tested by the phase 0 probe) |
| 8 | Windows UI | **Two UIs**: **WinUI 3** (Windows 10 version 1809+, x86 / x64 / ARM64) and plain **Win32** in C++11 (Windows 2000 and later, x86 / x64); **MFC dropped** (ADR 0009); §2.1.2 |
| 9 | Linux desktop UI | **Two UIs**: Modern = GTK 3 with gtkmm (C++, CMake), GTK 3.10 API as the floor, GTK 4 with gtkmm-4.0 as a build option, each newer feature behind a compile-time macro; Legacy = Xlib with Xft (C++11, CMake). Plain executables built on the machine that runs them, no Flatpak, no AppImage, no libadwaita (owner decisions 2026-11-12 and 2026-11-14; ADR 0005, 0006, 0007, 0010). Slint was not tried |
| 13 | Android UI | **Two UIs**: Legacy in Java views (API 9 to 23), Modern in Kotlin and Jetpack Compose (API 24+, the pinned Compose and AndroidX libraries need API 23, spike S8); ADR 0008, ADR 0016 |
| 14 | Rust toolchain for Windows XP | **Moot**: Rust is abandoned (ADR 0001). A C++11 Win32 executable built with MinGW-w64 runs on Windows 2000 build 2195 (spike S1; SP4 not run, XP by inference) |

### 16.2 Still open

Items 9, 13 and 14 were settled on 2026-11-15 and moved to §16.1 (Annex B); numbers are not reused.

| # | Item | Remark |
|---|---|---|
| 10 | Winding direction displayed by default | Relative, dial or CW / CCW |
| 11 | License and business model | Open source, free, paid; affects the stores, the dependencies and third-party code |
| 12 | Pilot platforms of the MVP | Suggestion: Android + WinUI 3 |
| 15 | AR placement (§8.4): markers, matching method, accuracy | Marker dictionary, size and layout, contour-matching method, tolerances and the platforms that offer it: to settle by a spike on a flat frame before the feature is built; the proposals of §8.4 are provisional |

---

## 17. Planned evolutions (out of current scope)

| Evolution | Detail | Priority |
|---|---|---|
| String stuck to the surface (geodesic) | On convex bodies, the string follows the surface instead of forming chords | P3 |
| 4- to 5-axis machine exports | G-code with head orientation, for inclined nails | P3 |
| 3D-printable drilling template | STL guide with the holes at the positions and inclinations of the nails | P3 |
| Relief from an image | Height map; UV coordinates of an imported mesh | P3 |
| Reconstruction from a point cloud | Without a provided mesh | P3 |
| Vector modes (§5.1) on developable surfaces | After unfolding the surface | P3 |
| Direct CAD import (STEP, IGES) | Today: prior conversion to a mesh | P3 |
| AR placement by shape detection on non-flat supports | Mode A of §8.4.1 on a 3D support (needs the mesh and a depth sensor or a 3D tracking); today only the markers (§8.4.2) | P3 |
| Automatic check of driven nails in AR | Detect the nail heads on the camera image and flag the ones off their position | P3 |

---

## Annex A — Request traceability

| User request | Sections |
|---|---|
| Initial requirements document: greedy algorithm, player, exports, planning | §5, §10, §8, §15 |
| Windows, Linux, macOS, Android, iPhone, old phones supported by the stores | §2.1, §2.3 |
| More shapes, import of an x/y table of nails | §3.2, §3.3 |
| Automatic nail placement, including inside | §3.4 |
| Several path computation modes | §5 |
| Solid black/white shapes: choice of the fill pattern | §5.1 |
| Photos: greedy or equivalent; least squares; generic algorithms | §5.2 |
| Right / left for each nail | §6.3 |
| Account for the string size and the nail position and size | §6.2 |
| Resolution according to the string size, recommendation in pixels | §6.1 |
| PDF of the nail positions, enlargement factor, direct printing | §8.1 |
| Multi-string: sequential vs. optimal color at each step | §7.2 |
| API 21; disable functions if needed | §2.1, §2.3 |
| CPU and GPU version; per-platform reimplementation possible | §2.2, §2.4 |
| Export the nail list for digital machines | §8.3 |
| Knowing where one is (undoing strings, deducing the position); multi-spool | §10.3 |
| No saving of the computation; manual / auto / voice scrolling; systematic saving | §2.4, §10.1, §10.2 |
| Windows ARM64; Rust and not C++ | §2.1, §2.2, §14 |
| Shape within a shape, interior free of string | §3.1 |
| Original default shapes (heart, drop, star…) | §3.2 |
| Import a path computed elsewhere, web server included, Bluetooth | §9 |
| Passing direction beyond right/left (up/down) | §6.3 |
| Translation into any language | §11 |
| Native interface per platform (Kotlin, SwiftUI, PWA / WebAssembly, desktop) | §2.2, §14, §16 |
| Light, dark, high-contrast themes | §12.1 |
| Non-flat supports: concave and convex shapes, 3D nails (interior / exterior), interior / exterior string, mesh input | §3.6, §9.1, §17 |
| Windows MFC version compatible with XP + WinUI 3 version | §2.1.2, §2.2.1, §16 |
| Verify the technical choices and build a PoC against the requirements of old systems | §15.1, §16 |
| Augmented reality to position the nails: film the shape, detect its edges, match it to the frame and draw the nails in 3D in real time; or place 4 markers | §8.4, §8.1, §12, §14, §16.2, §17 |

Note (2026-11-15): the requests "Rust and not C++" and "Windows MFC version compatible with XP" were superseded by the owner decisions of the spec Clarifications of 2026-11-12 (C++11 backend, plain Win32 instead of MFC); the rows keep tracing the original requests.

---

## Annex B — Revision history

| Date | Version | Change | Source |
|---|---|---|---|
| 2026-12-24 | V6.8 (no version bump) | §12: the Windows Modern UI (WinUI 3) Supports and Images editors follow the current code. The Fixed nails fill is Outline or Interior (Combine with outline, Delaunay or Grid placement). Adding an object opens no other tab, and an added image opens on Source. The Images editor has the Width (cm) box and the anchored nails preview, and the Fill list shows only the fills of the image type. Density is for photographs only (spec 014, FR-014) | Owner decisions of 2026-12-24, ADR 0044 (amended 2026-12-24) |
| 2026-12-06 | V6.8 (spec 009, no version bump) | §2.3: GPU engine of the path computation not available on the other platforms (table). §2.4: owner decisions of 2026-12-06 (whole loop on the GPU, results may differ, Direct3D 12 only on Windows 10 and 11), exception to the equivalence rule | Owner decisions of 2026-12-06, ADR 0041 |
| 2026-12-03 | V6.8 (no version bump) | §7.2: the Windows Modern UI (WinUI 3) Compute path and Spools tabs no longer offer the weaving strategy choice (sequential only) | Owner decision of 2026-12-03 |
| 2026-12-03 | V6.8 (no version bump) | §7.1: the Windows Modern UI (WinUI 3) Spools tab no longer offers the CMYK, grayscale and custom palettes | Owner decision of 2026-12-03 |
| 2026-11-28 | V6.8 (spec 007, no version bump) | Composition tab in the Computation group, between Network and Compute nails, WinUI 3 UI only: §2.3 postponed table for the other UIs (FR-036); §12 tab and composition input of Compute nails and Compute path; §9.1 compositions in `compute.json` (`compositions`, `next_composition_id`, `composition` member), snapshot in `result.json`, additive, no format version change | Spec 007 (`docs/implementation/specs/007-job-composition/spec.md`, FR-003 to FR-036); ADR 0035 (accepted 2026-11-27) |
| 2026-11-21 | V6.8 | Image handling split in two: §4.1 import (the images page only imports; a dedicated window gives a minimal edit before the definitive import: rotation, mirror, zoom, crop); §4.2 editing for a job (same tools plus fit to the support, centring and adjustments, kept with the job, never changing the imported image); §12 flow: inputs (images, supports, nail layouts, spools) separated from the computation (job) | Owner request 2026-11-21 (WinUI prototype, pages Images and Computation) |
| 2026-11-15 | V6.5 | Backend language: Rust, Cargo, `cbindgen` and UniFFI abandoned, one C++11 backend behind a handwritten C API; reading note, §2.1 column "Backend toolchain", §2.1.1 first sentence and 32-bit constraint, §2.2, §2.2.1, §14, §15.1.4 reading | Spec Clarifications 2026-11-12 (second session); ADR 0001, ADR 0011; spike S6 |
| 2026-11-15 | V6.5 | Windows legacy: Windows XP SP3 and MFC replaced by Windows 2000 (validated build 2195, no service pack) and plain Win32 built with MinGW-w64; XP by inference; end-of-life warning; §2.1, §2.1.2, §2.2.1, §3.6.9, §14, §15 phase 7, §15.1.5, §16.1 no. 1, 8 and 14 | Spec Clarifications 2026-11-12 (third session) and 2026-11-15; ADR 0009, ADR 0012; verdict `windows-2000-x86-legacy`; spike S1; report section 2 |
| 2026-11-15 | V6.5 | Windows modern: Windows 10 raised to version 1809, framework-dependent runtime requirement; §2.1, §2.2.1, §16.1 no. 8 | Research R6; deliverable `windows-11-x64-modern`; verdict `windows-11-x64-modern`; spike S8 |
| 2026-11-15 | V6.5 | Linux: GTK 4 with `gtk-rs`, AppImage and Flatpak replaced by gtkmm on GTK 3.10 (Modern) and Xlib (Legacy), binaries built on the target machine, lowest userland tried CentOS 5.11; §2.1, §2.2.1, §16.1 no. 9 | Spec Clarifications 2026-11-12 and 2026-11-14; ADR 0005, 0006, 0007, 0010; verdicts `linux-centos-5.11-x86_64-legacy`, `linux-ubuntu-24.04-x86_64-modern` |
| 2026-11-15 | V6.5 | Android: Legacy UI (API 9 to 23, NDK r15c, run on API 16) and Modern UI (API 24+, Kotlin and Compose) instead of minSdk 21; Compose or Views settled; §2.1, §2.2.1, §16.1 no. 13 | ADR 0008, ADR 0016; spikes S3 and S8; verdicts `android-4.1.2-x86-legacy`, `android-7.0-x86_64-modern` |
| 2026-11-15 | V6.5 | Web: WebAssembly path and JavaScript path (Emscripten 1.39.20 fastcomp), Firefox 10.0 on Windows 2000 as the Legacy floor, Internet Explorer up to 9 dropped, Safari covered by inference, Modern UI validated on one current browser; §2.1, §2.2.1 | Spec Clarifications 2026-11-12; ADR 0017; spike S5; verdicts `web-firefox-10-windows-2000-x86-legacy`, `web-chrome-157-windows-11-x64-modern` |
| 2026-11-15 | V6.5 | Tiers: no longer defined by Rust target availability, but by a C++11 compiler and the platform libraries; Rust triples removed from §2.1.1 | Spec Clarifications 2026-11-12 (second session); report section 10 |
| 2026-11-15 | V6.5 | CI on GitHub-hosted runners; the targets they cannot run are local runs; §2.1.1 | ADR 0018 |
| 2026-11-15 | V6.5 | Disabled features recorded by the trials added to §2.3 (Windows 2000: DPI awareness, dark theme; Linux Legacy: missing glyph, text shaping and bidi, glyph substitution; Android Modern: `uimode-contrast`; Web Legacy: peak memory) | Verdicts `windows-2000-x86-legacy`, `linux-*-legacy`, `android-7.0-x86_64-modern`, `web-firefox-10-windows-2000-x86-legacy`; report section 10 |
| 2026-11-15 | V6.5 | Phase 0 as run (minimal probe, PoC scope rule, reduced test bench), reading of the hypotheses matrix, go / no-go for Windows 2000 and XP; §15.1.3, §15.1.4, §15.1.5 | Spec Clarifications 2026-11-15 (fourth session) and Assumptions; report sections 2 and 9 |
| 2026-11-15 | V6.5 | Decisions of §16: no. 1 and 8 updated; no. 9, 13 and 14 settled and moved from §16.2 to §16.1; requirement identifiers and rows V1 to V20 unchanged | As the rows above |
| 2026-11-15 | V6.5 | macOS 11 and iOS 15 kept as the floors until a trial; the spec 001 targets macOS 10.6 and iOS 5 noted as untried (§2.1, §16.1 no. 2) | Owner decision 2026-11-15 |
| 2026-11-15 | V6.5 | PowerPC, MIPS, Itanium, Linux AArch64, ARM 32-bit and RISC-V kept and marked "outside the probe scope" (§2.1, §2.1.1, §16.1 no. 7) | Owner decision 2026-11-15 |
| 2026-11-15 | V6.5 | Tier A noted as not confirmed for any platform as a packaged application (§2.1.1) | Owner decision 2026-11-15; V20, validation report section 10 |
| 2026-11-15 | V6.5 | Win32 Legacy path drawing: plain GDI required, GDI+ optional and skipped where absent (§2.1.2) | Owner decision 2026-11-15 |
| 2026-11-15 | V6.5 | Milestone G0 left pending the owner's decision on each of the 15 uncovered hypotheses (§15.1.5); Rust-named library roles left to the reading note | Owner decision 2026-11-15 |
| 2026-11-15 | V6.5 | Status of G0 and the reading of the hypotheses matrix updated: V7 and V17 partly covered; V2 to V5, V11 to V14, V16, V18 and V20 not covered because not implemented yet; V1 not applicable; V8 pending Apple hardware (§15.1.4, §15.1.5) | Owner clarification 2026-11-15; `validation/hypotheses.json`; verdicts `android-4.1.2-x86-legacy`, `android-7.0-x86_64-modern`, `web-chrome-157-windows-11-x64-modern`, `web-firefox-10-windows-2000-x86-legacy` |
| 2026-11-17 | V6.5 | macOS Legacy floor moved from 10.6 to **10.7 Lion**: C++11 needs libc++, which the clang of Xcode 4.6.3 refuses below 10.7; Xcode 5.1.1 compiles the backend for 10.7 (macOS 10.6 stays untried, §2.1, §16.1 no. 2) | Owner decision 2026-11-17; `docs/implementation/validation/procedures/macos.md` M.11 | Compiled, not run |
| 2026-11-17 | V6.5 | iOS 5.0 Legacy target compiled with Xcode 5.1.1 (iOS 7.1 SDK, deployment 5.0, armv7 and armv7s); still not run on an iOS 5 device (§2.1, §16.1 no. 2) | Owner request 2026-11-17; procedure M.11 | Compiled, not run |
| 2026-11-20 | V6.7 | Augmented-reality nail placement added **[P2]**: mode A (film the shape, detect the contour, match it to the frame, confirm) and mode B (four fiducial markers, identifiers 0 to 3, printable sheet); common pose, placement session, degradation; marker definition proposed (open item no. 15); §2.3, §8.1, §8.4, §12, §14, §16.2, §17 | Owner request 2026-11-20 |
| 2026-11-17 | V6.6 | `.loomora` format: a project holds several frames, nail layouts, images, spools and results (one folder per item) instead of one support, one nail list and one sequence; `progress.json` and its merge rules removed, progress becomes application data keyed by project and result identifiers; hard limits (256 MB, 100,000 nails, 5,000,000 steps and triangles) replaced by warning thresholds and a decompression-ratio guard; `light` profile rules and result subsets; `GET export.loomora` selects results, no progress route; BLE metadata and transfer per result; §9.1, §9.2, §9.3, §10.2, §16.1 no. 5 | Spec 002 Clarifications 2026-11-17; `docs/implementation/specs/002-loomora-file-format/contracts/project-format.md` |
| 2026-12-11 | V6.8 | Nail screens (§2.3, §12) replaced by the Nails page: nailing areas, compositions and the six fills named by their UI names. The motif placement choice becomes the motif fill. Compute path keeps its composition input | Spec 011 (ADR 0044) |
| 2026-12-12 | V6.8 (spec 012, no version bump) | §12: Nails wizard tabs (Source, Nailing area, Picture, Fill, Options and Generate) with dropdowns, replacing the earlier steps. §2.3: phase of the other UIs for the Nails page set from §15 (Phase 3 or Phase 7) | Spec 012 (`specs/012-nails-page-interface/spec.md`, FR-001 to FR-028), spec 011 (ADR 0044) |
| 2026-12-13 | V6.8 (no version bump) | §3.2, Clover / rosette row: the odd and even rose and lobes formulas and the sine option replaced by two forms that work for every petal count from 2 to 20, selected by the parameter `form` (`through_centre` by default, or `central_disk`) | Code change in `core/include/loomora_shape.h` (branch feat/clover-form) |
| 2026-12-13 | V6.8 (no version bump) | §2.3 and §12: the Network section is disabled in the Windows Modern UI (WinUI 3), and the Supports, Images and Spools editors are saved or added when their tab changes or is clicked again, with the reason shown when the input is invalid | Windows Modern UI prototype (`ui/modern/windows-winui3/Prototype/`) |
| 2026-12-13 | V6.8 (no version bump) | §3.2, §7.1: a new support is white by default, and a new spool is black, with a diameter of 0.1 mm and a length of 1000 m | WinUI 3 prototype, Supports and Spools pages (branch feat/support-pages-ui) |
| 2026-12-13 | V6.8 (no version bump) | §12: Nails page tabs and buttons (Back and Next on the tab row, arrow back to the list), Generate tab without the summary line, nailing area and support thumbnails, fill icons and the UI name of the fill grid following the contours | Spec 012 contract `nails-page.md`, WinUI prototype of the Nails page |
| 2026-12-13 | V6.8 (no version bump) | §3.2: the Clover row is split into two shapes. Clover (token `clover`) passes its petal arcs through the centre, and Clover with a central disk (token `clover_disk`) stops them on a disc of one third of the radius. The parameter `form` is removed | Code change in `core/include/loomora_shape.h` and the WinUI 3 prototype (branch fix/ui-followup) |
| 2026-12-13 | V6.8 (no version bump) | §12: the Nails editor starts with its back arrow, above the description line and the tabs, as the Supports, Images and Spools pages do | WinUI 3 prototype of the Nails page (branch fix/ui-followup) |
| 2026-12-15 | V6.8 (spec 013, no version bump) | Nailing area nail plan as PDF: §12 Nails page command Export nail plan (PDF), with the paper choice, the reason text and the live region. §8.1: the nail plan at actual size on A4 or A3 sheets, with the numbers, the nailing area outline, the centring crosshair and the registration marks. The Positioning template gets the same numbers and crosshair, with no option to turn them off | Spec 013 (`specs/013-nailing-area-nail-plan-pdf/spec.md`, FR-001 to FR-020, SC-001 to SC-008) |
| 2026-12-16 | V6.8 (no version bump) | §3.2: the petal width of a clover is optional: empty, the petals keep their former shape. A clover with a central disc keeps its petal width and its disc size in the `.loomora` file | Branch feat/support-shape-controls (WinUI 3 prototype, Supports page; `core/tests/shape/test_shape.cpp`) |
| 2026-12-16 | V6.8 (no version bump) | §3.2: the clover with a central disc is removed, with its token `clover_disk` and its disc size. The nailing area shapes and the picker have eleven shapes. A file with a `clover_disk` shape or a `form` member other than `through_centre` is refused | Branch feat/support-shape-controls (core `shape`, WinUI 3 prototype) |
| 2026-12-16 | V6.8 (no version bump) | §2.3: the Add support button of the Supports page no longer shows a 3D item, disabled or not: it opens the 2D shape picker only. The 3D support choice stays listed in §2.3 as planned | Branch feat/support-shape-controls (WinUI 3 prototype, Supports page) |
| 2026-12-16 | V6.8 (no version bump) | §3.2: the regular polygon and the star go up to 50 sides or points, the drop tip points up (`x = sin t · sinᵐ(t/2)`, `y = −cos t`) with m up to 50, the clover has at least 3 petals and takes an optional petal width at half its length, and the clover with a central disc takes its disc size. The Add support button of the Supports page opens the shape picker directly (no menu), the 3D item is kept disabled beside it, and the supports are drawn as outlines only | Branch feat/support-shape-controls (WinUI 3 prototype, Supports page) and `core/include/loomora_shape.h` |
| 2026-12-16 | V6.8 (no version bump) | §12: New project opens the Supports page on its Add action, the shape picker. The first support opens the Images tab on its Add action, the first picture the Spools tab and the first spool the Nails tab, each on its Add action. The Nails page then opens on the Picture view, with the only support and the only picture chosen. An object that is not the first of its kind changes nothing | WinUI 3 prototype, first-run flow (branch claude/ui-first-run-flow) |
| 2026-12-17 | V6.8 (no version bump) | §12: Compute path fills the defaults that the project does not hold: the only composition, the first spool, the maximum string length of that spool and the number of lines from its length over the nails | WinUI 3 prototype, Compute path page (branch claude/ui-first-run-flow) |
| 2026-12-17 | V6.8 (no version bump) | §7.1, §9.1: a new spool starts with an opacity of 0.1 (was 0.4) and a diameter of 0.1 mm (was 0.3 mm). Existing spools keep their values | WinUI 3 prototype, Spools page and spool defaults (branch claude/ui-first-run-flow) |
| 2026-12-17 | V6.8 (no version bump) | §7.1: a new spool is named Spool. §12: the nailing area outline is drawn from the Nailing area tab on, the first composition opens the Compute path tab after Generate nails, and the Exclusion zones section of the Supports page starts collapsed | WinUI 3 prototype, Spools, Supports and Nails pages (branch claude/ui-defaults-flow) |
| 2026-12-18 | V6.8 (no version bump) | §4.2 and §12: the crop to the support (circular or rectangular) and the centring are removed from the job editing, the Compute path and the Nails page. The members `fit` and `centring` of the composition geometry in `compute.json` are removed, and a file that holds them is refused. The crop rectangle and the adjustments stay | Branch claude/remove-crop-centring (core and format schema, WinUI 3 prototype, spec 012) |
| 2026-12-18 | V6.8 (no version bump) | Nails page: the zone is renamed Nailing area everywhere (§2.2.1, §12, tabs, labels) | Branch claude/nailing-area |
| 2026-12-18 | V6.8 (no version bump) | §2.2.1, §12, §12.1: the Nails page has three tabs, Source, Picture and Nailing area. The name moves to Source. The picture controls sit in two groups, collapsed by default. Fill, Options and Generate merge into the Nailing area tab, with a Generate button. The nailing area outline is drawn on every tab. The support outline has one global definition (§12.1). The first spool opens the Nails page on Source | Branch claude/nails-tabs |
| 2026-12-19 | V6.8 (no version bump) | §3.2: the support preview is the list thumbnail (48 px) and draws no exclusion zone. The zones are set in their fields | Branch claude/support-preview |
| 2026-12-19 | V6.8 (no version bump) | §3.2: the support preview is twice the list thumbnail (96 px), centred. In the support editor each label stands beside its field when the options column is wide, and above it when narrow. The unit of the corner radius is %. | Branch claude/support-preview |
| 2026-12-20 | V6.8 (no version bump) | §12: the Supports list opens with an introduction (a short text and the exploded view of a support), above the list only | WinUI 3 Supports page (branch claude/supports-intro) |
| 2026-12-20 | V6.8 (no version bump) | §12: the first-run flow only shows the next section and starts no add action. New project opens the Supports page, the first support the Images tab, the first picture the Spools tab, the first spool the Nails page (on its list, with no composition started) and the first composition the Compute path tab. Objects after the first of their kind change nothing | WinUI 3 prototype, first-run flow (branch claude/first-run-navigation) |
| 2026-12-20 | V6.8 (no version bump) | §12: the picture of the Supports list is 50% larger (its picture 236 px wide to 354 px). The leader line and layer name of the exploded view are replaced by a numbered circle, 1 support, 2 image, 3 nails, 4 strings, and the number is three times the former caption size | WinUI 3 Supports page and `ui/assets/exploded-view/gen_overview.py` (branch claude/supports-layer-numbers) |
| 2026-12-20 | V6.8 (no version bump) | §12: the Images, Nails and Compute path pages open with an introduction and the exploded view of their layer, as the Supports list does | WinUI 3 Images, Nails and Compute path pages (branch claude/exploded-view-tabs) |
| 2026-12-20 | V6.8 (no version bump) | §12: the exploded views have no layer numbers. The generator option `--numbers` writes numbered copies, which are not committed. The exploded view has a fifth layer, the spool: a string in an S shape ends on a spool, drawn light grey unless the spool is highlighted (`overview-spool.svg`). The Spools tab does not show it yet | WinUI 3 Supports, Images, Nails and Compute path pages (branch claude/exploded-view-spool) |
| 2026-12-20 | V6.8 (no version bump) | §12: in the exploded views the string from the spool to the heart is never highlighted, while the strings of the heart can be. The spool is 20% smaller and 30% further from the heart | WinUI 3 Supports, Images, Nails and Compute path pages (branch claude/exploded-view-spool) |
| 2026-12-20 | V6.8 (no version bump) | §12: the exclusion zones of a support are disabled, not implemented. The support editor labels are shorter (Inner radius, Petal width, Circle radius and Circle offset). The petal width placeholder shows the default width for the petal count. The Spools page opens with the exploded view of the spool and an introduction, and its editor has no spool drawing | WinUI 3 Supports, Images, Nails, Compute path and Spools pages (branch claude/supports-spools-polish) |
| 2026-12-21 | V6.8 (no version bump) | §12: the highlighted layer of the introduction image of the Supports, Images, Nails, Compute path and Spools tabs blinks three times, 0.5 s each, when the tab opens, against the same picture with no highlighted layer, unless the system animations are off | WinUI 3 introduction images (branch claude/intro-image-blink) |
| 2026-12-22 | V6.8 (spec 014, no version bump) | §2.2 and §2.3: the parity sentence and the postponed tables name the Support, Images and String tabs. §8.1, §9.1 and §12: the Nails and Compute path pages become the String tab, the Support and Images editors gain their sub-tabs, and "+" on the Images tab opens the editor on Anchored nails. Strings replace the compositions in `compute.json`, anchored rules move to the image, the nail sources are exclusive, and a result stores its String and its anchored nails. §12.1: the support outline is drawn on the String stage | Spec 014 (`docs/implementation/specs/014-string-tab/`), owner decisions of 2026-12-22, ADR 0046 |
| 2026-12-23 | V6.8 (no version bump) | §3.2 and §12: the support editor draws the support on a stage at scale, with millimetre rulers, zoom and pan, in place of the 96 px preview. Shape and Fixed nails share its layout: the rail of fields beside the stage, or under it on a narrow window. Each label stands above its field (it no longer stands beside it on a wide column), a single field takes the width of the rail and the two fields of a pair share it in halves. Each sub-tab opens with one sentence that says what to do | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: the thumbnails of the Nailing area dropdown of Fixed nails are drawn dashed in the nailing area colour, the colour of the nails in the fill icons | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: every control of the Fixed nails rail takes the width of the rail, and two controls on one row share it in halves (the x and the y of the nailing area, Rename and Delete) | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: the Number of nails field of Fixed nails is labelled Maximum number of nails, the term of Anchored nails | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: Shape and Fixed nails share one stage of the support. Shape draws the support alone, and Fixed nails adds the nailing area and the nails of the chosen set | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: the Shape and Fixed nails sub-tabs stand above the rail of fields they switch, and the stage of the support belongs to the whole editor | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: Fixed nails shows the fixed nail sets in a dropdown, with + to start a new set and − to delete the chosen one, which replaces Delete. The sub-tab opens on the first set | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: the fields of a fixed nail set stand in three blocks that open one at a time, Nailing area, Fill and Options, the first open | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: a stored fixed nail set is read only while a String uses it. A set that no String uses stays editable, and Generate computes its nails again | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: OK replaces Rename on Fixed nails: it stores the changes of the set (its name, its position, and its nails computed again when its shape, its fill or its options changed), then returns to the supports | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: Next replaces OK on the Shape sub-tab of the Supports editor: it saves the support and opens Fixed nails. The first support of a new project opens the Images tab once its editor closes, after OK on Fixed nails or Back | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: the text at the top of Fixed nails says that the sub-tab sets the nails whose position does not depend on the image, and that the nails that follow the image are set when the image is added | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: Generate and OK of Fixed nails share one row, each in one half, and OK takes the whole row while Generate is hidden | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: the Nailing area and Fill blocks of Fixed nails become one block, Dimension and position, with the fill under the shape | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: on Fixed nails, the Options block becomes Nails, Nail diameter (mm) becomes Diameter (mm), and Nailing area x (mm) and Nailing area y (mm) become X (mm) and Y (mm) | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: Fixed nails says that it is optional and that the nails are set either here or with the image. A support with no set opens with the dropdown empty, no field, and + in the accent colour | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (no version bump) | §12: on Fixed nails the pointer moves the nailing area of an editable set by a press inside its box and resizes it by the eight handles of the box, as the image of the String tab, and the fields follow | WinUI 3 Supports page (branch claude/support-editor-workbench) |
| 2026-12-23 | V6.8 (spec 014, no version bump) | §12: a new String selects no spool, and its default maximum string length is that of its first spool, shown once a spool is chosen | Spec 014 (`docs/implementation/specs/014-string-tab/`), review of 2026-12-23 (FR-019, FR-024) |
| 2026-12-23 | V6.8 (no version bump) | §12: Finish saves the support without fixed nails and closes the editor, beside Next on the Shape sub-tab | WinUI 3 Supports page (branch claude/support-wizard-polish) |
| 2026-12-23 | V6.8 (no version bump) | §12: the fixed nail set dropdown is disabled while the support has no set, + lists the new set at once, and the Name field sits under the dropdown | WinUI 3 Supports page (branch claude/support-wizard-polish) |
| 2026-12-23 | V6.8 (no version bump) | §12: the page title shows the sub-window after it (Title > sub-window), greyed while a sub-window is shown, and returns to the main window on click. The back buttons of the sub-windows are removed | WinUI 3 shell and pages (branch claude/support-wizard-polish) |
| 2026-12-23 | V6.8 (no version bump) | §12: the String stage moves the image only, and its fixed nails stay with their support (ADR 0046, point 4) | WinUI 3 String tab (branch claude/support-wizard-polish) |
| 2026-12-24 | V6.8 (no version bump) | §12: the Supports editor has no Next, Finish, Generate or OK. A click on a shape creates the support and each valid value is stored on commit. The nails of a fixed set are computed as they change. The set name is typed in the dropdown, with a shape description by default. The minimum distance of a fixed set defaults to 1 cm, between nail centres | WinUI 3 Supports page (branch claude/support-wizard-polish) |
| 2026-12-24 | V6.8 (no version bump) | §12: the Dimension and position block of Fixed nails is split into Layout (the shape, the fill, the placement and Combine with outline) and Size and position (the grid spacing, the sizes and options of the shape, and the position). The three blocks open one at a time, the first open | WinUI 3 Supports page (branch claude/support-wizard-polish) |
| 2026-12-25 | V6.8 (no version bump) | §12: every placement on Supports and Images applies the minimum distance between a nail centre and the edge of the support, measured before the nailing area cuts the support, with no exemption for nails on the nailing area outline | WinUI 3 Supports page (branch claude/support-wizard-polish) |
| 2026-12-27 | V6.8 (no version bump) | §12: Enlarge nails is checked by default, and the fixed nail set dropdown stays enabled with or without a set | WinUI 3 Supports page (branch claude/supports-edit-layout) |
| 2026-12-27 | V6.8 (no version bump) | §12: the default window (1216 x 780 px) keeps the rail beside the stage at 100% display scale only, the rail goes under the stage at 125% | WinUI 3 Supports page (branch claude/supports-edit-layout) |
| 2026-12-27 | V6.8 (no version bump) | §12: the fixed nail set dropdown of the String tab stays enabled with or without a set, and its reason shows as its placeholder. It is disabled only while the image has anchored nail sets | WinUI 3 String tab (branch claude/string-fixed-set) |
| 2026-12-27 | V6.8 (no version bump) | §12: the preview of the anchored nails has no support, so the minimum distance applies between nails only and the frame border does not keep a nail away. The placements of Supports and the nails of a String keep the minimum distance from the support edge | Owner request on the anchored nails preview (branch claude/anchored-preview-frame) |
| 2026-12-27 | V6.8 (no version bump) | §12: the Fill list of an anchored set has no entry for no fill, and the minimum distance default of 10 mm applies to the first fill of a set only | WinUI 3 Images page (branch claude/anchored-nails-rules) |
| 2026-12-27 | V6.8 (no version bump) | §12: the maximum number of nails of Fixed nails is a whole number, and a decimal is refused | WinUI 3 Supports page (branch claude/spin-step-decimal) |
| 2026-12-27 | V6.8 (no version bump) | §12: the maximum number of nails of anchored nails is a whole number, and a decimal is refused | WinUI 3 Images page (branch claude/spin-step-decimal) |
| 2026-12-27 | V6.8 (no version bump) | §12: on the Anchored nails sub-tab of the Images editor, the Nails group is the last group for every fill, below the options group of the fill. Edge used to put its options first, and the other fills put Nails first | WinUI 3 Images page (branch claude/images-warnings-nails-2) |
| 2026-12-27 | V6.8 (no version bump) | §12: the Images list shows a warning button on an image with an issue: a Solid shape image with no anchored nail set, or an anchored nail set with no fill. The warning is advisory, its text is in the tooltip and in a flyout, and it follows the sets and the type of the image | WinUI 3 Images page (branch claude/images-warnings-nails-2) |
| 2026-12-27 | V6.8 (no version bump) | §12: the stage of the Images editor has the zoom and the millimetre rulers of the support stage, on every sub-tab: the zoom buttons, the wheel zoom around the pointer and the drag that moves the view. The image is drawn at the width in centimetres, in a frame with no support outline, and its centre is 0 mm. The anchored nails are drawn at their diameter, so they scale with the zoom | WinUI 3 Images page (branch claude/images-edit-stage-3) |
| 2026-12-27 | V6.8 (no version bump) | §12: the stage of the Images editor has three check boxes under it on the Anchored nails sub-tab, as the Supports stage has: Show image area (it replaces Show fixed nail area, which has no meaning for an image), Show nails and Enlarge nails. They are checked by default and not stored. Enlarge nails draws each nail at least 5 px across, so the minimum nail size of the Images stage goes from 1 px to 5 px | WinUI 3 Images page (branch claude/images-edit-stage-3) |
| 2026-12-27 | V6.8 (no version bump) | §9.1, §10.2 and §12: every value typed in the editor is kept in the `.loomora` file and read back (ADR 0049). The export choices are the member `export` of `manifest.json`, the bookmarks are the member `bookmarks` of each result, and the workshop mode and pace move to `settings.json`. The fixed set values are stored on each change, every fill and motif object is kept, and the width and the rotation of an image are kept as typed | ADR 0049 (branch claude/persistence-fixes-1) |
| 2026-12-27 | V6.8 (no version bump) | §7.1, §12: the Images stage has no Show image area check box, and the frame of the image with its picture is always shown. The report of an Anchored nails run has the same form for every fill, N of M nails created, with the reason when not every nail was created. The diameter spin buttons of a spool step by 0.1 mm. On the String tab, the Anchored nail set dropdown comes after the image fields | Owner review of the WinUI 3 UI (branch claude/ui-fixes-1) |
| 2026-12-27 | V6.8 (no version bump) | §12: the fixed nail set run reports in the same form as the anchored nails of an image | Owner review of the WinUI 3 UI (branch claude/ui-fixes-1) |
