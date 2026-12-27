idf_component_register(
    SRCS "src/hal_display.c"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES esp_lcd esp_driver_spi esp_driver_gpio freertos)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
