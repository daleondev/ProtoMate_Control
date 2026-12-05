add_library(hal_core STATIC)
add_library(hal::core ALIAS hal_core)

target_sources(hal_core PRIVATE core.hpp core.cpp Catalog.hpp)
target_link_libraries(hal_core PUBLIC hal::board)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Put the selected factories directly in each child image. Other tools link
    # the Host implementation from the normal hal_core archive.
    foreach(core IN ITEMS M4 M7)
        add_library(hal_core_${core} OBJECT core.cpp)
        target_compile_definitions(hal_core_${core} PRIVATE PROTOMATE_SIMULATED_CORE=${core})
        # These objects live in the ThreadX executable, including inline
        # standard-library functions instantiated by device factory headers.
        target_link_libraries(hal_core_${core} PRIVATE hal::board runtime::cxx_abi)
    endforeach()
endif()
