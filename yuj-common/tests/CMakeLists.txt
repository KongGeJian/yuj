add_executable(test_frame test_frame.c)
target_compile_options(test_frame PRIVATE -Wall -Wextra -Werror)
target_link_libraries(test_frame PRIVATE yuj-common)
add_test(NAME frame COMMAND test_frame)

add_executable(test_fhss test_fhss.c)
target_compile_options(test_fhss PRIVATE -Wall -Wextra -Werror)
target_link_libraries(test_fhss PRIVATE yuj-common)
add_test(NAME fhss COMMAND test_fhss)

add_executable(test_lq test_lq.c)
target_compile_options(test_lq PRIVATE -Wall -Wextra -Werror)
target_link_libraries(test_lq PRIVATE yuj-common)
add_test(NAME lq COMMAND test_lq)
