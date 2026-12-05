add_subdirectory(linux)

add_library(proto_ui_cli INTERFACE)
add_library(proto::ui::cli ALIAS proto_ui_cli)

set(layout_file "${PROJECT_SOURCE_DIR}/scripts/console_layout.json")
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS "${layout_file}"
)
file(READ "${layout_file}" layout)
foreach(
    key IN
    ITEMS prompt
          status_live
          status_history
          too_small
          minimum_rows
          minimum_columns
          reserved_rows
          scrollback
          wheel_lines
          tab_width
          max_line_bytes
)
    string(JSON ${key} GET "${layout}" ${key})
endforeach()
configure_file(ConsoleLayout.hpp.in generated/ConsoleLayout.hpp @ONLY)
target_include_directories(proto_ui_cli INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")

target_sources(
    proto_ui_cli
    INTERFACE Console.hpp
              Console.cpp
              Parser.hpp
              Parser.cpp
              filesystem.hpp
              FileStream.hpp
              FileStream.cpp
              utilities.hpp
              utilities.cpp
              display.hpp
              display.cpp
              profiling.hpp
              profiling.cpp
              network.hpp
              network.cpp
              reports.hpp
              reports.cpp
              state.hpp
              state.cpp
              motor.hpp
              motor.cpp
              motion.hpp
              motion.cpp
              robot.cpp
)

target_compile_definitions(proto_ui_cli INTERFACE PROTOMATE_CLI_FILEX=$<BOOL:${RUNTIME_FILESYSTEM}>)
if(RUNTIME_FILESYSTEM)
    target_sources(proto_ui_cli INTERFACE filesystem.cpp)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(proto_ui_cli INTERFACE runtime::filex_filesystem)
    endif()
else()
    target_sources(proto_ui_cli INTERFACE filesystem_unavailable.cpp)
endif()

target_link_libraries(proto_ui_cli INTERFACE pneumo::meta runtime::runtime platform::hal proto::ui::cli::linux)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND BUILD_TESTING)
    add_subdirectory(tests)
endif()
