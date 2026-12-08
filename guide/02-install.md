# 2 · Installing it on the grinder

[← Building it](01-build.md) · [Index](README.md) · [Next: the radio module →](03-radio-module.md)

This chapter writes to your grinder: it puts a new version of ours on a grinder that already runs
ours. Run everything from this folder, with `os/out/` freshly built (chapter 1).

> A grinder still on the stock system is [chapter 0](00-from-stock.md): ours goes into the spare
> slot beside the stock system first, `install.sh`, and replaces it only once it has proven itself.

## How the slot math works

The installer always writes **the other slot**, derived from the running kernel's `root=`:

```
running /dev/mmcblk1p4 (slot A)  ─writes─▶  slot B  /dev/mmcblk1p5
running /dev/mmcblk1p5 (slot B)  ─writes─▶  slot A  /dev/mmcblk1p4
```

An install is **refused if the other slot holds the stock system** (detected by a stock init
script): an update never overwrites the stock system's last copy by accident.

## Putting a new version on

A new version is one signed package, put into the slot you're *not* running. Build it and sign it on your computer (chapter 1):

```bash
sh os/build.sh
python3 -I update/package.py os/out os/out/coffee.swu
```

and check it as chapter 1 says.

Then copy `/data/coffee` to your computer:

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'tar -C /data -cf - coffee' > ~/Documents/coffee-data-$(date +%Y%m%d).tar
```

and install it one of two ways.

**In the browser.** The web app's **Firmware** page shows both slots, the running one and the
fallback. Sign in, choose the `.swu` or drop it on the page. It is sent in 1 MiB pieces, checked
exactly as an install would check it, written into the other slot, and the grinder restarts into
it; the page follows each step. It refuses while the grinder grinds.

<img src="images/web-firmware.png" alt="The web app's Firmware page: the running slot, the fallback, and a package to choose" width="480">

The panel follows the same update with its own screens:

| Uploading | Writing the new image | Restarting |
|---|---|---|
| ![upload](images/firmware-update-upload.png) | ![image 1](images/firmware-update-image1.png) | ![reboot](images/firmware-update-reboot.png) |

**Over SSH.** The same updater, `coffee-update`, by hand:

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'cat > /tmp/coffee.swu && sha256sum /tmp/coffee.swu' < os/out/coffee.swu
shasum -a 256 os/out/coffee.swu      # the same sum, or copy it again
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'coffee-update check /tmp/coffee.swu'
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'coffee-update install /tmp/coffee.swu'
```

What it can do:

- `coffee-update status` — slots, running version, staged package.
- `coffee-update check FILE` — verify exactly as an install would (signature against
  `/etc/swupdate/public.pem`, hardware `100`, **not a downgrade**); writes nothing.
- `coffee-update install FILE` — verify, then write the **other** slot and reboot into it once.
- `coffee-update confirm` — run at next boot once the control socket answers.


### Confirm and rollback (why a bad update can't brick you)

An install sets the new slot plus `ustate=1` — a **one-shot try**. At the next boot:

- If the control socket comes up and `coffee-update confirm` runs with the new slot actually
  booted → `ustate=2` (confirmed), `coffee_tries=0`. The update sticks.
- Otherwise → `ustate=3` (rolled back), and the next boot returns to the other (old) slot.
- If `confirm` never runs at all (the control program never answers), the new slot still gets only
  that one boot: at the next, U-Boot's `rollback.scr` finds `ustate` still 1, sets the old slot
  back and `ustate=3`. The watchdog makes sure there is a next boot.

**Downgrades are always refused:** `coffee-update check`/`install` pass the current version as a
floor, and SWUpdate rejects anything older with `PACKAGE_NO_UPGRADE`.

> Before every install, copy the data partition's `/data/coffee` to your computer. Do that, and
> you can lose nothing.


## The boot sequence

The boot script (`rcS`) runs, roughly in order:

1. **If tried (slot B):** set `bootsystem A` + `coffee_boots 0` first — so a power cut returns to
   stock.
2. Mount the data (alone) or the stock settings read-only (tried); read the stored disc distance.
3. Host name `e64ws-<serial>`; load the panel driver; brief settle.
4. **`coffee-control`** (owns watchdog/scale/motors/DB). If it exits unexpectedly: tried → park
   the discs and hand to a BusyBox watchdog; alone → restart up to 5×/boot, then the watchdog
   daemon.
5. **`coffee-screen`** once the control socket appears.
6. **`coffee-app`** once the socket appears: the web app and the API, HTTPS on 443, with HTTP on 80 redirecting to it.
7. **`coffee-update confirm`** once the socket appears — this is what makes a freshly installed
   slot "stick" (above).
8. **Radio + Wi-Fi:** `coffee-radio-trial before` → `coffee-wifi` → `coffee-radio-trial after`
   (chapter 3). On Wi-Fi success: Dropbear (keys only, port 22), avahi (mDNS), ntpd.
9. **`coffee-ares`** and **`coffee-bookoo`** after Wi-Fi (chapter 4); each ends in 30 s if there's no
   Bluetooth controller.
10. **If tried:** after the stay-timer (default 30 min, 1–720) hand back to stock via
    `coffee-return`. No network → hand back immediately.

Next: [the radio module →](03-radio-module.md)
