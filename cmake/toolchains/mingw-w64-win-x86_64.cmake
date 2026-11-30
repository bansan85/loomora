# MinGW-w64 GCC toolchain for 64-bit Windows (x86_64), floor Windows XP x64 Edition (NT 5.2).
#
#   cmake -S . -B build/windows-x64 -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-win-x86_64.cmake
#
# The compiler is looked up as <prefix>gcc / <prefix>g++ / <prefix>windres in PATH.
#   LOOMORA_MINGW_PREFIX  tool prefix (default "x86_64-w64-mingw32-"); set it with -D or in the
#                         environment of the same name, for example with a full path
#                         ("/opt/mingw64/bin/x86_64-w64-mingw32-").
#   LOOMORA_MINGW_THREADS thread model of the compilers, as in mingw-w64-win2000-i686.cmake: "win32"
#                         (default, the unsuffixed names, selected on Ubuntu from the
#                         g++-mingw-w64-x86-64-win32 package) or "posix" (the -posix names).
#
# The toolchain must provide the msvcrt.dll C runtime flavour, not UCRT (research R6), and the win32
# thread model of the shipped executables (owner decision 2026-11-30). The win32 model declares no
# condition variable below Vista (bits/gthr-default.h): LOOMORA_WIN32_THREADS_VISTA_HEADERS raises
# _WIN32_WINNT for the one translation unit that includes nanoflann (fallbacks.json win32-threads-vista-winnt).
#
# The Windows headers are limited to the API level of the floor, Windows XP x64 / Server 2003 x64
# (NT 5.2, _WIN32_WINNT=0x0502; the 32-bit build, whose floor is Windows 2000, uses 0x0500, see
# mingw-w64-win2000-i686.cmake); -static (with the GCC runtime libraries) leaves no runtime DLL
# to deploy next to the program.
#
# LOOMORA_AVOID_IOSTREAM: the floor is older than Windows Vista, and <iostream> of a static
# libstdc++ build imports the Vista-only condition variable functions (selftest, docs/implementation/adr/0004).

if(NOT DEFINED LOOMORA_MINGW_PREFIX)
  if(DEFINED ENV{LOOMORA_MINGW_PREFIX})
    set(LOOMORA_MINGW_PREFIX "$ENV{LOOMORA_MINGW_PREFIX}")
  else()
    set(LOOMORA_MINGW_PREFIX "x86_64-w64-mingw32-")
  endif()
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES LOOMORA_MINGW_PREFIX)

# The thread model, as in mingw-w64-win2000-i686.cmake.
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

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 5.2)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

set(CMAKE_C_COMPILER "${LOOMORA_MINGW_PREFIX}gcc${LOOMORA_MINGW_THREAD_SUFFIX}")
set(CMAKE_CXX_COMPILER "${LOOMORA_MINGW_PREFIX}g++${LOOMORA_MINGW_THREAD_SUFFIX}")
set(CMAKE_RC_COMPILER "${LOOMORA_MINGW_PREFIX}windres")

set(LOOMORA_WINNT 0x0502)
set(LOOMORA_WINNT_DEFINES "-D_WIN32_WINNT=${LOOMORA_WINNT} -DWINVER=${LOOMORA_WINNT}")
set(CMAKE_C_FLAGS_INIT "${LOOMORA_WINNT_DEFINES} -static-libgcc")
set(CMAKE_CXX_FLAGS_INIT
    "${LOOMORA_WINNT_DEFINES} ${LOOMORA_MINGW_THREAD_FLAG} -DLOOMORA_AVOID_IOSTREAM=1 -static-libgcc -static-libstdc++")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -static-libgcc -static-libstdc++")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-static-libgcc -static-libstdc++")

# Build-time programs (Python for the test vectors) are the host ones.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)

# The shim of ui/legacy/windows-win32/getthreadid_shim.cpp (the condition variable functions that
# libgcc's gthr-win32-cond.o imports, Vista and later) is linked into the executables of this floor.
set(LOOMORA_TARGET_WINXP64 ON)
