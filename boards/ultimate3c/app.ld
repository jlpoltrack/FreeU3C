/* Ultimate 3C BT app area. The bootloader is below it and saved data above: neither may be touched.
 * The stock radio microcode at 0x01030BBC to 0x01032AF8 must survive our flashing (radio_in_place.c). The chip scrambles
 * flash in 32 KB windows and erases them in shared sectors, so we stop at 0x01028000, a whole window below its own. */
MEMORY
{
  FLASH (rx) : ORIGIN = 0x01018000, LENGTH = 64K /* see below */
  RAM (rwx)  : ORIGIN = 0x00020000, LENGTH = 0xFF00 /* the stock app also stops here; use of the top 256 bytes is unknown */
}
stack_size = 2K;
stack_top = ORIGIN(RAM) + LENGTH(RAM);
ENTRY(app_entry)
PHDRS /* code in RAM and data are separate segments, so none is both writable and executable */
{
  text PT_LOAD FLAGS(5);
  ramcode PT_LOAD FLAGS(5);
  data PT_LOAD FLAGS(6);
  blob PT_LOAD FLAGS(4);
}
SECTIONS
{
  .text : {
    KEEP(*(.entry))
    *(.text .text.* .rodata .rodata.*)
    . = ALIGN(4);
  } > FLASH :text
  .ramcode : ALIGN(4) { /* code that runs while the flash is busy; start-up copies it with .data */
    data_start = .;
    *(.ramcode .ramcode.*)
    . = ALIGN(4);
  } > RAM AT > FLASH :ramcode
  .data : ALIGN(4) {
    *(.data .data.*)
    . = ALIGN(4);
    data_end = .;
  } > RAM AT > FLASH :data
  data_load = LOADADDR(.ramcode);
  .bss (NOLOAD) : ALIGN(4) {
    bss_start = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(4);
    bss_end = .;
  } > RAM :data
  /* Only in the complete images: two flash blocks of its own, so an update never has to erase it, and tools find it (docs/firmware.md). */
  .radio_blob 0x01026000 : AT(0x01026000) { KEEP(*(.radio_blob)) } :blob
  ASSERT(bss_end + stack_size <= stack_top, "no room for the stack")
  /DISCARD/ : { *(.ARM.exidx* .ARM.extab*) }
}
