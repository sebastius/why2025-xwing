# X-Wing (OpenXW) for the WHY2025 badge: a PC build of the same code, for tests without the badge.
# The game code of OpenXW, landru and iMUSE unchanged; of the Aeron engine only the parts without GPU, video
# or network; platform/ replaces the window, the GPU presentation and the audio device.
cmake_minimum_required(VERSION 3.20)
project(xw_host C CXX)
set(CMAKE_C_STANDARD 11)

set(APP ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(OPENXW ${APP}/openxw)
set(AERON ${OPENXW}/aeron)
list(APPEND CMAKE_PREFIX_PATH ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl3)
find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-static)

set(LANDRU_GAME XW)
set(LANDRU_MODERN ON)
add_subdirectory(${OPENXW}/src/landru landru)
set(IMUSE_ENABLE_FLUIDSYNTH OFF CACHE BOOL "" FORCE)
set(IMUSE_ENABLE_NUKED_SC55 OFF CACHE BOOL "" FORCE)
set(IMUSE_ENABLE_MT32 OFF CACHE BOOL "" FORCE)
set(IMUSE_ENABLE_GMIDI_TRACE OFF CACHE BOOL "" FORCE)
add_subdirectory(${OPENXW}/src/imuse imuse)

file(GLOB AERON_YAML_SOURCES ${AERON}/third_party/libyaml/src/*.c)
add_library(aeron_yaml STATIC ${AERON_YAML_SOURCES})
target_include_directories(aeron_yaml PUBLIC ${AERON}/third_party/libyaml/include)
target_compile_definitions(aeron_yaml PUBLIC YAML_DECLARE_STATIC PRIVATE YAML_VERSION_MAJOR=0 YAML_VERSION_MINOR=2
  YAML_VERSION_PATCH=5 YAML_VERSION_STRING="0.2.5")

# Aeron without GPU, video, network: the rest comes from platform/
set(AERON_KEEP log.c vfs.c vfs_iso9660.c config_file.c audio.c input.c surface.c sync.c time.c paths.c numeric.c
  random.c image.c compat/ddraw.c compat/dinput.c compat/dsound.c compat/winmm_audio.c
  compat/winmm_joystick.c compat/config.c compat/guids.c aeron.c events.c gamepad.c asset/lfd.c asset/pnl.c
  scene/settings.c window.c asset/decode_types.c)
list(TRANSFORM AERON_KEEP PREPEND ${AERON}/src/)
add_library(aeron_lite STATIC ${AERON_KEEP} ${APP}/platform/aeron_soft.c ${APP}/platform/aeron_host.c)
target_include_directories(aeron_lite PUBLIC ${AERON}/include PRIVATE ${AERON}/src ${AERON}/third_party/stb ${APP}/platform)
target_link_libraries(aeron_lite PUBLIC SDL3::SDL3-static aeron_yaml m)

include(${CMAKE_CURRENT_SOURCE_DIR}/xw_sources.cmake)
add_executable(xw_host ${XW_RECOVERED_SOURCES} ${XW_RUNTIME_SOURCES} ${XW_APP_SOURCES} ${APP}/platform/xw_remaster_off.c ${APP}/platform/xw_app_ui_off.c)
target_compile_definitions(xw_host PRIVATE XW_MODERN)
target_include_directories(xw_host PRIVATE ${OPENXW}/src ${AERON}/include)
target_compile_options(xw_host PRIVATE -fno-strict-aliasing -Wno-unused-parameter)
target_link_libraries(xw_host PRIVATE landru::landru imuse::imuse aeron_lite m pthread)

# Packaged resources next to the program, as OpenXW's packaging lays them out
file(COPY ${OPENXW}/resources/config.yaml ${OPENXW}/resources/opt_alpha_overrides.yaml ${OPENXW}/resources/gate_lights.yaml
  ${OPENXW}/resources/ui-theme.yaml DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/resources)
file(COPY ${AERON}/config/scene3d_defaults.yaml DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/resources/aeron)

# The offscreen SDL window never gets keyboard focus; the test build pretends it has it
set_source_files_properties(${AERON}/src/events.c PROPERTIES COMPILE_DEFINITIONS
  "SDL_GetWindowFlags=AeronHost_GetWindowFlags;SDL_GetGlobalMouseState=AeronHost_GetGlobalMouseState")
