# MinGW-w64 GCC toolchain for 32-bit Windows (i686), floor Windows 2000 SP4.
#
#   cmake -S . -B build/windows-x86 -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-win2000-i686.cmake
#
# The compiler is looked up as <prefix>gcc / <prefix>g++ / <prefix>windres in PATH.
#   LOOMORA_MINGW_PREFIX  tool prefix (default "i686-w64-mingw32-"); set it with -D or in the
#                         environment of the same name, for example with a full path
#                         ("/opt/mingw32/bin/i686-w64-mingw32-") or a variant prefix such as
#                         "i686-w64-mingw32-posix-".
#
# What the toolchain must provide (checked by spike S1, research R6):
#   - the msvcrt.dll C runtime flavour (NOT UCRT: Windows 2000 has no UCRT);
#   - the posix thread model by default (LOOMORA_MINGW_THREADS, below): std::mutex and std::thread
#     come with it, and nanoflann (spec 006) needs them. libwinpthread imports a few names of later
#     systems, which the shim of ui/legacy/windows-win32/getthreadid_shim.cpp satisfies (spec 006,
#     decision A, 2026-11-26). The win32 model does not provide std::condition_variable, so it
#     cannot compile the path module.
#
# Windows 2000 is NT 5.0: _WIN32_WINNT=0x0500 limits the Windows headers to the APIs of 2000, and
# -static (with the GCC runtime libraries) leaves no runtime DLL to deploy next to the program.
#
# This is the one toolchain that serves Windows 2000, so it is the one that sets the switches of
# the problems only Windows 2000 has (docs/implementation/adr/0004-fallback-per-case.md):
#   LOOMORA_TARGET_WIN2000  (CMake variable) link the GetThreadId shim, docs/implementation/adr/0002;
#   LOOMORA_AVOID_IOSTREAM  (compile definition) selftest prints with <cstdio>, not <iostream>,
#                           whose condition variables are Vista and later.

if(NOT DEFINED LOOMORA_MINGW_PREFIX)
  if(DEFINED ENV{LOOMORA_MINGW_PREFIX})
    set(LOOMORA_MINGW_PREFIX "$ENV{LOOMORA_MINGW_PREFIX}")
  else()
    set(LOOMORA_MINGW_PREFIX "i686-w64-mingw32-")
  endif()
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES LOOMORA_MINGW_PREFIX)

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 5.0)
set(CMAKE_SYSTEM_PROCESSOR i686)

#   LOOMORA_MINGW_THREADS   thread model of the compilers: "posix" (default, the packages
#                           i686-w64-mingw32-g++-posix and -gcc-posix) or "win32" (no suffix).
if(NOT DEFINED LOOMORA_MINGW_THREADS)
  set(LOOMORA_MINGW_THREADS "posix")
endif()
if(LOOMORA_MINGW_THREADS STREQUAL "posix")
  set(LOOMORA_MINGW_THREAD_SUFFIX "-posix")
else()
  set(LOOMORA_MINGW_THREAD_SUFFIX "")
endif()

set(CMAKE_C_COMPILER "${LOOMORA_MINGW_PREFIX}gcc${LOOMORA_MINGW_THREAD_SUFFIX}")
set(CMAKE_CXX_COMPILER "${LOOMORA_MINGW_PREFIX}g++${LOOMORA_MINGW_THREAD_SUFFIX}")
set(CMAKE_RC_COMPILER "${LOOMORA_MINGW_PREFIX}windres")

set(LOOMORA_TARGET_WIN2000 ON)
set(LOOMORA_WINNT 0x0500)
set(LOOMORA_WINNT_DEFINES "-D_WIN32_WINNT=${LOOMORA_WINNT} -DWINVER=${LOOMORA_WINNT}")
set(CMAKE_C_FLAGS_INIT "${LOOMORA_WINNT_DEFINES} -static-libgcc")
set(CMAKE_CXX_FLAGS_INIT
    "${LOOMORA_WINNT_DEFINES} -DLOOMORA_AVOID_IOSTREAM=1 -static-libgcc -static-libstdc++")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -static-libgcc -static-libstdc++")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-static-libgcc -static-libstdc++")

# Build-time programs (Python for the test vectors) are the host ones.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)

# Floating point (spike S-F2, spec 002 T059): 32-bit x86 GCC computes doubles on the x87 unit with
# 80-bit intermediates by default; the test fixtures that build the reference projects (cos, sin,
# rounding to 3 decimals) then give other nails than on x86-64 and the bytes of `multi` differ. The test
# programs are compiled with SSE2 arithmetic (core/tests/CMakeLists.txt, loomora_test_fp); libloomora
# and the UI are unchanged. Running them needs a CPU with SSE2 (the Windows 2000 floor itself does not).
# Fallback id x87-double-fixtures, platform windows-2000-x86.
set(LOOMORA_TEST_FP_FLAGS -msse2 -mfpmath=sse)
