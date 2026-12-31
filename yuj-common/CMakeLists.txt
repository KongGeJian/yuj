# yuj-common：双端共用协议源码库，零平台依赖。
# - yuj-core：经 components/yuj-common shim 走 idf_component_register()
# - yuj-rx / Host 单测：作为普通 CMake 库 add_subdirectory() 引入
cmake_minimum_required(VERSION 3.16)

set(YUJ_COMMON_SRCS
    src/yj_frame.c
    src/yj_fhss.c
    src/yj_lq.c
    src/yj_link.c
)

if(ESP_PLATFORM)
    idf_component_register(
        SRCS ${YUJ_COMMON_SRCS}
        INCLUDE_DIRS include)
    target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
else()
    add_library(yuj-common STATIC ${YUJ_COMMON_SRCS})
    target_include_directories(yuj-common PUBLIC include)
    target_compile_features(yuj-common PUBLIC c_std_11)
    target_compile_options(yuj-common PRIVATE -Wall -Wextra -Werror)
    add_library(yuj-common::yuj-common ALIAS yuj-common)

    if(CMAKE_CROSSCOMPILING)
        set(_yuj_tests_default OFF)
    else()
        set(_yuj_tests_default ON)
    endif()
    option(YUJ_COMMON_BUILD_TESTS "Build host unit tests" ${_yuj_tests_default})
    if(YUJ_COMMON_BUILD_TESTS)
        enable_testing()
        add_subdirectory(tests)
    endif()
endif()
