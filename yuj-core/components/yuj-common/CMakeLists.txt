# yuj-common 接入 shim：源码与头文件直接指向仓库根的 yuj-common
set(YUJ_COMMON_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../yuj-common")

idf_component_register(
    SRCS
        "${YUJ_COMMON_DIR}/src/yj_frame.c"
        "${YUJ_COMMON_DIR}/src/yj_fhss.c"
        "${YUJ_COMMON_DIR}/src/yj_lq.c"
        "${YUJ_COMMON_DIR}/src/yj_link.c"
    INCLUDE_DIRS "${YUJ_COMMON_DIR}/include")
