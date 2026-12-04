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

if(NOT DEFINED PROTOMATE_CONTROLLER_TARGET)
    set(PROTOMATE_CONTROLLER_TARGET ${PROJECT_NAME})
endif()

# Link the platform runtime and startup code into the executable.
function(runtime_attach target_name)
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
        if(NOT "${target_name}" STREQUAL "${PROTOMATE_CONTROLLER_TARGET}")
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

runtime_attach(${PROTOMATE_CONTROLLER_TARGET})

if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(tests)
endif()
