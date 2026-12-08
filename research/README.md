# Research

What the firmware rests on: the grinder's hardware, how my firmware is put together, and the two Bluetooth links it
speaks. These notes say what is true and how it was learnt; [the guide](../guide/README.md) says how to do things
with it.

| Note | What it covers |
|---|---|
| [`hardware.md`](hardware.md) | The board: every input and output, its pin, device, register and level, and how our kernel shows it. The code reaches the hardware only as this map says |
| [`architecture.md`](architecture.md) | Our Linux, the programs, the socket between them, the database, the disc distance, the two ways a boot goes |
| [`parts.md`](parts.md) | Every part in full: where it is, what it does, the control program's requests, the stock's limits on a distance, and how far each part is proven |
| [`wendougee-link.md`](wendougee-link.md) | The Wendougee Data S's grinder link: its registers, how it works out an adjustment, what the grinder must be over Bluetooth LE, the frames |
| [`bookoo-link.md`](bookoo-link.md) | A Bookoo scale over Bluetooth LE: finding it, its frames and commands, a brew time from them, what the kernel needs |

## Where each fact comes from

Every fact carries a tag. It matters when you decide how far to trust one on *your* grinder:

| Tag | Means |
|-----|-------|
| `[live]` | measured on my grinder |
| `[firmware]` | read from the vendor's decompiled software |
| `[dt]` | from the vendor's device tree |
| `[bench]` | seen on a virtual grinder, in the screen program's renderer, or on a bare ESP32, not on the grinder |
| `[community]` | reported by others, not checked |
| `[open]` | not settled |

A `[live]` fact is true on one grinder, mine: board `HEM-HSG-HMI-P01` rev `c200`, stock firmware `V01.16` build 24.
