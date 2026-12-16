# X-Wing (OpenXW) on the WHY2025 badge: OpenXW's game code, landru and iMUSE unchanged; Aeron without GPU, video
# and network; ../../platform replaces the GPU presentation, the remaster renderer and the GPU settings UI.
set(APP ${CMAKE_CURRENT_LIST_DIR}/../..)
set(XW ${APP}/openxw)
set(AERON ${XW}/aeron)
include(${CMAKE_CURRENT_LIST_DIR}/xw_sources.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/engine_sources.cmake)

set(AERON_KEEP log.c vfs.c vfs_iso9660.c config_file.c audio.c input.c surface.c sync.c time.c paths.c numeric.c
  random.c image.c compat/ddraw.c compat/dinput.c compat/dsound.c compat/winmm_audio.c compat/winmm_joystick.c
  compat/config.c compat/guids.c aeron.c events.c gamepad.c asset/lfd.c asset/pnl.c scene/settings.c window.c
  asset/decode_types.c)
list(TRANSFORM AERON_KEEP PREPEND ${AERON}/src/)
file(GLOB YAML_SRCS ${AERON}/third_party/libyaml/src/*.c)

idf_component_register(
    SRCS ${XW_RECOVERED_SOURCES} ${XW_RUNTIME_SOURCES} ${XW_APP_SOURCES} ${AERON_KEEP} ${YAML_SRCS}
         ${LANDRU_SRCS} ${IMUSE_SRCS}
         ${APP}/platform/aeron_soft.c ${APP}/platform/xw_remaster_off.c ${APP}/platform/xw_app_ui_off.c
         ${APP}/platform/aeron_badge.c ${APP}/platform/xw_bench.c
    INCLUDE_DIRS ${XW}/src ${AERON}/include ${APP}/platform ${XW}/src/landru/include ${XW}/src/imuse/include
    PRIV_INCLUDE_DIRS ${AERON}/src ${AERON}/third_party/stb ${AERON}/third_party/libyaml/include
    REQUIRES sdl3
    PRIV_REQUIRES badge-bsp esp_timer esp_driver_ppa esp_lcd esp_mm
    LDFRAGMENTS linker.lf)

target_compile_definitions(${COMPONENT_LIB} PUBLIC XW_MODERN PRIVATE YAML_DECLARE_STATIC YAML_VERSION_MAJOR=0
  YAML_VERSION_MINOR=2 YAML_VERSION_PATCH=5 YAML_VERSION_STRING="0.2.5")
target_compile_options(${COMPONENT_LIB} PRIVATE -fno-strict-aliasing -Wno-unused-parameter -Wno-error
  -Wno-unused-variable -Wno-unused-function -Wno-format-truncation -Wno-maybe-uninitialized
  -Wno-unused-but-set-variable -Wno-sign-compare -Wno-stringop-truncation -Wno-format
  -Wno-error=incompatible-pointer-types -Wno-incompatible-pointer-types)

# landru (cutscenes and menus) and iMUSE (music, OPL through Nuked OPL3) in this component: their own CMake
# files install exports, which ESP-IDF's component targets cannot join.
target_compile_definitions(${COMPONENT_LIB} PUBLIC LANDRU_GAME_XW LANDRU_MODERN)
set_source_files_properties(${LANDRU_SRCS} PROPERTIES INCLUDE_DIRECTORIES ${XW}/src/landru)
set_source_files_properties(${IMUSE_SRCS} PROPERTIES INCLUDE_DIRECTORIES
  "${XW}/src/imuse;${XW}/src/imuse/third_party/nuked-opl3-fast" COMPILE_DEFINITIONS HAVE_FM4_OPL3=1)
set_source_files_properties(${XW}/src/imuse/third_party/nuked-opl3-fast/opl3.c PROPERTIES COMPILE_DEFINITIONS
  "OPL_WF_TABLE_RUNTIME=0;OPL_ENABLE_STEREOEXT=0;OPL_COMPAT_OLD_EG=0;OPL_COMPAT_DEFERRED_4OP_ALG=0")

# OpenXW's main() is called from the badge's game task; the badge's keys go in where Aeron polls SDL's events
set_source_files_properties(${XW}/src/xw_app/main.c PROPERTIES COMPILE_DEFINITIONS main=xw_main)
set_source_files_properties(${AERON}/src/events.c PROPERTIES COMPILE_DEFINITIONS SDL_PollEvent=AeronBadge_PollEvent)
# Sound at the rate the game makes its music (44.1 kHz): nothing to resample; streams at that rate are copied
set_source_files_properties(${AERON}/src/audio.c PROPERTIES COMPILE_DEFINITIONS
  "AERON_AUDIO_DEVICE_RATE=44100;AERON_AUDIO_STREAM_FAST_PATH=1")
set_property(SOURCE ${XW}/src/imuse/mix.c APPEND PROPERTY COMPILE_DEFINITIONS XW_PROFILE_AUDIO=1)
set_source_files_properties(${APP}/platform/xw_bench.c PROPERTIES INCLUDE_DIRECTORIES ${XW}/src/imuse/third_party/nuked-opl3-fast)

# The AdLib soundtrack on DOSBox's dbopl instead of Nuked-OPL3 (too slow for the badge): platform/dbopl/opl3.h
# stands in for Nuked's header in the AdLib backend only. XW_OPL_NUKED=ON keeps Nuked for comparison.
option(XW_OPL_NUKED "AdLib music on Nuked-OPL3 (slower, the most exact)" OFF)
if(NOT XW_OPL_NUKED)
  target_sources(${COMPONENT_LIB} PRIVATE ${APP}/third_party/dbopl/dbopl.cpp ${APP}/platform/dbopl/xw_dbopl.cpp)
  set_source_files_properties(${APP}/third_party/dbopl/dbopl.cpp ${APP}/platform/dbopl/xw_dbopl.cpp PROPERTIES
    INCLUDE_DIRECTORIES "${APP}/platform/dbopl;${APP}/third_party/dbopl"
    COMPILE_OPTIONS "-O2;-Wno-unused-variable;-Wno-unused-function;-Wno-unused-but-set-variable")
  set_source_files_properties(${XW}/src/imuse/midi_xwing_adlib.c PROPERTIES INCLUDE_DIRECTORIES
    "${APP}/platform/dbopl;${XW}/src/imuse")
endif()
