# Voltra Dial

<img src="docs/photos/voltra-dial.jpg" width="640" alt="The knob on a small stand next to a Voltra I, both showing 10.0 kg">

A dedicated Bluetooth remote for the **Beyond Power Voltra I**, built on the
[Waveshare ESP32-S3-Knob-Touch-LCD-1.8](https://www.waveshare.com/wiki/ESP32-S3-Knob-Touch-LCD-1.8):
a round touchscreen with a rotary knob and haptics. Set the weight, load and unload,
and choose and set the workout modes, without reaching for the Voltra's screen or your phone.

> **Unofficial.** Voltra Dial is an independent project, not affiliated with or endorsed
> by Beyond Power. It drives the Voltra through a reverse-engineered protocol, and a
> firmware update could change that protocol. Use it at your own risk, and keep clear of
> the cable when loading.

> **Based on [kirby6365/voltra_remote](https://github.com/kirby6365/voltra_remote)**, with
> kilograms, a redrawn screen and other changes: see
> [What differs from the original](#what-differs-from-the-original).

![The main screen with its elements explained, and the other views](docs/screens/screen-elements.png)

## Features

- **Weight on the dial.** Turn slowly for 2.5 kg (5 lb) steps, spin for 5 kg (10 lb) steps that
  snap to round numbers. The buttons at the sides move it by 0.5 kg (1 lb). The dial stops at
  the Voltra's own max-weight setting. A step takes two clicks of the dial, so that a stray one
  changes nothing; this can be changed.
- **Load, unload and auto load.** Tap the weight to load or unload, also with the cable already
  pulled out. Hold it to start the Voltra's auto load, with its 3-second countdown on the knob.
- **Seven workout modes**, opened from the knob or on the Voltra: Weight Training, Resistance
  Band, Isokinetic, Damper, Isometric Test, Cardio (Row and Ski) and Sled Pull, each with its
  main settings. See [Workout modes](#workout-modes).
- **Eccentric, Chains, Inverse and Mountain** switch on and off with one tap, each at a
  percentage of its own. Near the maximum weight the knob shows what the Voltra really applies.
- **Auto Unload and Holding Time** with one tap: the Voltra lets go of the weight after a set
  number of reps, or when the cable is held still.
- **Set screen.** During a set only the weight, the set and the reps are shown, and the dial is
  locked, as the Voltra's own menu is. Between sets the last set stays on screen.
- **Always in step with the Voltra.** Changes made on the Voltra show up on the knob. It follows
  the Voltra's kg/lb setting too.
- **Easy on the battery.** The screen dims after 15 seconds without use and turns off after
  2 minutes (never while connected with weight loaded). A touch, the knob or the cable wakes it.

<img src="docs/photos/set-screen.jpg" width="420" alt="The set screen: 10.0 kg, set 2, 3 reps">

Custom Curves is not supported: the knob shows its name, and can load and unload.

Assist is not shown yet: when the Voltra lowers the weight to help you finish a rep, the knob
keeps showing the weight you set. Go by the Voltra's own screen. Support is planned.

## Safety

The knob can put weight on the cable from across the room.

- Before you tap to load, make sure nobody is holding the handle or standing by the cable.
- Isometric Test loads as soon as it is opened.
- Try each mode with a small weight first.
- The Voltra's own button and safety features work as always. Do not rely on the knob to
  unload in an emergency: a Bluetooth connection can drop.
- The software comes without any warranty (see [License](#license)).

## What differs from the original

- Kilograms or pounds, as set on the Voltra; the original works in pounds.
- All the workout modes besides Weight Training, and choosing one from the knob.
- Auto Unload and Holding Time.
- A redrawn screen: a larger weight with its decimal, ±0.5 kg buttons in place of the two
  presets, the knob's own battery, and a start screen with the Voltra's.
- A percentage of your choice for each of Eccentric, Chains, Inverse and Mountain.
- Power saving, a steadier battery reading, and a program that puts the second chip to sleep.
- Settings for the dial's clicks and the brightness.

## What you need

- A Beyond Power **Voltra I**. Tested against current firmware, which allows up to 250 lb.
- A **Waveshare ESP32-S3-Knob-Touch-LCD-1.8**.
- A USB-C data cable, and a computer with Chrome or Edge (or with
  [PlatformIO](https://platformio.org/), to build it yourself)
- Optional, to [mount it with magnets](#mounting-it-with-magnets-optional): a steel disc for phone
  holders and a magnetic phone stand, or a 3D-printed backplate and three 20 × 10 × 3 mm magnets.

## Mounting it with magnets (optional)

**The easy way, no printing.** Stick a thin steel disc, the kind sold for magnetic phone holders,
to the back of the knob. It then holds on a MagSafe-style phone stand, on any other holder with a
magnet in it, or on a plain magnet.

The stand in the photos has a magnet on both sides, so it also sticks to a steel rack, folded flat
or with the arm out.

| | |
|---|---|
| ![The back of the knob with a round steel disc on it, next to a folded magnetic phone stand](docs/photos/mount-parts.jpg) | ![The knob next to the open magnetic phone stand](docs/photos/mount-stand.jpg) |
| The steel disc on the knob, and the stand folded | The stand open |
| ![The knob on the upright of a rack, the stand folded flat](docs/photos/mount-rack.jpg) | ![The knob held away from the upright of a rack by the arm of the stand](docs/photos/mount-rack-arm.jpg) |
| On a rack, folded flat | On a rack, with the arm out |

### Printed backplate

`backplate/` holds a backplate that adds magnets to the back of the knob, so it can be
stuck to a steel surface or a matching magnet:

- `backplate.stl`: ready to print.
- `backplate.scad`: the OpenSCAD source, with every dimension as a named variable at the
  top.

It is a 60.5 mm disc, 2.5 mm thick, with three slots for magnets arranged in a triangle.
Four 4.5 mm holes on a 27.3 mm square line up with the screws on the back of the device,
so they stay reachable with the plate fitted.

**Magnets:** three **20 × 10 × 3 mm rectangular neodymium magnets**, one per slot.

- **Fit:** the slots are 19.5 × 9.7 mm, slightly smaller than the magnets, so they press
  in. If your printer prints tight or loose, adjust `slot_len` and `slot_wid` in the SCAD
  file and re-export the STL.
- **Thickness:** the magnets are 3 mm thick against the plate's 2.5 mm, so they stand
  0.5 mm proud of one face.
- **Polarity:** before pressing them in, check that all three face the same way, so the
  plate pulls evenly against whatever it attaches to.

## Installing

**From the browser (easiest).** Open
**[blankcrazyfear.github.io/voltra-dial](https://blankcrazyfear.github.io/voltra-dial/)** in Chrome or
Edge on a computer, plug the knob in over USB-C and press Install. There is nothing else to download.
To update later, do the same and leave "Erase device" unticked: the knob keeps its settings.

> **Which way round the USB-C plug goes matters.** The board has two chips, and the side the
> plug is on decides which one the computer sees. This program goes on the main one, the
> ESP32-S3: an Espressif USB device (VID:PID `303A:1001`), on a Mac `/dev/cu.usbmodem…`. If
> you see a CH340 serial port instead (`/dev/cu.usbserial…`), pull the plug out, turn it
> over and put it back in.

**Building it yourself.** Needs [PlatformIO](https://platformio.org/install/cli).

1. Clone this repository and open a terminal in it.
2. Connect the knob over USB-C.
3. Build and flash:

   ```bash
   pio run -e remote -t upload
   ```

   The first build downloads the toolchain and libraries, which takes a few minutes.

**Windows:** build from PowerShell or cmd, not Git Bash/MSYS. The toolchain installer
refuses to run under MSYS and leaves the compiler missing, so the build then fails
with `'xtensa-esp32s3-elf-gcc' is not recognized`.

Each build also writes a single flashable image, `.pio/build/remote/firmware.factory.bin`,
which can be written at offset `0x0` with any ESP32 flasher, such as
[ESP Web Flasher](https://espressif.github.io/esptool-js/).

**Putting the second chip to sleep (optional).** The board has a second chip, a plain ESP32
that this remote does not use. The knob this was tried on came with a Bluetooth speaker
program on it, which starts with the board and keeps its radio on. With that chip asleep,
the battery fell by 4% instead of 16% in 19 minutes of the same use. To put it to sleep, flip the USB-C plug so that the CH340 serial port
shows up, back up what is on it, and flash:

```bash
esptool --port PORT --baud 230400 read-flash 0 0x400000 second-chip-backup.bin
pio run -e second_chip_sleep -t upload
```

`esptool --port PORT write-flash 0 second-chip-backup.bin` puts the original program back.

## Using it

**First connection.** Switch the Voltra on and tap it (`VTR-…`) in the knob's list. The knob
remembers it and connects by itself from then on.

**Start screen.** Shows the Voltra's name and battery (green from 25%, yellow from 10%, red
below). Turn the knob, as the swinging arrows at the sides show, or tap the battery to see the
modes, turn to choose one and tap the middle to open it on the Voltra. Isometric Test loads as
soon as it opens, that is how the Voltra does it, but not while the cable is pulled out. The
house leaves the mode for the Voltra's menu. Turning alone changes nothing, and the ring goes
away after 8 seconds. Unload first: with weight on the mode cannot be changed. Choosing on the
Voltra works too. Once a mode is open the knob goes to the weight; leave the mode and it comes
back, as it does when the connection is lost. During an exercise, tap the top of the screen to
open it, and anywhere but the battery or Disconnect to go back. Disconnect brings back the
list, to choose another Voltra.

**Main screen**

| Do this | To |
|---|---|
| Turn the knob | set the weight (slow: 2.5 kg or 5 lb, fast: 5 kg or 10 lb; two clicks a step, see the knob's settings) |
| Tap the weight | load / unload (also with the cable already pulled out) |
| Press and hold the weight until the ring of dots is full | start auto load; tap again to cancel it before it loads |
| Tap -0.5 / +0.5 (at the sides) | move the weight by 0.5 kg (1 lb in pounds) |
| Tap the button under the weight | open the mode settings (it shows Weight Training, or the modes that are on) |

**Knob settings**, behind the cog in the ring of modes: every click of the dial is a step,
every second one, or two to start and then every one; and 100%, 60% or 20% brightness (20% at
first; dimmed it is 10%).

### Workout modes

**Weight Training: the button under the weight**

| Do this | To |
|---|---|
| Tap a mode | switch it on or off |
| Hold a mode for 1 s | set its percentage: the button gets a white ring; turn the knob (slow: 1%, fast: 5%) |
| Tap any button, or wait 5 s | finish setting the percentage; the knob remembers it |
| Tap the button at the bottom | go back to the main screen |

Changing the percentage of a mode that is on changes it on the Voltra straight away, also while
weight is loaded. Turning on Chains, Mountain or Inverse turns the other two off. While a mode
is on, its icon, percent and weight replace Weight Training on that button; with two on, the
button shows both icons and "2 ON".

**Auto Unload and Holding Time**, in the settings of weight training and of Resistance Band,
are the Voltra's own: it lets go of the weight by itself once the reps are done, or once the
cable has been held for so long. Tap one to switch it on or off. Hold it for 1 s and turn the
knob to set the reps (1 to 30) or the seconds (1 to 10). The knob remembers both (10 reps and
3 s at first), so the next tap brings them back without scrolling through the Voltra's list. What
is on shows as a small line above the bottom button, and during a set the reps read `8 /10`;
while the cable is held, a bar at the right edge sinks as the time runs out.

**Resistance Band.** The number is the band's maximum. During a set it is the resistance at the
current stretch, with the maximum beside it (`2.0 /5.0 kg`); at rest the maximum is back. Tap
the button under it for the band's settings: Length (turn the knob: 5 cm a click, 10 cm when
spun), Range of Motion (the first rep sets the stretch, in place of the length), Curve
(Logarithm or Power Law) and Inverse.

**Isokinetic.** The number is the speed, in steps of 0.05 m/s. During a set it is the resistance
right now. The button under it sets the return phase: at a set speed with a load limit, or at a
constant load, with or without Eccentric Hold. Metrics switches between weight and newtons.

**Damper.** The number is the level's factor, with the level under it. Turn the knob a level at
a time. During a set it is the peak power of the pull in watts. The button under it sets the
Resistance Experience, Standard or Intense.

**Isometric Test.** The number is the force range, with its time limit under it; turn the knob
for the next range. During a test it is the force right now, with the time and the peak below.
Afterwards the peak stays, with its percentage of your body weight, until you turn the knob or
load again. The button under it opens the settings: turn the knob for your body weight (0.5 kg
or 1 lb a click), tap Metrics for kilograms or newtons.

**Cardio.** Choose Row or Ski with the buttons at the sides or on the Voltra; each has its own
resistance level, 1 to 10, which the knob sets. Tap the number to start Just Row or Just Ski
and tap again to stop. During a session it shows the pace per 500 m, the strokes per minute,
the time and the meters; afterwards the distance and time stay under the level until you turn
the knob. For a distance (50 to 5000 m) hold the number, pick one with the knob or the - and +
buttons and tap it; the knob then counts down the meters left, as the Voltra does. In Row, the
button under the number sets the Voltra's Simulated Wear Level.

**Sled Pull.** The number is the sled's weight or HYROX preset, which is chosen on the Voltra. Tap
it to start Just Pull and tap again to stop. For a distance (12.5, 25, 50 m or your custom one)
hold the number, pick one and tap it. The knob shows the distance pulled, or what is left of the
one chosen, and the reps.

In every other mode the settings can be changed at rest, loaded or not. Pulling the cable
closes them and shows the set, as on the Voltra.

**Round numbers.** The dial moves the weight along a grid, to the next multiple of the step, not by
a fixed amount from where it is. From 21 kg a slow turn up gives 22.5 and a turn down 20; a fast
one gives 25 or 20. In pounds, 47 goes to 50 or 45. For the weights in between use the buttons at
the sides, which always add or take off 0.5 kg (1 lb).

**Units.** The knob follows the Voltra's own lb/kg setting. The weight moves 2.5 kg or
5 lb per step when turned slowly and 5 kg or 10 lb when spun; the side buttons move
it by 0.5 kg or 1 lb. The Voltra always stores whole pounds (see
[Kilograms](docs/PROTOCOL.md#kilograms)).

## Troubleshooting

- **Flashing fails: the port doesn't exist, or it is the wrong chip.** Turn the USB-C plug over,
  see [Installing](#installing).
- **The Voltra doesn't appear in the list.** Make sure it is switched on, and
  close the Beyond+ app on your phone if it is connected: the Voltra may not advertise
  while another app holds the connection.
- **Turning the knob does nothing, or double-counts.** Build with `-DKNOB_QUADRATURE=1`
  in `platformio.ini`. If it counts backwards, add `-DKNOB_INVERT=1`.
- **Something on the knob disagrees with the Voltra.** The knob re-reads the Voltra
  every few seconds; if it stays wrong, open an issue with what you did on each device.

## Development

| Path | What |
|---|---|
| `src/voltra/voltra_protocol.*` | Frame builder/parser, CRCs, parameter registry. No Arduino dependencies, so it is unit-tested on the host. |
| `src/voltra/voltra_client.*` | NimBLE central: scan, connect, handshake, paced writes, load handling, device state. |
| `src/ui/ui.cpp` | LVGL 8 screens: start, main, set, mode settings. |
| `src/ui/knob_step.h` | Fine/coarse knob stepping and snapping (unit-tested). |
| `src/ui/units.h` | Kilograms and pounds: rounding, steps and display (unit-tested). |
| `src/ui/mode_amount.h` | What a mode really adds under the maximum weight (unit-tested). |
| `src/ui/workout_mode.h` | The other workout modes and the setting the knob turns in each (unit-tested). |
| `src/ui/set_count.h` | Which set and rep count to show between sets (unit-tested). |
| `src/ui/power_save.h` | When the screen dims and turns off (unit-tested). |
| `src/ui/fonts/` | Generated fonts: Poppins text and numbers, and the icon font. |
| `src/hw/` | Board drivers: QSPI ST77916 panel and LVGL port, CST816 touch, knob, DRV2605 haptics, battery. |
| `include/lv_conf.h` | LVGL configuration. |
| `tools/` | Font, icon and screen-drawing generators, the diagnostic sweep generator, and the Poppins font files. |
| `test/test_protocol/` | Unity tests, mostly against frames captured from the Voltra and the official app. |
| `docs/PROTOCOL.md` | Everything known about the Voltra's BLE protocol. |
| `docs/screens/` | Drawings of the screens, also as editable SVG (in Polish: `docs/ekran/`). |
| `second_chip/` | Program that puts the board's unused second chip to sleep. |
| `backplate/` | Optional magnetic backplate: printable STL and its OpenSCAD source. |

**Tests.** Host-side tests cover the frame builder and parser against captured frames, the
knob stepping, kilograms, the load, auto-load and workout-status logic, the weight limit, the
mode percentages, the live weight, the battery reading and power saving, and when the cable
counts as pulled out:

```bash
pio test -e native
```

**Builds.** `remote` is the release build and prints nothing over serial. `remote_diag`
adds full logging and a register sweep for protocol work; see
[docs/PROTOCOL.md](docs/PROTOCOL.md#finding-undocumented-registers).

**Fonts and icons.** The generated files are committed; regenerate them only to change a
size or a shape. Both generators need Python with Pillow. The UI is set in Poppins:
Medium for text, Bold for numbers. The text sizes fall back to LVGL's built-in
Montserrat for the Bluetooth and battery symbols, which Poppins lacks (40 px on the start screen).

```bash
# text, 14/16/18/20/22 px (16 shown)
python tools/gen_font.py --ttf tools/Poppins-Medium.ttf --size 16 --ascii \
    --fallback lv_font_montserrat_16 --name font_poppins_16 --out src/ui/fonts/font_poppins_16.c
# the weight: whole part, decimal part (kg), and its unit; then the set / rep counters
python tools/gen_font.py --ttf tools/Poppins-Bold.ttf --size 106 --chars "0123456789-+" \
    --name font_poppins_bold_106 --out src/ui/fonts/font_poppins_bold_106.c
python tools/gen_font.py --ttf tools/Poppins-Bold.ttf --size 53 --chars ".0123456789" \
    --name font_poppins_bold_53 --out src/ui/fonts/font_poppins_bold_53.c
python tools/gen_font.py --ttf tools/Poppins-Medium.ttf --size 26 --chars "kglbm/sN.0123456789WPeakFctorIVX" \
    --name font_poppins_26 --out src/ui/fonts/font_poppins_26.c
python tools/gen_font.py --ttf tools/Poppins-Bold.ttf --size 64 --chars "0123456789" \
    --name font_poppins_bold_64 --out src/ui/fonts/font_poppins_bold_64.c
# digits as tall as the 18 px capitals, for the line under the weight
python tools/gen_font.py --ttf tools/Poppins-Medium.ttf --size 16 --chars "0123456789" \
    --fallback font_poppins_18 --name font_poppins_digits_16 --out src/ui/fonts/font_poppins_digits_16.c
# status messages, "Tap to Load" among them
python tools/gen_font.py --ttf tools/Poppins-Bold.ttf --size 14 --ascii \
    --name font_poppins_bold_14 --out src/ui/fonts/font_poppins_bold_14.c
# headings of the auto load steps
python tools/gen_font.py --ttf tools/Poppins-Bold.ttf --size 18 --ascii \
    --name font_poppins_bold_18 --out src/ui/fonts/font_poppins_bold_18.c
# the Voltra's battery on the start screen
python tools/gen_font.py --ttf tools/Poppins-Bold.ttf --size 28 --chars "%0123456789" \
    --name font_poppins_bold_28 --out src/ui/fonts/font_poppins_bold_28.c
# icons: drawn from shapes, at U+E000-U+E01E (the ICON_* macros in ui.cpp, the modes in workout_mode.h)
python tools/gen_icons.py --size 44 --name font_icons_44 --out src/ui/fonts/font_icons_44.c
python tools/gen_icons.py --size 34 --name font_icons_34 --out src/ui/fonts/font_icons_34.c
python tools/gen_icons.py --size 26 --name font_icons_26 --out src/ui/fonts/font_icons_26.c --preview icons.png
python tools/gen_icons.py --size 18 --name font_icons_18 --out src/ui/fonts/font_icons_18.c
```

**Screen drawings.** `tools/gen_screens.py` draws them from the same sizes, fonts and icons
as `ui.cpp`. The sizes are copied by hand, so update both when the layout changes. It needs
Pillow and fontTools, and a firmware built once; the PNGs are rendered on macOS only.

```bash
python tools/gen_screens.py
```

**Board pins** (ESP32-S3 side):

| Function | GPIO |
|---|---|
| LCD QSPI CS / SCK / D0–D3 / RST / backlight | 14 / 13 / 15, 16, 17, 18 / 21 / 47 |
| I²C SDA / SCL (CST816 touch `0x15`, DRV2605 haptics `0x5A`) | 11 / 12 |
| Touch INT / RST | 9 / 10 |
| Knob A / B | 8 / 7 |
| Battery ADC (10k/10k divider) | 1 |

## License

Voltra Dial is released under the [MIT License](LICENSE). The generated font files in
`src/ui/fonts/font_poppins_*.c` embed glyphs from Poppins and remain under the SIL Open
Font License; the third-party components below keep their own licences.

## Credits

This is a modified version of
[kirby6365/voltra_remote](https://github.com/kirby6365/voltra_remote), which the firmware,
the protocol notes and the backplate come from.

Designed and tested on a real Voltra I by blankcrazyfear, with the code written together with
Claude, Anthropic's AI assistant.

The protocol work builds on community reverse-engineering by
[dylanmaniatakes/Beyond-Power-HomeAssistant](https://github.com/dylanmaniatakes/Beyond-Power-HomeAssistant),
[dylanmaniatakes/Beyond-Power-Voltra-Android](https://github.com/dylanmaniatakes/Beyond-Power-Voltra-Android)
and [jpamorgan/voltra-sdk](https://github.com/jpamorgan/voltra-sdk). The accessory and
settings icons are redrawn after the Voltra's own.

Third-party components:

- [LVGL](https://lvgl.io/): MIT License.
- [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino): Apache License 2.0.
- [Poppins](https://github.com/itfoundry/Poppins) (via Google Fonts) and LVGL's built-in
  Montserrat: SIL Open Font License 1.1 (`tools/Poppins-OFL.txt`).
- [Arduino core for ESP32](https://github.com/espressif/arduino-esp32): LGPL 2.1; ESP-IDF: Apache License 2.0.

Beyond Power and Voltra are trademarks of their respective owner, used here only to
identify the device this remote works with.
