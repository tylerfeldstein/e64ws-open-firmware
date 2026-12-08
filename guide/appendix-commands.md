# Appendix · Command reference

[← Using it, and recovery](05-operate-and-recover.md) · [Index](README.md) · [Next: every screen →](appendix-screens.md)

Every command the guide uses, in one place. **Run all of them from the repository's top folder,
the one that holds this guide.**

Values to substitute: your grinder's address (mine `10.250.250.105`), and the files under
`~/.config/coffee/` you created in [chapter 1](01-build.md).

## From the stock firmware (chapter 0)

Run a script as root on a grinder on the stock system, through its web login's
flaw ([`reach/README.md`](../reach/README.md)). `--show` sends nothing; nothing is sent without
`--approved`:

```bash
python3 -I reach/stock.py --show --host <grinder> --command 'id'
python3 -I reach/stock.py --approved --host <grinder> --command 'id; cat /proc/cmdline'
python3 -I reach/stock.py --approved --host <grinder> --command 'cat /db/lockedDdStore.json'
```

The flaw off line, on your own copy of the vendor's package:

```bash
sh reach/proof/run.sh <the stock application partition>
```

Tried in the spare slot, beside the stock system, then the replacement:

```bash
sh install.sh check
sh install.sh show <step>
sh install.sh --approved system
sh install.sh --approved failsafe
sh install.sh --approved choose-b
sh install.sh --approved reboot
sh install.sh report
sh install.sh --approved undo
```

```bash
sh install.sh keep
sh install.sh system-a
sh install.sh data
sh install.sh alone
sh install.sh replaced
```

Our system while it is up in slot B:

```bash
sh reach/ours.sh 'a shell script'
```

## One-time setup (chapter 1)

```bash
mkdir -p ~/.config/coffee
```

```bash
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -out ~/.config/coffee/swupdate-key.pem
chmod 600 ~/.config/coffee/swupdate-key.pem
```

```bash
ssh-keygen -t ed25519 -N '' -f ~/.config/coffee/grinder-key
```

## Build and test (chapter 1)

```bash
sh os/build.sh
```

```bash
sh os/build.sh programs
```

```bash
sh programs/test.sh
```

```bash
sh os/test.sh
```

```bash
sh boot/test.sh
```

```bash
sh update/test.sh
```

## Package and verify an update (chapter 1)

```bash
python3 -I update/package.py os/out os/out/coffee.swu
```

```bash
mkdir /tmp/swu && (cd /tmp/swu && cpio -id) < os/out/coffee.swu
openssl pkey -in ~/.config/coffee/swupdate-key.pem -pubout > /tmp/swu/public.pem
openssl dgst -sha256 -verify /tmp/swu/public.pem -signature /tmp/swu/sw-description.sig /tmp/swu/sw-description
grep sha256 /tmp/swu/sw-description
shasum -a 256 /tmp/swu/rootfs.ext4.gz /tmp/swu/rollback.scr
```

## Reaching the grinder

Our system, over SSH with your key (chapter 5):

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'a shell script'
```

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'cat > /tmp/FILE' < FILE
```

The logs kept on the data partition, this boot's and the last one's, and why each copy was made (chapter 5):

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'coffee-logs show'
```

## Updates, day to day (chapter 2)

Copy the database to your computer first:

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'tar -C /data -cf - coffee' > ~/Documents/coffee-data-$(date +%Y%m%d).tar
```

Then either drop the `.swu` on the web app's **Firmware** page, or copy it over and run
`coffee-update` on the grinder, over SSH:

```bash
ssh -i ~/.config/coffee/grinder-key root@<grinder> 'cat > /tmp/coffee.swu && sha256sum /tmp/coffee.swu' < os/out/coffee.swu
```

```bash
coffee-update status
```

```bash
coffee-update check /tmp/coffee.swu
```

```bash
coffee-update install /tmp/coffee.swu
```

```bash
coffee-update confirm
```

## The radio module (chapter 3)

Run over SSH on the grinder, or with `--bench PORT` on a USB ESP32:

```bash
coffee-module identify
```

```bash
coffee-module backup /data/coffee/module/flash.bin
```

```bash
coffee-module write FILE ADDRESS
```

```bash
coffee-module run
```

```bash
coffee-radio-trial start FILE MD5
```

```bash
coffee-radio-trial status
```

## The web app on a virtual grinder (chapter 5)

The control program and `coffee-app` on a made-up board in a container. Its API is at
`http://127.0.0.1:8088`; its made-up serial number, `4400123456`, is the admin's password:

```bash
sh virtual-grinder/run.sh start
```

```bash
cd programs/app/ui && npm ci && npm run dev
```

## The panel's pictures, without the grinder

The screen program's checks draw every screen from made-up states, as `programs/test.sh`
builds them; `programs/screen/test.sh BUILD OUT` leaves the pictures, as PPM, in `OUT`.

## Files and variables

Everything the build reads from your computer. None of it is in the repository, and
none of it should be.

**Files**, in `~/.config/coffee/`, each mode 0600:

| File | What reads it | What it is |
|---|---|---|
| `swupdate-key.pem` | `os/build.sh`, `update/package.py` | Your signing key. The build puts its public half into the image as the only key an update is checked with; `package.py` signs with it. Lose it and nothing more installs on that grinder |
| `grinder-key`, `grinder-key.pub` | `os/build.sh`, you | Your SSH key. The build puts the public half into the image as root's only key; `ssh -i` takes the private half |

**Environment variables:**

| Variable | Read by | Default | What it does |
|---|---|---|---|
| `COFFEE_GRINDER` | `install.sh`, `reach/ours.sh` | `10.250.250.105` | The grinder's address (chapter 0) |
| `COFFEE_MAC` | `install.sh` | found from the route | Your computer's address on the grinder's network, when the one found is wrong |
| `COFFEE_SECONDS` | `install.sh`, `reach/ours.sh` | 300, at most 300 | How long a script may run |
| `COFFEE_KEEP` | `install.sh keep` | `~/Documents` | Where the stock settings are copied to |
| `COFFEE_PROGRAMS` | `programs/test.sh` | all of them | Which programs' checks to run, by folder name, space separated |
| `COFFEE_UI` | `virtual-grinder/run.sh` | unset | A built web app (`programs/app/ui/dist`) for the virtual grinder to serve as the grinder does |
| `COFFEE_VIRTUAL_PORT` | `virtual-grinder/run.sh` | 8088 | The virtual grinder's HTTP port on this computer; HTTPS is 355 above it |
| `COFFEE_API` | the web app's dev server | `http://127.0.0.1:8088` | Where `npm run dev` sends `/api` and the WebSocket |
| `COFFEE_UPDATE_*` | `coffee-update` | the grinder's paths | `_CMDLINE`, `_KEY`, `_VERSION`, `_RUN`, `_STAGE`, `_DATA`, `_BOOT` and `_REBOOT` move each path or command, for the bench and the virtual grinder only |
| `COFFEE_DATA_DEVICE`, `COFFEE_DATA_DIR` | `coffee-data` | the grinder's | The data partition and its mount point, for the bench |

The build's own (`COFFEE_AUTHORIZED_KEYS`, `COFFEE_SWUPDATE_PUBLIC_KEY`, `COFFEE_UI` inside the
build container, `COFFEE_ART`, `COFFEE_VERSION`, `COFFEE_BUILD_NO`) are set by `os/build.sh` and
CMake themselves; you don't set them.

---

[Back to the index](README.md)
