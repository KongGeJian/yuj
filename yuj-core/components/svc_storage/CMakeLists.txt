idf_component_register(
    SRCS "src/svc_storage.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES nvs_flash app_update bootloader_support esp_partition heap)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
