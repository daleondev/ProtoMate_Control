set(opcua_scripts ${PROJECT_SOURCE_DIR}/scripts/opcua)
set(opcua_standard_metadata ${CMAKE_CURRENT_BINARY_DIR}/generated/StandardMetadata.inc)
add_custom_command(
    OUTPUT ${opcua_standard_metadata} ${CMAKE_CURRENT_BINARY_DIR}/generated/StandardIds.hpp
    COMMAND
        ${Python3_EXECUTABLE} ${opcua_scripts}/generate_standard_metadata.py
        ${PROJECT_SOURCE_DIR}/external/open62541/deps/ua-nodeset/Schema/Opc.Ua.NodeSet2.xml ${opcua_standard_metadata}
    DEPENDS ${opcua_scripts}/generate_standard_metadata.py
            ${PROJECT_SOURCE_DIR}/external/open62541/deps/ua-nodeset/Schema/Opc.Ua.NodeSet2.xml
    VERBATIM
    COMMENT "Generating OPC UA standard metadata and node identifiers"
)
add_custom_target(
    opcua-standard-metadata
    DEPENDS ${opcua_standard_metadata}
    COMMENT "Preparing OPC UA standard metadata"
)
add_library(proto_opcua_schema STATIC schema/Standard.cpp ${opcua_standard_metadata})
target_include_directories(proto_opcua_schema PUBLIC ${PROJECT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(proto_opcua_schema PUBLIC open62541::open62541)

add_library(proto_ui_opcua_memory STATIC util/Memory.c util/Memory.h)
add_library(proto::ui::opcua_memory ALIAS proto_ui_opcua_memory)
set_target_properties(
    proto_ui_opcua_memory
    PROPERTIES C_STANDARD 11
               C_STANDARD_REQUIRED YES
               C_EXTENSIONS NO
)
target_include_directories(proto_ui_opcua_memory PUBLIC ${PROJECT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/transport)
target_link_libraries(proto_ui_opcua_memory PUBLIC open62541::open62541)
target_compile_options(proto_ui_opcua_memory PRIVATE -Wall -Wextra -Wpedantic)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(proto_ui_opcua_posix STATIC transport/Posix.c)
    target_link_libraries(proto_ui_opcua_posix PUBLIC open62541::open62541)
endif()

if(NOT PROTOMATE_OPCUA_SAMPLE)
    add_library(
        proto_ui_opcua_runtime STATIC
        Server.cpp
        Server.hpp
        Network.cpp
        Network.hpp
        util/Storage.cpp
        util/Storage.hpp
        util/WifiProfile.cpp
        util/WifiProfile.hpp
        catalog/Model.cpp
        catalog/Model.hpp
        catalog/Runtime.cpp
        catalog/Runtime.hpp
        catalog/TelemetryQuality.hpp
        catalog/Annotations.hpp
        catalog/EngineeringUnits.hpp
        catalog/Schema.hpp
        catalog/Call.cpp
        catalog/Call.hpp
        catalog/MotionTuning.hpp
        catalog/Methods.cpp
        catalog/Methods.hpp
        catalog/Records.hpp
        catalog/Wire.hpp
        Limits.hpp
        catalog/Contract.hpp
        catalog/Metadata.hpp
        catalog/Quantity.hpp
        catalog/Requests.hpp
        catalog/Values.hpp
        catalog/ValueShape.hpp
        catalog/modules/Axes.hpp
        catalog/modules/Capabilities.hpp
        catalog/modules/Diagnostics.hpp
        catalog/modules/IO.hpp
        catalog/modules/Jobs.hpp
        catalog/modules/Messages.hpp
        catalog/modules/Motors.hpp
        catalog/modules/Planning.hpp
        catalog/modules/Robot.hpp
        catalog/modules/Settings.hpp
        catalog/modules/System.hpp
        util/Utf8.hpp
        schema/TypeDefinition.h
    )
    set(PROTOMATE_OPCUA_HOST_MEASURE_BYTES
        ""
        CACHE STRING "Host-only arena characterization; empty preserves qualified limits"
    )
    target_compile_definitions(proto_ui_opcua_runtime PRIVATE PROTOMATE_NETWORK_STORAGE=$<BOOL:${RUNTIME_FILESYSTEM}>)
    if(PROTOMATE_OPCUA_HOST_MEASURE_BYTES)
        if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
            message(FATAL_ERROR "OPC UA memory characterization override is host-only")
        endif()
        target_compile_definitions(
            proto_ui_opcua_runtime PRIVATE PROTOMATE_OPCUA_HOST_MEASURE_BYTES=${PROTOMATE_OPCUA_HOST_MEASURE_BYTES}
        )
    endif()
    target_include_directories(proto_ui_opcua_runtime PUBLIC ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/platform)
    target_include_directories(proto_ui_opcua_runtime PRIVATE ${PROJECT_SOURCE_DIR}/external/open62541/deps)
    target_link_libraries(
        proto_ui_opcua_runtime
        PUBLIC proto::ui::opcua_memory proto_opcua_schema runtime::runtime
        PRIVATE pneumo::meta pneumo::coroutines pneumo::messaging project_compiler_settings
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
        target_link_libraries(proto_ui_opcua_runtime PRIVATE proto_ui_opcua_netx platform::network)
        target_compile_options(proto_ui_opcua_runtime PRIVATE -mno-unaligned-access)
        target_compile_definitions(
            proto_ui_opcua_runtime PRIVATE $<TARGET_PROPERTY:platform,INTERFACE_COMPILE_DEFINITIONS>
        )
        target_include_directories(
            proto_ui_opcua_runtime PRIVATE $<TARGET_PROPERTY:platform,INTERFACE_INCLUDE_DIRECTORIES>
        )
    else()
        target_link_libraries(proto_ui_opcua_runtime PRIVATE proto_ui_opcua_posix)
        if(TARGET runtime::filex_filesystem)
            target_link_libraries(proto_ui_opcua_runtime PRIVATE runtime::filex_filesystem)
        endif()
    endif()
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    add_library(proto_ui_opcua_netx STATIC transport/NetX.c transport/NetX.h transport/clock.cpp)
    set_target_properties(
        proto_ui_opcua_netx
        PROPERTIES C_STANDARD 11
                   C_STANDARD_REQUIRED YES
                   C_EXTENSIONS NO
                   CXX_STANDARD 26
                   CXX_STANDARD_REQUIRED YES
    )
    target_include_directories(
        proto_ui_opcua_netx
        PRIVATE ${PROJECT_SOURCE_DIR}/external/open62541/arch/common ${PROJECT_SOURCE_DIR}/external/open62541/deps
                $<TARGET_PROPERTY:platform,INTERFACE_INCLUDE_DIRECTORIES>
    )
    target_link_libraries(proto_ui_opcua_netx PUBLIC open62541::open62541 platform::network)
    target_link_libraries(proto_ui_opcua_netx PRIVATE project_compiler_settings runtime::cxx_abi)
    if(PROTOMATE_OPCUA_SAMPLE)
        target_compile_definitions(proto_ui_opcua_netx PRIVATE PROTOMATE_OPCUA_SAMPLE=1)
    endif()
    foreach(target proto_ui_opcua_netx proto_ui_opcua_memory)
        target_link_libraries(${target} PRIVATE platform_network_memory)
        target_compile_options(
            ${target} PRIVATE -mno-unaligned-access
                              "$<$<COMPILE_LANGUAGE:C>:-include;${PROJECT_SOURCE_DIR}/platform/network/ByteAccess.h>"
        )
        target_compile_definitions(${target} PRIVATE $<$<COMPILE_LANGUAGE:C>:NETWORK_BYTE_ACCESS_OVERRIDE>)
    endforeach()
endif()

add_library(proto_ui_opcua INTERFACE)
add_library(proto::ui::opcua ALIAS proto_ui_opcua)
target_link_libraries(proto_ui_opcua INTERFACE proto::ui::opcua_memory)
if(TARGET proto_ui_opcua_runtime)
    target_link_libraries(proto_ui_opcua INTERFACE proto_ui_opcua_runtime)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    target_link_libraries(proto_ui_opcua INTERFACE proto_ui_opcua_netx)
else()
    target_link_libraries(proto_ui_opcua INTERFACE proto_ui_opcua_posix)
endif()

if(BUILD_TESTING
   AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
   AND NOT PROTOMATE_OPCUA_SAMPLE
)
    add_executable(opcua-model-manifest catalog/Manifest.cpp)
    target_include_directories(opcua-model-manifest PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(opcua-model-manifest PRIVATE proto_opcua_schema pneumo::meta project_compiler_settings)
    runtime_attach(opcua-model-manifest)
    target_compile_definitions(opcua-model-manifest PRIVATE RUNTIME_APPLICATION_THREAD_STACK_SIZE=65536U)
    set(opcua_interface_dir ${CMAKE_CURRENT_BINARY_DIR}/interface)
    add_custom_command(
        OUTPUT ${opcua_interface_dir}/interface.json ${opcua_interface_dir}/nodes.md
               ${opcua_interface_dir}/ProtoMate.NodeSet2.xml
        COMMAND ${Python3_EXECUTABLE} ${opcua_scripts}/export.py $<TARGET_FILE:opcua-model-manifest>
                ${opcua_interface_dir}
        DEPENDS opcua-model-manifest ${opcua_scripts}/export.py ${opcua_scripts}/reference.py
                ${opcua_scripts}/nodeset.py
        VERBATIM
        COMMENT "Exporting the OPC UA contract and NodeSet"
    )
    add_custom_target(
        opcua-interface
        DEPENDS ${opcua_interface_dir}/interface.json ${opcua_interface_dir}/nodes.md
                ${opcua_interface_dir}/ProtoMate.NodeSet2.xml
        COMMENT "Preparing the exported OPC UA interface"
    )
    add_executable(opcua_catalog_tests tests/wire_test.cpp tests/units_test.cpp)
    target_include_directories(opcua_catalog_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(
        opcua_catalog_tests PRIVATE proto_opcua_schema pneumo::meta GTest::gtest_main project_compiler_settings
    )
    runtime_attach(opcua_catalog_tests)
    target_compile_definitions(opcua_catalog_tests PRIVATE RUNTIME_APPLICATION_THREAD_STACK_SIZE=65536U)
    add_test(NAME opcua.catalog COMMAND opcua_catalog_tests)
    set_tests_properties(opcua.catalog PROPERTIES TIMEOUT 20)
endif()
