idf_component_register(
    SRCS "src/svc_diag.c"
    INCLUDE_DIRS "include"
    REQUIRES board hal_input hal_io hal_radio svc_storage
    PRIV_REQUIRES nvs_flash)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
