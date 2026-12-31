# Ultimate 3C+ Wireless (81HL)

What can go wrong when it runs for the first time, and the plan for that day: [3c-plus-bringup.md](3c-plus-bringup.md).

Tags: **[C]** confirmed by a source, **[I]** inferred, **[?]** unknown. Unless noted, [C] here means
read in the stock firmware v1.02's code on 2026-12-28. **Nothing has been tried on a controller.**

## State of our firmware

| Part | State |
|---|---|
| USB: all five modes, settings page, analog triggers, rumble, profiles | Written, runs in the emulated pad |
| Way back to the bootloader, saved data | Written, runs in the emulated pad |
| Bluetooth LE: pairing, reconnecting, reports, settings page | Written. Tested against a stand-in for WCH's library, so the radio itself has never run |
| 2.4 GHz and the adapter's own firmware | Written. The link is tested in simulated air, both images against a stand-in for WCH's library. See "2.4 GHz" |
| Trigger motors | Off. Only the Xbox modes over Bluetooth can use them |
| Update file and flash tool | Written, tested against a simulated bootloader. See "Update" |

**Decided:** the switch picks Bluetooth or 2.4 GHz. A cable to a computer always wins; a charger does not. The mode is chosen by
the button held at power-on, as on the 3C, by the printed letter: B generic, X Xbox Elite, R + X Xbox, Y Switch, A DualShock 4.

**Different from the 3C:** the face buttons have the Xbox order, the triggers are analog, there is no motion sensor in the stock code
and no player light. In generic mode the triggers are two more axes (Brake and Accelerator).

## Bluetooth LE

`radio.c` starts WCH's library and `le_link.c` runs it from the main loop; `ble_gatt.c` holds the services, `ble_pairing.c` the pairing.

- **The chip has no Bluetooth Classic, and Switch and DualShock 4 pads only exist there.** Those two modes act as Xbox over Bluetooth;
  over USB they are themselves.
- **Xbox modes** use the IDs and reports of an Xbox Series pad (`045e:0b13`) and an Elite Series 2 (`045e:0b22`), as documented by others.
- **Generic mode** offers the same reports as over USB, settings included.
- **Pairing is as on the 3C:** hold Pair to make the pad visible. Each mode of each device has its own address, which also
  changes with every new pairing, as hosts keep to the keys they know for an address. A known pad is invisible and refuses new hosts.
- **Encrypted:** a host must pair before it can read or get reports. There is no PIN, as the pad has no keys for one.
- **Our own storage:** the library would write its pairings to flash by itself. `ble_pairing.c` replaces those functions, so only
  `store.c` writes, and only in our area.
- **If the library fails**, the chip restarts, as the library cannot be started twice. If it fails again, the pad goes on with USB only.
- **Random numbers** for the keys come from ChaCha20, started with 10 ms of converter noise.

## Chip

WCH CH585: RISC-V (QingKe V3), 128 KB RAM at `0x20000000`, 448 KB program flash at `0`, 32 KB data flash with its own addresses.
[Datasheet and examples](https://github.com/openwch/ch585). Registers used: `boards/ultimate3c_plus/ch585.h`.
No sign of a second chip in the stock code: it reads the sticks with the CH585's own converter, and drives the motors itself.

## Pins

A matrix of five lines (outputs, one low at a time) and six columns (pull-ups, low = pressed) **[C]**; names from
[8bitdont](https://github.com/mihailovily/8bitdont) **[C there]**, by printed letter:

| Line | PB8 | PA11 | PA10 | PB12 | PB13 | PB7 |
|---|---|---|---|---|---|---|
| PB15 | Up | Down | L3 | R4 | Pair | PL |
| PB16 | Left | Right | View | LB | Star | PR |
| PB17 | X | A | Menu | R3 | | |
| PB23 | Y | B | unnamed **[?]** | RB | | |
| PB4 | USB power | B again | | L4 | | low = charging **[I]** |

| Pin | Use |
|---|---|
| PB9 | Home, low = pressed |
| PA9, PA13 | Switches of the left and right trigger, low = closed |
| PA15 | Slide switch: high = Bluetooth, low = 2.4 GHz. PA14 is its other contact **[I]** |
| PB20 | High keeps the pad on |
| PA3, PA2 | Left stick Y (A6), X (A7) |
| PA0, PA1 | Right stick Y (A9), X (A8). All four axes: higher = left or up |
| PA5, PA6 | Left (A1) and right (A10) trigger: lower = pulled |
| PA4 | Battery (A0), divided by 3.7 |
| PB14, PA8, PA12 | Lights: white, red (both high = on), and a third (low = on) that stock lights only in the factory test |
| PB5, PB6 | Power for the motors, high = on |
| PB1, PB0 | Left and right grip motor: PWM7, PWM6 |
| PB3, PB2 | Left and right trigger motor: PWM9, PWM8 |
| PB10, PB11 | USB |

Stick and trigger readings are the sum of 8 samples of 12 bits. Motors: 200 Hz, 40 to 100 percent.

## Flash

| Program flash | Holds |
|---|---|
| `0x00000`-`0x05FFF` | Bootloader. Never written |
| `0x06000` up | The app. The bootloader takes up to `0x70000` **[C, 8bitdont]** |

**Image header [C]:** `0x04` product and vendor `2066 2dc8`, `0x08` product again, `0x14` length without the checksum. The sum of all
bytes follows the image. `tools/seal_3c_plus.py` adds it, and the bootloader checks it at every start **[C, 8bitdont]**.

| Data flash | Holds |
|---|---|
| `0x0000`-`0x0DFF` | Stock settings. Factory calibration: sticks at `0x200` (min, centre, max for each axis), triggers at `0x220`, each with a CRC-16/MODBUS |
| around `0x3000` | Stock, use unknown **[?]** |
| **`0x5000`-`0x6FFF`** | **Ours.** `flash.c` refuses every other address |
| `0x7D00`-`0x7EFF` | Stock Bluetooth pairing |

**To check before the first write:** that `0x5000`-`0x6FFF` is blank.

## The way back to the bootloader

- **LB + RB held at power-on or reset:** the bootloader checks this itself **[C, 8bitdont]**, so it should work even with a broken app.
- **From the app:** write `0x5A5AA5A5` to `0x20017F84`, USB off, wait 10 ms, jump to 0. As the stock app does **[C]**.
- **After a hang:** the watchdog (2 s, as stock) resets the chip, and the next start goes to the bootloader. As in the stock app this
  reset is like a power-on, so the chip may not tell of it; two marks in RAM, at `0x20012000` and `0x20017F90`, do **[I]**. On battery
  the reset also lets go of the power, so the pad switches off.
- **The decision comes before the crystal is started,** so a crystal that fails cannot prevent it.

## Update

The **Update** tab of `web/index.html` can flash over USB from Chrome or Edge on a computer. **Installing is switched off for the 3C+ and its adapter in 0.1.0** (`off` in `web/update.js`), until our firmware has run on a real one. It takes our `.dat` files, which the build
makes, and no others: the way back is 8BitDo's own software.
**Never tried on a controller.** `web/flash.js` is tested against a simulated bootloader that follows the notes below.

It refuses files for any other device, offers only the bootloader that fits the file, checks every 4 KB sector before it finishes, and skips sectors that are
already right, so a broken-off update goes on where it stopped. It cannot save what is on the controller: the bootloader only gives checksums.

### Update format

The bootloader (controller `2dc8:2065`, adapter `2068`) decrypts by itself **[C, 8bitdont]**.

- **File:** 28 bytes of header (version, address `0x6000`, size, product `0x2066` or `0x2069`, each 32 bits; stock has two more numbers), then the
  encrypted app. Ours have `OPEN` after the product, which only the page reads.
- **Cipher:** the 3C's with other numbers, so `tools/pack_3c_plus.py` builds on `third_party/cryptdo8`. Its 256 keys were worked out from
  8BitDo's four files of v1.00 and v1.02 and their plaintext, not taken from 8bitdont, which is GPL. Packing the stock plaintext again gives
  8BitDo's files byte for byte. The plaintext itself came from one run of 8bitdont's tool.
- **App:** ends with its checksum; the last word of the file is a second one over everything, as in stock files.
- **Size:** at most 63 sectors, as far as others have seen the cipher work on a controller. Our largest image has 47.

### Bootloader requests

Reports of 63 bytes after the report ID, which the page reads from the descriptor. All numbers are little-endian **[C, 8bitdont]**.

| Byte | Request | Answer |
|---|---|---|
| 0 | `5` | `5` |
| 1 | Request number (16 bits) | Status: 0 done, `0x10` busy, else refused |
| 3 | 0 | Request number |
| 5 | Bytes of data; when erasing `0x1000` | |
| 7 | CRC-16/MODBUS of the data, 0 if none | |
| 9 | Length (32 bits) | |
| 13 | Address (32 bits) | Address, or 0 after erasing and writing |
| 17 | Data, up to 46 bytes | CRC-16 of the sector |

`0xC0` hello (length 48, data size 46), `0xC3` CRC of a sector (data: address, size, 0), `4` erase 4 KB, `3` write (length: of the whole
app), `7` finish and restart.

## Questions for the first controller

1. Does `bringup` come back to the bootloader by Home, after a hang, and after a hang while asleep? Which light shows: white (the chip's
   flag) or red (our marks in RAM)?
2. Are the light colours, the third light, and "charging" as in the table?
3. Does the crystal clock start within our wait? If not, USB does not appear, and L + R still leads back.
4. Stick directions and trigger travel. Is there a motion sensor after all?
5. What is the unnamed button?
6. Does Bluetooth appear, and how long does pairing block the main loop? The watchdog allows 2 s; the library does the key arithmetic in software.
7. Does a link survive saving (interrupts off for about 0.1 s)?
8. Does the page flash stock v1.02 over stock v1.02 (skips everything), then `bringup`, then stock again?
9. Do Windows, macOS, Android and Linux take the Xbox modes, and which shortest interval do they grant (we ask for 7.5 to 11.25 ms)?

Adapter:

10. Does `dongle_bringup` go slow, off, then **fast** and end in the bootloader (`2dc8:2068`)? Only then flash `dongle`.
11. Is the data flash at `0x5000`-`0x6FFF` blank there too?
12. How many of 1000 packets a second arrive, at 1 m and at 5 m, next to busy Wi-Fi? How long from pressing A to the computer?
13. Does the link last over the radio's calibration every 2 minutes, and what does it cost the pad's battery?
14. **USB requests while input reports run**, on the pad and on the adapter: the sequences of `tools/pad_ep0.py`, with a report every millisecond. TinyUSB's driver knows a fault of a
    sister chip that kills endpoint 0 then, and calls the CH58x untested (`wch_usbfs_reg.h`, 196-201). If it dies here, first try `CH32_USBFS_H2D_IN_HOLD`; not without
    measuring. The 3C's FIFO overflow can't happen: this chip receives whole packets by DMA.

## 2.4 GHz

Our own firmware on both ends, so nothing of 8BitDo's link is used, and neither end works with stock on the other.

| File | Holds |
|---|---|
| `air.c` | The packets and the channel order |
| `air_pad.c`, `air_dongle.c` | Each end's side of the link. No chip in it: `tests/test_air.c` runs both in simulated air |
| `packet_radio.c` | WCH's library as a plain packet radio |
| `wireless.c` | `bt.h` for the pad: passes on to `le_link.c` or `dongle_link.c`, by the switch at power-on |
| `dongle.c`, `dongle_store.c`, `dongle_board.c` | The adapter's program |

- **Every millisecond** the pad sends its whole state, and the adapter answers at once with rumble and lights. Nothing is repeated: a lost
  packet is replaced by the next one 1 ms later. 2 Mbit/s, 30 and 10 bytes, 4 dBm.
- **Channels:** 20 of the 40, a new one every millisecond, more than 20 MHz from the last, in an order made from the pair's ID.
- **Finding each other** takes at most about 25 ms: the adapter waits on one channel, and the pad passes there every 20 ms.
- **In simulated air:** nothing lost with clocks 100 ppm apart; busy Wi-Fi over a quarter of the band loses a quarter of the packets, never the link.
- **The adapter is the pad** to the computer: it runs the same `src/mode*.c`, so all five modes work, and changes its USB identity when the pad
  comes in another mode. **Settings, profiles and live values** need the pad's own cable or Bluetooth.
- **Pad gone:** everything is let go after 0.15 s. After 3 s the adapter shows only its way to the bootloader (`1209:0002`), no gamepad.
- **Pairing:** hold Pair for 3 s. The adapter has no button, so it accepts a new pad **in the first 60 s after plugging in** until one has
  paired, or at any time while it has none. Both keep the new ID only after they have met on it.
- **Not encrypted.** Someone near with the right equipment could read or fake the inputs of a gamepad. Bluetooth is encrypted.
- **Changing the switch** while on: the pad saves and restarts, as WCH's library starts only once. On battery it then stays off until Home.
- **Light:** steady = pad connected, slow blinking = looking for it, fast = open for pairing.

### The adapter

Another CH585 with the same flash layout and update format, app IDs `2dc8:2069`. Read in its stock firmware **[C]**: one light, PA12, high = on.
**It has no button, and its bootloader looks for none.** So the firmware has to lead back there by itself:

- The page's bootloader button, or vendor request `0xB0`, with or without a pad.
- After a hang: watchdog, marks in RAM, bootloader, as on the pad.
- If the radio does not start, or a computer keeps resetting USB for 60 s without ever setting it up.
- An app with a wrong checksum never starts.

What remains is an app that runs, kicks the watchdog and has broken USB in a way that the computer does not even reset it.

**Flash `dongle_bringup` first.** Every way through it ends in the bootloader. Slow blinking for 4 s, then it hangs on purpose; after the
watchdog's reset, 4 s of **fast** blinking = the hang was noticed, so `dongle` would recover from one. **Steady** = not noticed: don't flash
`dongle`. If neither comes, the adapter is stuck: unplug it, and the next start goes to the bootloader (it left a note in data flash).

**From stock to the bootloader:** with the pad off the stock adapter is `2dc8:207d` and takes output report `0x81` with `00 50` and zeros
**[C, 8bitdont]**. The page's button sends that.

## Building

Needs [xPack GCC for RISC-V](https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack) 15.2.0-1. WCH's flash and Bluetooth libraries
are fetched from its repository, pinned by checksum; their licence is in `ultimate3-family.md`.

    cmake -G Ninja -S . -B build/plus -DPAD=ultimate3c_plus -DCMAKE_TOOLCHAIN_FILE=cmake/riscv-ch585.cmake
    cmake --build build/plus
    cmake -G Ninja -S . -B build/plus-host -DPAD=ultimate3c_plus && cmake --build build/plus-host

Images: `bringup` (first to flash), `trial` (writes no flash, never sleeps), `ultimate3c_plus`; for the adapter
`dongle_bringup` (first) and `dongle`. Tests: `ctest --test-dir build/plus-host`,
and `tests/test_plus_emu.py` runs the firmware in an emulated pad and adapter.
