# Choosing a device and a mode at power-on

The controller remembers four devices, such as a PC, a phone and a Mac, and can act as five kinds of controller.
You choose both with the buttons you hold while turning it on. All five modes start this way on a real 3C (2026-12-30); choosing a device isn't tried yet.

![D-pad: which device. Face buttons: which mode. Then press Home.](../web/power-on.svg)

1. Start with the controller off. If it is on, hold Home for 3 seconds.
2. Hold the buttons for the device, the mode, or both.
3. Press Home, and keep everything held until the lights come on.

Without a D-pad direction you get the last device; without a face button, the mode that device used last.
**A device never used before starts in Switch Pro mode** (on the Ultimate 3C+: generic).
**On a Mac the Xbox modes work over Bluetooth only,** also with the cable in ([which mode works where](compatibility.md)).
**For the settings page hold B:** with Home, or while plugging in the USB cable.
So most days, just press Home.

## Examples

![Six examples of buttons to hold](images/power-on-examples.svg)

**Too many buttons at once?** Do it in two goes: first the device, then turn the controller off and on again with the mode.
Or, with the controller off, hold the buttons and plug in the USB cable instead of pressing Home.

## Which mode?

| Hold | Mode | Good for |
|---|---|---|
| X | Xbox Elite | PC games. Back buttons are paddles over Bluetooth |
| R1 + X | Plain Xbox | PC games, if Elite mode gives trouble |
| B | Generic | Every button on its own, and the settings page |
| Y | Switch Pro | Switch; not tested on one |
| A | DualShock 4 | Games that use motion |

**Ultimate 3C+:** the same buttons, by their printed letters. Over Bluetooth its Switch Pro and DualShock 4 modes act as Xbox, as its
chip lacks the older Bluetooth that those controllers use.

Over USB, both Xbox modes are the same, without paddles.

## What the lights say

![Player lights for each device and mode](images/power-on-lights.svg)

In words:

| Player lights | Mode |
|---|---|
| 1 | Generic |
| 2 and 3 | Xbox Elite |
| 2 | Plain Xbox |
| 3 | Switch Pro |
| 4 | DualShock 4 |

These lights show something else when:

- **a light blinks for 1.5 seconds:** it's the number of the device you chose at power-on, or of the profile you just switched to;
- **a Switch, or a computer in an Xbox mode over USB, sets them:** then they show the player number it gave you, until you disconnect.

| Status LED | Meaning |
|---|---|
| Blinks fast | Waiting to be paired |
| Blinks slowly | Calling the device it knows, or calibrating the sticks |
| On | Connected |

**Power LED:** on = charging, off = full or not plugged in, blinking = battery low. **Mapping LED:** blinks while turbo, a macro or a mapped back button is at work.

The settings page shows the modes with their lights, and marks the one your controller is in.

## Pairing a new device

1. Turn the controller on with the D-pad direction and the mode you want. For example, Right + X for a second PC.
2. If the Status LED blinks fast, it is already waiting. If not, hold Pair for 3 seconds.
3. Choose the controller in the computer's Bluetooth settings.

Each mode of each device is paired separately, and shows up as another controller. Using a new mode on a paired PC means pairing once more,
but nothing you paired before is lost.

**Plugging in just after switching off:** the controller stays powered for 10 seconds after it is off. In builds before 0.1.0 a cable that comes
then only charges it: L1 + R1 and the mode buttons do nothing. Unplug, wait 15 seconds, and plug in again. Newer firmware starts as usual.

## If gyro or motion doesn't work

Known issue: the motion sensor can stay silent if the controller is started again shortly after it was switched off. Turning it on again within 10 seconds is fine;
between about 10 and 20 seconds it can happen. To cure it:

1. Unplug the USB cable. With the cable in, the sensor keeps its power and stays silent.
2. Hold Home for 3 seconds, until all lights are out.
3. Wait 10 seconds.
4. Press Home.

The Live tab of the settings page says "Not responding" when this has happened. Gyro aiming must also be switched on in the profile, and only
the Switch and DualShock 4 modes send motion to games.

## What the controller checks

```mermaid
flowchart TD
    on([Home pressed, or USB plugged in]) --> boot{L1 and R1 held?}
    boot -- yes --> loader[Bootloader]
    boot -- no --> dpad{D-pad direction held?}
    dpad -- yes --> chosen[That device; its light blinks]
    dpad -- no --> last[Last device]
    chosen --> face{Face button held?}
    last --> face
    face -- yes --> mode[That mode, saved for this device]
    face -- no --> same[The mode this device used last, at first Switch Pro]
    mode --> usb{Computer on the USB cable?}
    same --> usb
    usb -- yes --> wired[Use USB]
    usb -- no --> known{Paired before?}
    known -- yes --> call[Call that device]
    known -- no --> wait[Wait to be paired]
```

The buttons are read once, right at the start, so pressing them later changes nothing. If two of a kind are held, the first
in this order counts: Up, Right, Down, Left; B, X, A, Y. The code is `choose` in `src/app.c`.

The pictures come from `tools/draw_power_on.mjs`. The settings page shows the first one too.
