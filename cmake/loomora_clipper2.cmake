# Clipper2 C++11 port (spec 006, FR-022): the static target loomora_clipper2, built from the three
# library sources of the port (clipper.engine.cpp, clipper.offset.cpp, clipper.rectclip.cpp). The
# backend (core/src/path/) links it PRIVATE, from core/CMakeLists.txt.
# The root of the port is LOOMORA_CLIPPER2_DIR. Its default is the submodule third_party/clipper2 of
# this repository, at its pinned commit. The default is computed from this file's location, not from
# CMAKE_SOURCE_DIR: the Gradle project of the Android Modern UI is not the repository root and includes core/.
# A local clone of the fork can still be passed on the command line, for example
#   -DLOOMORA_CLIPPER2_DIR=C:/r/Clipper2-c11
# The port is a C++11 library: CXX_STANDARD 11 is a target property, never a global flag. The
# include directory is SYSTEM, so the warnings of the port never reach the backend's own warnings.
# -pedantic-errors is not added here: it belongs to the compile check of T022c, not to this target.
# POSITION_INDEPENDENT_CODE: loomora_shared (a shared library) links this static target, as it
# links loomora_zlib.

get_filename_component(LOOMORA_CLIPPER2_DEFAULT_DIR "${CMAKE_CURRENT_LIST_DIR}/../third_party/clipper2" ABSOLUTE)
set(LOOMORA_CLIPPER2_DIR "${LOOMORA_CLIPPER2_DEFAULT_DIR}" CACHE PATH
    "Root of the Clipper2 C++11 port (the owner's fork: CPP/Clipper2Lib)")

set(LOOMORA_CLIPPER2_SRC_DIR "${LOOMORA_CLIPPER2_DIR}/CPP/Clipper2Lib/src")
set(LOOMORA_CLIPPER2_INC_DIR "${LOOMORA_CLIPPER2_DIR}/CPP/Clipper2Lib/include")
set(LOOMORA_CLIPPER2_SOURCES clipper.engine.cpp clipper.offset.cpp clipper.rectclip.cpp)
foreach(LOOMORA_CLIPPER2_FILE IN LISTS LOOMORA_CLIPPER2_SOURCES)
  if(NOT EXISTS "${LOOMORA_CLIPPER2_SRC_DIR}/${LOOMORA_CLIPPER2_FILE}")
    message(FATAL_ERROR "Clipper2 port source not found: ${LOOMORA_CLIPPER2_SRC_DIR}/${LOOMORA_CLIPPER2_FILE}. "
                        "Set LOOMORA_CLIPPER2_DIR to the root of the Clipper2 C++11 fork (the folder that holds CPP/Clipper2Lib).")
  endif()
endforeach()
if(NOT EXISTS "${LOOMORA_CLIPPER2_INC_DIR}/clipper2/clipper.h")
  message(FATAL_ERROR "Clipper2 port headers not found: ${LOOMORA_CLIPPER2_INC_DIR}/clipper2/clipper.h. "
                      "Set LOOMORA_CLIPPER2_DIR to the root of the Clipper2 C++11 fork (the folder that holds CPP/Clipper2Lib).")
endif()

# The port uses std::max_align_t, which the libstdc++ of GCC 4.8 (the manylinux1 image) does not declare:
# the shim cmake/loomora_clipper2_compat.h is force-included, for GCC older than 4.9 only. Every other
# compiler (GCC 4.9 and later, Clang, Apple, MSVC) builds the port unchanged.
set(LOOMORA_CLIPPER2_MAX_ALIGN_SHIM OFF)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 4.9)
  set(LOOMORA_CLIPPER2_MAX_ALIGN_SHIM ON)
endif()

# The port calls std::round, std::nearbyint, std::ilogb and std::llabs, which the gnustl (libstdc++ 4.9) of the
# NDK r15c does not export into namespace std (it only exists in the global namespace there): the shim
# cmake/loomora_clipper2_android_math.h is force-included, only for the Android Legacy toolchain
# (LOOMORA_TARGET_ANDROID, set by cmake/toolchains/android-ndk-r15c.cmake) and only when this compile test
# fails. The Android Modern UI (NDK r30, libc++, its own CMake project) and every other platform never run it.
set(LOOMORA_CLIPPER2_ANDROID_MATH_SHIM OFF)
if(LOOMORA_TARGET_ANDROID)
  include(CheckCXXSourceCompiles)
  set(CMAKE_REQUIRED_FLAGS "-std=c++11")
  check_cxx_source_compiles("
#include <cmath>
#include <cstdlib>
int main() { return static_cast<int>(std::round(1.5) + std::nearbyint(1.5)) + std::ilogb(8.0) + static_cast<int>(std::llabs(-2LL)); }
" LOOMORA_CLIPPER2_STD_C99_MATH)
  unset(CMAKE_REQUIRED_FLAGS)
  if(NOT LOOMORA_CLIPPER2_STD_C99_MATH)
    set(LOOMORA_CLIPPER2_ANDROID_MATH_SHIM ON)
  endif()
endif()

list(TRANSFORM LOOMORA_CLIPPER2_SOURCES PREPEND "${LOOMORA_CLIPPER2_SRC_DIR}/")
add_library(loomora_clipper2 STATIC ${LOOMORA_CLIPPER2_SOURCES})
target_include_directories(loomora_clipper2 SYSTEM PUBLIC "${LOOMORA_CLIPPER2_INC_DIR}")
set_target_properties(loomora_clipper2 PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
                                                  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON
                                                  POSITION_INDEPENDENT_CODE ON)
# PUBLIC, not PRIVATE: the backend includes the port's headers too (core/src/path/admissibility.cpp and
# core/src/placement/placement.cpp include clipper2/clipper.h, which includes clipper.engine.h), so loomora,
# loomora_shared and loomora_fuzzlib, which link this target PRIVATE, must get the same -include to compile.
if(LOOMORA_CLIPPER2_MAX_ALIGN_SHIM)
  target_compile_options(loomora_clipper2 PUBLIC
                         "$<$<COMPILE_LANGUAGE:CXX>:-include>"
                         "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_LIST_DIR}/loomora_clipper2_compat.h>")
endif()
# SHELL: keeps the pair -include <file> together (CMake removes a duplicated -include option otherwise).
if(LOOMORA_CLIPPER2_ANDROID_MATH_SHIM)
  target_compile_options(loomora_clipper2 PUBLIC
                         "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/loomora_clipper2_android_math.h>")
endif()
