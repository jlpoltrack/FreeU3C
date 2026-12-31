# Which mode works where

For the Ultimate 3C. As of 2026-12-30, mostly on builds just before 0.1.0. Choosing a mode: [power-on.md](power-on.md).

**Only macOS has been tried.** Everything else in the chart is a guess from drivers and IDs, or open.

| Mark | Means |
|---|---|
| ✅ | **Tested** with a real controller |
| ❌ | **Tested,** doesn't work |
| 🔶 | **Expected,** not tested: that system's driver or documentation lists the controller we imitate |
| ❔ | **Not tested,** and no good reason to expect either |
| – | Not possible, or no reason to use it |

## Chart

| Platform | Link | Generic (B) | Xbox Elite (X) | Xbox (R1 + X) | Switch Pro (Y) | DualShock 4 (A) |
|---|---|---|---|---|---|---|
| **macOS** | USB | ✅ [1] | ❌ [2] | 🔶 won't work [2] | ✅ | ✅ |
| **macOS** | Bluetooth | ✅ [1] | ✅ | ✅ | ✅ | ✅ |
| **Windows** | USB | 🔶 [3] | 🔶 as plain Xbox [4] | 🔶 [4] | 🔶 Steam [5] | 🔶 Steam [5] |
| **Windows** | Bluetooth | 🔶 [3] | 🔶 [6] | 🔶 | 🔶 Steam [5] | 🔶 Steam [5] |
| **Linux** | USB | 🔶 [3] | 🔶 as plain Xbox [7] | 🔶 [7] | 🔶 [7] | 🔶 [7] |
| **Linux** | Bluetooth | 🔶 [3] | 🔶 [7] | 🔶 [7] | 🔶 [7] | 🔶 [7] |
| **Android** | USB | ❔ | ❔ | ❔ | 🔶 [8] | 🔶 [8] |
| **Android** | Bluetooth | ❔ | 🔶 [8] | 🔶 [8] | 🔶 [8] | 🔶 [8] |
| **iPhone, iPad** | USB | ❔ | ❔ | ❔ | ❔ | ❔ |
| **iPhone, iPad** | Bluetooth | ❔ [1] | 🔶 [9] | 🔶 [9] | ❔ | 🔶 [9] |
| **Nintendo Switch** | USB | – | – | – | 🔶 [10] | – |
| **Nintendo Switch** | Bluetooth | – | – | – | 🔶 [10] | – |
| **Nintendo Switch 2** | Both | – | – | – | ❔ [10] | – |

**On a Mac, the Xbox modes need Bluetooth, with or without a cable.** With a cable the controller charges and connects over Bluetooth after about 4 s.

## What was tried on macOS (Darwin 27.3)

| Mode | USB | Bluetooth |
|---|---|---|
| Generic | Buttons, sticks, motion. Live view and settings page in Chrome | Pairs and reconnects by itself. Buttons, sticks, motion. Settings page: profiles, macros, applying |
| Xbox Elite | No driver takes it | Pairs and reconnects by itself. Buttons, vibration. Seen as an Elite controller |
| Xbox | Not tried: same USB identity as Elite | Pairs. Buttons, vibration |
| Switch Pro | Recognised, 125 reports a second, motion. Vibration left, right and both. Buttons and sticks: not tried | Pairs. Buttons, vibration left, right and both, motion |
| DualShock 4 | Sticks with full range, motion, vibration left, right and both | Pairs. Buttons, vibration, motion |

- **Home** goes to macOS itself in every mode, which opens its games app.
- **Bluetooth** runs at about 66 reports a second. That is the Mac's choice.

- **Tilt in games: use DualShock 4.** In Switch mode the controller sends motion, but Mac games see only zeros [11].

## Notes

1. Apple's game framework doesn't list the generic mode, so games that rely on it won't see the controller. Other programs and browsers do. The iPhone and iPad use the same framework.
2. Elite over USB was seen twice: `2dc8:310b` shows up, but macOS attaches no driver. Plain Xbox has the same identity over USB, so it should do the same.
3. A standard HID gamepad with a test ID. The system shows it, but few games know its layout, so the buttons may have to be assigned by hand.
4. Over USB both Xbox modes are a wired Xbox 360 controller without paddles. The firmware tells Windows to load its own Xbox driver.
5. Windows gives games no Xbox-style input for these ([PC Gamer](https://www.pcgamer.com/how-to-use-a-nintendo-switch-pro-controller-on-pc)). Steam translates them; other games need their own support or a helper program.
6. The least certain one: whether Elite works outside Steam is open. See [firmware.md](firmware.md). If not, use plain Xbox.
7. Linux lists these IDs: [xpad](https://github.com/torvalds/linux/blob/master/drivers/input/joystick/xpad.c) (Xbox over USB), [hid-microsoft](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-microsoft.c) (Elite),
   [hid-nintendo](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-nintendo.c), [hid-playstation](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-playstation.c).
   Plain Xbox over Bluetooth is in [SDL's list](https://github.com/libsdl-org/SDL/blob/main/src/joystick/controller_list.h), which many games and Steam use. Older kernels may lack some.
8. Android ships [button layouts](https://github.com/aosp-mirror/platform_frameworks_base/tree/master/data/keyboards) for `045e:02e0` (Xbox), `057e:2009` (Switch Pro) and `054c:05c4` (DualShock 4).
   Elite has none there, but the [Ultimate 2 project](https://github.com/ClosetPie107/8bitdo-ultimate2-custom-firmware) reports it working. It also depends on the phone's kernel.
9. Apple lists the [Xbox controllers with Bluetooth, Elite Series 2 included](https://support.apple.com/111101), and the [DualShock 4](https://support.apple.com/en-gu/111100). But an iPad on iPadOS 15 would not
   pair with another project's Elite mode on a similar controller.
10. Written after public descriptions of the Switch Pro Controller, and a Mac accepts it. A real console may be stricter. Many other makers' controllers needed new firmware for the Switch 2,
    and 8BitDo's own update for this one seems to have been about that. Neither can be woken by our firmware.
11. Measured over USB: all 251 reports carried motion, which macOS itself had switched on, yet its game framework gave 0 for all six values. The cause is open.
    Our motion calibration (`src/switch_memory.c`, address `6020`) has the layout and the scale that public notes describe, and the user's own at `8026` reads as "none", so nothing there stands out.
    The test program is right: it read motion in DualShock 4 mode two minutes earlier. Next: log in `console` what macOS reads and sends.

Tried it on something else? Change the mark, and add the system's version and what you checked.
