add_library(runtime_libc STATIC)
add_library(runtime::libc ALIAS runtime_libc)

target_sources(runtime_libc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/libc.c wall_clock.cpp)
if(RUNTIME_FILESYSTEM)
    target_sources(runtime_libc PRIVATE filesystem.cpp)
    if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
        target_sources(runtime_libc PRIVATE stm32/storage_media.cpp)
        if(STM32_CORE STREQUAL "CM7")
            target_sources(runtime_libc PRIVATE stm32/InternalFlash.cpp storage/FlashJournal.cpp)
        endif()
    else()
        target_sources(runtime_libc PRIVATE storage_media.cpp)
    endif()
    target_link_libraries(runtime_libc PUBLIC filex levelx)
endif()

target_link_libraries(
    runtime_libc
    PRIVATE platform::hal
    PUBLIC threadx project_compiler_settings
)

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    target_sources(runtime_libc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cpu_clock.c entropy.cpp)
    target_link_options(runtime_libc INTERFACE LINKER:--undefined=_getentropy LINKER:--undefined=_gettimeofday)
    target_include_directories(runtime_libc BEFORE PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
else()
    target_link_options(runtime_libc INTERFACE LINKER:--wrap=timespec_get)
endif()

target_include_directories(runtime_libc PUBLIC ${PROJECT_SOURCE_DIR}/platform/runtime)

target_compile_features(runtime_libc PUBLIC c_std_11)

target_compile_definitions(runtime_libc PRIVATE RUNTIME_STORAGE_REQUIRED=$<BOOL:${RUNTIME_STORAGE_REQUIRED}>)

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    # Runtime hook providers and the FileX-backed syscall adapter have no
    # ordinary application references. Keep both archive members in the link.
    target_link_options(runtime_libc INTERFACE LINKER:--undefined=runtime_libc_initialize)
    if(RUNTIME_FILESYSTEM)
        target_link_options(runtime_libc INTERFACE LINKER:--undefined=runtime_filex_initialize)
    endif()
endif()
