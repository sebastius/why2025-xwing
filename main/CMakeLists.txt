idf_component_register(
    SRCS main.c
    PRIV_REQUIRES badge-bsp xwing sdl3 fatfs nvs_flash esp_timer esp_pm pthread
    INCLUDE_DIRS ".")
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=pthread_create")
