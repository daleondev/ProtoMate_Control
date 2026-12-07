if(NOT STM32_CORE STREQUAL "CM7")
    message(FATAL_ERROR "GIGA Wi-Fi belongs to M7")
endif()
set(NX_USER_FILE
    ${CMAKE_CURRENT_SOURCE_DIR}/nx_user.h
    CACHE FILEPATH "" FORCE
)
set(NXD_ENABLE_FILE_SERVERS
    OFF
    CACHE BOOL "" FORCE
)
set(NXD_ENABLE_BSD
    OFF
    CACHE BOOL "" FORCE
)
add_subdirectory(${PROJECT_SOURCE_DIR}/external/netxduo ${PROJECT_BINARY_DIR}/netxduo EXCLUDE_FROM_ALL)

set(sdk ${PROJECT_SOURCE_DIR}/external/infineon-stm32/Middlewares/Third_Party)
set(whd ${sdk}/wifi-host-driver/COMPONENT_WIFI5)
set(pal ${sdk}/pal)
# WHD initially exposes the ROM image, then the board supplies its per-device copy.
set(whd_resources ${whd}/resources/resource_imp/whd_resources.c)
set(whd_patch ${CMAKE_CURRENT_SOURCE_DIR}/giga/whd_resources.patch)
set(whd_adapted ${CMAKE_CURRENT_BINARY_DIR}/whd_resources.c)
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS ${whd_resources} ${whd_patch}
)
execute_process(
    COMMAND patch --silent --output=- ${whd_resources} ${whd_patch} OUTPUT_VARIABLE whd_content COMMAND_ERROR_IS_FATAL
                                                                                    ANY
)
file(
    GENERATE
    OUTPUT ${whd_adapted}
    CONTENT "${whd_content}"
)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(sdio_source ${pal}/targets/TARGET_STM32/Src/stm32_cyhal_sdio.c)
set(sdio_adapted ${CMAKE_CURRENT_BINARY_DIR}/stm32_cyhal_sdio.c)
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/network/prepare_sdio.py ${sdio_source} ${sdio_adapted}
            COMMAND_ERROR_IS_FATAL ANY
)
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS ${sdio_source} ${PROJECT_SOURCE_DIR}/scripts/network/prepare_sdio.py
)
set(netx_source ${sdk}/netxduo-network-interface-integration/source/cy_netxduo.c)
set(netx_adapted ${CMAKE_CURRENT_BINARY_DIR}/cy_netxduo.c)
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/network/prepare_netx.py ${netx_source} ${netx_adapted}
            COMMAND_ERROR_IS_FATAL ANY
)
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS ${netx_source} ${PROJECT_SOURCE_DIR}/scripts/network/prepare_netx.py
)
# WCM hands the initialized BSS to this board hook immediately before beaconing.
set_property(
    SOURCE ${sdk}/wifi-connection-manager/source/cy_wcm.c
    APPEND
    PROPERTY COMPILE_DEFINITIONS whd_wifi_start_ap=wifi_start_wpa2_bss
)
file(GLOB whd_sources CONFIGURE_DEPENDS ${whd}/src/*.c)
add_library(
    platform_wifi_vendor STATIC
    ${whd_sources}
    ${whd}/src/bus_protocols/whd_bus.c
    ${whd}/src/bus_protocols/whd_bus_common.c
    ${whd}/src/bus_protocols/whd_bus_sdio_protocol.c
    ${whd_adapted}
    ${whd}/resources/firmware/COMPONENT_4343W/4343WA1_bin.c
    ${whd}/resources/clm/COMPONENT_4343W/COMPONENT_MURATA-1DX/4343WA1_clm_blob.c
    ${sdk}/whd-bsp-integration/cybsp_wifi.c
    ${sdk}/whd-bsp-integration/COMPONENT_NETXDUO/cy_network_buffer_netxduo.c
    ${netx_adapted}
    ${sdk}/wifi-connection-manager/source/cy_wcm.c
    ${sdk}/connectivity-utilities/cy_log/cy_log.c
    ${sdk}/connectivity-utilities/cy_string/cy_string_utils.c
    ${sdk}/connectivity-utilities/linked_list/cy_linked_list.c
    ${sdk}/connectivity-utilities/network/cy_nw_helper_common.c
    ${sdk}/connectivity-utilities/network/COMPONENT_NETXDUO/cy_nw_helper.c
    ${pal}/common/Src/cyhal_system.c
    ${sdio_adapted}
    ${pal}/targets/TARGET_STM32/Src/stm32_cyhal_gpio.c
    ${pal}/targets/TARGET_STM32/Src/stm32_cyhal_trng.c
    ${pal}/abstraction-rtos/source/COMPONENT_THREADX/cyabs_rtos_threadx.c
    ${pal}/abstraction-rtos/source/cy_worker_thread.c
    ${PROJECT_SOURCE_DIR}/external/stm32h7xx-hal-driver/Src/stm32h7xx_hal_sd.c
    ${PROJECT_SOURCE_DIR}/external/stm32h7xx-hal-driver/Src/stm32h7xx_ll_sdmmc.c
)
target_include_directories(
    platform_wifi_vendor
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/giga
           ${pal}/hal/include
           ${pal}/core-lib/include
           ${pal}/common/Inc
           ${pal}/targets/TARGET_STM32/Inc
           ${pal}/abstraction-rtos/include
           ${pal}/abstraction-rtos/include/COMPONENT_THREADX
           ${whd}/inc
           ${whd}/src
           ${whd}/src/include
           ${whd}/src/bus_protocols
           ${whd}/resources/resource_imp
           ${whd}/resources/firmware/COMPONENT_4343W
           ${whd}/resources/clm/COMPONENT_4343W/COMPONENT_MURATA-1DX
           ${whd}/resources/nvram/COMPONENT_4343W/COMPONENT_MURATA-1DX
           ${sdk}/whd-bsp-integration
           ${sdk}/whd-bsp-integration/COMPONENT_NETXDUO
           ${sdk}/netxduo-network-interface-integration/include
           ${sdk}/wifi-connection-manager/include
           ${sdk}/wifi-connection-manager/source
           ${sdk}/wifi-connection-manager/source/COMPONENT_4343W
           ${sdk}/connectivity-utilities
           ${sdk}/connectivity-utilities/cy_log
           ${sdk}/connectivity-utilities/cy_string
           ${sdk}/connectivity-utilities/linked_list
           ${sdk}/connectivity-utilities/network
           $<TARGET_PROPERTY:platform,INTERFACE_INCLUDE_DIRECTORIES>
)
target_compile_definitions(
    platform_wifi_vendor
    PUBLIC $<TARGET_PROPERTY:platform,INTERFACE_COMPILE_DEFINITIONS>
           COMPONENT_WIFI5
           COMPONENT_4343W
           COMPONENT_MURATA_1DX
           COMPONENT_WIFI_INTERFACE_SDIO
           COMPONENT_THREADX
           COMPONENT_NETXDUO
           NETXDUO_ENABLED
           THREADX_ENABLED
           CY_RTOS_AWARE
           CY_USING_HAL
           HAL_SD_MODULE_ENABLED
           WHD_DYNAMIC_NVRAM
           CY_WIFI_HOST_WAKE_SW_FORCE=0
           CY_WIFI_COUNTRY=WHD_COUNTRY_GERMANY
           TX_PACKET_POOL_SIZE=12
           RX_PACKET_POOL_SIZE=12
           CY_WIFI_THREAD_STACK_SIZE=6144
           CY_WIFI_THREAD_PRIORITY=9
)
set_property(TARGET platform_wifi_vendor PROPERTY COMPILE_OPTIONS -Os -ffunction-sections -fdata-sections)
target_link_libraries(platform_wifi_vendor PUBLIC netxduo threadx)
add_library(platform_network_memory STATIC Memory.c ByteAccess.c)
target_include_directories(platform_network_memory PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(platform_network_memory PRIVATE threadx)
target_compile_options(platform_network_memory PRIVATE -Wall -Wextra -Wpedantic -mno-unaligned-access)
target_link_libraries(platform_wifi_vendor PRIVATE platform_network_memory)
target_compile_definitions(platform_wifi_vendor PRIVATE NETWORK_ALLOCATOR_OVERRIDE NETWORK_BYTE_ACCESS_OVERRIDE)
target_compile_options(
    platform_wifi_vendor
    PRIVATE -mno-unaligned-access
            "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/Memory.h -include ${CMAKE_CURRENT_SOURCE_DIR}/ByteAccess.h"
)
target_compile_definitions(netxduo PRIVATE NETWORK_BYTE_ACCESS_OVERRIDE)
target_compile_options(netxduo PRIVATE -mno-unaligned-access -include ${CMAKE_CURRENT_SOURCE_DIR}/ByteAccess.h)
target_link_libraries(netxduo PRIVATE platform_network_memory)
add_library(platform_network STATIC giga/Board.c Wifi.c)
add_library(platform::network ALIAS platform_network)
target_include_directories(platform_network PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(platform_network PUBLIC platform_wifi_vendor platform_network_memory)
target_compile_options(platform_network PRIVATE -Wall -Wextra -Wpedantic)
