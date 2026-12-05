/* Capture the exception SP before a compiler prologue. A stacking fault can
 * leave the interrupted stack unusable; the C recorder uses a private stack. */
.syntax unified
.thumb
.section .text.hal_crash_entry, "ax", %progbits
.align 2
.global giga_exception_entry, HardFault_Handler, MemManage_Handler, BusFault_Handler, UsageFault_Handler
.type HardFault_Handler,%function
.type MemManage_Handler,%function
.type BusFault_Handler,%function
.type UsageFault_Handler,%function
.thumb_func
HardFault_Handler:
.thumb_set giga_exception_entry,HardFault_Handler
.thumb_set MemManage_Handler,HardFault_Handler
.thumb_set BusFault_Handler,HardFault_Handler
.thumb_set UsageFault_Handler,HardFault_Handler
    cpsid i
    tst lr, #4
    ite eq
    mrseq r0, msp
    mrsne r0, psp
    mov r1, lr
    ldr r2, =giga_crash_stack_top
    msr msp, r2
    b giga_exception_capture
.size HardFault_Handler, .-HardFault_Handler

.global giga_software_panic
.type giga_software_panic,%function
.thumb_func
giga_software_panic:
    cpsid i
    mrs r2, control
    bic r2, r2, #2
    msr control, r2
    isb
    ldr r2, =giga_crash_stack_top
    msr msp, r2
    b giga_software_capture
.size giga_software_panic, .-giga_software_panic

.section .bss.giga_crash_stack,"aw",%nobits
.balign 8
.space 2048
giga_crash_stack_top:

#ifdef GIGA_CRASH_PROBE
/* Debugger-only qualification address. Never installed as a command or vector. */
.section .text.hal_crash_test,"axR",%progbits
.align 2
.global giga_crash_debug_probe
.type giga_crash_debug_probe,%function
.thumb_func
giga_crash_debug_probe:
    udf #0
.size giga_crash_debug_probe, .-giga_crash_debug_probe
#endif

.section .note.GNU-stack,"",%progbits
