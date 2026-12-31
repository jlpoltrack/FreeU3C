# Changelog

Versions are `major.minor.patch`: the git tag `v0.1.0`, the number in `src/version.h` and the heading here are the same.
What was tried on a real controller, and how: [docs/validation.md](docs/validation.md).

## v0.1.1 (2026-12-31)

For the **Ultimate 3C Bluetooth** only. Installed twice from the web page on one controller, with Chrome on a Mac.

**Changed**

- The project is now called FreeU3C, and so is the controller in generic mode ("Ultimate 3C Open" before). In Xbox mode over USB it is "FreeU3C Xbox". A host that knows the controller may show the old name until it is paired again.
- Installing from the page needs no file any more: update the controller via 8BitDo first, and the page takes the Bluetooth part from it.

**Fixed**

- Switch Pro mode over Bluetooth: stick movement is sent even to a device that never asks for full reports.
- Boot mode should no longer restart once by itself, a few seconds after it comes up. Seen once with 0.1.0. `tools/pad_flash.py` still waits 16 seconds for it; the page doesn't, once it has read the Bluetooth part.
- If a restart doesn't come, for example into boot mode, the watchdog restarts the controller after about 3 seconds instead of leaving it stuck.
- A tap of Home that is too short to start the controller, soon after switching it off, no longer leaves the motion sensor silent at the next start.
- If reading the saved settings fails at a start, they are no longer replaced by the defaults.
- Two rare faults in the Bluetooth link: a button change could be told late, or not at all until the next one.

**Known**

- 8BitDo's Mac app (V1.0.23) did not bring their firmware back in three tries: ours was still there, unharmed. `tools/pad_flash.py` with their V1.00 file did (README, "Going back").
- Not tried: 8BitDo's update on a controller that still runs their firmware, and then our page. If their software offers no update, the page finds no Bluetooth part and can't install.

## v0.1.0 (2026-12-30)

First release. For the **Ultimate 3C Bluetooth** only.

**Before you install**

- The way back to 8BitDo's V1.00 works with `tools/pad_flash.py`, tried once. 8BitDo's Mac app did not do it (see v0.1.1).
- It has run on **one** controller, with **one** Mac. Switch, Windows, Linux, Android and iOS are not tested.
- Installing from the web page has only been tried in simulation. On the real controller it was installed with `tools/pad_flash.py`.
- The Bluetooth part (radio microcode) is 8BitDo's and not included. The firmware uses the copy in your own controller, or takes it from 8BitDo's V1.00 or V1.01 file. Don't share an image that contains it.

**What you get**

- Five modes, over USB and Bluetooth: generic, Xbox Elite, Xbox, Switch Pro and DualShock 4. Face buttons go by position, as on the controller that each mode stands for. The Xbox modes don't work on a Mac over USB.
- Four paired devices, chosen with the D-pad at power-on.
- L4, R4, PL and PR as buttons of their own, as Xbox Elite paddles over Bluetooth, or mapped to other buttons.
- Four profiles with mapping, turbo, macros, a Shift layer, stick dead zones and curves, slow aim and gyro aiming.
- A settings page for all of that, over USB or Bluetooth, in Chrome or another browser with WebHID. It has a live view, and shows the firmware's version.
- Vibration with adjustable strength, motion, player lights, and a warning when the battery is low.

**Known problems**

- Motion can stay silent when the controller is switched on about 11 to 17 seconds after switching off. Switch it off for 10 seconds, and on again.
- Switch Pro mode over Bluetooth: a device that never asks for full reports doesn't see the sticks move until a button is pressed. A Mac does ask.
- Boot mode can restart once, a few seconds after it comes up. The installers wait for that.
- The battery lasts less long than it could: the chip doesn't sleep between two reports yet. Left unused, the controller switches itself off, after 15 minutes when connected.
- In Switch Pro mode, games on a Mac get no motion. DualShock 4 mode works.

**Ultimate 3C+ and its adapter:** the code is there, but has never run on a real one. Don't install it.
