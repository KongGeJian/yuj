idf_component_register(
    SRCS "src/svc_link.c" "src/svc_link_protocol_assert.c"
    INCLUDE_DIRS "include"
    REQUIRES board hal_radio yuj-common yjc_events)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
