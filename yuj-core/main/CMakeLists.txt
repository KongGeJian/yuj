idf_component_register(
    SRCS "app_main.c" "demo.c"
    INCLUDE_DIRS "."
    REQUIRES board hal_radio hal_display hal_input hal_io hal_audio hal_led hal_motor hal_power
             svc_link svc_storage
    PRIV_REQUIRES esp_timer)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
