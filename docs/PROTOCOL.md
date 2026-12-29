# Voltra BLE protocol notes

What Voltra Dial knows about the Beyond Power Voltra I's Bluetooth protocol, and how it
was established. It builds on community reverse-engineering (see
[Credits](../README.md#credits)); everything marked *captured* was confirmed against a
real Voltra I with this project's diagnostic build.

## Transport

The Voltra exposes one GATT service, `E4DADA34-0867-8783-9F70-2CA29216C7E4`.

| Characteristic | Use |
|---|---|
| `A010891D-F50F-44F0-901F-9A2421A9E050` | commands are written here (it also notifies) |
| `55CA1E52-7354-25DE-6AFC-B7DF1E8816AC` | responses and telemetry (notify) |
| `CA94658C-0525-5046-E78B-5391B65F47AD` | notify |

Devices advertise as `VTR-…`. Every frame is:

```
55 | len | type | crc8 | AA 10 | seq(2) | 20 00 | cmd | payload | crc16(2)
```

- `crc8` covers the first three bytes: init `0xEE`, poly `0x31`, reflected.
- `crc16` covers everything before it: init `0x496C`, poly `0x1021`, reflected.
- `AA 10` is sender (app) and receiver (Voltra); `20 00` is the protocol id.
- Frames can arrive split across notifications, or several to one notification.

On connect the app must send its "app hello" (command `0x4F`) within a short window,
followed by the bootstrap sequence captured from the official app. Only then does the
Voltra answer reads and accept writes.

| Command | Meaning |
|---|---|
| `0x0F` | read parameters: `count(2)` then ids; the reply carries `(id, value)` pairs |
| `0x10` | asynchronous push from the Voltra, same `(id, value)` layout |
| `0x11` | write one parameter: `01 00 id(2) value` |
| `0x4F` | app hello |
| `0xAA` | vendor channel: app → Voltra sub-commands, Voltra → app workout telemetry |

Values are little-endian. A parameter's width comes from the vendor dictionary
(`paramInfo.csv` in the Android port); ids missing from it have to be inferred.

## Parameters

| Setting | Parameter | Value |
|---|---|---|
| Target weight | `0x3E86` | u16 lb, 5 to the ceiling below |
| Max weight setting | `0x5314` | u16 lb (`EP_MAX_ALLOWED_FORCE`), the Voltra's own limit, up to 250 (see below) |
| Load / unload | `0x3E89` | u16: write `5` to load, `4` to unload (see [Loading](#loading)) |
| Enter weight training | `0x4FB0` | u8 `1` |
| Chains amount | `0x54DA` / `0x3E87` | i32 percent of base × 100 / u16 lb (see [Units](#chains-and-eccentric-units)) |
| Eccentric amount | `0x53D0` / `0x3E88` | i32 percent of base × 100 / i16 lb |
| Chains / eccentric limits | `0x54D4` / `0x5319` | u8 percent (100 / 60 on current firmware) |
| Inverse chains | `0x53B0` | u8 `0` / `1` |
| Mountain | `0x556F` | u8 `1` = mountain, `0` = plain chains (undocumented) |
| Accessory unit | `0x5569` | u8 `1` = percent, `0` = pounds (undocumented) |
| Weight unit | `0x506E` | u32 `1` = kg, `0` = lb (undocumented, display only; see [Kilograms](#kilograms)) |
| Battery | `0x4E2D` | u8 percent |
| Cable length setting | `0x506A` | u16 cm (`MC_DEFAULT_OFFLEN_CM`) |
| Cable position | `0x3E82` | i16 cm from fully retracted, valid while unloaded too |
| Auto load | command `0xAA`, payload `12` | then poll `0x53C7` and `0x53C8` (see [Auto load](#auto-load)) |

Chains, inverse chains and mountain are one accessory in three styles. They share one
amount (`0x54DA`), and the two flags pick the style, so only one can be on at a time.
Toggling Mountain on the Voltra itself moves `0x54DA`, which is what shows the amount is
shared rather than held per style. The knob writes the flags before the amount, so the
Voltra never briefly applies a new amount in the old style.

`0x556F`, `0x5569`, `0x53C7` and `0x5314` are never pushed asynchronously, so they have
to be polled.

The Voltra's max-weight setting is `0x5314`. *Captured* while changing it on the Voltra,
it read 250, 180, 220 and 250 in turn. The vendor dictionary gives its range as 10–200,
which is out of date: 250 lb firmware stores 250 there. `OVERDRIVE_USER_CFG_FORCE_MAX`
(`0x541E`), which sounds like the limit and is what the Android port reads, is not
answered at all on current firmware. Until `0x5314` has been read, the knob assumes
230 lb.

## Loading

`0x3E89` does not jump straight to the value written. *Captured* read-backs have three
values:

| Read | Meaning |
|---|---|
| `0` | unloaded |
| `1` | loaded, idle: just loaded, or resting between sets |
| `5` | loaded, set active |

`1` is easy to mistake for "unloaded", but the Voltra holds the weight there. Loading from
`0` steps through `1` first, so the knob re-issues the write every 600 ms (up to four
times) until it reads `5`. Unloading (writing `4`) lands on `0`.

Quirks handled alongside:

- After a settings write, and after reps, the Voltra echoes its whole settings block
  asynchronously, and the fitness mode in that echo is stale. *Captured* 100 ms apart
  while loaded: a direct read said `5`, the echo said `1`. A single-parameter push is a
  genuine change and is honoured; a multi-parameter one is an echo and its mode ignored.
- Changing the weight or an accessory during an active set drops the mode from `5` to
  `1`. The knob then re-asserts `5` so the change applies to the set in progress. It does
  not do this at `1` (resting), so a change between sets does not end the rest.

### Loading with the cable pulled out (direct load)

The Voltra's own **direct load** loads with the cable already out. Over BLE, a plain load
(`5`) written while the cable is out is refused. *Captured*: the mode reaches `4` and drops
back to `0` about 0.3 s later, and the workout status never leaves `0`. Writing `4` first
and `5` 90 ms later, inside that window, is refused the same way.

What works is auto load with its safety check bypassed: send the auto-load trigger, and as
soon as `0x53C7` reports `11` (waiting) or `12` (counting down), write `2` to
`DIRECT_LOAD_SAFETY_CHECK_CTRL` (`0x53C9`). *Captured*, each written once during an auto
load with the cable out:

| `0x53C9` | Effect |
|---|---|
| `1` | cancels the auto load; nothing loads |
| `2` | skips the countdown: loaded about 0.5 s after the trigger, mode `1`, `0x53C7` = `14` |
| `3` | no effect: the normal 3 s countdown |

With the cable in, the bypass also loads, but slower than a plain load and via the
Voltra's auto-load screen. So the knob picks by cable position. `BP_RUNTIME_POSITION_CM`
(`0x3E82`) counts from fully retracted, so a resting cable reads the Voltra's cable length
setting, `MC_DEFAULT_OFFLEN_CM` (`0x506A`). *Captured* with the handle resting: length 0
read 0/0, 20 in read 50/50 cm, 15 in read 37/38 cm. At the tap the knob reads both fresh,
then does a plain load unless the cable is at least 10 cm past its set length, and a direct
load if it is. If a plain load is refused anyway (the cable moved after
the reading), it switches to a direct load. A refused load is told apart by the workout
status staying `0`: the mode alone can read `0` for a load that worked, when its push fell
inside the echo guard window.

These frames go to the front of the send queue. Queued behind polls and read-backs, a load
went out up to 1 s after the tap, and a retry timer started before the write was sent
mistook a working load for a refused one.

## Workout telemetry

The Voltra pushes workout telemetry on command `0xAA`. Two frames matter here:

- **Rep telemetry** `81 2B phase set rep_hi rep_lo …`: `phase` is `0` idle, `1` pull,
  `2` transition, `3` return; `set` is the Voltra's set counter; the rep count is
  big-endian. It streams about ten times a second while the cable moves.

  After an unload and a load it already reports the next set with 0 reps, while the Voltra's
  own screen keeps the last set and its reps until the new set starts. So does the knob.

  Offset 11 (u16 LE) is the **live resistance in 0.1 lb**, including the accessories:
  what the Voltra and the Beyond+ app show as the live weight. *Captured* at a 20 lb
  base: with 50% chains it rose from 20.5 at the bottom of the pull to 30.0 at the top
  (the Voltra showed 30); with +20% eccentric it read about 20 on the way up and 24.3 on
  the way down (the Voltra showed 24). Between reps, as the cable goes slack, it falls
  towards 0. Offset 13 (u16 LE) tracks cable position.
- **Workout status** `80 25 01 00 SS …` (`01` is the kind of workout, see
  [Other workout modes](#other-workout-modes)), pushed the moment it changes (*captured*):

  | `SS` | Meaning |
  |---|---|
  | `0` | unloaded |
  | `1` | loading |
  | `2` | set in progress (also right after loading, before any rep) |
  | `3` | resting, about 3.5 s after the last rep |
  | `4` | unloading |

The fitness mode cannot separate a set from a rest: after the first set it stays at `1`
through every later set, and through all of them when the Voltra was loaded from its own
screen. The knob's set screen therefore keys off status `2` plus cable movement from the
rep telemetry, and ends on any other status.

## Auto load

The Voltra's own auto load ("direct load" in the Android port) is started with vendor
command `0xAA`, payload `12`, after making sure weight training is active (`0x4FB0`).
The Voltra then waits for the cable to be pulled out and held, counts down, and loads.

*Captured* on current firmware, the fitness mode goes to `0x23` (`35`) and **stays there
after loading**, so the mode alone cannot say whether the weight is on.
`DIRECT_LOAD_SAFETY_CHECK_ST` (`0x53C7`) does:

| `0x53C7` | Meaning |
|---|---|
| `11` | waiting for the cable to be pulled out |
| `12` | held: counting down (`0x53C8`, 3000 ms to 0, restarting if the cable moves) |
| `13` | countdown done, weight coming on |
| `14` | loaded |

The knob counts `0x23` with `13` or `14` as loaded. Writing `4` (unload) during the wait
cancels it. The Android port lists fitness modes `0x26` / `0x27` for this on its
firmware; those are treated the same way.

## Chains and eccentric units

The Voltra keeps chains and eccentric in both pounds and percent, but only one pair is
authoritative: whichever its own accessory lb/% setting (`0x5569`) selects. The other pair
is derived from it and the base weight, and a write to the derived pair is ignored or
reverted. *Captured* in percent mode, with a 40 lb base:

```
41.9s  tx write 3E87 = 0b00      write chains = 11 lb
42.2s  rx 10  0100873e0b00       Voltra acknowledges 11
42.4s  rx 0f  ... 873e0a00 ...   read back: 10 again (25% of 40 lb)
```

So the knob reads `0x5569`, dials and writes in that unit, and shows the other alongside.

Base and accessory together never exceed the max-weight setting (`0x5314`). *Captured* with
25% set and a 229 lb maximum: the pound register is `min(round(base x 25%), 229 - base)`,
so 46 at 182 lb, 42 at 187, 31 at 198, 9 at 220 and 0 at 229. The Voltra's screen shows that
as a percentage rounded down (22%, 15%, 4%), while the percent register stays at `2500` and
applies in full again once the base comes down. This holds for inverse chains and eccentric.

A percentage *written* while it does not fit is stored cut instead: eccentric 25% written at
198 lb read back as `1500`, and at 229 lb as `0`, and stayed there at lower weights.

Eccentric and a chain style can be on together. Set at a low weight they share the room
equally as the base goes up (25% each at 183 lb: 23 + 23 lb). Written at a heavy weight, the
last one written takes all it can and the other is cut to the rest: at 198 lb, `1500` (30 lb)
and `50` (1 lb), in either order. The knob therefore writes each mode its equal share, and
writes them again, up to 25%, when the weight comes down.

Two traps from the vendor dictionary:

- It lists 16-bit percent variants (`0x5189` / `0x518A`). They stay `0`; the signed 32-bit
  pair (`0x54DA` / `0x53D0`) is live.
- `WEIGHT_TRAINING_EXTRA_MODE` (`0x53C6`) sounds like the unit selector but is not: it
  stayed `0` in both modes.

## Kilograms

The Voltra's lb/kg setting is `0x506E` (u32, `1` = kg). *Captured* while switching it on
the Voltra: it went `1` -> `0` -> `1` with the setting, and the device pushes it when it
changes. It changes only what the Voltra shows. In kg mode the Voltra steps 0.5 kg on its
screen, but the target weight (`0x3E86`) and the per-rep target (0.1 lb) stay in whole
pounds: the nearest pound to the kg value. *Captured*:

| Shown on the Voltra | `0x3E86` | Per-rep target |
|---|---|---|
| 20.0 kg | 44 | 44.0 lb |
| 20.5 kg | 45 | 45.0 lb |
| 21.0 kg | 46 | 46.0 lb |
| 22.5 kg | 50 | 50.0 lb |

The minimum is the exception. The Voltra's lowest kg setting is 2.0 kg, stored as its
5 lb minimum and shown as 2.0 kg (*captured*: 3.0 kg -> 7, 2.5 -> 6, lowest -> 5), where
plain rounding would give 2.5 kg, the same as 6 lb.

So the knob keeps pounds and rounds to the nearest 0.5 kg for display (and shows 5 lb as 2.0 kg), which gives back
what the Voltra shows (one 0.5 kg step is 1.1 lb, so the two always agree).

## Other workout modes

`0x4FB0` says which mode is open on the Voltra, and is pushed when it changes. Each mode has
its own main setting, which is never pushed. *Captured* on the Voltra's own screen:

The state also reads 0 while something is open over the mode on the Voltra, though the mode comes back after it. The screen
id `0x5011` (not pushed, read at once) tells: `0` is the menu, `0x10` the cable length, `0x3F` and `0x46` the history (cardio,
sled pull), `0x48` and `0x49` the sled's weight (*captured*). The knob leaves a mode only for screen 0.
In weight training, resistance band, damper and isokinetic the state stays with a window open. There `0x5467` tells (not
pushed): the mode in its low byte, and in the high one 1 ready, 3 in a set, 5 between sets, 0 with a window open (*captured*).
The Voltra itself goes back to its menu from such a window after 30 s without a touch, with no other push.

Writing it opens that mode on the Voltra, and `0` its menu: `1`, `2`, `3`, `4`, `7`, `8` and `11` were tried, also from one mode
straight to another. The Voltra answers with a push of 0 and about 0.5 s later one of the new mode. The knob
never writes it while anything is loaded.

| Mode | `0x4FB0` | Main setting | Captured | Loaded `0x3E89` | `80 25` kind |
|---|---|---|---|---|---|
| Weight training | `1` | `0x3E86` | see above | `5`, `1` | `01` |
| Resistance band | `2` | `0x5362` u16 lb | 5, 12.5, 6 kg = 11, 28, 13 | `1` | `02` |
| Isokinetic | `7` | `0x5350` u32 mm/s | 0.1, 0.5, 1.0 m/s = 100, 500, 1000 | `0x4001` | `04` |
| Damper | `4` | `0x5103` u8, level I to X as 0 to 9 | set and read back on the Voltra | | |
| Isometric test | `8` | `0x5431` u16 lb, the force range | 181 kg = 400 | `0x81` | `05` |
| Cardio | `3` | `0x53A7` u8 row, `0x5522` u8 ski, level 1 to 10 as 0 to 9 | row 3, ski 6 = 2, 5 | `0x11` | `08` row, `09` ski |
| Sled pull | `11` | `0x5513` u32 lb | 70, 10, 15 kg = 154, 22, 33 | `1` | `0A` |

The resistance band's own settings, none of them pushed: `0x53B7` (u16) is the band length in
cm (*captured*: 100 with "100 cm" on the Voltra), `0x53B6` (u8) is 1 when the first rep sets
the stretch ("Range of Motion") instead, and `0x52E3` (u8) is 1 for an inverse band. `0x5361` (u8) is the
resistance curve, 1 logarithm and 0 power law. The length goes from 50 to 260 cm. Rep telemetry offset 43 (u16 LE,
0.1 lb) is the band's resistance at the current stretch, which the Voltra shows as "2.0 /5.0"
(*captured*: 50 at rest, 126 stretched).

Isokinetic's return (eccentric) phase, read when the mode opens: `0x5410` (u8) is 0 for an
isokinetic return and 1 for constant resistance, `0x5411` (u16) its speed in mm/s with 0 for
auto, `0x5412` (u16 lb) the constant resistance and `0x5413` (u16 lb) the "Max Eccentric
Load" (*captured*: 0, 0, 44, 22 with Isokinetic, Auto, 20.0 kg and 10.0 kg on the Voltra).
Offset 43 of the rep telemetry is the resistance now, as for the band. "Eccentric Hold" is
`0x5509` (u8) and "Metrics" `0x5347` (u8, 1 weight, 0 force in newtons); both are undocumented and
were found by sweeping while they were switched on the Voltra. The highest max load is 229 lb.

The damper's levels have the factors 5, 8, 11, 14, 17, 21, 27, 33, 41 and 50 (read off the app),
and the resistance is the factor times the speed. "Resistance Experience" is `0x52CA` (u8), 1
standard and 0 intense (confirmed on the Voltra). During a set the Voltra shows the peak
power of each pull. Offset 17 of the rep telemetry (u16 LE) is the power right now in W
(*captured* in isokinetic: it equals force x speed), and `82 3B 01 …`, pushed as a pull ends, has
its peak at offset 24 (u32 LE, W); `82 3B 02 …` is the same for the way back.

Auto Unload, in weight training and with the band: `0x5414` (u8) is Target Reps, 0 to 30, and `0x5415`
(u8) Holding Time, 0 to 10 s; 0 is off for both. The vendor dictionary lists them as
`AUTO_UNLOAD_TARGET_REPS` and `AUTO_UNLOAD_HOLDING_TIME`. `0x54DE` (u32, not pushed) is how the holding
goes: the top byte is 1 while it counts, with the time so far in ms in the low three, 2 once it has let go,
and 0 otherwise; moving the cable starts it over. After it has let go, `0x3E89` still reads 1 until the next
load, although the push said 0: the workout status (`0xAA`, `80 25`) is right, 4 and then 0.

The isometric test has five force ranges, each with its time limit in `0x53D2` (u8, s):
400 lb / 15 s, 300 / 20, 200 / 40, 100 / 90 and 50 / 180 (*captured*). `0x53D1` (u8) is its "Metrics",
1 weight and 0 force in newtons, and `0x535B` (u16, 0.1 kg) the body weight; `0x535A`, the same in
newtons by its name, did not follow it. While loaded the workout status stays 2 and there are no reps or
sets: offset 11 of the rep telemetry is the force, and offset 27 (u32 LE, ms) a clock. The Voltra's
results agree with counting a test from 4.7 lb (21 N) up to when the force falls below that again: 8.8 and
7.8 s for its 8.84 and 7.77, with the same peaks (80 and 134 N). The peak in percent of the body weight is
rounded down. While its "Test Settings" (the list of ranges) are open on the Voltra, `0x4FB0` reads 0 as in
the menu; the screen id `0x5011` (u8, not pushed) tells them apart: `0x42` there, 0 in the menu, `0x39` in
the test and `0x3A` while one runs (*captured*).

Cardio is rowing or skiing: `0x54F5` (u8) is 0 or 1, not pushed. Rowing also has the "Simulated Wear Level",
`0x53AE` (u8, 1 to 10 as 0 to 9; *captured*: 7 = 6). `0x3E89` is `0x11` from the start of a session to its end, pauses
included; writing `0x5165` (u32) = `03 3E 00 01` starts "Just Row" or "Just Ski" (from the Home Assistant port).
With `06` to `0B` in place of `03` it starts 50, 100, 500, 1000, 2000 or 5000 m (from the Android port, *tried*).
The pace and distance are in a summary the Voltra sends only when asked: `0x5183` (u32) picks the telemetry,
a bit each. It starts as `0x77`; bit 12 (`0x1000`) adds the summary and leaves the rest as it was
(*captured* by trying the bits the official app sets one by one). It is `95 25 …`, about 20 times a second:

| Offset | Meaning |
|---|---|
| 2 | u8 strokes per minute |
| 3 | u32 pace now, 0.1 s per 500 m |
| 7 | u32 average pace, 0.1 s per 500 m |
| 11 | u32 time, ms |
| 23 | u32 projected time, 0.1 s (300.0 without a goal) |
| 27 | u32 projected distance, 0.1 m (the goal, if there is one) |
| 31 | u32 distance goal, m, 0 without one (*captured*: 50, 100) |
| 35 | u32 distance done, m; with a goal the Voltra shows what is left |

While its settings are open on the Voltra `0x4FB0` reads 0, as in the isometric test, and the screen id is `0x30`; it is
`0x3D` in cardio and `0x3E` during a session (*captured*).

*Captured* at 62.1 s: 23 strokes, 4:11.5, 4:27.7 on average and 116 m, which is what that average gives.

Rep telemetry has the same layout in all of them. In sled pull the workout status frame also
carries the weight in 0.1 lb at offset 5. Sled pull was unknown to the other projects;
the knob shows its distance. `0x5165` = `03 45 00 01` starts what was run last, by analogy with cardio
(`0x5011` is `0x44` before and `0x45` during it), and `0x3E89` = 4 stops it or a distance (*both tried*). Writing
`0x3E89` = 1 does so too, but seems to leave the Voltra on its menu; the knob does not use that. What was run last is in
`0x5514` (u32, *captured*): the custom distance in its low bytes, 0.1 m, and in the top one 0 Just Pull, 1 the custom
distance, 2 = 12.5 m, 3 = 25 m, 4 = 50 m. The knob writes it before each start. The distance is in the set
summary `84 40 …`, pushed about once a second: offset 22 (u32) is the cable pulled out since
loading, all reps added up, in mm. The distance goal is in the workout status frame, offset 11
(u16, 0.1 m, 0 without a goal): 0, 125, 250, 500 *captured* for none, 12.5 m, 25 m and 50 m.
`0x5513` keeps the custom weight in its low bytes and a HYROX preset in the top one (*captured*): 0 custom, 1 Men 103 kg,
2 Men Pro 153, 3 Women 78, 4 Women Pro 103, 5 to 7 Doubles Men 103, Women 78, Mixed 103, 8 to 10 the same for Relay. These
are weights of the simulated sled, not what the cable pulls with.
A rest during a sled pull does not start a new set; the next pull is just another rep. Sets and reps count from the start
again whenever a mode is opened.

## Finding undocumented registers

Mountain, the accessory unit and parts of auto load are newer than the vendor
dictionary. The dictionary's highest id is `0x5522`, yet reading the *unlisted* ids in
`0x5300`–`0x57FF` turns up 38 live registers.

The diagnostic build finds them:

```bash
pio run -e remote_diag -t upload
```

It logs every parameter read and write and all workout telemetry, and periodically sweeps
the registers listed in `src/voltra/sweep_params.cpp`. `tools/gen_sweep_params.py`
generates that list from the vendor dictionary, in one of three modes:

- `documented`: every BP/MC id.
- `undocumented`: the unlisted ids in `0x5300`–`0x57FF`.
- `settings`: the BP ids followed by the undocumented range.

The method:

1. Capture the serial log while holding each device state long enough for a full sweep.
   A sweep takes about 50 s.
2. Diff the snapshots. Undocumented registers have unknown widths, so they are read in
   small batches and the widths inferred from where each next id falls in the response.
3. **Confirm what each value means by writing it** and watching the Voltra's own screen.
   The diff only identifies the register: Mountain's polarity was first read backwards.

Flash the release build (`pio run -e remote -t upload`) afterwards; it carries none of this.
