# GB Solo Legacy — exécutable unique regroupant les jeux recompilés.
#
# Paramètres (fournis par scripts/build.sh) :
#   SOLO_GEN_DIR  dossier contenant un sous-dossier généré par jeu
#   SOLO_GAMES    liste des jeux présents (red;blue;yellow)
#   GBRT_DIR      runtime gb-recompiled (third_party/gb-recompiled/runtime)
cmake_minimum_required(VERSION 3.20)
project(GBSoloLegacy C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(SOLO_GEN_DIR "" CACHE PATH "Dossier des jeux générés")
set(SOLO_GAMES "" CACHE STRING "Jeux à inclure")
set(GBRT_DIR "" CACHE PATH "Runtime gb-recompiled")

if(ANDROID)
    # SDL2 compilé depuis ses sources par le projet Gradle (android/app/jni)
    if(NOT TARGET SDL2::SDL2)
        add_library(SDL2::SDL2 ALIAS SDL2)
    endif()
else()
    find_package(SDL2 REQUIRED)
endif()

add_compile_options(-ffunction-sections -fdata-sections -Wno-unused-parameter)
if(ANDROID)
    # seul SDL_main doit être visible (SDLActivity) : appels directs, tables plus petites
    add_compile_options(-fvisibility=hidden -g0)
endif()

# --- Runtime partagé ----------------------------------------------------------
add_library(gbrt STATIC
    ${GBRT_DIR}/src/gbrt.c
    ${GBRT_DIR}/src/gbrt_data_mod.c
    ${GBRT_DIR}/src/gbrt_hash.c
    ${GBRT_DIR}/src/gbrt_host_configuration.c
    ${GBRT_DIR}/src/gbrt_port.c
    ${GBRT_DIR}/src/gbrt_presentation.c
    ${GBRT_DIR}/src/gbrt_semantic.c
    ${GBRT_DIR}/src/differential.c
    ${GBRT_DIR}/src/ppu.c
    ${GBRT_DIR}/src/audio.c
    ${GBRT_DIR}/src/audio_stats.c
    ${GBRT_DIR}/src/interpreter.c
    ${GBRT_DIR}/src/platform_sdl.cpp
    ${GBRT_DIR}/src/gbrt_gameplay_mutation.c
    ${GBRT_DIR}/src/gbrt_native_patch.c
    ${GBRT_DIR}/vendor/imgui/imgui.cpp
    ${GBRT_DIR}/vendor/imgui/imgui_draw.cpp
    ${GBRT_DIR}/vendor/imgui/imgui_tables.cpp
    ${GBRT_DIR}/vendor/imgui/imgui_widgets.cpp
    ${GBRT_DIR}/vendor/imgui/backends/imgui_impl_sdl2.cpp
    ${GBRT_DIR}/vendor/imgui/backends/imgui_impl_sdlrenderer2.cpp
)
target_include_directories(gbrt PUBLIC ${GBRT_DIR}/include)
# SYSTEM : les en-têtes Dear ImGui (code tiers) n'émettent pas d'avertissements
# non plus dans les cibles qui les incluent (ex. -Wnontrivial-memcall).
target_include_directories(gbrt SYSTEM PUBLIC ${GBRT_DIR}/vendor/imgui)
target_link_libraries(gbrt PUBLIC SDL2::SDL2)
target_compile_definitions(gbrt PUBLIC GB_HAS_SDL2 GBRT_ENABLE_NATIVE_PATCHES)
# Code tiers (runtime, Dear ImGui) : pas d'avertissements dans la sortie du build
target_compile_options(gbrt PRIVATE -w)

# --- Exécutable -----------------------------------------------------------------
if(ANDROID)
    # SDLActivity charge libmain.so et appelle SDL_main
    add_library(GBSoloLegacy SHARED)
    set_target_properties(GBSoloLegacy PROPERTIES OUTPUT_NAME main)
else()
    add_executable(GBSoloLegacy)
endif()
target_sources(GBSoloLegacy PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/launcher_main.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/look.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/look_draw.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/library.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/exchange_room.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/legacy_home.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/mon_icons.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/process_win.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/settings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/gba_player.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/cloud.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/http.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/http_win.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/dialog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/launcher/shader.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_gen1.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_store.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_npc.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_npc2.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_shiny.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_dexsync.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_celebi.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_boxes1.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_boxes2.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_caught.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_autosave.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_ball.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_gym1.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_gym2.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_soundpace.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_home.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_convert.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/solo/solo_gen3.cpp
)
target_include_directories(GBSoloLegacy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/solo ${CMAKE_CURRENT_SOURCE_DIR}/launcher)
target_link_libraries(GBSoloLegacy PRIVATE gbrt)
option(SOLO_DEBUG_RED "APK de débogage : Rouge seul, journal dans Download" OFF)
if(SOLO_DEBUG_RED)
    target_compile_definitions(GBSoloLegacy PRIVATE SOLO_DEBUG_RED)
endif()

foreach(game IN LISTS SOLO_GAMES)
    file(GLOB game_sources
        ${SOLO_GEN_DIR}/${game}/*.c
        ${SOLO_GEN_DIR}/${game}/native_patch/*.c)
    add_library(game_${game} OBJECT ${game_sources})
    target_include_directories(game_${game} PRIVATE ${SOLO_GEN_DIR}/${game})
    target_link_libraries(game_${game} PRIVATE gbrt)
    # Le code généré est volumineux : -O1 comme le profil par défaut de gbrecomp.
    target_compile_options(game_${game} PRIVATE -O1 -w)
    target_sources(GBSoloLegacy PRIVATE $<TARGET_OBJECTS:game_${game}>)
    target_include_directories(GBSoloLegacy PRIVATE ${SOLO_GEN_DIR}/${game})
    string(TOUPPER ${game} GAME_UPPER)
    target_compile_definitions(GBSoloLegacy PRIVATE PS_HAS_${GAME_UPPER})
endforeach()

if(ANDROID)
    target_link_libraries(GBSoloLegacy PRIVATE android log)
    target_link_options(GBSoloLegacy PRIVATE -Wl,--gc-sections)
endif()

# stb_image (textures des shaders) : code tiers, sans avertissements
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/launcher/shader.cpp PROPERTIES COMPILE_OPTIONS "-Wno-unused-function")

if(WIN32)
    target_link_libraries(GBSoloLegacy PRIVATE winhttp crypt32)
endif()

if(MINGW)
    # libc++/libunwind intégrées : seul SDL2.dll accompagne l'exécutable
    target_link_options(GBSoloLegacy PRIVATE -static -s -Wl,--gc-sections)
endif()
