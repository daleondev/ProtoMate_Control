# Adapt the pinned header in the build tree. Existing sink implementations keep
# their byte-output API and have an empty default record observer.
set(log_source "${PROJECT_SOURCE_DIR}/external/pneumo/include/pneumo/logging.hpp")
set(log_patch "${PROJECT_SOURCE_DIR}/cmake/pneumo-log-record.patch")
set(log_overlay "${PROJECT_BINARY_DIR}/pneumo-log-record/include")
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS "${log_source}" "${log_patch}"
)
file(SHA256 "${log_source}" log_source_hash)
if(NOT log_source_hash STREQUAL "1a3b13df6bebf97cd4d91a4169a51c563b3ac90a47f176634f2388ed35ddb3a8")
    message(FATAL_ERROR "Review the Pneumo log record observer for the new dependency revision")
endif()
find_program(PROTOMATE_PATCH_EXECUTABLE NAMES patch REQUIRED)
file(MAKE_DIRECTORY "${log_overlay}/pneumo")
execute_process(
    COMMAND "${PROTOMATE_PATCH_EXECUTABLE}" --batch --fuzz=0 --silent --output "${log_overlay}/logging.tmp"
            "${log_source}" "${log_patch}" COMMAND_ERROR_IS_FATAL ANY
)
file(SHA256 "${log_overlay}/logging.tmp" log_patched_hash)
if(NOT log_patched_hash STREQUAL "5d5c9a4b1e81d2b737842cee8b2cc747e7f3c87246ce2075a3c2c54aa7dae88e")
    message(FATAL_ERROR "Unexpected patched Pneumo log record header")
endif()
configure_file("${log_overlay}/logging.tmp" "${log_overlay}/pneumo/logging.hpp" COPYONLY)
# Upstream's umbrella uses relative includes. Qualify those paths in its
# build-tree copy to select the observer and reuse the original sibling headers.
set(umbrella "${PROJECT_SOURCE_DIR}/external/pneumo/include/pneumo/pneumo.hpp")
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS "${umbrella}"
)
file(READ "${umbrella}" umbrella_contents)
string(REPLACE "#include \"" "#include \"pneumo/" umbrella_contents "${umbrella_contents}")
file(CONFIGURE OUTPUT "${log_overlay}/pneumo/pneumo.hpp" CONTENT "${umbrella_contents}" @ONLY)
foreach(
    target IN
    ITEMS pneumo_common
          pneumo_meta
          pneumo_formatting
          pneumo_logging
          pneumo_messaging
          pneumo_coroutines
          pneumo_units
          pneumo
)
    target_include_directories(${target} BEFORE INTERFACE "${log_overlay}")
endforeach()
