# Backend tests: loomora_selftest (plain C++11, no framework, cross-compiled and run on
# every target) and loomora_tests (Catch2, host only).
#
# Both are driven by vectors.inc, generated into the build directory from vectors.json by
# tools/gen_vectors.py (a host tool: Python 3.8+). The generated file is not committed.

find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)

set(LOOMORA_TOOLS_DIR "${PROJECT_SOURCE_DIR}/tools")
set(LOOMORA_VECTORS_JSON "${CMAKE_CURRENT_SOURCE_DIR}/vectors.json")
set(LOOMORA_VECTORS_INC "${CMAKE_CURRENT_BINARY_DIR}/vectors.inc")

add_custom_command(
  OUTPUT "${LOOMORA_VECTORS_INC}"
  COMMAND "${Python3_EXECUTABLE}" "${LOOMORA_TOOLS_DIR}/gen_vectors.py"
          -o "${LOOMORA_VECTORS_INC}" "${LOOMORA_VECTORS_JSON}"
  DEPENDS "${LOOMORA_VECTORS_JSON}" "${LOOMORA_TOOLS_DIR}/gen_vectors.py"
          "${LOOMORA_TOOLS_DIR}/common.py"
  COMMENT "Generating vectors.inc from vectors.json"
  VERBATIM)
add_custom_target(loomora_vectors DEPENDS "${LOOMORA_VECTORS_INC}")

# Per-target floating-point switch (docs/implementation/adr/0004): a toolchain whose doubles are not
# the SSE2/IEEE ones (32-bit x86 with the x87 unit) sets LOOMORA_TEST_FP_FLAGS. The reference fixtures
# (basic_project.hpp, multi_project.hpp: cos/sin, round3, 0.1 + 0.2 of the tests) are computed with
# doubles and must give the same decompressed content as the other targets (FR-004); only the test
# programs take the flags, libloomora itself is not changed. Empty on every other toolchain.
function(loomora_test_fp target)
  if(LOOMORA_TEST_FP_FLAGS)
    target_compile_options(${target} PRIVATE ${LOOMORA_TEST_FP_FLAGS})
  endif()
endfunction()

# --- loomora_selftest: part of the default build and of ctest -------------------------------
add_executable(loomora_selftest selftest.cpp "${LOOMORA_VECTORS_INC}")
add_dependencies(loomora_selftest loomora_vectors)
target_include_directories(loomora_selftest PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(loomora_selftest PRIVATE loomora)
set_target_properties(loomora_selftest PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                  CXX_EXTENSIONS OFF)
# Windows 2000 build (cmake/toolchains/mingw-w64-win2000-i686.cmake sets LOOMORA_TARGET_WIN2000):
# libgcc's gthr-win32.o, pulled in by the exception machinery of libstdc++, would import
# KERNEL32!GetThreadId (Vista and later). The shim of the Legacy UI, compiled here from the same
# source file, satisfies the reference inside the executable (docs/implementation/adr/0002). Every other target
# links the system's own GetThreadId. The same toolchain defines LOOMORA_AVOID_IOSTREAM, which
# makes selftest.cpp print through <cstdio> (docs/implementation/adr/0004).
if(LOOMORA_TARGET_WIN2000 OR LOOMORA_TARGET_WINXP64)
  target_sources(loomora_selftest PRIVATE
    "${PROJECT_SOURCE_DIR}/ui/legacy/windows-win32/getthreadid_shim.cpp")
endif()
# Emscripten (cmake/toolchains/emscripten-*.cmake): the toolchain exports the six loomora_*
# functions of the module; the self-test needs its own main() kept instead, otherwise the linker
# drops it as dead code and the test would pass without running anything.
if(LOOMORA_TARGET_WEB)
  target_link_options(loomora_selftest PRIVATE
    "-sEXPORTED_FUNCTIONS=@${PROJECT_SOURCE_DIR}/bridge/wasm/exports-selftest.txt")
endif()
add_test(NAME selftest COMMAND loomora_selftest)

# --- loomora_format_selftest: the .loomora format, plain C++11 without a framework -----------
# Same special cases as loomora_selftest (the Windows 2000 GetThreadId shim, LOOMORA_AVOID_IOSTREAM
# honoured by format_selftest.cpp, the Emscripten exported main). Cross-compiled and run on every
# target. It uses the internal headers of core/src (limits(), testing.hpp) through the static
# library, so it needs no compile definition.
add_executable(loomora_format_selftest format_selftest.cpp)
target_include_directories(loomora_format_selftest PRIVATE "${PROJECT_SOURCE_DIR}/core/src")
target_include_directories(loomora_format_selftest SYSTEM PRIVATE "${LOOMORA_RAPIDJSON_DIR}")
target_link_libraries(loomora_format_selftest PRIVATE loomora)
set_target_properties(loomora_format_selftest PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                         CXX_EXTENSIONS OFF)
if(LOOMORA_TARGET_WIN2000 OR LOOMORA_TARGET_WINXP64)
  target_sources(loomora_format_selftest PRIVATE
    "${PROJECT_SOURCE_DIR}/ui/legacy/windows-win32/getthreadid_shim.cpp")
endif()
if(LOOMORA_TARGET_WEB)
  target_link_options(loomora_format_selftest PRIVATE
    "-sEXPORTED_FUNCTIONS=@${PROJECT_SOURCE_DIR}/bridge/wasm/exports-selftest.txt")
endif()
loomora_test_fp(loomora_format_selftest)
add_test(NAME format_selftest COMMAND loomora_format_selftest)

# --- loomora_tests: Catch2 --------------------------------------------------------------
# The backend is complete (greet, is_eol, eol_warning, probe_record), so loomora_tests is part
# of the default build and registered with ctest. It needs the Catch2 submodule
# (git submodule update --init); without it the target is skipped with a status message.
# Turn LOOMORA_BUILD_CATCH2_TESTS OFF to leave it out (for example on a cross build).
option(LOOMORA_BUILD_CATCH2_TESTS "Build and register the Catch2 tests" ON)

set(LOOMORA_CATCH2_DIR "${PROJECT_SOURCE_DIR}/third_party/catch2/single_include")
if(NOT LOOMORA_BUILD_CATCH2_TESTS)
  message(STATUS "Catch2 tests disabled (LOOMORA_BUILD_CATCH2_TESTS=OFF)")
elseif(EXISTS "${LOOMORA_CATCH2_DIR}/catch2/catch.hpp")
  # The tests of the .loomora format (spec 002) are every format/test_*.cpp, picked up by glob
  # (CONFIGURE_DEPENDS): a new test file needs no edit here.
  file(GLOB LOOMORA_FORMAT_TESTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/format/test_*.cpp")
  # The tests of the functional UI modules (spec 004) are every <module>/test_*.cpp of shape/,
  # nails_io/, image_ops/, exports/, workshop/ and jobs/, picked up the same way: a module test
  # added by a story task needs no edit here. An empty folder is an empty glob.
  file(GLOB LOOMORA_MODULE_TESTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/shape/test_*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/nails_io/test_*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/image_ops/test_*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/exports/test_*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/workshop/test_*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/jobs/test_*.cpp")
  # The tests of the placement module (spec 005) are every placement/test_*.cpp, picked up by glob
  # (CONFIGURE_DEPENDS) like the format tests: a new test file needs no edit here. An empty folder is
  # an empty glob.
  file(GLOB LOOMORA_PLACEMENT_TESTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/placement/test_*.cpp")
  # The fit check tests of the Strings (spec 007, spec 014) are every composition/test_*.cpp, picked up by glob
  # (CONFIGURE_DEPENDS) like the placement tests: a new test file needs no edit here.
  file(GLOB LOOMORA_COMPOSITION_TESTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/composition/test_*.cpp")
  # The headers of the public C API are compiled as C89 and as C++98 by two tiny libraries
  # (format/header_c89.c, format/header_cpp98.cpp) that test_c_header.cpp calls.
  add_library(loomora_header_c89 STATIC format/header_c89.c)
  target_include_directories(loomora_header_c89 PRIVATE "${PROJECT_SOURCE_DIR}/core/include")
  set_target_properties(loomora_header_c89 PROPERTIES C_STANDARD 90 C_STANDARD_REQUIRED ON
                                                      C_EXTENSIONS OFF)
  add_library(loomora_header_cpp98 STATIC format/header_cpp98.cpp)
  target_include_directories(loomora_header_cpp98 PRIVATE "${PROJECT_SOURCE_DIR}/core/include")
  set_target_properties(loomora_header_cpp98 PROPERTIES CXX_STANDARD 98 CXX_STANDARD_REQUIRED ON
                                                        CXX_EXTENSIONS OFF)
  if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(loomora_header_c89 PRIVATE -pedantic-errors -Wall -Wextra -Werror)
    target_compile_options(loomora_header_cpp98 PRIVATE -pedantic-errors -Wall -Wextra -Werror)
  endif()

  # The vectors of the greedy search (spec 006, T044), compiled into loomora_tests. A cache variable, so
  # that the Windows 2000 guest run can compile in its own path (a Windows path with backslashes).
  set(LOOMORA_PATH_VECTORS_JSON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/vectors-006.json" CACHE FILEPATH
      "Path of vectors-006.json compiled into loomora_tests (a Windows path for the guest run)")
  add_executable(loomora_tests
    test_main.cpp test_greet.cpp test_eol.cpp test_probe.cpp ${LOOMORA_FORMAT_TESTS}
    ${LOOMORA_MODULE_TESTS} ${LOOMORA_PLACEMENT_TESTS} ${LOOMORA_COMPOSITION_TESTS}
    "${LOOMORA_VECTORS_INC}")
  add_dependencies(loomora_tests loomora_vectors)
  # Windows 2000 (and XP x64): the shim of the Legacy UI (ADR 0002, spec 006 decision A), as for the selftests.
  if(LOOMORA_TARGET_WIN2000 OR LOOMORA_TARGET_WINXP64)
    target_sources(loomora_tests PRIVATE
      "${PROJECT_SOURCE_DIR}/ui/legacy/windows-win32/getthreadid_shim.cpp")
  endif()
  # The path computation tests (spec 006, T010): one line per Catch2 file of path/, every test tagged [path].
  # spike_admissibility.cpp (a timing spike with its own main) and fixtures/loomora_path_fixture.cpp (a
  # program with its own main) are not tests and are not listed.
  target_sources(loomora_tests PRIVATE
    path/test_geometry.cpp
    path/test_canvas.cpp
    path/test_fixed_math.cpp
    path/test_request.cpp
    path/test_admissibility.cpp
    path/test_admissibility_on_demand.cpp
    path/test_lazy_equals_full.cpp
    path/test_greedy_vectors.cpp
    path/test_greedy_layers.cpp
    path/test_greedy_colour.cpp
    path/test_line_search.cpp
    path/test_job_chunks.cpp
    path/test_job_stop.cpp
    path/test_default_opacity.cpp
    path/test_determinism.cpp
    path/test_settings.cpp
    path/test_preview.cpp
    path/test_c_api_path.cpp
    path/test_string_anchored.cpp
    path/test_path_nails_member.cpp
    path/test_path_size_nails.cpp
    path/test_result_round_trip.cpp
    path/test_result_workshop_export.cpp
    path/test_validate.cpp
    path/test_vector_pattern.cpp
    path/test_vector_route.cpp
    path/test_vector_run.cpp
    path/test_vector_thumbnail.cpp)
  # The GPU engine tests (spec 009, T001): path/gpu/test_gpu_*.cpp need Direct3D and are built only with
  # LOOMORA_GPU_ENGINE. path/gpu_pure/test_*.cpp are built on every target. path/gpu_off/test_*.cpp check
  # the build without the engine and are built only without it. spike_*.cpp files are not tests and are
  # not globbed. compare_report.cpp is the helper of test_gpu_compare.cpp, listed by name. An empty folder
  # is an empty glob. Every test case is tagged [path] (the loomora_path test).
  file(GLOB LOOMORA_GPU_PURE_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/path/gpu_pure/test_*.cpp")
  set(LOOMORA_GPU_TESTS "")
  set(LOOMORA_GPU_OFF_TESTS "")
  if(LOOMORA_GPU_ENGINE)
    file(GLOB LOOMORA_GPU_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/path/gpu/test_gpu_*.cpp")
    list(APPEND LOOMORA_GPU_TESTS "${CMAKE_CURRENT_SOURCE_DIR}/path/gpu/compare_report.cpp")
  else()
    file(GLOB LOOMORA_GPU_OFF_TESTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/path/gpu_off/test_*.cpp")
  endif()
  target_sources(loomora_tests PRIVATE ${LOOMORA_GPU_PURE_TESTS} ${LOOMORA_GPU_TESTS} ${LOOMORA_GPU_OFF_TESTS})
  target_include_directories(loomora_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
                                                   "${LOOMORA_CATCH2_DIR}"
                                                   "${PROJECT_SOURCE_DIR}/core/src"
                                                   "${CMAKE_CURRENT_SOURCE_DIR}/path/gpu")
  target_include_directories(loomora_tests SYSTEM PRIVATE "${LOOMORA_RAPIDJSON_DIR}" "${LOOMORA_CLIPPER2_INC_DIR}")
  target_link_libraries(loomora_tests PRIVATE loomora loomora_zlib loomora_header_c89
                                              loomora_header_cpp98)
  set_target_properties(loomora_tests PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                 CXX_EXTENSIONS OFF)
  loomora_test_fp(loomora_tests)
  # windows.h defines the min and max macros unless NOMINMAX is set: the tests call std::min and std::max.
  if(WIN32)
    target_compile_definitions(loomora_tests PRIVATE NOMINMAX)
  endif()
  # format/test_threads.cpp starts std::thread (the pthread library on a libc that needs it).
  find_package(Threads)
  if(Threads_FOUND)
    target_link_libraries(loomora_tests PRIVATE Threads::Threads)
  endif()
  # LOOMORA_SANITIZE (core/CMakeLists.txt): the test program is compiled and linked with it too.
  if(LOOMORA_SANITIZE_FLAGS)
    target_compile_options(loomora_tests PRIVATE ${LOOMORA_SANITIZE_FLAGS})
    target_link_options(loomora_tests PRIVATE ${LOOMORA_SANITIZE_FLAGS})
  endif()
  add_test(NAME loomora_tests COMMAND loomora_tests)
  # The path computation tests (spec 006): every test of core/tests/path/ is tagged [path].
  add_test(NAME loomora_path COMMAND loomora_tests "[path]")
  # The define is a C string literal: each backslash of the path is doubled, so that a Windows path
  # reaches the compiler intact (the spaces need no escape inside the literal).
  string(REPLACE "\\" "\\\\" LOOMORA_PATH_VECTORS_JSON_LITERAL "${LOOMORA_PATH_VECTORS_JSON_FILE}")
  target_compile_definitions(loomora_tests PRIVATE
    LOOMORA_PATH_VECTORS_JSON="${LOOMORA_PATH_VECTORS_JSON_LITERAL}")
  # The nail table fixtures of nails_io/test_nails_import.cpp (spec 004, T050).
  target_compile_definitions(loomora_tests PRIVATE
    NAILS_IO_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/nails_io/fixtures")
  # The expected workshop lines and unweaving results of workshop/test_workshop.cpp (spec 004, T068),
  # written by tools/gen_workshop_vectors.py.
  target_compile_definitions(loomora_tests PRIVATE
    WORKSHOP_VECTORS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/workshop")
  # The reference values of the placement PRNG (spec 005, T011), read by placement/test_prng.cpp.
  target_compile_definitions(loomora_tests PRIVATE
    VECTORS_005_JSON="${CMAKE_CURRENT_SOURCE_DIR}/vectors-005.json")
  # The reference vectors of the vector path mode (spec 010, T044), read by path/test_vector_run.cpp and
  # written by tools/gen_vector_vectors.py.
  target_compile_definitions(loomora_tests PRIVATE
    VECTORS_010_JSON="${CMAKE_CURRENT_SOURCE_DIR}/vectors-010.json")
  # The PDF checker run by exports/test_exports.cpp (spec 004, T069): the Python of the build and the
  # standard-library tool tools/pdf_check.py.
  target_compile_definitions(loomora_tests PRIVATE
    EXPORTS_PYTHON="${Python3_EXECUTABLE}"
    EXPORTS_PDF_CHECK="${PROJECT_SOURCE_DIR}/tools/pdf_check.py")
else()
  message(STATUS "Catch2 submodule not checked out (git submodule update --init): "
                 "loomora_tests is not defined")
endif()

# --- loomora_bench_placement: the placement benchmark (spec 005, T066; quickstart.md) ----------
# Not part of the default build nor of ctest: build it by hand with
# `cmake --build <dir> --target loomora_bench_placement --config Release`, and time it in Release only.
# Host only (std::thread and the steady clock), so the cross toolchains do not get it.
if(NOT CMAKE_CROSSCOMPILING AND NOT LOOMORA_TARGET_ANDROID AND NOT LOOMORA_TARGET_WEB
   AND NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WINXP64
   AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  find_package(Threads)
  add_executable(loomora_bench_placement EXCLUDE_FROM_ALL bench_placement.cpp)
  target_include_directories(loomora_bench_placement PRIVATE "${PROJECT_SOURCE_DIR}/core/src")
  target_link_libraries(loomora_bench_placement PRIVATE loomora)
  if(Threads_FOUND)
    target_link_libraries(loomora_bench_placement PRIVATE Threads::Threads)
  endif()
  set_target_properties(loomora_bench_placement PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                           CXX_EXTENSIONS OFF)
  if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(loomora_bench_placement PRIVATE -Wall -Wextra -pedantic)
  endif()
endif()
# --- end of loomora_bench_placement -----------------------------------------------------------

# --- loomora_bench_string_anchored: the anchored String benchmark (spec 014, research R11) ------------
# Not part of the default build nor of ctest: build it by hand with
# `cmake --build <dir> --target loomora_bench_string_anchored --config Release`, and time it in Release only.
# Host only (the steady clock of the host), so the cross toolchains do not get it.
if(NOT CMAKE_CROSSCOMPILING AND NOT LOOMORA_TARGET_ANDROID AND NOT LOOMORA_TARGET_WEB
   AND NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WINXP64
   AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(loomora_bench_string_anchored EXCLUDE_FROM_ALL bench_string_anchored.cpp)
  target_link_libraries(loomora_bench_string_anchored PRIVATE loomora)
  set_target_properties(loomora_bench_string_anchored PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                                 CXX_EXTENSIONS OFF)
  if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(loomora_bench_string_anchored PRIVATE -Wall -Wextra -pedantic)
  endif()
endif()
# --- end of loomora_bench_string_anchored -----------------------------------------------------------

# --- loomora_bench_single_run: one Solid shapes and one Photograph singular-point run (spec 008, quickstart.md section 4) ---
# Not part of the default build nor of ctest: build it by hand with
# `cmake --build <dir> --target loomora_bench_single_run --config Release`, and time it in Release only.
# Host only (the steady clock of the host), so the cross toolchains do not get it.
if(NOT CMAKE_CROSSCOMPILING AND NOT LOOMORA_TARGET_ANDROID AND NOT LOOMORA_TARGET_WEB
   AND NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WINXP64
   AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(loomora_bench_single_run EXCLUDE_FROM_ALL bench_single_run.cpp)
  target_include_directories(loomora_bench_single_run PRIVATE "${PROJECT_SOURCE_DIR}/core/src")
  target_link_libraries(loomora_bench_single_run PRIVATE loomora)
  set_target_properties(loomora_bench_single_run PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                           CXX_EXTENSIONS OFF)
  if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(loomora_bench_single_run PRIVATE -Wall -Wextra -pedantic)
  endif()
endif()
# --- end of loomora_bench_single_run ----------------------------------------------------------

# --- loomora_bench_nails_preview: the preview of a slider step on the Nails page (spec 012, research R5) ---
# Not part of the default build nor of ctest: build it by hand with
# `cmake --build <dir> --target loomora_bench_nails_preview --config Release`, and time it in Release only.
# Host only (the steady clock of the host), so the cross toolchains do not get it.
if(NOT CMAKE_CROSSCOMPILING AND NOT LOOMORA_TARGET_ANDROID AND NOT LOOMORA_TARGET_WEB
   AND NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WINXP64
   AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(loomora_bench_nails_preview EXCLUDE_FROM_ALL bench_nails_preview.cpp)
  target_link_libraries(loomora_bench_nails_preview PRIVATE loomora)
  set_target_properties(loomora_bench_nails_preview PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                              CXX_EXTENSIONS OFF)
  if(NOT MSVC OR CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(loomora_bench_nails_preview PRIVATE -Wall -Wextra -pedantic)
  endif()
endif()
# --- end of loomora_bench_nails_preview ------------------------------------------------------------

# --- spike S-F1 (spec 002, T009): zlib and RapidJSON on a toolchain ---------------------------
# Not part of the default build or of ctest: build it by hand with
# `cmake --build <dir> --target loomora_spike_fmt_deps` and run it on each toolchain.
add_executable(loomora_spike_fmt_deps EXCLUDE_FROM_ALL spike_fmt_deps.cpp)
target_include_directories(loomora_spike_fmt_deps SYSTEM PRIVATE "${LOOMORA_RAPIDJSON_DIR}")
target_link_libraries(loomora_spike_fmt_deps PRIVATE loomora_zlib)
set_target_properties(loomora_spike_fmt_deps PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                         CXX_EXTENSIONS OFF)
if(LOOMORA_TARGET_WIN2000 OR LOOMORA_TARGET_WINXP64)
  target_sources(loomora_spike_fmt_deps PRIVATE
    "${PROJECT_SOURCE_DIR}/ui/legacy/windows-win32/getthreadid_shim.cpp")
endif()
if(LOOMORA_TARGET_WEB)
  # The spike does not link libloomora: only its main() is exported (the toolchain's list would
  # name functions that are not there).
  target_link_options(loomora_spike_fmt_deps PRIVATE
    "-sEXPORTED_FUNCTIONS=@${PROJECT_SOURCE_DIR}/bridge/wasm/exports-main.txt")
endif()

# --- loomora_refgen: writes the `basic` reference project (spec 002, T039). Host only ----------
# Also built by the MinGW-w64 Windows toolchains (an .exe run on Windows) and by the i686 Linux
# toolchain (run natively on the 64-bit host) for the cross-architecture identity of the files (T059);
# also by the Web builds, run by node with NODERAWFS (the module writes the real files of the host),
# and by the Android NDK r15c toolchain (run with adb on the emulator, T060); not by the iOS cross
# build, which cannot run it.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"
   AND (NOT CMAKE_CROSSCOMPILING OR LOOMORA_TARGET_WEB OR CMAKE_SYSTEM_NAME STREQUAL "Windows"
        OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
  add_executable(loomora_refgen refgen.cpp)
  target_link_libraries(loomora_refgen PRIVATE loomora)
  loomora_test_fp(loomora_refgen)
  if(LOOMORA_TARGET_WIN2000 OR LOOMORA_TARGET_WINXP64)
    target_sources(loomora_refgen PRIVATE
      "${PROJECT_SOURCE_DIR}/ui/legacy/windows-win32/getthreadid_shim.cpp")
  endif()
  set_target_properties(loomora_refgen PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                  CXX_EXTENSIONS OFF)
  # Web: node only (the files are written through the file system of node, NODERAWFS), and the
  # exported main() kept as for the self-tests.
  if(LOOMORA_TARGET_WEB)
    target_link_options(loomora_refgen PRIVATE
      "-sEXPORTED_FUNCTIONS=@${PROJECT_SOURCE_DIR}/bridge/wasm/exports-selftest.txt"
      -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1)
  endif()
endif()
# --- loomora_use_demo: the use-mode client run by tools/check_readonly.py (spec 002, T042). Host only ---
if(NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WEB AND NOT CMAKE_CROSSCOMPILING)
  add_executable(loomora_use_demo use_demo.cpp)
  target_include_directories(loomora_use_demo SYSTEM PRIVATE "${LOOMORA_RAPIDJSON_DIR}")
  target_link_libraries(loomora_use_demo PRIVATE loomora)
  set_target_properties(loomora_use_demo PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                    CXX_EXTENSIONS OFF)
endif()
# --- end of loomora_use_demo ------------------------------------------------------------------------
# --- loomora_path_fixture: writes path-reference.loomora (spec 006, T045), the fixture of the UI scenario
# compute-path, which tools/gen_ui_scenarios.py --path-fixture runs. Host only ---------------------------
if(NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WEB AND NOT CMAKE_CROSSCOMPILING)
  add_executable(loomora_path_fixture path/fixtures/loomora_path_fixture.cpp)
  target_link_libraries(loomora_path_fixture PRIVATE loomora)
  loomora_test_fp(loomora_path_fixture)
  set_target_properties(loomora_path_fixture PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                        CXX_EXTENSIONS OFF)
endif()
# --- end of loomora_path_fixture --------------------------------------------------------------------
# --- reader corpus (spec 002, T035) ---------------------------------------------------------
# format/test_project_reader.cpp opens the files of tools/gen_invalid_corpus.py (independent of
# the C++ code). The corpus is generated into the build directory at build time and its path is
# passed to the tests as FMT_CORPUS_DIR; the tests say so and do nothing when it is absent.
if(TARGET loomora_tests)
  set(FMT_CORPUS_DIR "${CMAKE_CURRENT_BINARY_DIR}/corpus")
  add_custom_command(
    OUTPUT "${FMT_CORPUS_DIR}/corpus.json"
    COMMAND "${Python3_EXECUTABLE}" "${LOOMORA_TOOLS_DIR}/gen_invalid_corpus.py"
            "${FMT_CORPUS_DIR}" --skip-truncate
    DEPENDS "${LOOMORA_TOOLS_DIR}/gen_invalid_corpus.py" "${LOOMORA_TOOLS_DIR}/loomora_pyfmt.py"
    COMMENT "Generating the .loomora corpus"
    VERBATIM)
  add_custom_target(loomora_corpus DEPENDS "${FMT_CORPUS_DIR}/corpus.json")
  add_dependencies(loomora_tests loomora_corpus)
  target_compile_definitions(loomora_tests PRIVATE FMT_CORPUS_DIR="${FMT_CORPUS_DIR}")
  # The expected content of `multi` written by tools/gen_reference.py (T054).
  target_compile_definitions(loomora_tests PRIVATE
    FMT_MULTI_EXPECTED="${CMAKE_CURRENT_SOURCE_DIR}/format/multi.expected.json")
  # The expected content of the field matrix written by tools/gen_field_matrix.py (spec 004, T010).
  target_compile_definitions(loomora_tests PRIVATE
    FMT_FIELD_MATRIX="${CMAKE_CURRENT_SOURCE_DIR}/format/field_matrix.json")
  # The matrix as .loomora files written by Python (tools/gen_field_matrix.py --build), generated into the build
  # directory like the corpus (spec 004, T012): the reference files of format/test_field_matrix_files.cpp.
  set(FMT_FIELD_MATRIX_DIR "${CMAKE_CURRENT_BINARY_DIR}/field-matrix")
  add_custom_command(
    OUTPUT "${FMT_FIELD_MATRIX_DIR}/matrix.loomora"
    COMMAND "${Python3_EXECUTABLE}" "${LOOMORA_TOOLS_DIR}/gen_field_matrix.py" --build "${FMT_FIELD_MATRIX_DIR}"
    DEPENDS "${LOOMORA_TOOLS_DIR}/gen_field_matrix.py"
    COMMENT "Generating the field matrix .loomora files"
    VERBATIM)
  add_custom_target(loomora_field_matrix DEPENDS "${FMT_FIELD_MATRIX_DIR}/matrix.loomora")
  add_dependencies(loomora_tests loomora_field_matrix)
  target_compile_definitions(loomora_tests PRIVATE FMT_FIELD_MATRIX_DIR="${FMT_FIELD_MATRIX_DIR}")
endif()
# --- end of reader corpus ---------------------------------------------------------------------
# --- loomora_bench_format: the SC-005 measurement of the reader (spec 002, T074). Host only, never built by default ---
if(NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WEB AND NOT CMAKE_CROSSCOMPILING)
  add_executable(loomora_bench_format EXCLUDE_FROM_ALL bench_format.cpp)
  target_link_libraries(loomora_bench_format PRIVATE loomora)
  if(WIN32)
    target_link_libraries(loomora_bench_format PRIVATE psapi)
  endif()
  set_target_properties(loomora_bench_format PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                        CXX_EXTENSIONS OFF)
endif()
# --- end of loomora_bench_format --------------------------------------------------------------------
# --- loomora_bench_path: the path computation benchmark (spec 006, T078). Host only, never built by default ---
if(NOT LOOMORA_TARGET_WIN2000 AND NOT LOOMORA_TARGET_WEB AND NOT CMAKE_CROSSCOMPILING)
  add_executable(loomora_bench_path EXCLUDE_FROM_ALL path/bench_path.cpp)
  target_link_libraries(loomora_bench_path PRIVATE loomora loomora_zlib)
  set_target_properties(loomora_bench_path PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                                                      CXX_EXTENSIONS OFF)
endif()
# --- end of loomora_bench_path ----------------------------------------------------------------------
