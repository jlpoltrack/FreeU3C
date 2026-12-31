# Ultimate 3C Bluetooth (80NF): facts from 8BitDo's app and stock firmware

Tags: **[C]** confirmed by a source, **[I]** inferred, **[?]** unknown.
App facts were read statically from the .NET code of Ultimate Software V2 for Windows V1.40
(see `vendor-docs.md`). "Confirmed" means the app says so.
What was seen on a controller since then is marked where it stands; results are in `validation.md`.

## Stock firmware

From `tools/fw_info.py`, a byte comparison, and Ghidra on the owner's Mac. The files are not in git.

| | V1.00 | V1.01 |
|---|---|---|
| SHA-256 of the `.dat` | `33ca65675c1846471c143de918e6c946177f34087bdcaabc6aaae5e59cee3015` | `312a9ef393af1b207dd77a12532a3b11bc2a385ba7ef7201af5e66013a98f919` |
| Radio blob | `0x01030bbc` | `0x01030bc4` |

- One section in each: load address `0x01018000`, 118784 bytes, header PID
  `0x2089`, Yichip cipher **[C]**.
- **The chip is in the YC3121 family [C]**: Yichip entry stub, all four radio
  registers and the known blob format. Probably not the -L (`yc3121.md`)
  **[I]**.
- Radio blob: 7988 bytes, identical in both versions; 6378 bytes of microcode
  (`8554a0a6c0a2`) and 72 records. No other pad checked has this build **[C]**.
- Model codes in the image are 80GQ and 80ND, not 80NF. Identify the 3C by its
  header PID, and expect code meant for other pads **[C]**.
- V1.00 is the factory version. V1.01 is the newest on 8BitDo's support page (seen 2026-12-30), which says it fixes USB to a Switch 2 **[C]**.
- V1.00 to V1.01: exactly one function changed **[C]**. `0x0102ecd4`, called from
  `0x0102cd60` (looks like the USB output-report handler), used to copy and
  return the caller's length; it now uses a stored count at `0x20121`. That
  would fit the Switch 2 USB fix **[I]**. It is 8 bytes longer, and every other
  code and pointer difference is that shift. Three bytes near `0x01034f60`, in
  what looks like start-up data, also each grew by 8, probably moved addresses
  **[I]**.
- **Flash used outside the app** (V1.01 code references, contents **[?]**):
  `0x0107D000`, `0x0107D100`, `0x0107E000`, `0x0107F000`; an area from
  `0x01088000` addressed as banks of `0xC000` holding `0x4000` slots
  (`0x0101ED8C`); and a range check at `0x01025DC0` that treats
  `0x010BF000`-`0x010C0000` specially and rejects anything past `0x01100000`.
  So the code allows for 1 MB of flash. Some of it may be code shared with other
  pads. Until dumped and understood, **treat everything outside the app as data
  to preserve**. Map: `analysis/boot-flash.md` section 6.
- Pins, sticks, power, motion sensor and rumble: `analysis/`.
- BTstack is linked but only its timers and run loop are used, as in the other
  pads (`radio.md`) **[C]**.

## Identity

| Item | Value | Tag |
|---|---|---|
| USB ID, normal | `2dc8:2089` | [C] |
| USB ID, boot mode | `2dc8:2088` | [C] |
| Names in the macOS app V1.0.23 | "Ultimate C3 / 80NF", "Ultimate C3 Boot / 80NF" | [C] |
| Firmware type | 137 (`0x89`) | [C] |
| Update query | POST `/firmware/select?firmware_type=137&beta=0` | [C] |

The old server (`dl.8bitdo.com:8080`) returned nothing for types 1 to 330, 137
included. `support.8bitdo.com` refuses scripted clients, so download by browser.

Other product IDs in the same app **[C]**: Ultimate 3C wireless `208c`, 3C+
`2066`, Ultimate 3 `209e`, Ultimate 2 BT `600f`, Ultimate 2C BT `301a`.

## Updater used in Switch mode (`SwitchUltimate3Update.UpdateCoreCbt`)

Only operand order was decoded, not the full data flow: treat the meaning of
payload fields as **[I]**.

- File header: u32 at 0 (read, use unclear), u32 at 8 = length, checked against
  file size minus 28, u32 at 12 = PID, compared with the device's or `0x2089`.
- Frame: 64 bytes, a 3-byte head, then `0x05`. Payload at offset 20, 44 bytes
  at most. CRC16 starts at `0xffff`, polynomial `0xa001`. Up to 3 tries, 1000 ms.
- Works in 4096-byte blocks padded with `0xff`: read the block's CRC, skip it if
  equal, otherwise erase and write.

| Command | Use |
|---|---|
| `03` | Write, 32-byte chunks |
| `04` | Erase |
| `07` | Reset |
| `08` | Get PID: u32 at reply offset 20 |
| `C3` | CRC of a flash range: 12-byte payload, u16 at reply offset 20 |
| `C4` | Set firmware flag: 16-byte payload, u32, u32, `0x20240306`, then a u16 |

READ (`05`) is not used in this routine, so whether the 3C supports it is **[?]**.

## Boot mode (`2dc8:2088`)

**Seen on the owner's pad, 2026-12-29 [C]:** L + R with USB gives "8BitDo 80NF Boot", bcdDevice 2.00. One HID interface: output report
`0x81` and input report `0x02`, 63 bytes each. It did not answer IDENTIFY in the layouts of the other pads, unnumbered or with report ID 5,
an ID that it does not have. The descriptor: `06a0ff 0901 a101 8502 0903 1500 2600ff 7508 953f 8102 8581 0904 1500 2600ff 7508 9102 c0`.

**Frame**, from `WriteReadBootPacket2088` in the Windows app V1.40, works on the pad **[C]**: the known frame behind the
report ID, 64 bytes in all.

| Byte | Request | Reply |
|---|---|---|
| 0 | `81` | `02` |
| 1 | `05` | `05` |
| 2 | u16 command | u16 status, 0 = good |
| 4 | u16 subcommand, always 0 | u16 command |
| 6 | u16 payload length | u16 length |
| 8 | u16 CRC of the payload, 0 without one | u16 CRC of the data |
| 10 | u32 total | |
| 14 | u32 address | u32 address |
| 18 | Payload, at most 46 bytes | Data |

- **Sent by the app in boot mode [C]:** `C0` (boot version: u32 at data + 4), `C3`, `C4`, `03`, `04`, `07`. Never `08` or `05`.
- **IDENTIFY (`08`) works [C]:** length 4, data `89 20 00 00`.
- **ERASE, WRITE and `C3` take offsets from the start of the app, not addresses [C]:** in 8BitDo's updater one position, starting at 0 in
  steps of `0x1000`, is the place in the file (after its 28-byte header), the address of ERASE and WRITE, and the first word of `C3`.
  `0x01018000` is never added; the Switch-mode path does the same. **What an absolute address does in ERASE or WRITE is unknown: never send one.**
- **READ (`05`) gives what is staged, deciphered, by offsets from the start of the app [C]** (2026-12-30, status 0, 32 bytes a request, subcommand 0):
  offset 0 our own image, and `0x18BBC` the whole microcode of v1.00, right to the hash, in about a second. The reply's CRC is that of the data.
  At the absolute address `0x01018000` only `FF`; `0x010C0000` and `0x010D8BBC` status 1.
  **So there is no backup of the installed app, only of what was last staged.** On 2026-12-29 it gave `FF` everywhere, as staging was still blank.
  Subcommand `5B` was not tried: its side effects are unknown.
- **`C3` (CRC of a block):** payload u32 offset, u32 length (the last block may be shorter), u32 `0x1000`; address field 0. The answer is the
  CRC-16 of the **encrypted** bytes, as in the update file **[C]**. It probably only reads **[I]**: the updater asks before it decides whether
  to erase. **Not the same everywhere:** on the Ultimate 2 Bluetooth's receiver (another chip) a 20-byte `C3` also stores a checksum, and an
  old Ultimate 2C bootloader hangs on it until it is plugged in again.
- **`C3` on the owner's pad gives the checksums of blank flash [C]** (2026-12-29): all 29 equal the CRC of 4096 x `FF` put through the `.dat`
  cipher for that offset. So they say nothing about the installed app.
- **Boot mode works on a staging area, not on the app [I], strongly supported:** on 2026-12-29 all 29 blocks of v1.00 were written without `C4`. `C3` showed
  blank flash before and the right checksums after, while the pad had been running v1.00 all along [C] (`flash-plan.md`). The stock app has the same commands, and there an address below `0x40000`
  means raw `0x010C0000` + address, and any higher one `0x01080000` (`0x01020210`). WRITE decrypts into staging, `C3` encrypts what is there
  again before the CRC, `C4` records the update at `0x01017800`. A blank staging area explains every `FF` READ gave. If boot mode does the same,
  **an update can be checked with `C3` before `C4` installs it** (done for v1.00, then installed with `C4` and RESET). Staging survives a normal start [C]. Where staging is in flash is still only inferred.
- **`C0` is 8BitDo's own version request [C]**: `81 05 C0 00`, the rest 0. **The owner's pad says 1.00, beta 0**
  (2026-12-29). Data in the reply: u16 PID, `00 64` (fixed in the stock app's code), u32 version: version x 100 in the low half, beta number in the high half, `FFFFFFFF` = none. The app shows it on the update page.
  In boot mode it is probably what the last update stored (`C4`), not read from the app itself **[I]**. In Switch mode the running app gets
  `01 66 AA 05 C0 00`, with the PID at byte 20 of the reply and the version at 24. Bytes 8-13 are private to the pad: don't commit them.
- The app waits 1000 ms and tries 3 times, 100 ms apart.

## Compared with the known bootloader

- The command codes match, which suggests the same bootloader family **[I]**.
- The known frame has `05` at offset 0 and its payload at 17. Moving it along by
  the 3-byte head gives `05` at 3 and the payload at 20, exactly as above, so
  this looks like the same frame inside a Switch-mode wrapper **[I]**.
- The head's three bytes are `01 66 aa` in requests and `81 66 a5` in replies **[C]**. That is for the running app in Switch
  mode; `tools/pad_read.py` talks only to boot mode.
- `C4` carries more here than the known 8-byte `<length><version>` form. Do not
  reuse the Ultimate 2 Bluetooth flasher on a 3C.
