set(LOOMORA_SOURCES
  src/c_api.cpp src/eol.cpp src/greet.cpp src/probe.cpp src/utf8.cpp src/version.cpp)

# The .loomora file format (spec 002): every .cpp of src/format/ (any depth) and every
# src/c_api_project*.cpp is picked up by glob, so a new file needs no edit here (CONFIGURE_DEPENDS
# re-globs at build time). The platform files of src/format/io/ are #if-guarded: they compile to
# nothing on the other platforms.
file(GLOB_RECURSE LOOMORA_FORMAT_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/format/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_project*.cpp")
list(APPEND LOOMORA_SOURCES ${LOOMORA_FORMAT_SOURCES})

# The functional UI modules (spec 004): every .cpp of src/shape/, src/nails_io/, src/image_ops/,
# src/exports/, src/workshop/ and src/jobs/ (any depth) and every src/c_api_{shape,nails,image,
# export,workshop,jobs}*.cpp is picked up by glob (CONFIGURE_DEPENDS), so a new file needs no edit
# here. A folder without a .cpp yet is an empty glob and builds.
file(GLOB_RECURSE LOOMORA_MODULE_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/shape/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/nails_io/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/image_ops/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/exports/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/workshop/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/jobs/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_shape*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_nails*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_image*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_export*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_workshop*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_jobs*.cpp")
list(APPEND LOOMORA_SOURCES ${LOOMORA_MODULE_SOURCES})

# The path computation (spec 006): every .cpp of src/path/ (any depth) and src/c_api_path.cpp are
# picked up by glob (CONFIGURE_DEPENDS), so a new file needs no edit here. The sources link the
# Clipper2 port (loomora_clipper2) and nanoflann (headers only), see below.
file(GLOB_RECURSE LOOMORA_PATH_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/path/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_path.cpp")
list(APPEND LOOMORA_SOURCES ${LOOMORA_PATH_SOURCES})
# The placement module (spec 005): every .cpp of src/placement/ (any depth) and every
# src/c_api_placement*.cpp is picked up by glob (CONFIGURE_DEPENDS), so a new file needs no edit
# here. A folder without a .cpp yet is an empty glob and builds.
file(GLOB_RECURSE LOOMORA_PLACEMENT_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/placement/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_placement*.cpp")
list(APPEND LOOMORA_SOURCES ${LOOMORA_PLACEMENT_SOURCES})
# The composition (spec 007): every .cpp of src/composition/ and every src/c_api_composition*.cpp is picked up
# by glob (CONFIGURE_DEPENDS), so a new file needs no edit here.
file(GLOB LOOMORA_COMPOSITION_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/composition/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/c_api_composition*.cpp")
list(APPEND LOOMORA_SOURCES ${LOOMORA_COMPOSITION_SOURCES})

# The GPU engine of the path computation (spec 009): the Direct3D 12 files of src/path/gpu/ compile only
# when LOOMORA_GPU_ENGINE is ON, which also sets LOOMORA_HAS_GPU_ENGINE to 1 for the backend (see below).
# The default is ON for MSVC on Windows x64 and ARM64 (the host-msvc presets) and OFF for every other
# toolchain. When ON, the HLSL kernels of src/path/gpu/shaders/ are embedded in a generated source of the
# build tree by cmake/loomora_gpu_shaders.cmake.
if(MSVC AND WIN32 AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "^(x64|ARM64)$")
  set(LOOMORA_GPU_ENGINE_DEFAULT ON)
else()
  set(LOOMORA_GPU_ENGINE_DEFAULT OFF)
endif()
option(LOOMORA_GPU_ENGINE "Compile the Direct3D 12 GPU engine of the path computation (src/path/gpu/)"
       ${LOOMORA_GPU_ENGINE_DEFAULT})
if(LOOMORA_GPU_ENGINE)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/loomora_gpu_shaders.cmake")
  loomora_embed_gpu_shaders(LOOMORA_GPU_SHADER_SOURCE
                            "${CMAKE_CURRENT_SOURCE_DIR}/src/path/gpu/shaders"
                            "${CMAKE_CURRENT_BINARY_DIR}/gpu_shaders.cpp")
  list(APPEND LOOMORA_SOURCES ${LOOMORA_GPU_SHADER_SOURCE})
endif()

# The floating-point rule of the placement (spec 005, research R4, rule 2): no contraction of a
# multiply and an add into one fused operation, so that the same nails come from every compiler. It
# is set on the sources of src/placement/ (any depth) only, as source properties, never globally: the
# rest of the backend keeps its flags. MSVC gets /fp:precise (its default, written out); GCC and Clang
# get -ffp-contract=off.
file(GLOB_RECURSE LOOMORA_PLACEMENT_MATH_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/placement/*.cpp")
if(LOOMORA_PLACEMENT_MATH_SOURCES)
  if(MSVC)
    set_source_files_properties(${LOOMORA_PLACEMENT_MATH_SOURCES} PROPERTIES COMPILE_OPTIONS /fp:precise)
  else()
    set_source_files_properties(${LOOMORA_PLACEMENT_MATH_SOURCES} PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
  endif()
endif()

# Internal headers are included as "format/report.hpp", "internal/config.hpp"; RapidJSON is a
# SYSTEM include so -pedantic-errors -Werror never applies to it; zlib is the C library
# loomora_zlib (cmake/loomora_zlib.cmake, its own flags).
# A parent project that is not the repository root (the Gradle build of the Android Modern UI) sets it first.
if(NOT LOOMORA_RAPIDJSON_DIR)
  set(LOOMORA_RAPIDJSON_DIR "${PROJECT_SOURCE_DIR}/third_party/rapidjson/include")
endif()

# The path computation (spec 006, FR-020, FR-022): the Clipper2 C++11 port is the static target
# loomora_clipper2 (cmake/loomora_clipper2.cmake, its root in LOOMORA_CLIPPER2_DIR); nanoflann
# (third_party/nanoflann, v1.9.0) is header-only and a SYSTEM include.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/loomora_clipper2.cmake")
# The repository root is the parent of this folder, whatever the parent project: PROJECT_SOURCE_DIR is the
# folder of the Gradle project of the Android Modern UI, which is its own CMake project (not the root).
if(NOT LOOMORA_NANOFLANN_DIR)
  set(LOOMORA_NANOFLANN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/nanoflann/include")
endif()

# nanoflann with the gnustl (libstdc++ 4.9) of the NDK r15c: two configure-time tests, run only for the Android
# Legacy toolchain (LOOMORA_TARGET_ANDROID, set by cmake/toolchains/android-ndk-r15c.cmake), each turning on one
# fallback of fallbacks.json when it fails. The Android Modern UI (NDK r30, libc++, its own CMake project) and every
# other platform never run them, and nanoflann (a submodule) is never edited.
# - LOOMORA_NANOFLANN_ANDROID_LOG2_SHIM: nanoflann.hpp names std::log2, which this gnustl declares only with
#   _GLIBCXX_USE_C99_MATH_TR1 (not for armeabi, armeabi-v7a and x86): cmake/loomora_nanoflann_android_math.h is
#   force-included.
# - LOOMORA_NANOFLANN_ANDROID_NO_THREADS: nanoflann.hpp declares a std::future in the concurrent tree build, and this
#   gnustl defines std::future only when ATOMIC_INT_LOCK_FREE > 1 (not for armeabi, ARMv5TE): NANOFLANN_NO_THREADS,
#   the switch of nanoflann itself, removes the concurrent build (a tree asked for more than one thread throws). The
#   backend builds its trees with one thread (n_thread_build is 1, the default of KDTreeSingleIndexAdaptorParams,
#   core/src/path/admissibility.cpp), which never reaches that branch, so the behaviour is the same.
set(LOOMORA_NANOFLANN_ANDROID_LOG2_SHIM OFF)
set(LOOMORA_NANOFLANN_ANDROID_NO_THREADS OFF)
if(LOOMORA_TARGET_ANDROID)
  include(CheckCXXSourceCompiles)
  set(CMAKE_REQUIRED_FLAGS "-std=c++11")
  check_cxx_source_compiles("
#include <cmath>
int main() { return static_cast<int>(std::log2(8.0)); }
" LOOMORA_NANOFLANN_STD_LOG2)
  check_cxx_source_compiles("
#include <future>
int main() { std::future<int> f; return f.valid() ? 1 : 0; }
" LOOMORA_NANOFLANN_STD_FUTURE)
  unset(CMAKE_REQUIRED_FLAGS)
  if(NOT LOOMORA_NANOFLANN_STD_LOG2)
    set(LOOMORA_NANOFLANN_ANDROID_LOG2_SHIM ON)
  endif()
  if(NOT LOOMORA_NANOFLANN_STD_FUTURE)
    set(LOOMORA_NANOFLANN_ANDROID_NO_THREADS ON)
  endif()
endif()
# Applies the two fallbacks above to a target that includes nanoflann. SHELL: keeps the pair -include <file>
# together (CMake removes a duplicated -include option otherwise).
get_filename_component(LOOMORA_NANOFLANN_ANDROID_MATH_HEADER
                       "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/loomora_nanoflann_android_math.h" ABSOLUTE)
function(loomora_nanoflann_fallbacks target)
  if(LOOMORA_NANOFLANN_ANDROID_LOG2_SHIM)
    target_compile_options(${target} PRIVATE
                           "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${LOOMORA_NANOFLANN_ANDROID_MATH_HEADER}>")
  endif()
  if(LOOMORA_NANOFLANN_ANDROID_NO_THREADS)
    target_compile_definitions(${target} PRIVATE NANOFLANN_NO_THREADS)
  endif()
endfunction()

# Triangle 1.6 (Jonathan Richard Shewchuk; spec 005, research R15, decision D6): the Delaunay refinement of
# the placement (core/src/placement/delaunay_refine.cpp). The sources are the submodule third_party/triangle,
# the fork bansan85/triangle at commit 21a41f8: Triangle 1.6 with one change, the 64-bit pointer fix of that
# commit. They are compiled by the C static library loomora_triangle, which sets its own C standard: the C++11
# target property of libloomora never applies to it.
# Same root as the nanoflann default above (the repository root, not PROJECT_SOURCE_DIR).
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/triangle/triangle.c")
  message(FATAL_ERROR "third_party/triangle is missing: run git submodule update --init third_party/triangle")
endif()
add_library(loomora_triangle STATIC "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/triangle/triangle.c")
target_include_directories(loomora_triangle SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/triangle")
# TRILIBRARY: triangulate() is the entry point, no main(). ANSI_DECLARATORS: prototypes. NO_TIMER: no
# <sys/time.h>. SINGLE stays undefined: REAL is double (research R4). EXTERNAL_TEST: triunsuitable() is
# defined by the wrapper (delaunay_refine.cpp, C linkage), the size criterion of research R8.
target_compile_definitions(loomora_triangle PRIVATE TRILIBRARY ANSI_DECLARATORS NO_TIMER EXTERNAL_TEST)
set_target_properties(loomora_triangle PROPERTIES C_STANDARD 90 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                                                  POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
  target_compile_options(loomora_triangle PRIVATE -Wall -Wextra -pedantic -ffp-contract=off)
endif()

# LEMON (spec 010, decision D4): the exact pairing of core/src/path/vector_route.cpp uses the header-only
# matching of the pinned submodule third_party/lemon. The .cc files it needs are lemon/base.cc, which defines
# INVALID (declared extern in lemon/core.h), and lemon/bits/windows.cc, which defines WinLock for the lock of
# lemon/bits/lock.h when LEMON_USE_WIN32_THREADS is set (Windows, MinGW-w64 too). loomora_lemon holds them, as
# C++11 like loomora, and its headers are SYSTEM includes. LEMON's CMakeLists.txt files are not added: they form a full project (tests,
# docs, hg calls, solver searches), and the top level asks for CMake 2.8, which CMake 4 rejects.

# Writes OUT_DIR/lemon/config.h from lemon/config.h.in, with the checks of LEMON's lemon/CMakeLists.txt.
# The LP and MIP solvers (GLPK, CPLEX, CLP, CBC, SOPLEX) are not searched: the matching includes no LP
# header, and a solver found on the host would change the build without need. Their macros stay undefined.
function(loomora_configure_lemon out_dir)
  # config.h.in reads @PROJECT_VERSION@. LEMON reads it from hg, which a Git checkout lacks, so the
  # Mercurial revision of the pin is written. The variable is local to this function.
  set(PROJECT_VERSION "a278d16bd2d0")
  if(WIN32)
    set(LEMON_WIN32 TRUE)
  endif()
  include(CheckTypeSize)
  check_type_size("long long" LONG_LONG)
  set(LEMON_HAVE_LONG_LONG ${HAVE_LONG_LONG})
  include(CheckCXXCompilerFlag)
  check_cxx_compiler_flag("-std=c++11" LEMON_CXX11)
  find_package(Threads)
  if(CMAKE_USE_PTHREADS_INIT)
    set(LEMON_THREADING "Pthread")
  elseif(CMAKE_USE_WIN32_THREADS_INIT)
    set(LEMON_THREADING "Win32")
  else()
    set(LEMON_THREADING "None")
  endif()
  if(LEMON_THREADING STREQUAL "Pthread")
    set(LEMON_USE_PTHREAD TRUE)
  elseif(LEMON_THREADING STREQUAL "Win32")
    set(LEMON_USE_WIN32_THREADS TRUE)
  endif()
  if((CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "4.8")
     OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "Intel")
    set(LEMON_NO_UNUSED_LOCAL_TYPEDEF_WARNINGS TRUE)
  endif()
  file(MAKE_DIRECTORY "${out_dir}/lemon")
  configure_file("${LOOMORA_LEMON_DIR}/lemon/config.h.in" "${out_dir}/lemon/config.h")
endfunction()

get_filename_component(LOOMORA_LEMON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/lemon" ABSOLUTE)
if(NOT EXISTS "${LOOMORA_LEMON_DIR}/lemon/matching.h")
  message(FATAL_ERROR "third_party/lemon is missing: run git submodule update --init third_party/lemon")
endif()
# The configure step runs here for every backend target, whether or not the tests are built.
set(LOOMORA_LEMON_CONFIG_DIR "${CMAKE_CURRENT_BINARY_DIR}/lemon_config")
loomora_configure_lemon("${LOOMORA_LEMON_CONFIG_DIR}")
add_library(loomora_lemon STATIC "${LOOMORA_LEMON_DIR}/lemon/base.cc" "${LOOMORA_LEMON_DIR}/lemon/bits/windows.cc")
target_include_directories(loomora_lemon SYSTEM PUBLIC "${LOOMORA_LEMON_DIR}" "${LOOMORA_LEMON_CONFIG_DIR}")
# LEMON_ENABLE_DEBUG: LEMON's Debug setting, read by the LEMON_DEBUG checks of its headers.
target_compile_definitions(loomora_lemon PUBLIC $<$<CONFIG:Debug>:LEMON_ENABLE_DEBUG>)
# POSITION_INDEPENDENT_CODE: loomora_shared (a shared library) links this static target.
set_target_properties(loomora_lemon PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
                                               CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON
                                               POSITION_INDEPENDENT_CODE ON)

# Fuzz targets (core/fuzz, libFuzzer; Clang only): OFF by default.
option(LOOMORA_BUILD_FUZZ "Build the fuzz targets of core/fuzz (Clang with libFuzzer)" OFF)

# Sanitizer build of the backend and of its Catch2 tests, for a check by hand (never part of
# tools/verify.py): -DLOOMORA_SANITIZE=thread (ThreadSanitizer, the test of the threads) or address
# (AddressSanitizer + UndefinedBehaviorSanitizer). The flags go to the loomora and loomora_tests
# targets only: build that one target (`cmake --build <dir> --target loomora_tests`), the other
# programs of the tree are not linked with the sanitizer runtime. GCC or Clang on Linux.
set(LOOMORA_SANITIZE "" CACHE STRING "Sanitizer for loomora and loomora_tests: thread, address or empty")
set_property(CACHE LOOMORA_SANITIZE PROPERTY STRINGS "" thread address)
set(LOOMORA_SANITIZE_FLAGS "")
if(LOOMORA_SANITIZE STREQUAL "thread")
  set(LOOMORA_SANITIZE_FLAGS -fsanitize=thread -fno-omit-frame-pointer)
elseif(LOOMORA_SANITIZE STREQUAL "address")
  set(LOOMORA_SANITIZE_FLAGS -fsanitize=address,undefined -fno-sanitize-recover=undefined
                             -fno-omit-frame-pointer)
elseif(NOT LOOMORA_SANITIZE STREQUAL "")
  message(FATAL_ERROR "LOOMORA_SANITIZE must be empty, thread or address (got '${LOOMORA_SANITIZE}')")
endif()

add_library(loomora STATIC ${LOOMORA_SOURCES})
if(LOOMORA_SANITIZE_FLAGS)
  target_compile_options(loomora PRIVATE ${LOOMORA_SANITIZE_FLAGS})
endif()
target_include_directories(loomora PUBLIC include)
target_include_directories(loomora PRIVATE src)
target_include_directories(loomora SYSTEM PRIVATE "${LOOMORA_RAPIDJSON_DIR}")
target_include_directories(loomora SYSTEM PRIVATE "${LOOMORA_NANOFLANN_DIR}")
loomora_nanoflann_fallbacks(loomora)
target_link_libraries(loomora PRIVATE loomora_zlib loomora_triangle)
target_link_libraries(loomora PRIVATE loomora_clipper2)
target_link_libraries(loomora PRIVATE loomora_lemon)
set_target_properties(loomora PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
                                         CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  target_compile_options(loomora PRIVATE -Wall -Wextra -pedantic)
endif()
# LOOMORA_HAS_GPU_ENGINE (internal/config.hpp) is 1 wherever the GPU engine is compiled. PUBLIC: the programs
# that link loomora (the tests, the CLI) include the same internal headers and must see the same value.
if(LOOMORA_GPU_ENGINE)
  target_compile_definitions(loomora PUBLIC LOOMORA_HAS_GPU_ENGINE=1)
endif()
# The test double of the Windows UI battery (python tools/build.py windows modern --ui-test-double): the GPU report
# reads LOOMORA_TEST_GPU_REPORT (gpu_runtime.cpp). Off in every other build, which the configure step sets explicitly.
option(LOOMORA_UI_TEST_DOUBLE "Build the test-double switches of the GPU report (test builds only)" OFF)
if(LOOMORA_UI_TEST_DOUBLE)
  target_compile_definitions(loomora PRIVATE LOOMORA_UI_TEST_DOUBLE=1)
endif()

# Shared library (loomora.dll for WinUI, libloomora.so / .dylib elsewhere). Only the loomora_*
# functions marked LOOMORA_API are exported; tools/check_std.py verifies it.
option(LOOMORA_BUILD_SHARED "Also build the shared library loomora_shared" OFF)
if(LOOMORA_BUILD_SHARED)
  add_library(loomora_shared SHARED ${LOOMORA_SOURCES})
  target_include_directories(loomora_shared PUBLIC include)
  target_include_directories(loomora_shared PRIVATE src)
  target_include_directories(loomora_shared SYSTEM PRIVATE "${LOOMORA_RAPIDJSON_DIR}")
  target_include_directories(loomora_shared SYSTEM PRIVATE "${LOOMORA_NANOFLANN_DIR}")
  loomora_nanoflann_fallbacks(loomora_shared)
  target_link_libraries(loomora_shared PRIVATE loomora_zlib loomora_triangle)
  target_link_libraries(loomora_shared PRIVATE loomora_clipper2)
  target_link_libraries(loomora_shared PRIVATE loomora_lemon)
  target_compile_definitions(loomora_shared PRIVATE LOOMORA_BUILD_SHARED_LIB)
  if(LOOMORA_GPU_ENGINE)
    target_compile_definitions(loomora_shared PRIVATE LOOMORA_HAS_GPU_ENGINE=1)
  endif()
  if(LOOMORA_UI_TEST_DOUBLE)
    target_compile_definitions(loomora_shared PRIVATE LOOMORA_UI_TEST_DOUBLE=1)
  endif()
  target_compile_definitions(loomora_shared INTERFACE LOOMORA_USE_DLL)
  set_target_properties(loomora_shared PROPERTIES
    OUTPUT_NAME loomora CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  # MSVC (host-msvc preset, loomora.dll of the WinUI 3 UI): the C runtime is linked statically
  # (/MT, /MTd in Debug), so the DLL needs no Visual C++ redistributable. MSVC has no /std:c++11:
  # CXX_STANDARD 11 adds no flag and cl.exe compiles in its default, /std:c++14, the lowest it
  # accepts; the sources stay strict C++11 (checked by the GCC and Clang builds).
  if(MSVC)
    set_target_properties(loomora_shared PROPERTIES
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  endif()
  # The import library of loomora.dll is named loomora_dll.lib: loomora.lib is the static library
  # linked by the CLI and the tests, and the two would overwrite each other in the same folder.
  # Every Windows toolchain with a .lib import library (MSVC, clang-cl, clang++ with the MSVC target)
  # gets the name. The MSVC variable is false for clang++, so the test is not MSVC. MinGW writes
  # libloomora.dll.a, which never clashes with libloomora.a.
  if(WIN32 AND NOT MINGW)
    set_target_properties(loomora_shared PROPERTIES ARCHIVE_OUTPUT_NAME loomora_dll)
  endif()
  if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(loomora_shared PRIVATE -Wall -Wextra -pedantic)
  endif()
  # -fvisibility=hidden does not hide the std templates (libstdc++ marks namespace std as
  # default-visibility): the export list is enforced at link time too.
  if(APPLE)
    set_target_properties(loomora_shared PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/loomora.exp")
    target_link_options(loomora_shared PRIVATE
      "LINKER:-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/loomora.exp")
  elseif(UNIX)
    set_target_properties(loomora_shared PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/loomora.map")
    target_link_options(loomora_shared PRIVATE
      "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/loomora.map")
  endif()
endif()

install(FILES include/loomora.h include/loomora_project.h include/loomora_shape.h
              include/loomora_nails.h include/loomora_image.h include/loomora_export.h
              include/loomora_workshop.h DESTINATION include)
install(TARGETS loomora ARCHIVE DESTINATION lib)
if(LOOMORA_BUILD_SHARED)
  install(TARGETS loomora_shared ARCHIVE DESTINATION lib LIBRARY DESTINATION lib
                  RUNTIME DESTINATION bin)
endif()

if(LOOMORA_BUILD_TESTS)
  add_subdirectory(tests)
endif()

# --- fuzz targets (spec 002, T072): core/fuzz/CMakeLists.txt ---------------------------------------
if(LOOMORA_BUILD_FUZZ)
  add_subdirectory(fuzz)
endif()
# --- end of fuzz targets ----------------------------------------------------------------------------
