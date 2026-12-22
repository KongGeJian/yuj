idf_component_register(
    SRCS "src/app_ui.c" "src/ui_components.c" "src/ui_pages.c"
         "src/fonts/lv_font_yj_14.c" "src/fonts/lv_font_yj_16.c" "src/fonts/lv_font_yj_20.c"
         "src/assets/icons_gen.c"
    INCLUDE_DIRS "include"
    REQUIRES svc_link svc_storage svc_input svc_power svc_model svc_feedback svc_led yjc_events hal_display hal_io
             lvgl esp_lvgl_port
    PRIV_REQUIRES nvs_flash)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
