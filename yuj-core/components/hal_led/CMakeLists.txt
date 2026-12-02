idf_component_register(
    SRCS "src/hal_led.c"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES esp_driver_rmt)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
