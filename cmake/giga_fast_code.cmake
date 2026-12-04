# Every source listed here is compiled with symbols and optimization even in
# Debug, and its code/constants/unwind metadata are copied to instruction RAM.
set(giga_fast_sources
    platform/profiling/Recorder.c
    platform/profiling/Native.c
    platform/hal/drivers/impl/StepGenerator.cpp
    platform/hal/drivers/impl/StepOutput.cpp
    platform/hal/drivers/impl/stm32/StepHardware.cpp
    platform/hal/drivers/impl/stm32/QuadratureEncoder.cpp
    platform/hal/drivers/impl/stm32/Gpio.cpp
    platform/hal/drivers/impl/stm32/Timer.cpp
    platform/hal/drivers/impl/stm32/InterCoreChannel.cpp
    platform/hal/stm32/FaultShutdown.cpp
    platform/hal/devices/impl/IndexFeedback.cpp
    platform/hal/devices/impl/QuadratureEncoderFeedback.cpp
    platform/hal/devices/impl/Dm542tDriver.cpp
    platform/hal/devices/impl/Tmc2209Driver.cpp
    platform/hal/devices/util/DriverFaultMonitor.cpp
    src/io/motion/StepperMotor.cpp
    src/io/motion/Controller.cpp
    src/io/motion/Sequence.cpp
    src/io/motion/ProfileSchedule.cpp
    src/io/motion/Executor.cpp
    src/common/motion/Profile.cpp
    # BridgeLifecycle.cpp uses ordinary CODE RAM; construction/start/teardown do not run
    # in the steady-state transfer path. Keep dispatch and lane loops in RAM.
    src/common/icc/bridge/Bridge.cpp
    src/common/icc/bridge/ConnectionHealth.cpp
    src/common/icc/bridge/TopicBridge.cpp
    src/common/icc/bridge/ServiceBridge.cpp
    src/common/icc/bridge/ActionBridge.cpp
    src/common/icc/bridge/Frame.cpp
    src/common/icc/transport/InterCoreTransport.cpp
    platform/runtime/synchronization/Notification.cpp
    platform/runtime/libstdcxx/clock.cpp
    platform/runtime/libstdcxx/SteadyClock.cpp
    platform/runtime/libstdcxx/atomic.cpp
    platform/runtime/libstdcxx/tls.cpp
    platform/runtime/libstdcxx/backend.cpp
    platform/runtime/threadx/Support.cpp
    platform/runtime/stm32/initialize.cpp
    platform/runtime/libc/libc.c
    platform/runtime/libc/cpu_clock.c
    platform/runtime/startup.cpp
    platform/hal/stm32/hal.cpp
)
if(GIGA_STEP_BENCH)
    list(APPEND giga_fast_sources examples/giga_step_bench/IoBench.cpp)
endif()
if(GIGA_MOTION_BENCH)
    list(
        APPEND
        giga_fast_sources
        examples/giga_motion_bench/Bench.cpp
        examples/giga_motion_bench/ProfileBench.cpp
        examples/giga_motion_bench/FixedBench.cpp
        examples/giga_motion_bench/CompactExpand.cpp
        examples/giga_motion_bench/FastControl.cpp
        examples/giga_motion_bench/Pulses.cpp
    )
endif()
set(GIGA_FAST_OBJECTS "")
foreach(source IN LISTS giga_fast_sources)
    get_filename_component(name ${source} NAME)
    # Match the complete basename, both standalone and in an archive. A suffix
    # match for Bridge.cpp would also silently relocate ActionBridge.cpp, etc.
    string(APPEND GIGA_FAST_OBJECTS " */${name}.obj(.text* .rodata*) *:${name}.obj(.text* .rodata*)")
endforeach()
# RTOS wakeups and software floating-point helpers are used by ISR callbacks.
string(APPEND GIGA_FAST_OBJECTS " *libthreadx.a:*(.text* .rodata*) *libgcc.a:*(.text* .rodata*)")
# Newlib's assembly memcpy uses plain .text rather than .text.memcpy.
# Select its object explicitly so frame/buffer copies really execute from RAM.
string(APPEND GIGA_FAST_OBJECTS " *libc_a-memcpy.o(.text* .rodata*)")

string(APPEND GIGA_FAST_OBJECTS " *stm32h7xx_hal_gpio.c.obj(.text* .rodata*)")
set(giga_fast_functions
    # Only evaluation/inversion is time-critical; admission and certification use ordinary CODE.
    _ZNK6motion12ProgressPath2atEdj
    _ZNK6motion12ProgressPath8crossingEdRNS0_6CursorE
    _ZNK6motion10Polynomial2atEdj*
    memcpy
    memmove
    memcmp
    memset
    ceil
    sqrt
    cbrt
    __ieee754_sqrt
    __errno
    floor
    llround
    malloc
    free
    _malloc_r
    _free_r
    __malloc_lock
    __malloc_unlock
    # Profiled ICC wake/transfer paths. M4 has no instruction cache for QSPI;
    # these small, frequently executed paths otherwise compete with UI reads.
    _Znwj
    _ZdlPv*
    HAL_HSEM_FastTake
    HAL_HSEM_Release
    HAL_HSEM_IRQHandler
    HAL_HSEM_ActivateNotification
    HAL_IncTick
    _ZNSt3_V216generic_categoryEv
    _ZNSt6chronossIxSt5ratioILx1ELx1000000000EExS2_EEDaRKNS_8durationIT_T0_EERKNS3_IT1_T2_EE
)
if(GIGA_MOTION_BENCH)
    # This weak inline fallback is selected from the QSPI kernel object by the
    # linker, even when its ISR caller lives in ProfileBench's RAM section.
    list(APPEND giga_fast_functions _ZNK12motion_bench7compact5Curve7crossedEmd _ZN3hal5stm3214InterruptGuard*)
endif()
foreach(symbol IN LISTS giga_fast_functions)
    string(APPEND GIGA_FAST_OBJECTS " *(.text.${symbol})")
endforeach()
