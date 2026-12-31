/* Ultimate 3C+ app area: the bootloader is below it and takes images up to 0x70000. */
MEMORY
{
  FLASH (rx) : ORIGIN = 0x00006000, LENGTH = 0x6A000 - 4 /* the checksum follows the image */
  RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 0x17F00 /* above it the bootloader and the stock app leave each other notes */
}
stack_size = 4K;
stack_top = ORIGIN(RAM) + LENGTH(RAM);
ENTRY(app_entry)
PHDRS /* code in RAM and data are separate segments, so none is both writable and executable */
{
  text PT_LOAD FLAGS(5);
  ramcode PT_LOAD FLAGS(5);
  data PT_LOAD FLAGS(6);
}
SECTIONS
{
  .entry : { KEEP(*(.entry)) } > FLASH :text
  .ramcode : { /* first in RAM and right behind the entry in flash: the vector table must be there in both */
    data_start = .;
    KEEP(*(.vectors))
    *(.ramcode .ramcode.* .highcode .highcode.* .highcode_lp .highcode_lp.*) /* highcode: WCH's libraries */
    *packet_radio.c*(.text .text.*)  /* the radio's timing suffers when code has to come from flash */
    *:air.c*(.text .text.*)
    *:air_*.c*(.text .text.*)
    *soc.c*(.text.soc_micros .text.soc_millis .text.soc_irq_off .text.soc_irq_restore .text.tick_handler)
    . = ALIGN(4);
  } > RAM AT > FLASH :ramcode
  .data : ALIGN(4) {
    *(.data .data.*)
    __global_pointer$ = . + 0x400;
    *(.sdata .sdata.*)
    . = ALIGN(4);
    data_end = .;
  } > RAM AT > FLASH :data
  data_load = LOADADDR(.ramcode);
  .text : ALIGN(4) {
    *(.text .text.* .rodata .rodata.* .srodata .srodata.*)
    . = ALIGN(4);
    text_end = .;
  } > FLASH :text
  image_size = text_end - ORIGIN(FLASH);
  .bss (NOLOAD) : ALIGN(4) {
    bss_start = .;
    *(.sbss .sbss.* .bss .bss.* COMMON)
    . = ALIGN(4);
    bss_end = .;
  } > RAM :data
  ASSERT(ADDR(.entry) == 0x6000 && LOADADDR(.ramcode) == 0x6004, "the image header is in the wrong place")
  ASSERT(ORIGIN(RAM) % 1024 == 0, "mtvec takes a table at a multiple of 1024 only")
  ASSERT(bss_end + stack_size <= stack_top, "no room for the stack")
  ASSERT(bss_end <= ORIGIN(RAM) + 0x10000, "the USB block only reaches the first 64 KB")
  /DISCARD/ : { *(.eh_frame*) }
}
