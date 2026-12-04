include_guard(GLOBAL)
# Keep the pinned vendor checkout unchanged. Its desktop CMake project changes
# global configuration settings and compiles unused font/2D support.
set(tgx_root "${PROJECT_SOURCE_DIR}/external/tgx")
# An unfixed enum can only represent values up to the bit containing its highest
# enumerator. Keep the vendor enum ABI and limit bitwise complement to that range.
# Renderer3D and its consumers must see the same inline definitions.
set(tgx_source "${tgx_root}/src")
set(tgx_include "${PROJECT_BINARY_DIR}/tgx-patched")
file(GLOB tgx_headers CONFIGURE_DEPENDS "${tgx_source}/*.h" "${tgx_source}/*.inl")
list(REMOVE_ITEM tgx_headers "${tgx_source}/ShaderParams.h")
foreach(header IN LISTS tgx_headers)
    get_filename_component(name "${header}" NAME)
    configure_file("${header}" "${tgx_include}/${name}" COPYONLY)
endforeach()
configure_file("${tgx_source}/Renderer3D.cpp" "${tgx_include}/Renderer3D.cpp" COPYONLY)
set(tgx_patch "${PROJECT_SOURCE_DIR}/src/ui/gui/scene3d/patches/tgx-shader-mask.patch")
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS "${tgx_source}/ShaderParams.h" "${tgx_patch}"
)
find_program(PATCH_EXECUTABLE NAMES patch REQUIRED)
execute_process(
    COMMAND "${PATCH_EXECUTABLE}" --batch --forward --fuzz=0 --silent --output=- "${tgx_source}/ShaderParams.h"
            "${tgx_patch}" OUTPUT_VARIABLE tgx_shader COMMAND_ERROR_IS_FATAL ANY
)
file(
    GENERATE
    OUTPUT "${tgx_include}/ShaderParams.h"
    CONTENT "${tgx_shader}"
)

add_library(proto_tgx STATIC "${tgx_include}/Renderer3D.cpp")
add_library(tgx::engine ALIAS proto_tgx)
target_include_directories(proto_tgx SYSTEM PUBLIC "${tgx_include}")
set_target_properties(proto_tgx PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED YES)
target_compile_options(proto_tgx PRIVATE -w -O3 -ffunction-sections -fdata-sections)
# Use the same arithmetic paths on the MCU and host. No Arduino runtime,
# texture shader, speculative fast-math assumptions or dynamic mesh caches.
target_compile_definitions(
    proto_tgx PUBLIC TGX_USE_FAST_INV_TRICK=0 TGX_USE_FAST_SQRT_TRICK=0 TGX_USE_FAST_INV_SQRT_TRICK=0
                     TGX_USE_FMA_MATH=0 TGX_USE_FMA_MATH_MISC=0 TGX_SHADER_USE_INCREMENTAL_PIXEL_POINTERS=1
)
