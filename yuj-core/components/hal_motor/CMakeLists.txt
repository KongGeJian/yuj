idf_component_register(
    SRCS "src/hal_motor.c"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES esp_driver_ledc)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
