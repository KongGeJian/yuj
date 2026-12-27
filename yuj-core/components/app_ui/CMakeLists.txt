idf_component_register(
    SRCS "src/app_ui.c" "src/ui_components.c" "src/ui_pages.c"
         "src/pages/page_main.c" "src/pages/page_debug.c" "src/pages/page_model.c"
         "src/pages/page_settings.c" "src/pages/page_diag.c" "src/pages/page_calib.c"
         "src/pages/page_diag_test.c" "src/pages/page_stub.c"
         "src/fonts/lv_font_yj_14.c" "src/fonts/lv_font_yj_16.c" "src/fonts/lv_font_yj_20.c"
         "src/assets/icons_gen.c"
    INCLUDE_DIRS "include"
    REQUIRES svc_link svc_storage svc_input svc_power svc_model svc_feedback svc_led svc_diag yjc_events
             hal_display hal_io board lvgl esp_lvgl_port esp_app_format esp_hw_support
    PRIV_REQUIRES nvs_flash)

set(YJC_STAMP_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(YJC_STAMP_HDR "${YJC_STAMP_DIR}/yuj_build_stamp.h")
add_custom_target(yjc_build_stamp ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${YJC_STAMP_DIR}"
    COMMAND ${CMAKE_COMMAND} -DOUT=${YJC_STAMP_HDR} -P ${CMAKE_CURRENT_LIST_DIR}/gen_build_stamp.cmake
    BYPRODUCTS "${YJC_STAMP_HDR}"
    VERBATIM)
target_include_directories(${COMPONENT_LIB} PRIVATE "${YJC_STAMP_DIR}" "${CMAKE_CURRENT_LIST_DIR}/src")
add_dependencies(${COMPONENT_LIB} yjc_build_stamp)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
