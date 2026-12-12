# Loomora Constitution

## Core Principles

### I. Single backend in C++11
The backend is compiled as C++11 (as a target property, never globally), with no second implementation. Legacy UIs are C++11; Modern UIs may use up to C++17.

### II. One boundary: the C API
No logic in the UIs. No C++ type and no exception in the header; data passes through buffers supplied by the caller. The API stays additive as long as the owner does not change `LOOMORA_ABI_VERSION`.

### III. Fallbacks per case
A fallback targets only the platform, compiler or version at fault, never the most restrictive one for everyone. Each fallback is declared in `validation/fallbacks.json`.

### IV. Tests first
Tests are written before the code. `python tools/verify.py quick` is a global sanity check, not the proof of a branch: `python tools/verify.py --changed` runs the checks that match the changed files, and `python tools/verify.py all` runs only on the owner's request. `full` only for a graphical change; no screenshot to check that something works.

### V. Sober evidence
Evidence is stored only if it shows something new. No image without the owner's agreement.

### VI. Git flow
`master` contains only `--no-ff` merges. Every change is on a dedicated branch. No merge and no move of the docs submodule pointer without the owner's explicit agreement. CLAUDE.md gives that agreement in advance for `../loomora-docs`: its docs branches are merged and its pointer moved without asking.

### VII. Commits
In English, Conventional Commits, title of 50 characters at most, imperative mood.

### VIII. Implementation documentation
ADRs, validation and evidence live in the `docs/implementation` submodule; Spec Kit specs live in `specs/`. The build never needs the submodule.

### IX. Builds
Linux Legacy and Modern: built from WSL. Windows Legacy: cross-compiled with MinGW-w64 from WSL; Windows Modern: built with Visual Studio. Apple: built from macOS VMs under QEMU/KVM in WSL2 (ADR 0019). WebAssembly: built from WSL with Emscripten. Every WSL build is under `$HOME`.

### X. Host tools
Python 3.8+ with the standard library (`jsonschema` accepted).

## Governance

These principles take precedence over any other practice. Any exception requires an ADR (the reason and the simpler alternative rejected). Amendment: a change to this file validated by the owner, with semantic versioning (MAJOR: removal or redefinition of a principle; MINOR: addition; PATCH: rewording). Every plan or analysis review checks compliance.

**Version**: 1.1.0 | **Ratified**: 2026-11-17 | **Last Amended**: 2026-12-12
