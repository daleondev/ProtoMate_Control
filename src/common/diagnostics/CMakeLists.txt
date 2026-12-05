add_library(proto_common_diagnostics INTERFACE)
add_library(proto::common::diagnostics ALIAS proto_common_diagnostics)

target_sources(proto_common_diagnostics INTERFACE Profiling.hpp Profiling.cpp Memory.hpp Memory.cpp)

target_link_libraries(proto_common_diagnostics INTERFACE runtime::threadx)

target_sources(proto_common_diagnostics INTERFACE LogRecord.hpp LogRecord.cpp)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
    execute_process(
        COMMAND git rev-parse --short=16 HEAD
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE report_revision
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
endif()
target_compile_definitions(proto_common_diagnostics INTERFACE PROTOMATE_LOG_BUILD_ID="sim-${report_revision}")
