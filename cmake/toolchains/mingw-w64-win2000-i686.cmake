# MinGW-w64 GCC toolchain for 32-bit Windows (i686), floor Windows 2000 SP4.
#
#   cmake -S . -B build/windows-x86 -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-win2000-i686.cmake
#
# The compiler is looked up as <prefix>gcc / <prefix>g++ / <prefix>windres in PATH.
#   LOOMORA_MINGW_PREFIX  tool prefix (default "i686-w64-mingw32-"); set it with -D or in the
#                         environment of the same name, for example with a full path
#                         ("/opt/mingw32/bin/i686-w64-mingw32-").
#
# What the toolchain must provide (checked by spike S1, research R6):
#   - the msvcrt.dll C runtime flavour (NOT UCRT: Windows 2000 has no UCRT);
#   - the win32 thread model (LOOMORA_MINGW_THREADS, below), the one of the shipped executables (owner
#     decision 2026-11-30, ADR 0012). The win32 model declares no condition variable below Vista
#     (bits/gthr-default.h), so the translation unit that includes nanoflann raises _WIN32_WINNT for its
#     own headers (LOOMORA_WIN32_THREADS_VISTA_HEADERS, fallbacks.json win32-threads-vista-winnt); the
#     condition variables themselves are the ones of the shim of ui/legacy/windows-win32/getthreadid_shim.cpp.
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

#   LOOMORA_MINGW_THREADS   thread model of the compilers: "win32" (default, the unsuffixed names
#                           i686-w64-mingw32-g++ and -gcc, which update-alternatives selects on Ubuntu
#                           from the g++-mingw-w64-i686-win32 package) or "posix" (the -posix names, for
#                           the test programs only: mingw-w64-win2000-i686-posix-tests.cmake).
#   The model is also a compile definition of the C++ sources: LOOMORA_MINGW_WIN32_THREADS or
#   LOOMORA_MINGW_POSIX_THREADS (read by internal/config.hpp and ui/legacy/windows-win32/getthreadid_shim.cpp).
if(NOT DEFINED LOOMORA_MINGW_THREADS)
  set(LOOMORA_MINGW_THREADS "win32")
endif()
if(LOOMORA_MINGW_THREADS STREQUAL "win32")
  set(LOOMORA_MINGW_THREAD_SUFFIX "")
  set(LOOMORA_MINGW_THREAD_FLAG "-DLOOMORA_MINGW_WIN32_THREADS=1")
elseif(LOOMORA_MINGW_THREADS STREQUAL "posix")
  set(LOOMORA_MINGW_THREAD_SUFFIX "-posix")
  set(LOOMORA_MINGW_THREAD_FLAG "-DLOOMORA_MINGW_POSIX_THREADS=1")
else()
  message(FATAL_ERROR "LOOMORA_MINGW_THREADS is \"${LOOMORA_MINGW_THREADS}\": expected \"win32\" or \"posix\"")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES LOOMORA_MINGW_THREADS)

set(CMAKE_C_COMPILER "${LOOMORA_MINGW_PREFIX}gcc${LOOMORA_MINGW_THREAD_SUFFIX}")
set(CMAKE_CXX_COMPILER "${LOOMORA_MINGW_PREFIX}g++${LOOMORA_MINGW_THREAD_SUFFIX}")
set(CMAKE_RC_COMPILER "${LOOMORA_MINGW_PREFIX}windres")

set(LOOMORA_TARGET_WIN2000 ON)
set(LOOMORA_WINNT 0x0500)
set(LOOMORA_WINNT_DEFINES "-D_WIN32_WINNT=${LOOMORA_WINNT} -DWINVER=${LOOMORA_WINNT}")
set(CMAKE_C_FLAGS_INIT "${LOOMORA_WINNT_DEFINES} -static-libgcc")
set(CMAKE_CXX_FLAGS_INIT
    "${LOOMORA_WINNT_DEFINES} ${LOOMORA_MINGW_THREAD_FLAG} -DLOOMORA_AVOID_IOSTREAM=1 -static-libgcc -static-libstdc++")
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
