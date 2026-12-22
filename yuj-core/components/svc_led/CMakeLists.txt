idf_component_register(
    SRCS "src/svc_led.c" "src/led_logic.c"
    INCLUDE_DIRS "include"
    REQUIRES hal_led svc_power svc_link svc_input svc_storage yjc_events
    PRIV_REQUIRES nvs_flash esp_timer)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
