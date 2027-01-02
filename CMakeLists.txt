cmake_minimum_required(VERSION 3.24)
project(ValEngine CXX RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/utf-8> $<$<COMPILE_LANGUAGE:CXX>:/permissive->)
endif()

set(IMGUI third_party/imgui)
add_library(imgui STATIC
  ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
  ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui PUBLIC ${IMGUI} ${IMGUI}/backends)

# The versions of what is read from the game go inside the application.
file(READ data_versions.txt DATA_VERSIONS)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data_versions.txt)
configure_file(src/engine/core/data_versions_text.h.in generated/data_versions_text.h @ONLY)

# The maps of the game too. The extractor has the same list.
file(READ tools/extractor/maps.txt MAP_LIST)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS tools/extractor/maps.txt)
configure_file(src/game/maps/map_list_text.h.in generated/map_list_text.h @ONLY)

# The language of the mods, without what opens files and programs (io, os, package, debug). As C++, its errors release what is in the way.
file(GLOB LUA third_party/lua/*.c)
set_source_files_properties(${LUA} PROPERTIES LANGUAGE CXX)
add_library(lua STATIC ${LUA})
target_include_directories(lua PUBLIC third_party/lua)
if(MSVC)
  target_compile_options(lua PRIVATE /W0 "/FI${CMAKE_SOURCE_DIR}/src/game/mods/lua_errors.h")
endif()

# Rules without video or sound: everything here is tested without opening a window.
add_library(val_rules STATIC
  src/engine/core/data_versions.cpp
  src/engine/core/safe_file.cpp
  src/engine/physics/collision.cpp
  src/engine/render/air_light.cpp
  src/engine/render/occlusion.cpp
  src/engine/render/skin_points.cpp
  src/game/abilities/ability_kit.cpp
  src/game/abilities/jett.cpp
  src/game/abilities/reyna.cpp
  src/game/bots/bot_pose.cpp
  src/game/bots/bots.cpp
  src/game/drills/attack_drill.cpp
  src/game/drills/awareness.cpp
  src/game/deathmatch/deathmatch.cpp
  src/game/deathmatch/senses.cpp
  src/game/drills/defense_drill.cpp
  src/game/drills/drill_code.cpp
  src/game/drills/drill_plan.cpp
  src/game/drills/horde_drill.cpp
  src/game/drills/instincts.cpp
  src/game/drills/spike_routes.cpp
  src/game/drills/walker.cpp
  src/game/maps/map_list.cpp
  src/game/maps/map_parts.cpp
  src/game/maps/openings.cpp
  src/game/maps/pixel_marks.cpp
  src/game/maps/map_use.cpp
  src/game/maps/portals.cpp
  src/engine/physics/rope.cpp
  src/game/maps/ways.cpp
  src/game/mods/mod_file.cpp
  src/game/mods/mod_mesh.cpp
  src/game/mods/mod_script.cpp
  src/game/modes/narration.cpp
  src/game/modes/training.cpp
  src/game/modes/training_log.cpp
  src/game/player/footsteps.cpp
  src/game/player/movement.cpp
  src/game/rhythm/auto_map.cpp
  src/game/rhythm/beatmap.cpp
  src/game/rhythm/rhythm_game.cpp
  src/game/rhythm/spectrum.cpp
  src/game/settings/keys.cpp
  src/game/spike/spike.cpp
  src/game/mods/map_props.cpp
  src/game/mods/mod_lists.cpp
  src/game/settings/settings.cpp
  src/game/training/key_tap.cpp
  src/game/training/tap_lab.cpp
  src/game/settings/valorant_config.cpp
  src/game/ui/chat_log.cpp
  src/game/ui/language.cpp
  src/game/ui/crosshair.cpp
  src/game/weapons/penetration.cpp
  src/game/weapons/recoil.cpp
  src/game/weapons/trigger.cpp
  src/game/weapons/weapon_stats.cpp)
target_include_directories(val_rules PUBLIC src PRIVATE "${CMAKE_BINARY_DIR}/generated")
target_link_libraries(val_rules PUBLIC user32 PRIVATE lua)

# Video, sound and files. Knows nothing about weapons, bots or modes.
add_library(val_engine STATIC
  src/engine/assets/map_file.cpp
  src/engine/assets/picture.cpp
  src/engine/audio/sound.cpp
  src/engine/core/bytes.cpp
  src/engine/core/chunks.cpp
  src/engine/render/gpu_timer.cpp
  src/engine/render/model.cpp
  src/engine/render/model_points.cpp
  src/engine/render/paint.cpp
  src/engine/render/renderer.cpp
  src/engine/render/scene.cpp
  src/engine/render/shader.cpp
  src/engine/render/screen.cpp
  src/engine/render/glass.cpp
  src/engine/render/sign.cpp
  src/engine/render/ball_paint.cpp
  src/engine/video/video_player.cpp)
target_include_directories(val_engine PRIVATE ${IMGUI})
target_compile_definitions(val_engine PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(val_engine PUBLIC val_rules gdi32 d3d11 dxgi d3dcompiler xaudio2 ole32 oleaut32 cabinet mfplat mfuuid mfreadwrite windowscodecs)

# Weapons, bots, levels and modes on top of the engine.
add_library(val_game STATIC
  src/game/audio/narrator.cpp
  src/game/audio/ambience.cpp
  src/game/audio/surface_sounds.cpp
  src/game/abilities/ability_view.cpp
  src/game/bots/agent_pool.cpp
  src/game/bots/bot_renderer.cpp
  src/game/deathmatch/deathmatch_view.cpp
  src/game/spike/spike_view.cpp
  src/game/maps/level.cpp
  src/game/mods/mesh_view.cpp
  src/game/mods/piece_view.cpp
  src/game/modes/game_mode.cpp
  src/game/ui/countdown.cpp
  src/game/ui/kill_banner.cpp
  src/game/weapons/hands.cpp
  src/game/weapons/impacts.cpp
  src/game/weapons/particles.cpp
  src/game/weapons/particles_draw.cpp
  src/game/weapons/skins.cpp
  src/game/weapons/weapon.cpp
  src/game/weapons/weapon_display.cpp
  src/game/weapons/weapon_draw.cpp
  src/game/weapons/weapon_effects.cpp
  src/game/weapons/weapon_fire.cpp
  src/game/weapons/weapon_load.cpp
  src/game/weapons/weapon_pose.cpp)
target_link_libraries(val_game PUBLIC val_engine)

# New versions: asked for and downloaded by the game, put in their place by the launcher.
add_library(val_update STATIC src/update/download.cpp src/update/package.cpp src/update/updater.cpp)
add_library(val_install STATIC src/update/install.cpp)
foreach(name val_update val_install)
  target_include_directories(${name} PUBLIC src)
  target_compile_definitions(${name} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endforeach()
target_link_libraries(val_update PUBLIC winhttp bcrypt)

add_executable(ValEngine WIN32
  src/app/abilities.cpp
  src/app/app.cpp
  src/app/loading.cpp
  src/app/chat.cpp
  src/app/chat_play.cpp
  src/app/combat.cpp
  src/app/crosshair_view.cpp
  src/app/deathmatch_play.cpp
  src/app/drawing.cpp
  src/app/drills/drill_editor.cpp
  src/app/drills/drill_editor_view.cpp
  src/app/drills/drills_tab.cpp
  src/app/file_picker.cpp
  src/app/game_data.cpp
  src/app/bot_orders.cpp
  src/app/mod_bridge.cpp
  src/app/mod_points.cpp
  src/app/mods.cpp
  src/app/game_hud/abilities_hud.cpp
  src/app/game_hud/chat_hud.cpp
  src/app/game_hud/free_for_all_hud.cpp
  src/app/game_hud/game_hud.cpp
  src/app/game_hud/hud_art.cpp
  src/app/game_hud/key_icon.cpp
  src/app/game_hud/match_hud.cpp
  src/app/game_hud/prompts.cpp
  src/app/game_hud/round_hud.cpp
  src/app/hud.cpp
  src/app/hud_style.cpp
  src/app/loadout.cpp
  src/app/menu/buy_menu.cpp
  src/app/menu/collection.cpp
  src/app/menu/crosshair_tab.cpp
  src/app/menu/main_menu.cpp
  src/app/menu/menu_kit.cpp
  src/app/menu/mods_page.cpp
  src/app/menu/pause_menu.cpp
  src/app/menu/settings_tabs.cpp
  src/app/menu/showcase.cpp
  src/app/menu/skin_pictures.cpp
  src/app/menu/tap_page.cpp
  src/app/menu/training_page.cpp
  src/app/map_parts.cpp
  src/app/portals.cpp
  src/app/ropes.cpp
  src/app/map_reads.cpp
  src/app/spike_play.cpp
  src/app/main.cpp
  src/app/narration.cpp
  src/app/options.cpp
  src/app/pixels.cpp
  src/app/pixels_play.cpp
  src/app/refresher.cpp
  src/app/rhythm/hit_sounds.cpp
  src/app/rhythm/rhythm_editor.cpp
  src/app/rhythm/rhythm_stage.cpp
  src/app/rhythm/rhythm_view.cpp
  src/app/rhythm/space_scene.cpp
  src/app/setup.cpp
  src/app/simulation.cpp
  src/app/test_run.cpp
  src/app/training_log_play.cpp
  src/app/training_play.cpp
  src/app/updates.cpp
  src/app/window.cpp
  src/app/app.rc
  src/app/mods.rc)
file(GLOB MOD_TEXTS CONFIGURE_DEPENDS mods/*/*.txt mods/*/*.lua docs/MODS*.md)
set_source_files_properties(src/app/mods.rc PROPERTIES OBJECT_DEPENDS "${MOD_TEXTS}")
target_link_libraries(ValEngine PRIVATE val_game val_update val_install imgui winmm)

# What the player opens, next to the folder of the game.
add_executable(launcher WIN32 src/launcher/main.cpp src/app/app.rc)
set_target_properties(launcher PROPERTIES OUTPUT_NAME ValEngine RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/launcher")
target_link_libraries(launcher PRIVATE val_install)
target_compile_definitions(launcher PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

enable_testing()
set(STATS_FILE "${CMAKE_SOURCE_DIR}/tests/weapon_stats.txt")
foreach(name language abilities mods chat movement recoil trigger bots crosshair rhythm light attack_drill defense_drill horde_drill deathmatch drill_code spike narration training tap walls ways openings scene valorant_config)
  add_executable(${name}_tests tests/${name}_tests.cpp)
  target_link_libraries(${name}_tests PRIVATE val_rules)
  target_compile_definitions(${name}_tests PRIVATE STATS_FILE="${STATS_FILE}" MODS_FOLDER="${CMAKE_SOURCE_DIR}/mods")
  add_test(NAME ${name} COMMAND ${name}_tests)
  target_link_options(${name}_tests PRIVATE /STACK:8388608)  # they keep whole matches in main
endforeach()
add_executable(hud_text_tests tests/hud_text_tests.cpp src/app/hud_style.cpp)
target_compile_definitions(hud_text_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(hud_text_tests PRIVATE val_rules imgui)
add_test(NAME hud_text COMMAND hud_text_tests)

add_executable(skin_text_tests tests/skin_text_tests.cpp)
target_link_libraries(skin_text_tests PRIVATE val_game)
add_test(NAME skin_text COMMAND skin_text_tests)

add_executable(kill_banner_tests tests/kill_banner_tests.cpp)
target_link_libraries(kill_banner_tests PRIVATE val_game)
add_test(NAME kill_banner COMMAND kill_banner_tests ${CMAKE_BINARY_DIR}/data/banners -)
add_executable(game_data_tests tests/game_data_tests.cpp src/app/game_data.cpp)
target_link_libraries(game_data_tests PRIVATE val_game imgui)
add_executable(game_chat_tests tests/game_chat_tests.cpp src/app/chat.cpp src/app/game_data.cpp)
target_link_libraries(game_chat_tests PRIVATE val_game imgui)
add_test(NAME game_chat COMMAND game_chat_tests)
add_test(NAME game_data COMMAND game_data_tests "${CMAKE_SOURCE_DIR}/data_versions.txt")
add_executable(fake_game WIN32 tests/fake_game.cpp)
add_executable(update_tests tests/update_tests.cpp)
foreach(name fake_game update_tests)
  target_link_libraries(${name} PRIVATE val_install)
  target_compile_definitions(${name} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endforeach()
target_link_libraries(update_tests PRIVATE val_rules val_update ws2_32)
add_dependencies(update_tests launcher fake_game)
add_test(NAME update COMMAND update_tests $<TARGET_FILE:launcher> $<TARGET_FILE:fake_game>)
