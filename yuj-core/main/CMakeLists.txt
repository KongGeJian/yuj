idf_component_register(
    SRCS "app_main.c" "selftest.c"
    INCLUDE_DIRS "."
    REQUIRES board hal_radio hal_display hal_input hal_io hal_audio hal_led hal_motor hal_power
             svc_link svc_storage svc_input svc_model svc_power svc_feedback yjc_events app_ui
    PRIV_REQUIRES esp_timer esp_event)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
