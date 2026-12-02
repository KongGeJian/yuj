idf_component_register(
    SRCS "src/hal_io.c"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES esp_driver_i2c esp_driver_gpio)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
