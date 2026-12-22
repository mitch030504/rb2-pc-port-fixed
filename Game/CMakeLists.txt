# rb2 - ReXGlue Recompiled Project
#
# The SDK package provides rexglue_project and the rexglue_setup_* functions.

cmake_minimum_required(VERSION 3.25)
project(rb2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (REXSDK_DIR)
  add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
else ()
  find_package(rexglue 0.15.0 REQUIRED CONFIG)
endif ()
if (RB2_CODEGEN)  # when building for Windows on Linux: the rexglue program of Linux
  set_target_properties(rex::rexglue PROPERTIES IMPORTED_LOCATION_RELEASE "${RB2_CODEGEN}")
endif ()
rexglue_project(rb2 OUTPUT_DIR generated/default)

# The mod loader.
set(MODS ../PortNative)
add_library(rb2_mods STATIC src/mods.cpp ${MODS}/patched_archive.cpp ${MODS}/character_folders.cpp ${MODS}/character_registry.cpp
  ${MODS}/character_sources.cpp ${MODS}/character_archives.cpp ${MODS}/asset_name.cpp ${MODS}/container.cpp ${MODS}/packed_file.cpp
  ${MODS}/ps3_files.cpp ${MODS}/ps3_convert.cpp ${MODS}/ps3_effects.cpp ${MODS}/character_config.cpp ${MODS}/mod_manifest.cpp
  ${MODS}/rb2mod_install.cpp ${MODS}/zip.cpp)
target_compile_options(rb2_mods PRIVATE -Wno-c23-extensions)  # embed, for the lists of names
rexglue_setup_host_library(rb2_mods)

if (WIN32)
  add_executable(rb2 WIN32 src/main.cpp)
else ()
  add_executable(rb2 src/main.cpp)
endif ()

rexglue_setup_target(rb2)
target_link_libraries(rb2 PRIVATE rb2_mods)
