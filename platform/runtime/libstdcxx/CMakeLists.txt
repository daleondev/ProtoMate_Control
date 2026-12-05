add_library(runtime_libstdcxx STATIC)
add_library(runtime::libstdcxx ALIAS runtime_libstdcxx)

# The vendored filesystem and atomic sources are identical in GCC 16.1
# and 16.2, so both toolchains use the same source snapshot.
set(RUNTIME_LIBSTDCXX_VENDOR_DIR ${CMAKE_CURRENT_SOURCE_DIR}/vendor/gcc-16)

target_sources(
    runtime_libstdcxx
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/atomic.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/backend.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/clock.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/SteadyClock.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/condition_variable.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/cxx_guard.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/future.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/once.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/random.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/sleep.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/terminate.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/thread.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/thread_exit.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/tls.cpp
)

if(CMAKE_SYSTEM_NAME STREQUAL "Generic" AND RUNTIME_FILESYSTEM)
    target_sources(runtime_libstdcxx PRIVATE filex_operations.cpp ${RUNTIME_LIBSTDCXX_VENDOR_DIR}/c++17/fs_dir.cc)
endif()

# Controller services opt into FileX-backed standard streams and filesystem operations.
# Keep their definitions private so native shared libraries retain host I/O.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND RUNTIME_FILESYSTEM)
    add_library(
        runtime_filex_filesystem STATIC filex_operations.cpp linux/file_streams.cpp
                                        ${RUNTIME_LIBSTDCXX_VENDOR_DIR}/c++17/fs_dir.cc
    )
    add_library(runtime::filex_filesystem ALIAS runtime_filex_filesystem)
    target_include_directories(runtime_filex_filesystem BEFORE PRIVATE ${RUNTIME_LIBSTDCXX_VENDOR_DIR})
    set_source_files_properties(
        ${RUNTIME_LIBSTDCXX_VENDOR_DIR}/c++17/fs_dir.cc
        PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/linux/filex_bindings.hpp"
    )
    target_link_libraries(runtime_filex_filesystem PRIVATE runtime::cxx_abi runtime::libc project_compiler_settings)
    target_link_options(
        runtime_filex_filesystem INTERFACE "LINKER:--exclude-libs,$<TARGET_FILE_NAME:runtime_filex_filesystem>"
    )
endif()

# GCC 16 moved atomic wait/notify helpers out of the headers. Build the
# matching implementation against this runtime's gthreads port: the Arm
# archive omits it, while the Linux library's copy uses pthreads directly.
target_sources(runtime_libstdcxx PRIVATE ${RUNTIME_LIBSTDCXX_VENDOR_DIR}/c++20/atomic.cc)

target_include_directories(
    runtime_libstdcxx BEFORE PUBLIC $<$<STREQUAL:${CMAKE_SYSTEM_NAME},Generic>:${RUNTIME_LIBSTDCXX_VENDOR_DIR}>
)

target_link_libraries(
    runtime_libstdcxx
    PRIVATE platform::hal runtime::threadx
    PUBLIC runtime::cxx_abi runtime::libc threadx project_compiler_settings
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(runtime_libstdcxx PRIVATE LinuxAllocator.cpp)
    set(size_abi "m")
    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(size_abi "j")
    endif()
    set(allocation_symbols
        malloc
        calloc
        realloc
        free
        aligned_alloc
        posix_memalign
        mallinfo2
    )
    foreach(op IN ITEMS "_Znw${size_abi}" "_Zna${size_abi}" _ZdlPv _ZdaPv)
        list(APPEND allocation_symbols "${op}" "${op}RKSt9nothrow_t" "${op}St11align_val_t"
             "${op}St11align_val_tRKSt9nothrow_t"
        )
    endforeach()
    foreach(op IN ITEMS _ZdlPv _ZdaPv)
        list(APPEND allocation_symbols "${op}${size_abi}" "${op}${size_abi}St11align_val_t")
    endforeach()
    foreach(symbol IN LISTS allocation_symbols)
        target_link_options(runtime_libstdcxx INTERFACE "LINKER:--wrap=${symbol}")
    endforeach()
    # GCC emits libatomic calls for std::atomic<T> objects that are wider
    # than the host's native lock-free operations.
    target_link_libraries(runtime_libstdcxx PUBLIC atomic)
    # These replacements belong to ThreadX application objects. Exporting them
    # interposes on native shared libraries (e.g. Mesa/LLVM's __cxa_guard_acquire
    # during SDL presentation), causing native threads to enter ThreadX.
    # Local application references still resolve to this archive normally.
    target_link_options(runtime_libstdcxx INTERFACE "LINKER:--exclude-libs,$<TARGET_FILE_NAME:runtime_libstdcxx>")
endif()

# Keep the automatic runtime hook and the replacement guard ABI in the final
# link even when no ordinary C++ reference pulls their archive members first.
target_link_options(
    runtime_libstdcxx INTERFACE LINKER:--undefined=__cxa_guard_acquire
    LINKER:--undefined=runtime_install_terminate_handler LINKER:--undefined=runtime_libstdcxx_initialize
)

if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    # Avoid unoptimized STL instantiations exhausting a core's 1 MiB bank once
    # the motor services/actions are linked. Preserve Debug symbols and stepping.
    target_compile_options(runtime_libstdcxx PRIVATE $<$<CONFIG:Debug>:-Og>)
    target_link_options(
        runtime_libstdcxx INTERFACE LINKER:--undefined=__aeabi_read_tp LINKER:--undefined=__cxa_get_globals
        LINKER:--undefined=__cxa_thread_atexit
    )
endif()
