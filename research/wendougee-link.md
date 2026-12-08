# The Wendougee Data S and its grinder link

The Data S espresso machine adjusts a grinder after each shot, over Bluetooth LE, if that grinder is its maker's own
ARES. The ARES's firmware has never been seen, so this is the machine's side of the link, read from its two
firmwares and tried on my machine. My grinder plays the ARES: everything below is what it must look like and what it
is sent. What ours then does with an adjustment is in `../guide/04-grind-by-sync.md` and `parts.md`
("The ARES link").

Tags: `[firmware]` read from the machine's decompiled firmwares, the main board's `V180` and the radio's
`dataIotV015` unless another version is named; `[live]` seen on my Data S, with the grinder or with an ESP32 board
playing the ARES; `[open]` not settled.

## The machine's two boards

| Board | Chip | What it does here |
|---|---|---|
| Main board | STM32, firmware `V180` on my machine | Times the shot and works out the adjustment, in its registers |
| Radio board | ESP32-C3, firmware `dataIotV015` | The Bluetooth LE central: carries the main board's registers to the grinder and back |

The two talk Modbus over a UART: the radio reads and writes the main board's registers 448 to 461 every 200 ms
`[firmware]`.

## The registers

| Register | Way | What |
|---|---|---|
| R449, R450, R451 | grinder → machine | The grinder's three values. The main board reads only whether R451 has **changed**; R450 goes into a value it overwrites; R449 is never read `[firmware]` |
| R452 | machine → grinder | Direction: **0 finer** (the shot ran faster than its target), **1 coarser** (slower), **2 none** `[firmware]` |
| R453 | machine → grinder | A counter, one up at every adjustment, a change or not `[firmware]` |
| R454 | machine → grinder | The size, 0 to 16 `[firmware]` |
| R455 | machine | Set to 1 at a shot's end `[firmware]` |
| R456 | setting | The shots averaged, 1, 2 or 3 `[firmware]` |
| R458 | setting | The target brew time `[firmware]` |
| R459 | setting | The dead band `[firmware]` |
| R1405 | machine | The last shot's time, in whole seconds `[live]` |

The finer and coarser readings of R452 come from the sign of the error: a shot slower than its target came back with
R452 1 `[live]`.

## How the machine works out an adjustment

1. A shot ends, by weight, volume, time or an empty tank, from a preset whose "Comm. grinder" switch is on (the
   preset's byte s[6]) `[firmware]` `[live]`.
2. The main board sets R455 to 1, and goes on only if **R451 has changed since its last adjustment** and the shot ran
   at least 9 s (R1405 ≥ 9) `[firmware]`. R451 is the grinder's, so the machine adjusts at most once per dose ground.
   A shot under 9 s still uses up that change `[live]`.
3. The error is e = R458 − R1405 × 10, the target less the shot's time. A shot with no flow counts as too slow, e =
   −32 `[firmware]`. The last three errors are kept.
4. With the dead band d = R459 and n = R456 shots averaged: when each of the last n errors lies beyond d, all with one
   sign, the size is m = |Σe ∓ n·2d/3| / n / 10, cut to 16. Anything else changes nothing (R452 2) `[firmware]`.
5. R452, R453 and R454 are set, R453 one up. The radio sends all three to the grinder on every good Modbus reply,
   about every 200 ms, whether they changed or not `[firmware]`. **A new adjustment is a change of R453.**

So the size is whole seconds of error, less two thirds of the dead band. **16 is a ceiling, not a measure:** it says
only that the shot was 16 s or more off.

### The units, as my machine keeps them

`V180` takes the error as R458 − R1405 × 10 `[firmware]`, and R1405 is whole seconds: a 31 s shot read 31 afterwards
`[live]`. So R458 and R459 are in tenths of a second: 300 and 10 mean a 30 s target within 1 s. `V18504` and
`V18710` compare R458 with R1405 directly `[firmware]`.

- The firmware's defaults are R458 25, R459 3 and R456 2 in `V180`, and R458 250, R459 30 in `V18710` `[firmware]`.
- The Wendougee app's grinder page (Connections, Commercial: Target time, Error time, Error count) writes R458, R459
  and R456, **each only when its field is changed**; the page shows what it last saved, not what the machine holds.
  Each changed away and back, it wrote R458 300, R459 10, R456 1 `[live]`.
- Until then my machine held R456 0 `[live]`. The firmware divides by it, so what 0 does is `[open]`; it may be why a
  21 s shot against a 30 s target came back at 16.
- With R456 at 1, each shot alone decides: the machine's only guard against an odd shot, its averaging, is off
  `[live]`.

## What the grinder must be, over Bluetooth LE

The machine's radio is the central; the grinder is a peripheral it finds by name and connects to `[firmware]`. Each
row has been seen working with my machine `[live]`: found by its name, connected to again by itself whenever it
advertised, FFE2 subscribed, FFE1 written, no pairing asked.

| What | The ARES's | Source |
|---|---|---|
| Name | Complete local name (AD type 9), 10 to 30 bytes, starting `WDGm_` and **not** `WDGm_M`, which is another grinder with other frames. Read from the advertising or the scan response. Ours is `WDGm_E64WS0001`, and at most 22 bytes so that it fits one advertising packet | `[firmware]` `gap_event_handler`, `slot_from_name` |
| Service | `0xFFE0`, its characteristics in order `0xFFE1`, `0xFFE2`, `0xFFE3` | `[firmware]` |
| From the grinder | Notifications on `0xFFE2`; the radio subscribes by writing `01 00` to its `0x2902` | `[firmware]` |
| To the grinder | Writes without response to `0xFFE1` | `[firmware]` |
| `0xFFE3` | Nothing the machine uses | `[firmware]` |
| Pairing | None: no bonding and no encryption are asked, so anyone in range can connect, and can claim to be the machine | `[firmware]` |
| Reconnecting | The radio scans every 6 s and connects again to the device it last saw under its saved name, when its auto-connect bit 1 (`bleAutoConn`) is set | `[firmware]` |

## The frame, both ways

    FF 55 <station hi> <station lo> <type> 00 <length> <payload> <sum>

The sum is the 8-bit sum of every byte after the first `FF`, through the payload's last `[firmware]`. The radio checks
neither the sum nor the length of what it receives `[firmware]`.

| Type | Way | Payload | What the radio does |
|---|---|---|---|
| `0x03` | grinder → machine | The station id, 2 bytes, big-endian | Takes it as the grinder's station id, whatever the frame's own station bytes; answers with `0x8A` `[firmware]` |
| `0x8A` | machine → grinder | `04 00` | The answer to `0x03` `[firmware]` |
| `0x20` | grinder → machine | R449, R450, R451, 16 bits each, big-endian | Taken only when the frame's station bytes are the id it holds; written to the main board every 200 ms, and the last values kept after a disconnect `[firmware]` |
| `0x20` | machine → grinder | R452, R453, R454, 16 bits each, big-endian | Sent every 200 ms while the grinder is connected `[firmware]` |

### The station id

The radio's station id is 0 at each connection `[firmware]`, so the grinder sends its `0x03` first, then its `0x20`
frames carrying the same id. **It is sent after the radio's write of the `0x2902` has finished:** sent from inside
that write's own event it was lost; half a second later the radio took it at once, answered `0x8A` and put the id in
its own frames `[live]`. Any id but `0x0000` and `0xFFFF` will do; which one an ARES sends is `[open]`.

An adjustment seen on the link, after a 21 s shot against a 30 s target:

    FF 55 00 01 20 00 06 00 01 00 01 00 10 8E

Station 1, type `0x20`: R452 1 coarser, R453 1, R454 16 `[live]`.

## What the machine makes of a shot

| Case | What the machine does |
|---|---|
| Several grinds before one shot | One adjustment at the shot's end: R451 changed once as far as it is concerned `[firmware]` |
| Two shots on one puck, or a second shot with no new grind | The second adjusts nothing: R451 has not changed `[firmware]` |
| A shot under 9 s | Nothing adjusted, and the dose's change of R451 used up `[firmware]` `[live]` |
| A shot far too slow, or with no flow | The size at its ceiling, 16 `[firmware]` |
| A shot by weight with the scale off | A 64 s shot of 112 ml with the scale off adjusted nothing: R453 stayed `[live]`. In the weight branch the time is checked only after the tare `[firmware]`; whether a shot stopped by hand adjusts is `[open]` |

## On the grinder's side

- **R451** is the only value the machine acts on, so the grinder sends in it a count that moves once per dose put in
  the cup: a failed grind with nothing in it, a purge or a grind by hand must not move it. After a restart the count
  must go on from where it was: a dose numbered again from 0 took the last one's number, and the machine adjusted
  nothing `[live]`.
- **R450 and R449** are read by nothing; ours sends the disc distance in µm and 0. What an ARES sends in them is
  `[open]`.
- **Bluetooth.** The grinder's radio module is an ESP32. Its stock firmware, ESP-Hosted FG `01.11`, reports
  capabilities `0x01`, Wi-Fi alone `[live]`. Ours (`../radio/`) reports `0x0d`, Wi-Fi and Bluetooth LE over SDIO, and
  Linux brings the controller up as `hci0` `[live]` (`hardware.md`, "The radio module and the nozzle light").
- **Unpaired by design.** The machine asks no pairing, so the grinder itself must tell the machine from an impostor.
  Ours keeps the machine's address once it is paired, on the panel or in the web app behind its admin's password, refuses any other, and takes at most one
  adjustment per dose. An address can be copied; the one-per-dose rule is what
  bounds a copy.

## Open

- What an ARES sends in R449, R450 and as its station id.
- What R456 = 0 does.
- Whether a shot stopped by hand adjusts.
- How many µm one step of size should be. On my grinder and beans, 8 µm finer took a 21 s shot to 37 s, about 2 s a
  µm, so about 0.5 µm a step; at 1.0 µm a step the requests swung finer and coarser in turn `[live]`, from two shots.
