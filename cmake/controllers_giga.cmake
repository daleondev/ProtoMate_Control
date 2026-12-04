# Reuse the standalone presets and their output directories. Each core keeps
# its own architecture flags, generated headers, libraries and linker layout.
if(NOT CMAKE_BUILD_TYPE MATCHES "^(Debug|Release)$")
    message(FATAL_ERROR "Use giga-debug or giga-release for the combined build")
endif()
string(TOLOWER "${CMAKE_BUILD_TYPE}" configuration)

foreach(role io ui)
    set(preset giga-${role}-${configuration})
    if(GIGA_STEP_BENCH)
        set(preset giga-${role}-bench-debug)
    endif()
    if(GIGA_MOTION_BENCH)
        set(preset giga-${role}-motion-bench-${configuration})
    endif()
    if(GIGA_MOTION_API_TEST)
        set(preset giga-${role}-motion-api-${configuration})
    endif()
    if(PROTOMATE_PROFILING)
        set(preset giga-${role}-profile)
    endif()
    if(PROTOMATE_OPCUA_SAMPLE)
        set(preset giga-${role}-opcua-${configuration})
    endif()
    set(core_options)
    if(role STREQUAL "io")
        list(APPEND core_options -DGIGA_M4_SDRAM_CODE=${GIGA_M4_SDRAM_CODE})
    endif()
    add_custom_target(
        ${role}-controller
        COMMAND ${CMAKE_COMMAND} --preset ${preset} ${core_options}
        COMMAND ${CMAKE_COMMAND} --build --preset ${preset}
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "Building ${role} controller (${CMAKE_BUILD_TYPE})"
        USES_TERMINAL VERBATIM
    )
endforeach()

# Always invoke the inner builds so source changes and their memory reports
# are handled even when the orchestration project itself has not changed.
add_custom_target(controllers ALL COMMENT "Building both GIGA controller cores")
add_dependencies(controllers io-controller ui-controller)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(io_build giga-io-${configuration})
set(ui_build giga-ui-${configuration})
if(GIGA_STEP_BENCH)
    set(io_build giga-io-bench-debug)
    set(ui_build giga-ui-bench-debug)
endif()
if(GIGA_MOTION_BENCH)
    set(io_build giga-io-motion-bench-${configuration})
    set(ui_build giga-ui-motion-bench-${configuration})
endif()
if(GIGA_MOTION_API_TEST)
    set(io_build giga-io-motion-api-${configuration})
    set(ui_build giga-ui-motion-api-${configuration})
endif()
if(PROTOMATE_PROFILING)
    set(io_build giga-io-profile)
    set(ui_build giga-ui-profile)
endif()
if(PROTOMATE_OPCUA_SAMPLE)
    set(io_build giga-io-opcua-${configuration})
    set(ui_build giga-ui-opcua-${configuration})
endif()
file(
    GENERATE
    OUTPUT ${PROJECT_BINARY_DIR}/firmware-paths.json
    CONTENT "{\"io\":\"${PROJECT_SOURCE_DIR}/build/${io_build}\",\"ui\":\"${PROJECT_SOURCE_DIR}/build/${ui_build}\"}\n"
)
add_custom_target(
    images ALL
    COMMAND
        ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/giga_images.py --m4
        ${PROJECT_SOURCE_DIR}/build/${io_build}/io-controller.elf --m7
        ${PROJECT_SOURCE_DIR}/build/${ui_build}/ui-controller.elf --output ${PROJECT_BINARY_DIR}/images
    DEPENDS controllers
    VERBATIM
    COMMENT "Packaging the matched M4 and M7 images"
)
add_custom_target(
    flash
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/giga_program.py flash --build ${PROJECT_BINARY_DIR}
    DEPENDS images
    USES_TERMINAL VERBATIM
    COMMENT "Programming the GIGA controller image pair"
)
