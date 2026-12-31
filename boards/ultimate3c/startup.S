/* App entry table and start-up. The vector table is in ROM or the bootloader, which jumps to fixed offsets
 * here (docs/yc3121.md), so the order and size of every entry matters. */
    .syntax unified
    .cpu cortex-m0
    .thumb

    .section .entry, "ax", %progbits
    .global app_entry
    .type app_entry, %function
app_entry:                  /* 0x00: reset. Same bytes as the stock app, which has its address word at 0x168 */
    ldr r0, reset_address
    bx r0

    .macro exception offset, handler
    .org \offset
    ldr r0, =\handler
    bx r0
    .endm
    exception 0x04, fault_handler   /* HardFault */
    exception 0x0A, fault_handler   /* SVCall: unused */
    exception 0x10, fault_handler   /* PendSV: unused */
    .org 0x16                       /* SysTick */
    bl tick_handler
    b tick_exit

    .org 0x1C                       /* IRQ 0..31, 4 bytes each */
    .set n, 0
    .rept 32
    movs r0, #(4 * n)
    b irq_dispatch
    .set n, n + 1
    .endr
    .org 0x9C                       /* a bootloader may also enter here, with r0 = 4 * IRQ number */
irq_dispatch:
    ldr r1, =irq_table
    ldr r0, [r1, r0]
    bx r0                           /* LR still holds the exception return code */
tick_exit:                          /* as in the stock app: whatever LR the bootloader passed on */
    ldr r0, =0xFFFFFFF9             /* return to the main program */
    bx r0
    .ltorg

    .org 0x168
reset_address:
    .word reset_handler

    .text
    .thumb_func
    .global reset_handler
    .type reset_handler, %function
reset_handler:
    cpsid i                         /* the bootloader may have left interrupts on */
    ldr r0, =stack_top
    mov sp, r0
    bl soc_early_init               /* the watchdog, before anything that could hang */
    ldr r0, =data_start
    ldr r1, =data_end
    ldr r2, =data_load
    b 2f
1:  ldmia r2!, {r3}
    stmia r0!, {r3}
2:  cmp r0, r1
    blo 1b
    ldr r0, =bss_start
    ldr r1, =bss_end
    movs r3, #0
    b 4f
3:  stmia r0!, {r3}
4:  cmp r0, r1
    blo 3b
    bl main
    /* main never returns; if it does, fall through */

    .thumb_func
    .global fault_handler
    .type fault_handler, %function
fault_handler:                      /* let the watchdog reset the chip: the next start then sees a hang */
    b fault_handler                 /* and goes to the bootloader (recovery.c) */

    .section .rodata.irq_table, "a", %progbits
    .align 2
    .weak usb_irq_handler               /* test images without USB */
    .set usb_irq_handler, fault_handler
irq_table:                          /* the radio is polled, so USB is the only one */
    .word usb_irq_handler
    .rept 31
    .word fault_handler
    .endr
