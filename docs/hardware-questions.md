# Open questions for the hardware

The finer points that only a real 3C can answer. The next tests, and all results: [validation.md](validation.md). By system: [compatibility.md](compatibility.md).
When one is answered, put the fact into the doc it belongs to and delete it here. Numbers are kept, as other docs and commits use them. Each write needs the owner's go-ahead.

## Recovery

| # | Question | How |
|---|---|---|
| 1.9 | Does holding Home 10 to 20 s cut the power, with and without USB? | Try it. If not, a hung pad must run its battery flat |
| 3.9 | Can an older stock version go over a newer one? | v1.00 over v1.01, then v1.01 again |
| 3.10 | Can 8BitDo's own updater bring a pad with our firmware back to stock? | In boot mode, their Mac app, three times, 2026-12-31: transferred, not installed (`validation.md`) |

## Board, only if the pad is opened

Not needed to go on. Details: `analysis/gpio.md` section 11, `analysis/analog-power.md` section 11, `analysis/imu-rumble.md` section 14.

| # | Question | How | Why it matters |
|---|---|---|---|
| 2.1 | Which chip exactly? | Marking, pin count | Pin numbers in our notes |
| 2.2 | Which charger, and does the main chip control it? | Marking, trace its enable pin | Battery safety |
| 2.3 | Does the cell have its own protection? | Look at the cell | Whether our 3.3 V cut-off is the only one |
| 2.4 | Are there diodes in the button matrix? | Diode mode | 4.3 |
| 2.5 | Are SWDIO, SWCLK and reset reachable, and is SWD open? | Test pads, J-Link under reset | A second way to recover |
| 2.6 | Are the sticks TMR, and what motors are fitted? | Look | Stick noise, rumble levels |

## Firmware

| # | Question | How | If the answer is bad |
|---|---|---|---|
| 3.7 | Does sleep work, and does the watchdog still work asleep? | `bringup`, Minus then B | Remove `soc_sleep` |
| 4.1 | Does USB stay up for an hour, and survive the computer's sleep? | Leave it plugged in; `analysis/usb-gamepad.md` section 10 | USB driver |
| 4.3 | Do three or more buttons at once read right? | Hold Up + X + Left; power on with Up + R1 + X | Pick other power-on keys |
| 4.4 | Is stick noise low at rest and at the edge? | Live tab | `sticks`, dead zone |
| 4.5 | Is debounce good enough? | Press each button many times; look for double presses | `debounce` |
| 4.10 | Is vibration even from 5 to 100 %? | Page slider | Change the lowest level in `rumble` |
| 4.11 | Does the chip's own thermometer work? | Live tab: warm up the pad | Drop it from the page |
| 5.1 | Is the measured voltage right? | Live tab against a meter | Correct the 3.7 ratio |
| 5.5 | What does it draw in each mode, idle and in use? Is 50 Hz worth keeping? | Meter and test script | Delete the setting if it saves under about 10 % |
