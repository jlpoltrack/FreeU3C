/* For images without USB and Bluetooth: their interrupts are faults. Kept out of startup.S, as the linker would take
 * these instead of looking for the real ones in the Bluetooth library. */
    .section .text.no_drivers, "ax", @progbits
    .global usb_irq_handler, ble_irq_handler, LLE_IRQHandler, Ecall_M_Mode_Handler, Ecall_U_Mode_Handler
usb_irq_handler:
ble_irq_handler:
LLE_IRQHandler:
Ecall_M_Mode_Handler:
Ecall_U_Mode_Handler:
    j fault_handler
