# YC3121 radio interface

Read from stock images, statically. Nothing here has been run on hardware, and
the 3C's own radio code is still being analysed. Its image has the same registers,
entry stub and blob format (`3c-facts.md`).

Addresses are for Ultimate 2 Bluetooth v2.00. Register names come from
RT-Thread's `bsp/yichip/yc3121-pos/libraries/core/yc3121.h`.

## Summary

- The radio is a separate core. The M0 app loads its microcode at boot, then
  sends commands and receives events through a shared-memory ring.
- Classic HID, SDP and pairing appear to be handled on the radio side: the app
  only supplies an address, name, class, SDP record and stored link keys.
- Parts of BTstack are linked in, but only its timers and run loop do anything.
  All 8 BTstack memory pools (sized for connections, L2CAP channels and so on)
  are created at boot and never referenced again, so its protocol layers are not
  in use. Checked in Ultimate BT 1.11, Ultimate C BT 1.07, Zero 2 1.08,
  Ultimate 2 BT 2.00 and Ultimate 3C BT 1.00 and 1.01. An earlier version of this file wrongly said
  BTstack was absent. We should not need a host stack, or BTstack's licence.
- The microcode + settings blob is about 7.5 KB. It is byte-identical in
  Ultimate BT 1.11, Ultimate C BT 1.07, Zero 2 1.08 and Ultimate 2 BT 1.04.
  Ultimate 2 BT 2.00 (6362 bytes of microcode) and the 3C (6378) each have their
  own build in the same format.
- The blob is vendor code with no known licence, so it must not be committed.
  Plan: the build extracts it from the user's own firmware file or pad.

## Bring-up on the 3C (`0x0102533C`)

Full detail, including the start-up commands: `analysis/radio.md`.

1. Mask IRQ 11 (BT).
2. `WAKEUP_BT` (`0xF853C`) = `0x94`, wait 10 ms.
3. `BT_RESET` (`0xC8010`) = 1, wait 1 ms.
4. Poll `BT_CONFIG` (`0xC8043`) until bit 7 is set, then clear bit 7. Stock waits
   forever; ours must have a limit.
5. Radio power-domain registers, written indirectly (`0x0102F7C0`): value a byte at a
   time to `0xC804C`-`0xC804F`, then `1 << index` to `0xC8005`. Index 1 = its current
   value (`0xC8124`) with bits 20, 22 and 23 set and bit 17 clear; index 0 =
   `0x3084CF0F` (`0xC8120`). **Never write index 5 or 6 (`0xC8128`-`0xC812F`)**: on a
   related chip they control the battery charger. Then clear `0xC0000`-`0xC0FFF` and
   `0xC4000`-`0xC4FFF`.
6. Load the blob.
7. `WAKEUP_BT` = `0x9C`, wait 100 ms.

Stock skips all this when RAM `0x2FFF4` holds `0x20210624`. Ours should not.

## Blob

`boards/ultimate3c/radio_blob.c` parses this format, with a host test on made-up data.

    u16 ?            0x0200 in all images seen; the loader skips it
    u16 0x55AA
    u16 len, ucode   DMA to BT_UCODE_DATA (0xC8025), after BT_UCODE_LO = 0,
                     BT_UCODE_HI = 0, BT_UCODE_CTRL = 0x80; CTRL = 0 when done
    repeat while next u16 is 0x55AA:
      u16 0x55AA, u16 len, u16 addr, data    copy to 0xC0000 + addr

Two records are special-cased: 4 bytes at `0xC453D` (3 replaced from the stack)
and 1 byte at `0xC4ACF` (forced to 0).

## Ring

Pointers are 16-bit offsets from `0xC0000`, little-endian, at `0xC4FF0`
(RX start, end, read, write) and `0xC4FF8` (TX start, end, read, write).

- To send: copy the packet in, then update the write pointer. The code that wakes and
  holds the radio first is never reached in the 3C.
- 3C packet, both directions: `type op len16 data`. Other pads use `01 op len8 data`
  for short packets.
- IRQ 11 fires on receive. Most commands wait for a completion event, tracked
  in a 64-bit map (3C: `0x20010`, with a 500 ms limit). Our firmware polls instead.

## Commands

"Log" = named by a log string in the code. "Gen 1" = from the
gomezluisj/8bitdo-ultimate-re notes. The rest are unnamed.

| Op | Length | Meaning | Source |
|---|---|---|---|
| `00` | 6 | Set Classic address | Log |
| `01` | 6 | Set BLE address | Log |
| `02` | 1 | Visibility: bit 0 discoverable, bit 1 connectable, bit 2 BLE advertising (bit roles inferred) | Log |
| `03` | n | Set Classic name | Log |
| `04` | n | Set BLE name | Gen 1 |
| `0C` | 1 | Set confirm-key mode | Log |
| `15` | 3 | Set class of device | Log |
| `26` | n | Load stored pairing data ("nvram") | Log |
| `34` | n | Set BLE advertising data | Gen 1 |
| `70` | n | Enable Switch wake | Log |
| `A0` | long | Set SDP service record | Log |
| `A1` | n | Reset features | Log |
| `B2` | n | Send data on the HID control channel | Log |
| `B0` | long | **HID input report**: `A1`, report ID, data | 3C code |
| `39` `42` `79` | | Unknown | |

`analysis/radio.md` section 4 covers the others.

## App image

The app does not start with a vector table. It starts with a jump table
(`ldr r0,[pc]; bx r0` at offset 0, then 4-byte entries), so the ROM or
bootloader owns the real vectors and forwards interrupts. Our startup code must
match that table.
