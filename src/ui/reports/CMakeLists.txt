add_library(proto_ui_reports INTERFACE)
add_library(proto::ui::reports ALIAS proto_ui_reports)
target_sources(proto_ui_reports INTERFACE Archive.hpp Archive.cpp storage.hpp storage.cpp)
target_link_libraries(proto_ui_reports INTERFACE runtime::runtime glaze::glaze)
target_compile_definitions(proto_ui_reports INTERFACE PROTOMATE_REPORT_FILEX=$<BOOL:${RUNTIME_FILESYSTEM}>)

if(TARGET runtime::filex_filesystem)
    target_link_libraries(proto_ui_reports INTERFACE runtime::filex_filesystem)
endif()
