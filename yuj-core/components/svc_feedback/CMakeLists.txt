idf_component_register(
    SRCS "src/svc_feedback.c"
    INCLUDE_DIRS "include"
    REQUIRES yjc_events hal_motor hal_audio
    PRIV_REQUIRES esp_event esp_timer)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
