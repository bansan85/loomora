# MinGW-w64 GCC toolchain for the TEST programs of the Windows 2000 i686 build: the posix thread model.
#
#   cmake -S . -B build/windows-x86-tests -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-win2000-i686-posix-tests.cmake
#
# Not a shipped configuration: the shipped executables use the win32 model (owner decision 2026-11-30,
# ADR 0012, mingw-w64-win2000-i686.cmake). The test programs still need the posix model:
# core/tests/format/test_threads.cpp uses <mutex> and std::thread at the Windows 2000 level
# (_WIN32_WINNT 0x0500), and the win32 model declares the condition variables that <mutex> needs only
# from Vista on (LOOMORA_WIN32_THREADS_VISTA_HEADERS is applied to core/src/path/admissibility.cpp only).
# The posix model (libwinpthread, linked statically: no DLL to deploy) has them at any level; the names
# it imports from later systems are satisfied by the shim (ui/legacy/windows-win32/getthreadid_shim.cpp,
# LOOMORA_MINGW_POSIX_THREADS). The Windows 2000 run of loomora_tests recorded in
# validation/results/006-path-computation used this file.
#
# This file is mingw-w64-win2000-i686.cmake with LOOMORA_MINGW_THREADS=posix: the compilers are the
# -posix variants of the same GCC (i686-w64-mingw32-g++-posix). CMake takes one compiler per build
# directory, not per target: a directory configured with this file is posix all over, libloomora
# included. Remove it when the test programs build with the win32 model.

set(LOOMORA_MINGW_THREADS "posix")
include("${CMAKE_CURRENT_LIST_DIR}/mingw-w64-win2000-i686.cmake")
