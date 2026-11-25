# Clipper2 C++11 port (spec 006, FR-022): the static target loomora_clipper2, built from the three
# library sources of the port (clipper.engine.cpp, clipper.offset.cpp, clipper.rectclip.cpp). The
# backend (core/src/path/) links it PRIVATE, from core/CMakeLists.txt.
# The root of the port is LOOMORA_CLIPPER2_DIR. Its default is the submodule third_party/clipper2,
# which is not pinned yet (the pin waits for gate G4, the owner's publication of the fork): until
# then a local clone is passed on the command line, for example
#   -DLOOMORA_CLIPPER2_DIR=C:/r/Clipper2-c11
# The port is a C++11 library: CXX_STANDARD 11 is a target property, never a global flag. The
# include directory is SYSTEM, so the warnings of the port never reach the backend's own warnings.
# -pedantic-errors is not added here: it belongs to the compile check of T022c, not to this target.
# POSITION_INDEPENDENT_CODE: loomora_shared (a shared library) links this static target, as it
# links loomora_zlib.

set(LOOMORA_CLIPPER2_DIR "${CMAKE_SOURCE_DIR}/third_party/clipper2" CACHE PATH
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

list(TRANSFORM LOOMORA_CLIPPER2_SOURCES PREPEND "${LOOMORA_CLIPPER2_SRC_DIR}/")
add_library(loomora_clipper2 STATIC ${LOOMORA_CLIPPER2_SOURCES})
target_include_directories(loomora_clipper2 SYSTEM PUBLIC "${LOOMORA_CLIPPER2_INC_DIR}")
set_target_properties(loomora_clipper2 PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
                                                  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON
                                                  POSITION_INDEPENDENT_CODE ON)
