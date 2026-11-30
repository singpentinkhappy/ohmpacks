add_executable(ohm_core_tests test_core.cpp)
target_link_libraries(ohm_core_tests PRIVATE ohm_core)
add_test(NAME ohm_core_tests COMMAND ohm_core_tests)
