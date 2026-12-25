idf_component_register(
    SRCS "src/hal_power.c"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES esp_adc)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
