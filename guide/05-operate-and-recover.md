# 5 · Using it, and recovery

[← Grind by Sync](04-grind-by-sync.md) · [Index](README.md) · [Next: command reference →](appendix-commands.md)

Day to day use, and, more to the point, every way back out when something goes wrong.

## Reaching it

**The panel** needs nothing. No sign-in, no password, no roles: whoever is standing at the grinder
owns it. Turn the knob to move, press it to choose; the two buttons grind and purge.

**Over the network**, three doors, all on your own Wi-Fi, none through anyone's cloud:

- **The web app**: `https://<grinder>/`, or by its mDNS name, `e64ws-<serial>.local`,
  `e64ws-35659A.local` on mine. A bookmark to the stock's own `.local` name no longer answers. Anyone on your
  network can see the home page and which firmware is in each slot. Everything that changes the
  grinder, or reads more than its surface, asks for the **admin's password**: the grinder's serial
  number until you set your own or remove it. Set your own. HTTPS uses a certificate the grinder
  makes itself, so your browser complains once, because nobody sold you a certificate. Before you
  accept it, check its SHA-256 fingerprint against the one on the panel, under **Info → Web
  Certificate**; if they differ, something between you and the grinder made it. Plain
  HTTP only sends you to HTTPS, so no password crosses your network in clear.
- **The API**: the same server. HTTP under `/api`, and the WebSocket `/api/events`, which pushes
  the grinder's state at every change. It can drive the discs. It never starts a grind: a grinder
  that starts by itself because a script misfired is how fingers get hurt.
- **SSH**, by key only, as root:
  ```bash
  ssh -i ~/.config/coffee/grinder-key root@<grinder> 'a shell script'
  ssh -i ~/.config/coffee/grinder-key root@<grinder> 'cat > /tmp/FILE' < FILE
  ```
  The key is the one whose public half went into the image at the build (chapter 1). There is no
  password to try: the grinder refuses every one.

## The panel

| Main screen, a named recipe | Menu | Recipes |
|---|---|---|
| ![main screen](images/main-name.png) | ![menu](images/menu-main.png) | ![recipes](images/menu-recipes.png) |

| A recipe | Its name | Its disc distance |
|---|---|---|
| ![recipe](images/menu-recipe.png) | ![naming a recipe](images/menu-recipe-name.png) | ![recipe disc distance](images/menu-recipe-dd.png) |

Recipes have names. Up to 16 characters, typed on the panel's own keyboard, shown on the main
screen under the dose and everywhere else a recipe is named, the web app included. A recipe with
no name is "Recipe N", as before. The factory reset clears them.

Grinding is the stock's, mode for mode: by weight, by time, and by hand. One difference: when the
grinder is asleep, the first press of any button or the knob only wakes it, and a grind takes a second
press. The stock grinds on that first press of the top button.

| By weight | By time | By hand |
|---|---|---|
| ![by weight](images/grinding-weight.png) | ![by time](images/grinding-time.png) | ![by hand](images/grinding-manual.png) |

The **Service** menu holds the calibrations and the factory reset. The **Disc distance** screen is
the knob's click:

| Service | Disc calibration | Disc distance |
|---|---|---|
| ![service](images/service-menu.png) | ![disc calibration](images/service-disc-calibration.png) | ![disc distance](images/disc-distance.png) |

**Settings**, **Notifications**, **Info** and **Connectivity** are in the main menu, as on the
stock panel. **Grind by Sync** is ours, after Settings (chapter 4).

| Settings | Notifications | Info | Wi-Fi |
|---|---|---|---|
| ![settings](images/settings.png) | ![notifications](images/menu-notifications.png) | ![info](images/menu-info.png) | ![wifi](images/connectivity-wifi.png) |

## The web app

The panel's menus, laid out for a screen wider than 480 pixels. Light or dark, as your system
says or as you pick.

| Page | What it has |
|---|---|
| **Grinder** | The scale live with its last minute, the disc distance on the panel's own bar, the last grind, the alerts, the firmware and the radio module. Open to anyone on your network |
| **Recipes** | Every recipe: its name, mode, amount, type, icon, portafilters, disc distance, brew weight, whether it shows on the grinder, and its Grind by Sync with the Bookoo scale. The portafilters and their scan |
| **Log** | Statistics, every grind, the alert history, the service log |
| **Settings** | Every row of the panel's Settings |
| **Grind by Sync** | The Data S and the Bookoo scale, the same sections and rows as the panel (chapter 4) |
| **Service** | The calibrations, the counters, the resets and the factory reset. Each destructive one asks twice |
| **Network** | The Wi-Fi, a scan, a connection, the diagnosis |
| **System** | The grinder's information, burr health, the clock, a download of the database, a restart |
| **Firmware** | Both slots, and a new package into the one not running (chapter 2). The slots are open to anyone; the install is the admin's |
| **Password** | The admin's password: the serial number, your own, or none |

| Grinder | Recipes |
|---|---|
| ![home](images/web-home.png) | ![recipes](images/web-recipes.png) |

| Log | Settings |
|---|---|
| ![log](images/web-log.png) | ![settings](images/web-settings.png) |

| Service | Network |
|---|---|
| ![service](images/web-service.png) | ![network](images/web-network.png) |

| System | Password |
|---|---|
| ![system](images/web-system.png) | ![password](images/web-password.png) |

| Signed out | Dark | On a phone |
|---|---|---|
| ![signed out](images/web-home-signed-out.png) | ![dark](images/web-home-dark.png) | ![phone](images/web-home-phone.png) |

## Updating, day to day

New versions go in over the network, one slot at a time, with confirm and roll back. Build and
sign a `.swu` (chapter 1), check it, copy `/data/coffee` to your computer, then drop the package on
the web app's Firmware page or run `coffee-update install` over SSH. The whole procedure is in
[chapter 2](02-install.md#putting-a-new-version-on). A bad image rolls back by itself.

## Recovery — the ways back

This is the section to read *before* you need it. In rough order of "how far back":

### The main program died
If `coffee-control` exits, the boot script restarts it (up to 5×/boot when running alone). If it's
truly stuck and nothing feeds `/dev/watchdog`, the board's **32-second hardware watchdog resets
it** — and with A/B that's a recovery, not a brick.

### The grinder dropped off the network
The panel can show the Wi-Fi as connected while nothing reaches the grinder, once. So the
grinder asks its router every 20 seconds; once three answers in a row are missing, **Connectivity →
Status** says **Failed** until the router answers again, and the web app's Network page says the
same. A power cycle brought it back. What led up to it is in the logs it kept (below).

### What it said: the logs
What the programs and the kernel say is kept in memory, and copied onto the data partition only when
something happens, so that the grinder's storage isn't worn by a log nobody reads: when the network is
lost, when a program ends that shouldn't, before every reboot, and once an hour if anything was said.
This boot's copy and the last boot's are in `/data/log/system/current` and `/data/log/system/previous`,
each with `saved.txt`, why and when each copy was made. A power cut loses only what was said since the
last copy. `coffee-logs show` lists them over SSH; the live logs are `/run/coffee-*.log`.

### A new firmware slot is bad
You installed into the other slot and it won't boot or won't confirm. **It rolls back by itself:**
`ustate` makes the new slot a one-shot try, and if `coffee-update confirm` doesn't run (socket
never comes up), U-Boot's `rollback.scr` returns you to the old slot at the next boot. Nothing
to do but wait for the reset. (You checked the package first, as chapter 1 says, and you kept the
old slot — so there's always a good one.)

### The radio module (Wi-Fi/BLE) is bad
The self-restoring trial (chapter 3) puts the known-good module backup back automatically, over the
local wire, with no network, if the new module firmware doesn't bring up both Wi-Fi and BLE by the
fourth boot. If you ever need to force it by hand (on a shell): `coffee-module write <backup> 0`
then `coffee-module run`. The ESP32 ROM can't be overwritten, so this always works.

### The burrs moved, or the distance is unknown
Every drive stays within the stock's own range, and a watcher stops the motor if the program
driving it dies. If the distance store is found **locked** at boot (a drive was cut off), the
position is unknown and `DiscCalibrationMissing` is raised until a **disc calibration** (Service
menu), or a drive that completes, makes the distance known again. You never lose a known-good
position silently.

### All the way back to stock
There is no button for it, and that is on purpose. Once ours runs alone, the stock system is gone
from the grinder, and our updater installs only packages signed with *your* key, so the maker's
own package is refused. The stock's settings stay on the data partition, read-only, in
`/data/stock`. Putting the stock system back into a slot is not written or tried.

## A troubleshooting quick-reference

| Symptom | Look at |
|---|---|
| Can't SSH in | Wi-Fi up? **Connectivity → Status** says **Failed** when the router stopped answering: power cycle it, then read `/data/log/system/previous`. The module trial may have self-restored to stock Wi-Fi — still reachable. |
| Panel blank but motor behaves | `coffee-screen` crashed; `coffee-control` is fine (that's the whole point). It restarts. |
| Burrs won't move | `DiscCalibrationMissing` (a locked store): run a disc calibration. A distance outside the stock's range is clipped to it. |
| Update refused | downgrade (refused by design), wrong signing key, or a damaged U-Boot env (libubootenv 0.3.8 refuses it loudly). Run `coffee-update check FILE`. |
| Data S won't link | Grind by Sync, Status. "Not running" means `coffee-ares` found no Bluetooth controller: the module's firmware must be ours (chapter 3). |
| Bookoo scale won't pair | Grind by Sync with the scale must be on to search, and the Data S must not hold the scale: it takes one connection at a time. |
| The serial number no longer signs in | Someone set their own password. Delete `/data/coffee-app/password` over SSH and the serial number is the password again. |
| Grind by Sync moves too much / too little | **µm per Step** for the Data S, **Largest Change** for either. Keep **Apply to Recipe** off while you learn the first (chapter 4). |

Next: [the command reference →](appendix-commands.md)
