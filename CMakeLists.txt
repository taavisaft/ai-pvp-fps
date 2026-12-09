cmake_minimum_required(VERSION 3.20)
project(pvp_shooter CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL2 REQUIRED)
find_package(OpenGL REQUIRED)

include(FetchContent)
# glm 0.9.9.8 declares a pre-3.5 cmake_minimum_required, rejected by CMake 4+
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        0.9.9.8)
FetchContent_MakeAvailable(glm)

set(SHARED_SOURCES
    src/physics.cpp
    src/projectiles.cpp
    src/tree_collision.cpp
    src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp
    src/net_common.cpp
    src/tree_scatter.cpp)

set(ENGINE_SOURCES
    src/settings_menu.cpp
    src/offline_teleport.cpp
    src/random_runner.cpp
    src/practice_runners.cpp
    src/practice_deer.cpp
    src/practice_deer_follow.cpp
    src/animal_path.cpp
    src/quadruped_gait.cpp src/quadruped_leg.cpp src/quadruped_species.cpp src/quadruped_action.cpp src/wolf_actions.cpp
    src/wolf_profiles.cpp src/wolf_rest.cpp src/quadruped_rest.cpp
    src/quadruped_body.cpp
    src/practice_wolf.cpp
    src/practice_wolf_draw.cpp
    src/practice_wolf_body.cpp
    src/practice_wolf_hunt.cpp src/practice_wolf_attack.cpp src/practice_wolf_tactics.cpp
    src/practice_prey.cpp
    src/practice_prey_draw.cpp
    src/quadruped_ragdoll.cpp
    src/quadruped_contact.cpp
    src/practice_deer_ragdoll.cpp
    src/practice_deer_draw.cpp
    src/practice_deer_model.cpp
    src/skinned_animal_model.cpp
    src/lobby_godzilla.cpp
    src/wolf_lab.cpp
    src/wolf_lab_tuning.cpp
    src/wolf_lab_draw.cpp
    src/wolf_lab_menu.cpp
    src/wolf_lab_actions.cpp
    src/player_visual.cpp
    src/anatomy_mesh.cpp
    src/player_visual_effects.cpp
    src/imported_uzi.cpp
    src/uzi_effects.cpp
    src/kar98_mesh.cpp
    src/imported_kar98.cpp
    src/gl_loader.cpp
    src/shader.cpp
    src/font.cpp
    src/mesh.cpp
    src/texture.cpp
    src/texture_map.cpp
    src/satellite_map.cpp
    src/material.cpp
    src/terrain_render.cpp
    src/vegetation.cpp
    src/tree_occlusion.cpp
    src/vegetation_draw.cpp
    src/landscape_map.cpp
    src/training_meadow_mesh.cpp
    src/training_tree.cpp
    src/training_spruce_mesh.cpp
    src/training_broadleaf_mesh.cpp
    src/veg_meadow.cpp
    src/veg_world_grass.cpp
    src/veg_mesh.cpp
    src/veg_trunks.cpp
    src/veg_rocks.cpp
    src/nature_plants.cpp
    src/nature_fence_visual.cpp
    src/renderer.cpp
    src/renderer_passes.cpp
    src/renderer_draw.cpp
    src/khrushchevka_visual.cpp
    src/renderer_world.cpp
    src/renderer_landscape.cpp
    src/renderer_window.cpp
    src/hud.cpp
    src/hud_stats.cpp
    src/hud_engine_info.cpp
    src/process_usage.cpp
    src/hud_panels.cpp
    src/perf.cpp
    src/gpu_timing.cpp
    src/traversal_benchmark.cpp
    src/camera.cpp
    src/input.cpp
    src/network.cpp
    src/lobby.cpp
    src/audio.cpp
    src/audio_mixer.cpp
    src/footsteps.cpp
    src/footstep_sound.cpp)

# engine_core: headless world/physics/net (no SDL/OpenGL). engine: client runtime.
add_library(engine_core STATIC ${SHARED_SOURCES})
target_include_directories(engine_core PUBLIC src)
target_link_libraries(engine_core PUBLIC glm::glm)

add_library(engine STATIC ${ENGINE_SOURCES})
target_link_libraries(engine PUBLIC engine_core SDL2::SDL2 OpenGL::GL)

add_executable(game src/main.cpp)
target_link_libraries(game PRIVATE engine)

add_executable(server src/server_main.cpp src/server_fire.cpp src/server_rewind.cpp)
target_link_libraries(server PRIVATE engine_core)

if(APPLE)
    enable_language(OBJCXX)
    find_library(FPS_METAL_FRAMEWORK Metal REQUIRED)
    find_library(FPS_FOUNDATION_FRAMEWORK Foundation REQUIRED)
    target_sources(engine PRIVATE src/metal_canopy.mm)
    set_target_properties(engine PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED ON)
    target_compile_options(engine PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(engine PUBLIC ${FPS_METAL_FRAMEWORK} ${FPS_FOUNDATION_FRAMEWORK})
    add_executable(metal_forest EXCLUDE_FROM_ALL tools/metal/forest.mm
        src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    set_target_properties(metal_forest PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED ON)
    target_compile_options(metal_forest PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_include_directories(metal_forest PRIVATE src)
    target_link_libraries(metal_forest PRIVATE glm::glm ${FPS_METAL_FRAMEWORK} ${FPS_FOUNDATION_FRAMEWORK})
endif()

if(WIN32)
    target_link_libraries(engine_core PUBLIC ws2_32)
    target_link_libraries(engine PUBLIC psapi)
    target_compile_definitions(engine_core PUBLIC _WIN32_WINNT=0x0601)
endif()

# Each games/<name>/ folder becomes executable <name>, linked to the engine.
file(GLOB GAME_DIRS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/games/*)
foreach(dir ${GAME_DIRS})
    if(IS_DIRECTORY ${dir})
        get_filename_component(name ${dir} NAME)
        file(GLOB_RECURSE srcs CONFIGURE_DEPENDS ${dir}/*.cpp)
        add_executable(${name} ${srcs})
        target_include_directories(${name} PRIVATE ${dir})
        target_link_libraries(${name} PRIVATE engine)
    endif()
endforeach()

# Copy shaders next to the binary. A standalone ALL target (not POST_BUILD) so a
# shader-only edit still refreshes the copy — POST_BUILD skips when game doesn't relink.
add_custom_target(copy_shaders ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/shaders $<TARGET_FILE_DIR:game>/shaders)
add_dependencies(copy_shaders game)

# Refresh textures on asset-only edits too, just like shaders.
add_custom_target(copy_textures ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/models/textures $<TARGET_FILE_DIR:game>/textures)
add_dependencies(copy_textures game)

# Copy sound assets next to the binary (optional; synth fallback if absent)
add_custom_target(copy_sounds ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/sounds $<TARGET_FILE_DIR:game>/sounds)
add_dependencies(copy_sounds game)


include(CTest)
if(BUILD_TESTING)
    add_executable(uzi_effects_tests tests/uzi_effects_tests.cpp src/uzi_effects.cpp)
    target_include_directories(uzi_effects_tests PRIVATE src)
    target_link_libraries(uzi_effects_tests PRIVATE glm::glm)
    add_test(NAME uzi_effects COMMAND uzi_effects_tests)
    add_executable(offline_teleport_tests tests/offline_teleport_tests.cpp src/offline_teleport.cpp
        src/physics.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(offline_teleport_tests PRIVATE src)
    target_link_libraries(offline_teleport_tests PRIVATE glm::glm)
    add_test(NAME offline_teleport COMMAND offline_teleport_tests)
    add_executable(satellite_map_tests tests/satellite_map_tests.cpp src/satellite_map.cpp
        src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(satellite_map_tests PRIVATE src)
    target_link_libraries(satellite_map_tests PRIVATE glm::glm)
    add_test(NAME satellite_map COMMAND satellite_map_tests)
    add_executable(khrushchevka_tests tests/khrushchevka_tests.cpp
        src/physics.cpp src/tree_scatter.cpp src/forest_site.cpp
        src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(khrushchevka_tests PRIVATE src)
    target_link_libraries(khrushchevka_tests PRIVATE glm::glm)
    add_test(NAME khrushchevka COMMAND khrushchevka_tests)
    add_executable(footsteps_tests tests/footsteps_tests.cpp src/footstep_sound.cpp
        src/audio.cpp src/audio_mixer.cpp src/footsteps.cpp src/physics.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(footsteps_tests PRIVATE src)
    target_link_libraries(footsteps_tests PRIVATE SDL2::SDL2 glm::glm)
    add_test(NAME footsteps COMMAND footsteps_tests)
    add_executable(camera_look_tests tests/camera_look_tests.cpp src/camera.cpp)
    target_include_directories(camera_look_tests PRIVATE src)
    target_link_libraries(camera_look_tests PRIVATE glm::glm)
    add_test(NAME camera_look COMMAND camera_look_tests)
    add_executable(connect_prompt_input_tests tests/connect_prompt_input_tests.cpp
        src/input.cpp src/camera.cpp)
    target_include_directories(connect_prompt_input_tests PRIVATE src)
    target_link_libraries(connect_prompt_input_tests PRIVATE SDL2::SDL2 glm::glm)
    add_test(NAME connect_prompt_input COMMAND connect_prompt_input_tests)
    add_executable(practice_runners_tests tests/practice_runners_tests.cpp
        src/practice_runners.cpp src/random_runner.cpp src/physics.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(practice_runners_tests PRIVATE src)
    target_link_libraries(practice_runners_tests PRIVATE glm::glm)
    add_test(NAME practice_runners COMMAND practice_runners_tests)
    add_executable(practice_deer_tests tests/practice_deer_tests.cpp
        src/practice_deer.cpp src/practice_deer_follow.cpp src/animal_path.cpp src/practice_deer_ragdoll.cpp src/physics.cpp src/projectiles.cpp
        src/tree_collision.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp
        src/khrushchevka_details.cpp)
    target_include_directories(practice_deer_tests PRIVATE src)
    target_link_libraries(practice_deer_tests PRIVATE glm::glm)
    add_test(NAME practice_deer COMMAND practice_deer_tests)
    add_executable(quadruped_gait_tests tests/quadruped_gait_tests.cpp
        src/quadruped_gait.cpp src/quadruped_leg.cpp src/quadruped_species.cpp src/quadruped_action.cpp src/wolf_actions.cpp src/wolf_profiles.cpp src/wolf_rest.cpp src/quadruped_rest.cpp src/quadruped_body.cpp src/quadruped_ragdoll.cpp src/quadruped_contact.cpp src/practice_wolf.cpp
        src/practice_wolf_body.cpp src/practice_wolf_hunt.cpp src/practice_wolf_attack.cpp src/practice_wolf_tactics.cpp src/practice_prey.cpp src/animal_path.cpp src/projectiles.cpp
        src/physics.cpp src/tree_collision.cpp src/tree_scatter.cpp src/forest_site.cpp
        src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(quadruped_gait_tests PRIVATE src)
    target_link_libraries(quadruped_gait_tests PRIVATE glm::glm)
    add_test(NAME quadruped_gait COMMAND quadruped_gait_tests)
    add_executable(quadruped_ragdoll_tests tests/quadruped_ragdoll_tests.cpp
        src/quadruped_gait.cpp src/quadruped_leg.cpp src/quadruped_species.cpp src/quadruped_action.cpp src/wolf_actions.cpp src/wolf_profiles.cpp src/wolf_rest.cpp src/quadruped_rest.cpp src/quadruped_body.cpp src/quadruped_ragdoll.cpp src/quadruped_contact.cpp src/practice_wolf.cpp
        src/practice_wolf_body.cpp src/practice_wolf_hunt.cpp src/practice_wolf_attack.cpp src/practice_wolf_tactics.cpp src/practice_prey.cpp src/animal_path.cpp src/projectiles.cpp
        src/physics.cpp src/tree_collision.cpp src/tree_scatter.cpp src/forest_site.cpp
        src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(quadruped_ragdoll_tests PRIVATE src)
    target_link_libraries(quadruped_ragdoll_tests PRIVATE glm::glm)
    add_test(NAME quadruped_ragdoll COMMAND quadruped_ragdoll_tests)
    add_executable(wolf_coverage tools/wolf/wolf_coverage.cpp
        src/quadruped_gait.cpp src/quadruped_leg.cpp src/quadruped_species.cpp src/quadruped_action.cpp src/wolf_actions.cpp src/wolf_profiles.cpp src/wolf_rest.cpp src/quadruped_rest.cpp src/quadruped_body.cpp
        src/quadruped_ragdoll.cpp src/quadruped_contact.cpp)
    target_include_directories(wolf_coverage PRIVATE src)
    target_link_libraries(wolf_coverage PRIVATE glm::glm)
    add_executable(player_anim_tests tests/player_anim_tests.cpp
        src/physics.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(player_anim_tests PRIVATE src)
    target_link_libraries(player_anim_tests PRIVATE glm::glm)
    add_test(NAME player_anim COMMAND player_anim_tests)
    add_executable(benchmark_route_tests tests/benchmark_route_tests.cpp)
    target_include_directories(benchmark_route_tests PRIVATE src)
    add_test(NAME benchmark_route COMMAND benchmark_route_tests)
    add_executable(pond_reflection_tests tests/pond_reflection_tests.cpp)
    target_include_directories(pond_reflection_tests PRIVATE src)
    target_link_libraries(pond_reflection_tests PRIVATE glm::glm)
    add_test(NAME pond_reflection COMMAND pond_reflection_tests)
    add_executable(server_fire_tests tests/server_fire_tests.cpp src/server_fire.cpp src/server_rewind.cpp
        src/physics.cpp src/projectiles.cpp src/tree_collision.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(server_fire_tests PRIVATE src)
    target_link_libraries(server_fire_tests PRIVATE glm::glm)
    add_test(NAME server_fire COMMAND server_fire_tests)
    add_executable(client_fire_tests tests/client_fire_tests.cpp src/network.cpp src/net_common.cpp)
    target_include_directories(client_fire_tests PRIVATE src)
    target_link_libraries(client_fire_tests PRIVATE glm::glm)
    if(WIN32)
        target_link_libraries(client_fire_tests PRIVATE ws2_32)
    endif()
    add_test(NAME client_fire COMMAND client_fire_tests)
    add_executable(tree_collision_tests tests/tree_collision_tests.cpp
        src/physics.cpp src/projectiles.cpp src/tree_collision.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(tree_collision_tests PRIVATE src)
    target_link_libraries(tree_collision_tests PRIVATE glm::glm)
    add_test(NAME tree_collision COMMAND tree_collision_tests)
    add_executable(paldiski_nature_tests tests/paldiski_nature_tests.cpp
        src/physics.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(paldiski_nature_tests PRIVATE src)
    target_link_libraries(paldiski_nature_tests PRIVATE glm::glm)
    add_test(NAME paldiski_nature COMMAND paldiski_nature_tests)
    add_executable(lobby_ground_tests tests/lobby_ground_tests.cpp
        src/physics.cpp src/tree_scatter.cpp src/forest_site.cpp src/khrushchevka.cpp src/khrushchevka_details.cpp)
    target_include_directories(lobby_ground_tests PRIVATE src)
    target_link_libraries(lobby_ground_tests PRIVATE glm::glm)
    add_test(NAME lobby_ground COMMAND lobby_ground_tests)
    add_executable(training_spruce_tests tests/training_spruce_tests.cpp src/training_spruce_mesh.cpp)
    target_include_directories(training_spruce_tests PRIVATE src)
    target_link_libraries(training_spruce_tests PRIVATE glm::glm)
    add_test(NAME training_spruce COMMAND training_spruce_tests)
    add_executable(training_woodland_tests tests/training_woodland_tests.cpp
        src/training_spruce_mesh.cpp src/training_broadleaf_mesh.cpp)
    target_include_directories(training_woodland_tests PRIVATE src)
    target_link_libraries(training_woodland_tests PRIVATE glm::glm)
    add_test(NAME training_woodland COMMAND training_woodland_tests)
    # Window/GL mock symbols cannot override Windows dllimport declarations.
    if(NOT WIN32)
        add_executable(renderer_size_tests tests/renderer_size_tests.cpp src/renderer_window.cpp)
        target_include_directories(renderer_size_tests PRIVATE src)
        target_link_libraries(renderer_size_tests PRIVATE SDL2::SDL2 glm::glm)
        add_test(NAME renderer_size COMMAND renderer_size_tests)
    endif()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME server_fire_udp COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/server_fire_udp.py $<TARGET_FILE:server>)
        set_tests_properties(server_fire_udp PROPERTIES TIMEOUT 20)
    endif()
endif()
