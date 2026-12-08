# A Bookoo scale over Bluetooth LE

A Bookoo scale gives Grind by Sync the one thing it needs, each shot's brew time, with no espresso machine and no
cloud involved: the grinder connects to the scale, reads its timer and weight, and works the brew time out itself.
This note covers the scale's protocol, how it behaves, and what the grinder's kernel needs in order to talk to it.
What ours then does with a shot is in `../guide/04-grind-by-sync.md` and `parts.md`.

Tags: `[community]` from Bookoo's own published protocol, not checked on a scale; `[live]` seen with my scale and
grinder; `[bench]` tried on the bench alone; `[open]` not settled.

The protocol is Bookoo's own, MIT licensed: `github.com/BooKooCode/OpenSource`, `bookoo_mini_scale/protocols.md`
and `bookoo_ultra_scale/protocols.md`, as of 2026-11-17 `[community]`. Three decoders written by others read the
weight frame the same way, byte for byte: Beanconqueror's (`graphefruit/Beanconqueror`,
`src/classes/devices/bokooScale.ts`), `aiobookoo`, the library behind Home Assistant's Bookoo integration
(`makerwolf/aiobookoo`), and its fork for the Ultra (`Esojma-Silverbullet/aiobookoo-Ultra`), as of 2026-12-07
`[community]`.

## Finding it

- **By name.** A scale advertises a local name starting `BOOKOO_SC`: the Themis, the Mini and the Ultra alike, so the
  name does not tell the models apart `[community]`. `BOOKOO_EM` is Bookoo's espresso monitor, a pressure sensor,
  not a scale.
- **Its address** is random static `[live]`. Bluetooth lets such an address change only at a power cycle; whether a
  Bookoo's does is `[open]`. If it does, a scale kept by its address has to be paired again after one.
- **One connection at a time.** A connected scale stops advertising. With my scale on and linked to the Data S, a
  20 s search from the grinder heard 68 devices and no `BOOKOO_SC`; with the Data S off, the grinder found the scale
  at once `[live]`. The Data S must not be holding the scale while the grinder uses it.

## Talking to it

- **No pairing.** Nothing is bonded and nothing is exchanged. The grinder connects, finds service `0x0FFE`, writes
  `01 00` to the `0x2902` of `0xFF11`, and the scale sends its weight from then on `[community]` `[live]`.

| UUID | What |
|---|---|
| `0x0FFE` | The scale's service |
| `0xFF11` | Notified: the weight frames, and on the Ultra its auto-mode events (`03 0D`) |
| `0xFF12` | Written: commands |

### The weight frame

A notification of `0xFF11`, 20 bytes, starting `03 0B`, every number big-endian `[community]`:

| Bytes | What |
|---|---|
| 0 to 1 | `03 0B` |
| 2 to 4 | The scale's timer, ms |
| 5 | The unit: `01` grams, `02` ounces on the Ultra; the weight is in grams either way |
| 6 | The weight's sign: `-` (`0x2D`) negative; `+` (`0x2B`), a space or `0x00` positive |
| 7 to 9 | The weight × 100, g |
| 10 | The flow's sign, as the weight's |
| 11 to 12 | The flow × 100, g/s |
| 13 | The battery, % |
| 19 | The XOR of bytes 0 to 18 |

A frame whose XOR is wrong, or whose sign byte is none of those four, is dropped. Bookoo's documents give the sign
only as "+/-"; the decoders take `0x2D` for `-`, and the Ultra's takes `0x2B` or `0x00` for `+` `[community]`.
`aiobookoo` itself reads the timer and the weight from two bytes each, not three, so it loses anything above
655.35 g or 65.5 s; its fork for the Ultra reads three, as ours does. My scale's first frames read 0.20 g, timer 0,
battery 20 % `[live]`.

### Commands

Six bytes written to `0xFF12`: `03 0A <op> 00 00 <XOR of the five>` `[community]`.

| Op | What |
|---|---|
| `01` | Tare |
| `04` | Start the timer |
| `05` | Stop it |
| `06` | Reset it |
| `07` | Tare and start |

The scale answers none; its next weight frames show what it did. The timer commands act only in the scale's timing
mode, which only its own buttons choose `[community]`. Ours sends none: the timer is the scale's, started on the
scale or by its auto mode.

## A brew time from the frames

The scale sends no "shot" event, so a shot is worked out from its timer and weight. The brew time is the scale's own
timer, as the scale shows it. Ours (`../programs/bookoo/shot.hpp`) reads it so `[bench]`:

1. A shot starts when the timer runs up from 0. After a shot the timer must go back to 0 before another can start, so
   that no shot is counted twice. One already running when the scale is first heard is not counted.
2. It ends at whichever comes first:
   - the timer stopped (unchanged for 1.5 s): the brew time is the timer's;
   - the weight settled (no gain of 0.1 g in 4 s): the timer's when the weight last rose;
   - the cup taken away (10 g below the most it weighed): the timer's when the weight last rose.
3. Its weight is the most the cup weighed. Under 5 g it is no shot.

A whole shot from a real scale has not yet been seen through `[open]`.

## What the grinder's kernel needs

The grinder talks to the scale as a Bluetooth LE central on the same controller (`hci0`) on which it advertises to
the Data S as a peripheral, using the kernel's own sockets with no BlueZ daemon. Each of these was found on the
grinder `[live]`, from the kernel's source (`net/bluetooth/`, Linux 7.3):

- **LE on.** The management interface's Set Low Energy must be sent, as BlueZ's daemon would. Without it every
  connection is refused at once with `ECONNREFUSED`.
- **Discovery, never raw HCI scanning.** The kernel takes a raw scan's enable for a discovery of its own and never
  ends it; from then on it starts no scan for a connection, and every connection waits forever. A discovery the
  kernel holds to be running is stopped before a new one starts.
- **Both roles at once.** The experimental "LE simultaneous roles" feature (UUID `671b10b5-42c0-4696-9227-eb28d1b049d6`)
  must be on; this controller has it. Without it the kernel stops all advertising while it connects as a central,
  and never starts it again.
- **The peripheral's links kept apart.** The kernel hands a listening attribute-channel socket every new LE link
  that has no client channel of its own: the advertiser was once given the scale's link as if the Data S had
  connected. The advertiser must check its role in each link, from the kernel's list of the controller's
  connections, and serve only those where the grinder is the peripheral.
- **Advertising sent again.** After the controller had been used as a central, the Data S did not find the grinder
  until its advertising was sent anew. Ours sends it again every 15 s while no machine is connected.
- **Connections fail now and then.** With my scale, a connection often failed after about 8 s with `ENOSYS`: the
  kernel's word for an HCI status it has no errno for, most likely `0x3E`, "Connection Failed to be Established"
  (`net/bluetooth/lib.c`, `bt_to_errno`). The next try, 5 s on, held, 8 s after it began. Ours waits up to 20 s for
  each try and tries again 5 s after one ends.

## Open

- A whole shot from a real scale, end to end.
- Whether the scale's address survives a power cycle.
- The Data S finding the grinder again after a power cycle while the grinder is searching for, or holding, the
  scale.
