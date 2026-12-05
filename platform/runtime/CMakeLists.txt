add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wpedantic>")
option(RUNTIME_FILESYSTEM "Build FileX/LevelX filesystem support" ON)

# HAL factories and application code exchange C++ objects. On Arm, the
# toolchain otherwise defaults shared_ptr to the single-threaded policy in
# HAL and the atomic policy in the ThreadX application. Share headers and
# ABI definitions without making the lower HAL depend on runtime binaries.
add_library(runtime_cxx_abi INTERFACE)
add_library(runtime::cxx_abi ALIAS runtime_cxx_abi)
target_include_directories(
    runtime_cxx_abi BEFORE INTERFACE ${PROJECT_SOURCE_DIR}/platform ${PROJECT_SOURCE_DIR}/platform/runtime
                                     ${CMAKE_CURRENT_SOURCE_DIR}/libstdcxx/include
)
target_compile_definitions(
    runtime_cxx_abi
    INTERFACE THREADX_STD_ENABLED=1 _GLIBCXX_HAS_GTHREADS=1 _GLIBCXX_HAVE_POSIX_SEMAPHORE=1 _GLIBCXX_USE_SCHED_YIELD=1
              $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Generic>:RUNTIME_LIBSTDCXX_HAVE_TLS=1>
)
target_link_libraries(runtime_cxx_abi INTERFACE threadx)

add_library(runtime INTERFACE)
add_library(runtime::runtime ALIAS runtime)

add_subdirectory(threadx)
add_subdirectory(synchronization)
add_subdirectory(libc)
add_subdirectory(libstdcxx)

target_link_libraries(
    runtime INTERFACE platform::profiling runtime::synchronization runtime::libc runtime::libstdcxx
                      project_compiler_settings
)

add_library(runtime_threads INTERFACE)
add_library(runtime::threads ALIAS runtime_threads)
target_sources(runtime_threads INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/ThreadGroup.hpp)
target_link_libraries(runtime_threads INTERFACE runtime::runtime pneumo::meta)

# Link the platform runtime and startup code into the executable.
function(runtime_attach target_name)
    cmake_parse_arguments(ATTACH "" "SIMULATED_CORE" "" ${ARGN})
    if(NOT TARGET ${target_name})
        message(FATAL_ERROR "Unknown runtime executable target: ${target_name}")
    endif()

    target_sources(${target_name} PRIVATE ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/startup.cpp)
    if(NOT RUNTIME_FILESYSTEM)
        target_compile_definitions(${target_name} PRIVATE RUNTIME_SKIP_STORAGE_INIT)
    endif()

    target_link_libraries(${target_name} PRIVATE runtime::runtime platform::hal)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(${target_name} PRIVATE LINKER:--undefined=protomate_sim_wait_interrupt)
        if(ATTACH_SIMULATED_CORE)
            target_link_libraries(${target_name} PRIVATE hal_core_${ATTACH_SIMULATED_CORE})
            target_compile_definitions(${target_name} PRIVATE PROTOMATE_SIMULATED_CORE=${ATTACH_SIMULATED_CORE})
            if(ATTACH_SIMULATED_CORE STREQUAL "M4")
                target_compile_definitions(${target_name} PRIVATE RUNTIME_SKIP_STORAGE_INIT)
            endif()
        else()
            target_sources(
                ${target_name}
                PRIVATE ${PROJECT_SOURCE_DIR}/platform/hal/tests/fixtures/Hardware.cpp
                        ${PROJECT_SOURCE_DIR}/platform/hal/tests/fixtures/LegacyStepHardware.cpp
                        ${PROJECT_SOURCE_DIR}/platform/hal/tests/fixtures/SimulatedStepHardware.cpp
                        ${PROJECT_SOURCE_DIR}/platform/hal/tests/fixtures/Tmc2209Model.cpp
            )
        endif()
    endif()
    target_link_options(${target_name} PRIVATE LINKER:--wrap=main)
endfunction()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    runtime_attach(protomate_m4 SIMULATED_CORE M4)
    runtime_attach(protomate_m7 SIMULATED_CORE M7)
else()
    runtime_attach(${PROJECT_NAME})
endif()

if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(tests)
endif()
