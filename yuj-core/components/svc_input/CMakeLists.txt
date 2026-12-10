idf_component_register(
    SRCS "src/svc_input.c"
    INCLUDE_DIRS "include"
    REQUIRES board hal_io hal_input yjc_events esp_timer
    PRIV_REQUIRES esp_event)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
