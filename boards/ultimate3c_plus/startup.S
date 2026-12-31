/* Image header, vector table and start-up. The bootloader checks the IDs, the length and the checksum behind the
 * image (docs/3c-plus.md); as in the stock app, they sit in vectors that the chip never uses. */
    .section .entry, "ax", @progbits
    .global app_entry
app_entry:
    .option push
    .option norvc
    j reset_handler
    .option pop

    .section .vectors, "a", @progbits
    .global vector_table
vector_table:
    .word 0x2DC80000 | PRODUCT  /* 0: 8BitDo's IDs of this pad or its adapter; pad.cmake sets PRODUCT */
    .word PRODUCT               /* 1 */
    .word fault_handler         /* 2: NMI */
    .word fault_handler         /* 3: hard fault */
    .word image_size            /* 4: up to the checksum */
    .word Ecall_M_Mode_Handler  /* 5: the Bluetooth library's way back from its long interrupt */
    .word 0x50                  /* 6: as in the stock app; its meaning is unknown */
    .word 1                     /* 7: our version. Stock has 102 for v1.02 */
    .word Ecall_U_Mode_Handler  /* 8 */
    .word fault_handler
    .word 0
    .word 0
    .word tick_handler          /* 12: SysTick */
    .word 0
    .word fault_handler
    .word 0
    .rept 4
    .word fault_handler         /* 16 to 19 */
    .endr
    .word ble_irq_handler       /* 20 */
    .word LLE_IRQHandler        /* 21: the Bluetooth library's */
    .word usb_irq_handler       /* 22 */
    .rept 17
    .word fault_handler         /* 23 to 39 */
    .endr

    .section .text.reset_handler, "ax", @progbits
    .global reset_handler
reset_handler:
    csrci mstatus, 8            /* interrupts off. 0x800 may be read-only until 0xbc0 is written */
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    la sp, stack_top
    call soc_early_init         /* the watchdog, before anything that could hang */
    la a0, data_load
    la a1, data_start
    la a2, data_end
    bgeu a1, a2, 2f
1:  lw t0, (a0)
    sw t0, (a1)
    addi a0, a0, 4
    addi a1, a1, 4
    bltu a1, a2, 1b
2:  la a0, bss_start
    la a1, bss_end
    bgeu a0, a1, 4f
3:  sw zero, (a0)
    addi a0, a0, 4
    bltu a0, a1, 3b
4:  li t0, 0x25                 /* as in WCH's start-up code: reading ahead from flash, among others */
    csrw 0xbc0, t0
    li t0, 1
    csrw 0xbc1, t0
    li t0, 3                    /* the Bluetooth library needs both: registers saved by hardware, and nesting */
    csrw 0x804, t0              /* GCC's handlers also save their own, which does no harm */
    la t0, vector_table
    ori t0, t0, 3               /* a table of addresses */
    csrw mtvec, t0
    li t0, 0x88                 /* main runs in user mode, as in the stock app and WCH's examples */
    csrw mstatus, t0
    la t0, main
    csrw mepc, t0
    la ra, fault_handler
    mret
