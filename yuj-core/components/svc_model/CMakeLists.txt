idf_component_register(
    SRCS "src/svc_model.c"
    INCLUDE_DIRS "include"
    REQUIRES svc_input yjc_events)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
