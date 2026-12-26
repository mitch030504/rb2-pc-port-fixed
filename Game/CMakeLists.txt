# The program. It has no code of the game in it: that is in a library which every player builds from their own disc,
# see gamecode/ and src/game_code.h.
cmake_minimum_required(VERSION 3.25)
project(rb2 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(rexglue 0.15.0 EXACT REQUIRED CONFIG)

# The mod loader.
set(MODS ../PortNative)
add_library(rb2_mods STATIC src/mods.cpp ${MODS}/button_icons.cpp ${MODS}/patched_archive.cpp ${MODS}/character_folders.cpp ${MODS}/character_registry.cpp
  ${MODS}/character_sources.cpp ${MODS}/character_archives.cpp ${MODS}/added_characters.cpp ${MODS}/stages.cpp ${MODS}/auras.cpp ${MODS}/features.cpp ${MODS}/space_path.cpp ${MODS}/model_files.cpp ${MODS}/other_model.cpp ${MODS}/xv2_model.cpp ${MODS}/sz_file.cpp ${MODS}/sz_model.cpp ${MODS}/model_looks.cpp ${MODS}/game_structure.cpp ${MODS}/block_pictures.cpp ${MODS}/effect_packs.cpp ${MODS}/own_effects.cpp ${MODS}/shader_code.cpp ${MODS}/sz_effect.cpp ${MODS}/own_clips.cpp ${MODS}/face_poses.cpp ${MODS}/face_shapes.cpp ${MODS}/spring_bones.cpp ${MODS}/ultimate_items.cpp ${MODS}/asset_name.cpp ${MODS}/container.cpp ${MODS}/packed_file.cpp ${MODS}/mod_file.cpp
  ${MODS}/ps3_files.cpp ${MODS}/ps3_convert.cpp ${MODS}/ps3_effects.cpp ${MODS}/ps3_stages.cpp ${MODS}/character_config.cpp ${MODS}/mod_manifest.cpp
  ${MODS}/resident_tables.cpp ${MODS}/stage_extras.cpp ${MODS}/rb2mod_install.cpp ${MODS}/zip.cpp ${MODS}/picture.cpp)
target_compile_options(rb2_mods PRIVATE -Wno-c23-extensions)  # embed, for the lists of names
target_link_libraries(rb2_mods PRIVATE rex::sdk)
rexglue_apply_target_settings(rb2_mods)

if (WIN32)
  add_executable(rb2 WIN32 src/main.cpp src/hooks.cpp src/pc_menu.cpp src/world_effects.cpp src/planet_destruction.cpp src/space_film.cpp src/photo_mode.cpp src/fps120.cpp src/form_extras.cpp src/model_extras.cpp src/moveset_events.cpp src/second_looks.cpp src/effect_packs.cpp src/other_effects.cpp src/auras.cpp src/character_select.cpp src/small_pictures.cpp src/select_fighters.cpp src/character_list.cpp src/ultimate_items.cpp src/custom_sets.cpp src/clip_camera.cpp src/giants.cpp src/skinning.cpp src/tag_team.cpp src/tag_team_fight.cpp src/online.cpp)
else ()
  add_executable(rb2 src/main.cpp src/hooks.cpp src/pc_menu.cpp src/world_effects.cpp src/planet_destruction.cpp src/space_film.cpp src/photo_mode.cpp src/fps120.cpp src/form_extras.cpp src/model_extras.cpp src/moveset_events.cpp src/second_looks.cpp src/effect_packs.cpp src/other_effects.cpp src/auras.cpp src/character_select.cpp src/small_pictures.cpp src/select_fighters.cpp src/character_list.cpp src/ultimate_items.cpp src/custom_sets.cpp src/clip_camera.cpp src/giants.cpp src/skinning.cpp src/tag_team.cpp src/tag_team_fight.cpp src/online.cpp)
endif ()
target_link_libraries(rb2 PRIVATE rb2_mods rex::sdk $<$<PLATFORM_ID:Windows>:ws2_32>)
rexglue_configure_target(rb2)
