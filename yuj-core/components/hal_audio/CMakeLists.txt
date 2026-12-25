idf_component_register(
    SRCS "src/hal_audio.c"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES esp_driver_i2s)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
