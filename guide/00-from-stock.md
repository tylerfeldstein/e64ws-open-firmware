# 0 · From the stock firmware

[Index](README.md) · [Next: building it →](01-build.md)

This chapter is for a grinder that still runs the maker's firmware. It takes it to one that runs
ours, in two phases: **first tried**, in the spare slot beside the stock system, where every step can
be undone; then, once you have lived with it, **the replacement**. If yours already runs ours, start
at [chapter 1](01-build.md); [chapter 2](02-install.md) covers updates from there.

![The install flow, both phases](diagrams/install-flow.svg)

Everything here was done on one grinder, mine, on the stock firmware `V01.16` build 24.
The steps that write have since been re-pointed at a new runner that goes through the stock login
directly, and that runner has only been tried on a made-up grinder. So read each step,
run `show` first, and stop at the end of any one that gives you pause.

## Before you start

**On your computer:**

- Docker, `python3`, `ssh`, `git`, OpenSSL, as in [chapter 1](01-build.md).
- This repository, cloned, and an image built from it **with your own two keys** (chapter 1): the
  signing key, whose public half goes into the image, and the SSH key. Without the SSH key in the
  image there is no way into our system once it boots.
- A place on the grinder's network. The grinder fetches the image from your computer and posts its
  output back to it, so both ways have to be open: the same network, no isolation between clients,
  no firewall in the way.

**On the grinder:**

- On your network, with its address. The stock panel sets its Wi-Fi under Connectivity.
- The stock firmware `V01.16` build 24, or `V01.14-2`: the way in below works on both. A
  newer build may have it mended. The panel's Info shows the version.
- Nothing being ground, and the discs not moving.

**You do not open the grinder.** No screwdriver, no programmer: everything goes over the network.

## What the stock grinder is, underneath

A small ARM Linux computer: an STM32MP151A on the board `HEM-HSG-HMI-P01`, an eMMC
(`/dev/mmcblk1`) with two system slots and a settings partition, U-Boot as the boot loader, which is
never replaced, and a BusyBox Linux running one big Qt application for the panel. A separate ESP32
module gives it Wi-Fi.

| Partition | What it holds |
|---|---|
| 1 | The boot partition: the kernel, the device tree, the boot scripts, U-Boot's environment |
| 4 | System A: the stock system, the one it boots |
| 5 | System B: a second copy of the stock system, spare |
| 10 | `db`: the stock's settings, recipes and logs, 2.7 GB |

The stock application keeps the distance of the discs in `db`'s `lockedDdStore.json`, and carries it
forward from a counter that starts at 0 at every boot. **Everything below is built around
not disturbing that file**: it is read before and after every step that writes, and a step that
finds it locked, which means a drive of the discs may be under way, stops.

The stock grinder has no SSH and no reachable USB port. The one thing it exposes is its
web interface.

## Getting in: the stock web login's flaw

The stock web interface's login builds a shell command around the role it is handed, without
escaping it, and runs it with `sudo`: a role with a quote in it runs whatever follows, as root.
It is known outside this project, and it was used on mine,
on `V01.16` build 24, on 2026-11-24. The whole of it, with the vendor's code, is in
[`reach/README.md`](../reach/README.md).

> **It is for the grinder you own.** The flaw is there on every one of these grinders. Use it on
> yours.

`reach/stock.py` runs a script on the stock grinder as root and brings its output back:

```bash
python3 -I reach/stock.py --show --host <grinder> --command 'id'
python3 -I reach/stock.py --approved --host <grinder> --command 'id; uname -a'
```

`--show` prints what would be sent and sends nothing. `--approved` says you own the grinder: nothing
is sent without it. A script is at most 6,000 bytes, and its output is waited for at most
`--timeout` seconds (60), never longer. **The output comes back as it is, secrets included.**

To see the flaw off line first, on your own copy of the vendor's package:

```bash
sh reach/proof/run.sh <the stock application partition>
```

It runs the vendor's own `checkLogin.php` in a container with no network.

### The first reads

Reads need no approval and change nothing:

```bash
python3 -I reach/stock.py --approved --host <grinder> --command 'id; cat /proc/cmdline; fw_printenv'
python3 -I reach/stock.py --approved --host <grinder> --command 'cat /db/lockedDdStore.json'
```

The first should say `uid=0(root)`, and a command line with `root=/dev/mmcblk1p4` and
`booted_system=A`: the stock system, from slot A. The second is your discs' stored
distance: note it. Keep both.

### The rules, while you are on the stock system

- **Reads are free. A write is yours to approve**, one command at a time, and to read back
  afterwards. `install.sh` does both for its own steps: `show` prints each script first, and each
  step that writes refuses without `--approved`.
- **Keep reads short, bounded and light.** No `find /`, no loop without an end, nothing that reads
  the scale's buffer: the stock application is reading it. The board idles at a load of about 3.
- **Nothing stops the stock application, and nothing touches `/dev/watchdog`.** It feeds a hardware
  watchdog; with nothing feeding it the board resets in about half a minute.
- **The stock web interface is the only way in.** Nothing changes it, removes it or the stock
  system, until another way in has been seen working: that is SSH on our system in B.

## Phase 1: tried in slot B, beside the stock system

Our system goes into **partition 5**, the spare slot. Partition 4, the one running, is never
written. Our boot sets the stock system for the *next* reset before anything else it does, so any
reset, of any kind, comes back to stock; it stays up for a set time, 30 minutes unless you say
otherwise, and hands the grinder back by itself. Partitions 4 and 6 are untouched
throughout.

Run every command from the repository's top folder, with `os/out/` freshly built (chapter 1).

| Step | Command | What it does |
|---|---|---|
| 1 | `sh install.sh check` | Reads only: the grinder's state, the discs' stored distance, the sums of `os/out` |
| 2 | `sh install.sh show <step>` | Prints the script a step *would* run, and runs nothing. Try it on each step below |
| 3 | `sh install.sh --approved system` | Our root filesystem into partition 5, its SHA-256 read back; stops if it is not the image's. The discs' distance is kept in `os/out/discs-before.txt`, and the step refuses if that store is locked |
| 4 | `sh install.sh --approved failsafe` | `rollback.scr` onto partition 1, its sum read back: what makes U-Boot fall back to A |
| 5 | `sh install.sh --approved choose-b` | `bootsystem B` and `coffee_boots 0` in U-Boot's environment, read back |
| 6 | `sh install.sh --approved reboot` | The reboot into B. Refused while the discs' store is locked |
| 7 | `sh install.sh report` | Reads only, once the stock system is back: our boot's log, the control program's included, and the discs' distance against the one kept in step 3 |

The grinder fetches the image from a server on your computer that is open only while a step runs.
`COFFEE_GRINDER` names the grinder's address and `COFFEE_MAC` your computer's, when the one found
from the route is wrong.

### What happens in B

1. Our system comes up in partition 5, and sets `bootsystem` A first of all.
2. It joins your network with the Wi-Fi the stock grinder already had, and starts SSH with the key
   you built into the image, the web app, and mDNS.
3. It runs for the set time. **This is the time to live with it:** the panel, a grind, the web app
   at `http://<grinder>/`, the API.
4. When the time is up it brings the discs back to where the stock left them, and hands the grinder
   back to the stock system, which boots as though nothing had happened.

To reach our system while it is up:

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder>
sh reach/ours.sh 'a shell script'
```

**If our system never comes up:** the watchdog resets the board, `rollback.scr` counts the boot,
and after three that never got through it sets A. The grinder is on the stock system
again, with nothing changed but partition 5 and that one file.

### Going back

Until the replacement, `undo` returns the grinder to pure stock:

```bash
sh install.sh --approved undo
```

It takes `rollback.scr` off partition 1 and sets `bootsystem` A, read back. Partition 5 still holds
our image, which the stock system never boots; the stock's own update overwrites it in the ordinary
way. **Stop here if you want to.** Nothing else has changed.

## Phase 2: the replacement

Only once ours has proven itself on your grinder. These run over SSH, on our system booted in B,
and each refuses unless ours is running in B beside the stock system and the step before it was
done. So do them inside the stay time of one boot, or raise it first: the number of minutes in
`coffee-stay-minutes` on partition 1, 1 to 720.

| Step | Command | What it does |
|---|---|---|
| 1 | `sh install.sh keep` | **Reads only.** The stock's settings partition copied to your computer, every file's sum compared, into `~/Documents/coffee-stock-db-DATE.tar` (`COFFEE_KEEP` names another folder). Refuses to overwrite one that is there |
| 2 | `sh install.sh system-a` | Our root filesystem into partition 4, the stock's slot A, its sum read back |
| 3 | `sh install.sh data` | Our programs stopped, the discs back where the stock left them and the watchdog fed meanwhile; partition 10 made our data partition; the stock's files into `/data/stock` and our database into `/data/coffee`, their sums read back; `bootsystem` B. Refused unless partition 4 is our image |
| 4 | `sh install.sh alone` | The reboot into ours alone. Refused unless step 3 was done |
| 5 | `sh install.sh replaced` | Reads only: ours alone, its log, its data partition, and the discs' distance |

After `alone` there is no stock system to go back to. Ours boots alone, keeps the discs' distance in
its own store, and runs for good. Your stock recipes, portafilters, calibrations and settings were
read once into our database; the stock's own files stay on the data partition, read-only, in
`/data/stock`. From here on, [chapter 2](02-install.md) is how it updates.

**This is the point of no return, so be deliberate.** Once the replacement is done, the stock system
is gone from the grinder, and ours installs only packages signed with *your* key, so the maker's own
package is refused. Putting the stock system back is not written or tried; your `keep` tar
has its settings, not its system.

## If something goes wrong

| What you see | What it means, and what to do |
|---|---|
| `no output arrived from the grinder within N s` | The script may have run, but the grinder could not post back. Can it reach your computer: another subnet, client isolation on the Wi-Fi, a VPN, a firewall? `--show`, and a read of `/tmp` for a file named `ra.` |
| `the grinder answered the login with 200` | Nothing ran. Either the grinder is not on the stock system any more, or its build has the flaw mended |
| `no reply to the login request` | Nothing is listening on port 443 at that address, or it is not the grinder. Check the address |
| `'system' writes to the grinder: pass --approved` | As it says. Every step that writes stops there until you pass it |
| `the discs' distance could not be read, or its store is locked` | `system` stopped before writing anything. A drive of the discs may be under way: let it finish, and run `check` again |
| `PARTITION 5 IS NOT THE IMAGE: do not choose B` | The write was cut short. It said so: **do not run `choose-b`**. Run `system` again |
| `not running system A: stopped` | The grinder is not on the stock system, in A. `check` says where it is |
| Ours in B never shows on the network | Wait out the stay time, or the watchdog's three boots. The grinder is back on stock; `report` says what our boot did |
| You need the grinder off the network, or on another one, while in B | Ours has no network, so it hands back to stock at once. Change the Wi-Fi from the stock panel, then start Phase 1 again |

## What is not settled

- **The runner as it is now.** `reach/stock.py` carries the same request that was used on the
  grinder, and passes its check on a made-up grinder, but has not itself run on a
  stock one.
- **Other stock versions.** `V01.14-2` and `V01.16` build 24 have the flaw. Whether a
  later build still does, and whether its partition layout is the same, is not checked.
- **Putting the stock system back** after the replacement.

Next: [building it →](01-build.md)
