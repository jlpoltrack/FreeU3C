# Ultimate 3 family: chips, and what is worth new firmware

Tags: **[C]** confirmed by a source, **[I]** inferred, **[?]** unknown. Read from 8BitDo's
firmware files on 2026-12-28. No controller was opened or connected. The files are not in git.

## Chips

| Model | USB ID in the file | Chips | Tag |
|---|---|---|---|
| Ultimate 3C Bluetooth (80NF) | `2089` | Yichip YC3121 family, Cortex-M0 | [C] |
| Ultimate 3C+ Wireless (81HL) | `2066` | WCH CH585, RISC-V. A second chip is possible, see below | [C], second chip [?] |
| Ultimate 3C+ adapter | `2069` | WCH CH585 | [C] |
| Ultimate 3C+ Wired for Xbox | `2072` | File not readable | [?] |
| Ultimate 3 for Xbox (81HJ) | `2038` | Two WCH CH585, one WCH CH59x, one Artery AT32F405 (Cortex-M4F) | WCH [C], Artery [I] |
| Ultimate 3M | `200f` | File not readable | [?] |
| Ultimate 3M for Rare | `2031` | File not readable; same layout as the 3M, so probably the same chips | [?] |
| Ultimate 3E for Xbox | not found | File not readable, and a format of its own | [?] |

The Ultimate 3C Wireless (`208c`) is also in 8BitDo's app. No file for it was looked at.

## Evidence

- **3C:** `3c-facts.md`.
- **3C+ and its adapter**, v1.00 and v1.02: load address `0x6000`. They decrypt with
  [8bitdont](https://github.com/mihailovily/8bitdont)'s tool with both checksums right, and name `CH585_BLE_LIB_V1.4.4`.
- **3C+, second chip:** 8BitDo's product page claims a 216 MHz processor and a 12-bit ADC chip. 216 MHz is the
  AT32F405's top speed, and probably beyond the CH585 **[I]**. But no second image is in the files, and the stock code reads the
  sticks and drives the motors itself (`3c-plus.md`). A board photo would settle it.
- **3C+ Wired for Xbox**, v1.02: load address `0x4000`. The 3C+ tool gives wrong checksums.
- **Ultimate 3:** one file holds four images, told apart by their load address:

| Load address | Chip | Evidence | Job |
|---|---|---|---|
| `0x10000000` | CH585 | Names its Bluetooth library | USB and Xbox messages, headset; "Ultimate 3 Controller" **[I]** |
| `0x20000000` | AT32F405 | Arm code for `0x08005000`; peripheral addresses, two clock registers (`0xA0`, `0xA4`) and 102 KB RAM as in [Artery's files](https://github.com/ArteryTek/AT32F402_405_Firmware_Library); high-speed USB, which the F402 lacks **[I]** | Sticks, motion sensor, calibration |
| `0x30000000` | CH59x | Names its Bluetooth library | Unknown **[?]** |
| `0x40000000` | CH585 | Names its Bluetooth library | 2.4 GHz link and USB; perhaps the adapter **[?]** |

- **3M:** three encrypted images, at `0`, `0x8800a000` and `0x40000000`. The middle one hardly differs between all five files.
- **3E:** a different header, then encrypted data. [PC Gamer](https://www.pcgamer.com/hardware/controllers/8bitdo-ultimate-3e-review/)
  says it has Microsoft's wireless chip (seen only as a search summary).

## Worth new firmware?

| Model | Verdict | Why |
|---|---|---|
| 3C Bluetooth | **Yes, this project** | One chip and one image, as far as known. Bluetooth Classic, so Switch, DualShock 4 and Classic Xbox modes work |
| 3C+ Wireless | **Yes, in progress:** `3c-plus.md` | CH585 has a public datasheet and examples. 8bitdont reports flashing and going back to stock on real hardware |
| 3C+ Wired for Xbox | No | Chip unknown, file not readable |
| Ultimate 3 | No | Up to four chips to write for and keep in step |
| 3M, 3E | No | Chips unknown, files not readable |

New firmware for any Xbox model would most likely lose Xbox consoles: they check for a licensed accessory, and we have no keys for that **[I]**.

## The 3C+ adapter

It can be supported. The adapter is a CH585 too, with its own bootloader (`2068`), and
[8bitdont](https://github.com/mihailovily/8bitdont/blob/main/docs/PROTOCOL.md) has run changed firmware on it. Two ways:

| | Keep 8BitDo's adapter firmware | Our own firmware on the adapter too |
|---|---|---|
| Radio link | Must match 8BitDo's exactly. Only the contents of its messages are known, not how it pairs and changes channels | Our own on both sides, so nothing to work out |
| Modes on the computer | Xbox 360 only, without separate back buttons | All of ours, back buttons included. No Bluetooth involved, so Switch and DualShock 4 too |
| Risk | None to the adapter | It has no boot button: firmware that can't get back to its bootloader may leave it dead |

**Our own on both is the better way.** The pad sends its state, the adapter turns it into reports with the same `src/mode*.c`,
and sends rumble back. **Written on 2026-12-28:** `3c-plus.md`, "2.4 GHz".

- **What is known of 8BitDo's messages [C, 8bitdont]:** 14 bytes of input (32 button bits, four 16-bit stick axes, two 8-bit triggers);
  rumble; and a tunnel for settings.
- **Getting the adapter into its bootloader [C, 8bitdont]:** a vendor USB command. While the pad is off, the adapter shows up as `207D` and accepts it.
- **Before writing to an adapter:** the way back must work after a hang and without a pad, tested in the first image. A spare adapter is worth having.
- **Open:** how stable 1000 reports a second are. WCH claims up to 8000.

## May we use WCH's radio libraries?

Yes, for Bluetooth LE and for 2.4 GHz. Read on 2026-12-28; not legal advice.

- **Licence:** [WCH's CH585 repository](https://github.com/openwch/ch585) is under Apache-2.0 as a whole, and holds the
  libraries (`EVT/EXAM/BLE/LIB/`), the examples and the datasheet **[C]**. That allows shipping them, also inside our images, if the licence text goes along.
- **Extra line in the library headers:** "This software (modified or not) and binary are used for microcontroller manufactured by
  Nanjing Qinheng Microelectronics" (WCH) **[C]**. The CH585 is one, so we comply.
- **Closed:** the libraries come without source. Our own code can still be open. Avoid the GPL for the 3C+ firmware: it doesn't go with a
  library without source, or with that extra line **[I]**.
- **Open alternative for 2.4 GHz:** `extralibs/iSLER.h` in [ch32fun](https://github.com/cnlohr/ch32fun), MIT licence, has code for sending and
  receiving on the CH585 **[C]**. Untested by us. It has no pairing, channel changes or encryption: those would be ours to write.
