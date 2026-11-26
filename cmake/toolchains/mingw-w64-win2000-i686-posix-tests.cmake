# MinGW-w64 GCC toolchain for the TEST programs of the Windows 2000 i686 build: the posix thread model.
#
#   cmake -S . -B build/windows-x86-tests -G Ninja \
#         -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-win2000-i686-posix-tests.cmake
#
# The win32 thread model of mingw-w64-win2000-i686.cmake has no std::condition_variable, so
# core/tests/format/test_threads.cpp does not compile with it. This file takes everything of
# mingw-w64-win2000-i686.cmake and switches the compilers to the -posix variants of the same GCC
# (Debian/Ubuntu naming, the one of the WSL cross build: i686-w64-mingw32-g++-posix). The posix model
# links winpthreads statically: the -static flag of CMAKE_EXE_LINKER_FLAGS_INIT leaves no DLL to
# deploy, as the win32 model.
#
# CMake takes one compiler per build directory, not per target: a directory configured with this
# file is posix all over, libloomora included. The shipped binaries are never built from it; they
# keep the win32 model of mingw-w64-win2000-i686.cmake (the build directory of the product).

include("${CMAKE_CURRENT_LIST_DIR}/mingw-w64-win2000-i686.cmake")

set(CMAKE_C_COMPILER "${LOOMORA_MINGW_PREFIX}gcc-posix")
set(CMAKE_CXX_COMPILER "${LOOMORA_MINGW_PREFIX}g++-posix")
