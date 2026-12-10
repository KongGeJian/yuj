idf_component_register(
    SRCS "src/svc_power.c"
    INCLUDE_DIRS "include"
    REQUIRES board hal_io hal_power yjc_events
    PRIV_REQUIRES esp_event esp_timer)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
