# SDL 3.4 (SDL/ = libsdl-org/SDL release-3.4.22, zlib) for the WHY2025 badge: the subsystems Aeron uses.
set(S ${CMAKE_CURRENT_LIST_DIR}/SDL/src)
file(GLOB SDL_SRCS
    ${S}/*.c
    ${S}/atomic/*.c
    ${S}/audio/*.c
    ${S}/audio/dummy/*.c
    ${S}/render/*.c
    ${S}/cpuinfo/*.c
    ${S}/events/*.c
    ${S}/filesystem/*.c
    ${S}/filesystem/posix/*.c
    ${S}/haptic/*.c
    ${S}/haptic/dummy/*.c
    ${S}/io/*.c
    ${S}/io/generic/*.c
    ${S}/joystick/*.c
    ${S}/joystick/virtual/*.c
    ${S}/loadso/dummy/*.c
    ${S}/locale/*.c
    ${S}/locale/dummy/*.c
    ${S}/main/*.c
    ${S}/main/generic/*.c
    ${S}/misc/*.c
    ${S}/misc/dummy/*.c
    ${S}/power/*.c
    ${S}/process/*.c
    ${S}/process/dummy/*.c
    ${S}/sensor/*.c
    ${S}/sensor/dummy/*.c
    ${S}/stdlib/*.c
    ${S}/storage/*.c
    ${S}/storage/generic/*.c
    ${S}/thread/*.c
    ${S}/thread/pthread/*.c
    ${S}/time/*.c
    ${S}/timer/*.c
    ${S}/timer/unix/*.c
    ${S}/tray/*.c
    ${S}/tray/dummy/*.c
    ${S}/dialog/*.c
    ${S}/dialog/dummy/*.c
    ${S}/video/*.c
    ${S}/video/dummy/*.c
    ${S}/video/yuv2rgb/*.c)
list(FILTER SDL_SRCS EXCLUDE REGEX "libusb")

idf_component_register(
    SRCS ${SDL_SRCS} badge/badge_sdl.c badge/badge_fs.c badge/SDL_systime.c
    INCLUDE_DIRS include SDL/include
    PRIV_INCLUDE_DIRS SDL/src include/build_config
    PRIV_REQUIRES badge-bsp esp_driver_i2s pthread)
target_compile_definitions(${COMPONENT_LIB} PRIVATE USING_GENERATED_CONFIG_H)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-type-limits -Wno-unused-function -Wno-unused-variable
    -Wno-error -Wno-format -Wno-maybe-uninitialized -Wno-unused-but-set-variable -Wno-sign-compare)

# The badge has no current directory (badge_sdl.c answers /sd/xwing/) and its FAT layer no "." path segments:
# SDL's POSIX file functions are renamed *_posix and badge/badge_fs.c cleans the paths before calling them.
set_source_files_properties(${S}/filesystem/posix/SDL_sysfsops.c PROPERTIES COMPILE_DEFINITIONS
  "SDL_SYS_GetCurrentDirectory=SDL_SYS_GetCurrentDirectory_posix_unused;SDL_SYS_EnumerateDirectory=SDL_SYS_EnumerateDirectory_posix;SDL_SYS_RemovePath=SDL_SYS_RemovePath_posix;SDL_SYS_RenamePath=SDL_SYS_RenamePath_posix;SDL_SYS_CopyFile=SDL_SYS_CopyFile_posix;SDL_SYS_CreateDirectory=SDL_SYS_CreateDirectory_posix;SDL_SYS_GetPathInfo=SDL_SYS_GetPathInfo_posix")
set_source_files_properties(${S}/io/SDL_iostream.c PROPERTIES COMPILE_DEFINITIONS "fopen=badge_fopen")
# ESP-IDF has no pthread_condattr_*
set_source_files_properties(${S}/thread/pthread/SDL_syscond.c PROPERTIES COMPILE_DEFINITIONS
  "pthread_condattr_init=badge_condattr_init;pthread_condattr_destroy=badge_condattr_destroy;pthread_cond_init=badge_cond_init")
