# APK GB Solo Legacy : SDL2 (sources) + le lanceur et les jeux de src/.
cmake_minimum_required(VERSION 3.20)
project(GBSoloLegacyAndroid C CXX)
add_subdirectory("${SDL2_SOURCE_DIR}" SDL EXCLUDE_FROM_ALL)
add_subdirectory("${SOLO_SRC_DIR}" solo)
