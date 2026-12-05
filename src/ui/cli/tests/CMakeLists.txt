add_executable(proto_cli_tests parser_test.cpp filesystem_test.cpp utilities_test.cpp console_test.cpp)
target_link_libraries(proto_cli_tests PRIVATE proto::ui GTest::gtest_main)
target_compile_definitions(proto_cli_tests PRIVATE RUNTIME_APPLICATION_THREAD_STACK_SIZE=65536U)
runtime_attach(proto_cli_tests)
# An empty media directory gives each run its own automatically removed device images.
add_dependencies(proto_cli_tests protomate_simulation_test_launcher)
add_test(NAME application.cli COMMAND protomate_simulation_test_launcher $<TARGET_FILE:proto_cli_tests> ""
                                      --gtest_color=no
)
if(PROTOMATE_TEST_INSTRUMENTED)
    set_tests_properties(application.cli PROPERTIES TIMEOUT 90)
else()
    set_tests_properties(application.cli PROPERTIES TIMEOUT 30)
endif()
