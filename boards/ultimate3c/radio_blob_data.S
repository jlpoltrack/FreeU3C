/* The radio core's microcode, taken from the user's own firmware file at build time (tools/radio_blob.py),
 * or a stand-in for the emulator. Only in the complete images: pad.cmake. */
    .section .radio_blob, "a", %progbits
    .align 2
    .global radio_blob_start
radio_blob_start:
    .incbin RADIO_BLOB_FILE
