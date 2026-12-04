if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    if(STM32_CORE STREQUAL "CM4")
        target_sources(${PROJECT_NAME} PRIVATE Io.cpp)
        return()
    else()
        add_subdirectory(${PROJECT_SOURCE_DIR}/platform/network ${PROJECT_BINARY_DIR}/network)
        target_sources(${PROJECT_NAME} PRIVATE Giga.cpp Echo.c Server.cpp)
        target_link_libraries(${PROJECT_NAME} PRIVATE platform::network)
        target_compile_definitions(${PROJECT_NAME} PRIVATE RUNTIME_APPLICATION_THREAD_STACK_SIZE=8192U)
    endif()
endif()
include(${PROJECT_SOURCE_DIR}/cmake/opcua.cmake)
add_library(opcua_sample_model STATIC Model.c)
set_target_properties(
    opcua_sample_model
    PROPERTIES C_STANDARD 11
               C_STANDARD_REQUIRED YES
               C_EXTENSIONS NO
)
target_include_directories(opcua_sample_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(opcua_sample_model PUBLIC open62541::open62541)
target_compile_options(opcua_sample_model PRIVATE -Wall -Wextra -Wpedantic)
if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    target_link_libraries(${PROJECT_NAME} PRIVATE opcua_sample_model proto::ui::opcua_memory proto_ui_opcua_netx)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(opcua-sample Linux.c)
    set_target_properties(
        opcua-sample
        PROPERTIES C_STANDARD 11
                   C_STANDARD_REQUIRED YES
                   C_EXTENSIONS NO
    )
    target_link_libraries(opcua-sample PRIVATE opcua_sample_model proto::ui::opcua_memory proto_ui_opcua_posix)
    target_compile_options(opcua-sample PRIVATE -Wall -Wextra -Wpedantic)
    include(CTest)
    if(BUILD_TESTING)
        find_package(GTest REQUIRED)
        add_library(opcua_byte_access STATIC ${PROJECT_SOURCE_DIR}/platform/network/ByteAccess.c)
        target_include_directories(opcua_byte_access PUBLIC ${PROJECT_SOURCE_DIR}/platform/network)
        add_executable(
            opcua-unit-tests tests/MemoryTest.cpp tests/ByteAccessTest.cpp tests/WifiProfileTest.cpp
                             ${PROJECT_SOURCE_DIR}/src/ui/opcua/util/WifiProfile.cpp
        )
        target_link_libraries(opcua-unit-tests PRIVATE proto::ui::opcua_memory GTest::gtest_main)
        target_link_libraries(opcua-unit-tests PRIVATE opcua_byte_access)
        add_test(NAME opcua.memory COMMAND opcua-unit-tests)
        add_library(opcua_netx_test_adapter STATIC ${PROJECT_SOURCE_DIR}/src/ui/opcua/transport/NetX.c)
        target_include_directories(
            opcua_netx_test_adapter PRIVATE tests/fakes ${PROJECT_SOURCE_DIR}/external/open62541/arch/common
                                            ${PROJECT_SOURCE_DIR}/external/open62541/deps
        )
        target_link_libraries(opcua_netx_test_adapter PUBLIC open62541::open62541)
        add_executable(opcua-netx-tests tests/NetXTest.cpp)
        target_include_directories(opcua-netx-tests PRIVATE tests/fakes)
        target_link_libraries(
            opcua-netx-tests PRIVATE opcua_netx_test_adapter proto::ui::opcua_memory GTest::gtest_main
        )
        add_test(NAME opcua.netx-lifecycle COMMAND opcua-netx-tests)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_test(NAME opcua.workflow
                 COMMAND ${Python3_EXECUTABLE} -m pytest -q ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_server.py
                         ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_tcp.py --server=$<TARGET_FILE:opcua-sample>
        )
        set_tests_properties(opcua.workflow PROPERTIES TIMEOUT 120)
    endif()
endif()
