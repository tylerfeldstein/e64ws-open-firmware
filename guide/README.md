# The guide: your grinder, your firmware

What this firmware is, how to build it, how to put it on a grinder, how to use it, and how to get out of trouble. Written for you, on your grinder, not mine.

The hardware is the Mahlkönig E64 WS: the single-dose espresso grinder with the colour panel, two buttons and a knob, on the board `HEM-HSG-HMI-P01`. That is the only reason the maker's name is here. Everything below runs on that hardware and owes the maker's servers nothing.

This guide says how to do each thing. What it rests on, the hardware, the parts and the links to the Data S and the Bookoo scale, each fact tagged with where it was learnt, is in [`../research/`](../research/README.md).

---

## What it does

Everything the stock grinder does, except talk to a cloud. Plus a few things the stock never did.

| On the panel | In a browser |
|---|---|
| <img src="images/main-name.png" alt="The main screen: a named recipe, 19.0 g by weight, at 69 µm" width="400"> | <img src="images/web-home.png" alt="The web app's home page: the scale live, the disc distance, the last grind" width="400"> |

- **Grinding**, by weight, by time and by hand, the purge, portafilter detection. The algorithms are the stock's own, read from its code, so a dose lands where it always did.
- **Recipes with names**, typed on the panel or in the browser. The stock firmware gave you "Recipe 1" through "Recipe 6" and that was that.
- **Every menu** of the stock panel: settings, service, calibrations, notifications, Wi-Fi, the setup and dial-in wizards, in English, with its own icons, in the same open typeface its font is cut from.
- **A web app** on your own network, over HTTPS, with every page the panel has and a few it hasn't, like the grind log and a download of the database. A password guards what changes the grinder: the serial number, until you set your own or remove it. The panel never asks.
- **A local API.** HTTP, and a WebSocket that pushes the state as it changes. Yours to script.
- **Grind by Sync**: after each shot, the next one's grind moves by itself. With a Wendougee Data S espresso machine, or with a Bookoo scale. Nobody's cloud in between.
- **Signed updates** into the slot you aren't running, with an automatic fall back to the old slot if the new one doesn't come up. Signed with *your* key, not ours, not the maker's.
- **Key-only SSH.**

What it doesn't do: phone home, ask you to make an account, collect "usage data", or accept firmware from anyone but you.

---

## Read this first

**You are replacing the operating system and every program on a grinder, with software its maker didn't write.** That can be undone, and this project goes a long way to keep it that way, but only if you keep the rules.

- **It has run on one grinder: mine.** Serial `35659A`, board `HEM-HSG-HMI-P01` rev `c200`, stock firmware `V01.16` build 24. Yours may differ in ways that matter ("[What is specific to my grinder](#what-is-specific-to-my-grinder)", below).
- **The burrs can move.** The firmware drives the motor that sets the disc distance, within the stock's own range (5 to 391 µm on mine). A watcher stops the motor if the program driving it dies, and a drive stops on a stall, a fault or too much current ([`../research/architecture.md`](../research/architecture.md)). Before every install the stored distance is read, and again after.
- **Two system slots, A and B.** You install into the slot you are *not* running and keep the running one as the fallback. You never write both at once. If the new slot fails to start, U-Boot goes back to the old one by itself.
- **The board has a hardware watchdog.** If the control program dies and nothing feeds it, the board resets in about 30 seconds. With A/B that's a recovery, not a brick.
- **The radio module can't be bricked.** Its ESP32's boot ROM is in silicon, so its original firmware can always be written back (chapter 3).

Every chapter ends in a state you can leave the grinder in. If something makes you uneasy, stop at the end of one.

---

## Who this is for

You own one of these grinders. You are comfortable with a Linux shell, `ssh` and Docker, and have an afternoon. And you want one or more of:

- firmware on it that answers to you: no cloud, a local web app, a local API;
- your recipes named, not numbered;
- the grind adjusted after each shot, by a **Wendougee Data S** or a **Bookoo** scale, without a vendor's server in the loop.

You do **not** open the grinder or attach a programmer. Everything goes over the network, the radio module included.

---

## The shape of the whole thing

![The whole system: your computer, the grinder, the Data S, the Bookoo scale](diagrams/system-overview.svg)

Every diagram is in [`diagrams/`](diagrams/):
[system overview](diagrams/system-overview.svg) ·
[eMMC A/B slots](diagrams/emmc-ab-slots.svg) ·
[software architecture](diagrams/architecture.svg) ([research](../research/architecture.md)) ·
[radio module trial](diagrams/radio-trial.svg) (ch. 3) ·
[Grind by Sync sequence](diagrams/grind-by-sync-sequence.svg) (ch. 4).

---

## The chapters

| # | Chapter | What it covers |
|---|---------|----------------|
| 0 | [From the stock firmware](00-from-stock.md) | Getting into a stock grinder, ours tried in the spare slot beside the stock system, then replacing it |
| 1 | [Building it](01-build.md) | Docker, Buildroot, your own signing key, the image, the checks |
| 2 | [Installing it](02-install.md) | A/B slots, a new version into the other slot, confirm and roll back, the boot |
| 3 | [The radio module](03-radio-module.md) | Backing up the ESP32, flashing ours (Wi-Fi and Bluetooth), the self-restore trial |
| 4 | [Grind by Sync](04-grind-by-sync.md) | Pairing the Data S or a Bookoo scale, the settings, what a request does |
| 5 | [Using it, and recovery](05-operate-and-recover.md) | The panel, the web app, the API, troubleshooting, every way back out |
| A | [Command reference](appendix-commands.md) | Every command in one place |
| B | [Every screen](appendix-screens.md) | Every screen of the panel and every page of the web app |

Read them in order the first time. Chapter 0 is for a grinder still on the stock firmware: start there if yours is, and at chapter 1 if it already runs ours. For how the pieces fit together before you start, read [the architecture](../research/architecture.md).

---

## What you need

**On your computer:**

- Docker. The image and the checks build in throwaway containers; nothing is installed on your machine.
- `python3`, `ssh`, `git`, OpenSSL.
- This repository, cloned.
- About 20 GB free, and a few hours for the first full build.

**On the grinder, before you start:**

- It on your network, and its address.
- The stock firmware `V01.16` build 24 or `V01.14-2`, if it is not on ours yet. Those have the way in that [chapter 0](00-from-stock.md) uses; a newer build may not, which I haven't checked. Yours already on ours: start at chapter 1.

**One thing you must make yourself:**

- **Your own signing key.** The grinder installs only updates signed by the key whose public half is in its image. Generate yours, build your own image with its public half in it. You can't install my packages, and you wouldn't want to: then I'd own your grinder, which is the whole problem this project exists to solve. Chapter 1.

---

## What is specific to my grinder

These values are mine. Find yours; the chapters say where each is used.

| Thing | Mine | Where it comes from |
|-------|------|---------------------|
| Grinder address | `10.250.250.105` | your network's DHCP |
| Serial / host name | `35659A` / `e64ws-35659A` | the board's EEPROM, `/proc/device-tree/hde/sernr`; the host name is `e64ws-` and that number, its hotspot `E64WS-` and that number |
| Web app password, at first | the grinder's serial number | the number on its type plate and in the panel's Info (the stock's `grinderSn`), not the board's serial above |
| Stock firmware | `V01.16` build 24 | the vendor; yours may be newer, or patched |
| Stored disc distance | `68.8 µm` | the grinder's `/db/lockedDdStore.json` |
| Signing key | `~/.config/coffee/swupdate-key.pem` | **you make your own** (chapter 1) |
| SSH key to our system | `~/.config/coffee/grinder-key` | **you make your own** (chapter 1) |
| Name the Data S links to | `WDGm_E64WS0001` | the name your Data S looks for |

Two keys live on your computer and never in a repository: `~/.config/coffee/swupdate-key.pem` (your signing key) and `~/.config/coffee/grinder-key` (your SSH key). Chapter 1 makes them.

---

## How far to trust this on your grinder

This guide was written from one grinder, mine. Where something was only tried on a simulated grinder, or isn't settled, it says so in plain words. The [research notes](../research/README.md) carry the provenance of every fact, each one tagged with where I learnt it.

The panel's pictures are the screen program's own, drawn by its checks from made-up states (`programs/screen/test.sh`); the same code draws the real panel. The web app's pictures are from my grinder.

Start with [chapter 0](00-from-stock.md) on a stock grinder, or [chapter 1](01-build.md) on one already running ours.
