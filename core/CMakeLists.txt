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
target_link_libraries(loomora PRIVATE loomora_zlib loomora_triangle)
target_link_libraries(loomora PRIVATE loomora_clipper2)
set_target_properties(loomora PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
                                         CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  target_compile_options(loomora PRIVATE -Wall -Wextra -pedantic)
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
  target_link_libraries(loomora_shared PRIVATE loomora_zlib loomora_triangle)
  target_link_libraries(loomora_shared PRIVATE loomora_clipper2)
  target_compile_definitions(loomora_shared PRIVATE LOOMORA_BUILD_SHARED_LIB)
  target_compile_definitions(loomora_shared INTERFACE LOOMORA_USE_DLL)
  set_target_properties(loomora_shared PROPERTIES
    OUTPUT_NAME loomora CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  # MSVC (host-msvc preset, loomora.dll of the WinUI 3 UI): the C runtime is linked statically
  # (/MT, /MTd in Debug), so the DLL needs no Visual C++ redistributable. MSVC has no /std:c++11:
  # CXX_STANDARD 11 adds no flag and cl.exe compiles in its default, /std:c++14, the lowest it
  # accepts; the sources stay strict C++11 (checked by the GCC and Clang builds).
  # The import library of loomora.dll is named loomora_dll.lib: loomora.lib is the static library
  # linked by the CLI and the tests, and the two would overwrite each other in the same folder.
  if(MSVC)
    set_target_properties(loomora_shared PROPERTIES
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
      ARCHIVE_OUTPUT_NAME loomora_dll)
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
