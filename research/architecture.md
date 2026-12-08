# The architecture of my firmware

[Research](README.md) · [The guide](../guide/README.md)

This is what runs on the grinder once ours has replaced the stock system: our Linux, five
long-running programs, a local socket between them, one SQLite database, and the development
store of the disc distance. Each part in full, and how far it is proven, is in
[`parts.md`](parts.md); this note is the map of it.

## Our Linux

A Buildroot system built for the STM32MP151A, entirely ours — nothing of the stock OS is kept.

| Piece | Version / note |
|---|---|
| Buildroot | 2026.11 (GCC 16.2, glibc 2.44, BusyBox 1.38, Dropbear 2026.94) |
| Kernel | Linux 7.3.7, mainline, with our device tree + our drivers |
| Device tree | `os/board/dts/`, built on `stm32mp151.dtsi`, written from the board's hardware map |
| Panel driver | `os/package/coffee-panel/` — a DRM driver for the ST7796U |
| Radio driver | `os/package/coffee-esp-hosted/` — Espressif ESP-Hosted FG `fg-v0.0.5` + two patches for newer kernels |
| GUI toolkit | LVGL 9.6.0, static-linked into the screen program, drawing straight to the framebuffer |
| Web server | Mongoose 7.24, built into `coffee-app`; the app itself is TypeScript and Preact, built by Vite at image time |
| Also | SWUpdate + libubootenv (updates), OpenSSL, avahi (mDNS), dnsmasq, ntpd, e2fsprogs, Dropbear (key-only SSH) |

The newest stable of everything is taken from each registry's `latest` at the time it is chosen
and pinned exactly (a project rule); a few packages are built from newer sources than Buildroot's
own via `os/newer-packages/` (notably SWUpdate `2026.12` and libubootenv `0.3.8` — the guide's
[chapter 1](../guide/01-build.md) explains why 0.3.8 matters for update safety).

## Two programs, and why

The design decision that shapes everything: **a control program owns the hardware; the screen is
a separate program that asks it for everything over a local socket.** The reason is blunt — *a
screen that crashes must never leave a motor running.* Because the control program is the sole
owner of the watchdog, the scale, both motors and the database, the UI can die, restart, or hang
and the hardware stays safe (and the board's own 32 s watchdog is the backstop under that).

The long-running programs:

| Program | Role |
|---|---|
| **`coffee-control`** | The one owner of the hardware: watchdog, scale, grind motor, adjustment motor, and the database. Driven by `poll()` on the scale buffer, a 20 ms timer, and its socket `/run/coffee-control.sock`. ~14% CPU while weighing (it reads every one of 20,000 ADC conversions/second). |
| **`coffee-screen`** | The LVGL UI on the panel. Owns no hardware; every reading and every action goes over the socket. Started only after the control socket appears. |
| **`coffee-app`** | The web app and the API: HTTPS on 443 with a certificate the grinder makes itself (HTTP on 80 only redirects to it), the WebSocket `/api/events` that pushes the state, and the firmware update. It holds no logic of the grinder's: every answer is the control program's. What changes the grinder, or reads more than its surface, needs the admin's password (the grinder's serial number until the admin sets another or removes it); the panel never asks for one. It may drive the discs; it never starts a grind. |
| **`coffee-ares`** | Makes the grinder look like the Data S's own grinder over Bluetooth LE, for Grind by Sync (the guide's [chapter 4](../guide/04-grind-by-sync.md)). Started after Wi-Fi; ends after 30 s if there is no Bluetooth controller. |
| **`coffee-bookoo`** | Finds, pairs and holds a Bookoo scale over Bluetooth LE, and tells the control program each shot's time, for Grind by Sync with the scale (the guide's [chapter 4](../guide/04-grind-by-sync.md)). Same controller, same 30 s rule. Neither Bluetooth program moves anything: they ask the control program, as the screen does. |

![The programs, the socket, and the one owner of the hardware](../guide/diagrams/architecture.svg)

Plus single-shot helpers that `coffee-control` and the boot script invoke: `coffee-grind`,
`coffee-scale`, `coffee-adjust` (all behind the control program in normal use), `coffee-wifi`,
`coffee-module` / `coffee-radio-trial` (the radio module, the guide's [chapter 3](../guide/03-radio-module.md)), `coffee-update` ([chapter 2](../guide/02-install.md)),
`coffee-data` (the data partition), `coffee-return` (hand the grinder back to stock), and
`coffee-bringup` (milestone 1; run by hand over SSH with `coffee-control` stopped, since both feed
the watchdog).

All of it is one C++20 CMake project under [`../programs/`](../programs/), with
a shared `board/` layer (paths, devices-by-name, GPIO lines, baud rates) so no device number is
ever hard-coded.

## The socket protocol

`/run/coffee-control.sock` speaks one JSON object per line. A flavour of it (full list in
`README.md`):

- Reads: `{"get":"state"}`, `{"get":"recipes"}`, `{"get":"portafilters"}`, `{"get":"settings"}`,
  `{"get":"counters"}`, `{"get":"grinds","n":N}`, `{"get":"alert_history"}`, `{"get":"info"}`,
  `{"get":"network"}`, `{"get":"clock"}`, `{"get":"ares_requests","n":N}`.
- Grinding: `{"do":"grind","recipe":N}` / `{"grams":G}` / `{"seconds":S}`, `{"do":"manual"}`,
  `{"do":"purge"}`, `{"do":"stop"}`, `{"do":"abort"}`, `{"do":"tare"}`.
- Buttons as the screen reads them: `{"do":"button","name":"top","event":"click"}` (also
  released/long; knob click/long; home click), and `{"do":"screen","grind_start":true}` to allow
  a button or portafilter to start a grind.
- Recipes / settings: `{"do":"select","recipe":N}`, `{"do":"setting","key":K,"value":V}`,
  `{"do":"recipe","recipe":N,"field":F,"value":V}`, where `name` is one of the fields: at most 16
  characters, kept in our own table, since the stock has nowhere to put one.
- The burrs: `{"do":"move","counts":N}` and `{"do":"distance","um":X}` — both bounded by the
  stock limits.

The web app reaches the same socket through `coffee-app`, behind an allowed list: never a grind, a
purge, a button or the screen's own requests.

The grinding logic inside `coffee-control` is a state-for-state reimplementation of the stock
controller, by its own numbers, read from the decompiled sources — grind by weight (with learned
overshoot), grind by time, manual grind, purge, portafilter detection, the alert manager, the
grinding "routine" as C++ coroutines mirroring the stock's `[firmware]`.

## The database

One SQLite file, owned by `coffee-control`:

- **The stock's own tables, at the stock's schema 31**: recipes, portafilters, settings, the
  grind, alert and event logs, each value kept in the stock's unit, minus the cloud's rows.
- **Our tables**: `machine_config` (the stock `HsgConfig.json`, one key per row), `counters` (the
  stock `machineCounters.json`) and `recipe_names`.
- **A one-time import at first start:** it reads the stock data *once*, read-only, from a copy in
  `/run` (so the `-wal` with the stock's newest rows is read too), all-or-nothing. Recipes,
  portafilters, settings and counters come across; anything holding a password or sign-in is
  stored only as "set," never given out.

Once ours has replaced the stock system, the database lives on its own data partition at
`/data/coffee/`, which an update never touches (the guide's [chapter 2](../guide/02-install.md)). While ours is only tried in slot B
beside the stock system, it is `/var/lib/coffee/coffee.db` on slot B's root filesystem, and the
import runs again after each install there.

## The disc distance

The control program keeps its own distance store `dd-store.json` beside the database, exactly as
the stock keeps `lockedDdStore.json`: `ddValue` in tenths of a µm plus `locked`, written with
fsync+rename, locked as a drive starts and unlocked with the distance reached as it ends, the live
counter added to it at start. A store found **locked** at start means a drive was cut short — the
disc position is unknown, and `DiscCalibrationMissing` is raised until a disc calibration, or a
drive that completes, makes the distance known again. A drive goes only within the stock's own
range, 5 to 391 µm here.

## Two ways our system boots

The boot script (`os/board/rootfs-overlay/etc/init.d/rcS`) decides its mode by whether a partition
labelled `coffee-data` exists:

- **Tried (in slot B, beside stock)** — no `coffee-data` partition yet. It *first* sets the stock
  system for the next reset (so a power cut returns you to stock), runs under the stock's host
  name, starts control → screen → app, joins the network, starts SSH/mDNS/ntpd, then **after a set
  time (default 30 min) hands back to stock** via `coffee-return` (app and screen stopped, then
  control, the adjustment counter driven back to 0 first). A `reboot` does the same. With no
  network, it hands back at once ("no network, so no way in").
- **Alone (after the replacement)** — the `coffee-data` partition exists. The same programs run
  from it, with **no timer and nothing set back**; the control program is restarted up to 5× per
  boot if it exits, and the discs are left where they are.

The full ordered boot sequence (including the radio-module self-restore trial and the
confirm/rollback step) is in the guide's [chapter 2](../guide/02-install.md#the-boot-sequence).
