add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wpedantic>")

if(PROTOMATE_OPCUA_SAMPLE)
    add_subdirectory(${PROJECT_SOURCE_DIR}/examples/opcua_sample ${PROJECT_BINARY_DIR}/opcua_sample)
    return()
endif()

add_subdirectory(common)

if(GIGA_MOTION_BENCH)
    add_subdirectory(${PROJECT_SOURCE_DIR}/examples/giga_motion_bench ${PROJECT_BINARY_DIR}/motion_bench)
    return()
endif()

if(GIGA_STEP_BENCH)
    add_subdirectory(${PROJECT_SOURCE_DIR}/examples/giga_step_bench ${PROJECT_BINARY_DIR}/step_bench)
    return()
endif()

if(DEFINED STM32_CORE)
    if(STM32_CORE STREQUAL "CM4")
        set(application_role io)
    else()
        set(application_role ui)
    endif()

    add_subdirectory(${application_role})

    if(GIGA_MOTION_API_TEST)
        target_sources(
            ${PROJECT_NAME} PRIVATE ${PROJECT_SOURCE_DIR}/examples/giga_motion_api_test/${application_role}.cpp
                                    ${PROJECT_SOURCE_DIR}/examples/giga_motion_api_test/Trace.cpp
        )
        if(STM32_CORE STREQUAL "CM4")
            # Unoptimized inline helpers from the fixture can displace the RAM-resident
            # versions used by the production IRQ and feedback paths.
            set_property(
                SOURCE ${PROJECT_SOURCE_DIR}/examples/giga_motion_api_test/io.cpp TARGET_DIRECTORY ${PROJECT_NAME}
                APPEND
                PROPERTY COMPILE_OPTIONS $<$<CONFIG:Debug>:-Os>
            )
        endif()
    else()
        target_sources(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/${application_role}/main.cpp)
    endif()

    target_link_libraries(${PROJECT_NAME} PRIVATE proto::${application_role})

else()
    add_subdirectory(io)
    add_subdirectory(ui)

    target_sources(protomate_m4 PRIVATE io/main.cpp)
    target_link_libraries(protomate_m4 PRIVATE proto::io)
    target_sources(protomate_m7 PRIVATE ui/main.cpp)
    target_link_libraries(protomate_m7 PRIVATE proto::ui)
endif()

if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(tests)
endif()
