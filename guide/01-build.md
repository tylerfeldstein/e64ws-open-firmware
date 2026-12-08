# 1 · Building it

[← From the stock firmware](00-from-stock.md) · [Index](README.md) · [Next: installing it →](02-install.md)

Everything builds in throwaway Docker containers — **no toolchain is installed on your Mac/PC.**
By the end of this chapter you have your own signing key, your own SSH key, a signed `.swu`
package, and a passing test suite. Run every command from the repository's top folder, the one
this guide is in.

## What you need

- **Docker.** Every build and test runs in a `debian:trixie-slim` container.
- `python3`, `ssh`, `git`, OpenSSL on the host.
- ~20 GB free disk, and a few hours for the first full OS build.

## Step 1 — make your own keys (do this first)

The grinder will only ever install an update signed by the key whose **public half is baked into
the image**. You cannot use my pre-built packages: you generate your own key and build your own
image around your public half. You also need an SSH key so you can reach our system once it is
running.

These three files live on your computer under `~/.config/coffee/` and are **never committed to any
repository and never put in any image**:

```bash
mkdir -p ~/.config/coffee
```

**Firmware signing key** (RSA; the grinder verifies updates with its public half):

```bash
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -out ~/.config/coffee/swupdate-key.pem
chmod 600 ~/.config/coffee/swupdate-key.pem
```

> Keep this safe. If you lose it, nothing more can ever be installed on a grinder that trusts it,
> short of opening the grinder up. The build extracts the
> public half automatically; you never handle it by hand.

**SSH login key** (to reach our system over the network once it boots):

```bash
ssh-keygen -t ed25519 -N '' -f ~/.config/coffee/grinder-key
```

`build.sh` requires `~/.config/coffee/grinder-key.pub` and aborts if it is missing; it bakes the
public half into the image as `/root/.ssh/authorized_keys`. The private half stays on your
computer.

## Step 2 — build the image

```bash
sh os/build.sh            # the whole system; FIRST run ~1–2 hours — run it in the background
sh os/build.sh programs   # only our C++ programs → os/out/programs/
sh os/build.sh shell      # an interactive shell in the build container
```

What the full build does:

- Clones Buildroot **2026.11** pinned to an exact commit and **aborts if HEAD doesn't match** —
  the build tree lives in a Docker volume `coffee-buildroot`.
- Applies `os/newer-packages/` overrides (a package folder with a `version` file and a
  `.hash`), because a few packages must be newer than Buildroot 2026.11 ships:
  - **SWUpdate 2026.12** — the update mechanism.
  - **libubootenv 0.3.8** — since 0.3.8, `fw_setenv` *refuses* a U-Boot `env.bin` it cannot read,
    where 0.3.7 silently rewrote it. That refusal is a safety feature: a damaged environment makes
    an install fail loudly instead of fabricating a bad one.
- Extracts your signing key's public half with `openssl pkey … -pubout` and installs it in the
  rootfs at `/etc/swupdate/public.pem` (verified to contain `BEGIN PUBLIC KEY`).
- Builds `make … O=/build/out BR2_EXTERNAL=/src/os coffee_defconfig`.
- Builds the web app under Node 26.14.0, and puts it in the image at `/usr/share/coffee-app/ui`.
  No CDN, no fonts fetched at run time: the grinder serves every byte of it itself.

**Outputs land in `os/out/`:**

| File | What |
|---|---|
| `rootfs.ext4.gz` | the root filesystem image (gzip of a 160 MB ext4) — this is what gets written to a slot |
| `rollback.scr` | the U-Boot rollback script image |
| `sha256sums` | checksums of the above |
| `zImage`, `*.dtb`, `version` | kernel, device tree, version string |

The programs-only build drops `os/out/programs/coffee-*` so you can push just the
programs over SSH without a whole new image (handy while iterating).

The full build timeout is 3 h; the log is `os/out/build.log` (last 40 lines printed on
failure). When a build fails, find the cause before re-running — don't just retry.

## Step 3 — run the tests

```bash
sh programs/test.sh      # program tests in Docker (~minutes)
```

This compiles the whole C++ project with `-Wall -Wextra -Werror -O2` and runs each program's own
`test.sh` against fake device trees — nothing touches real hardware. There are also harnesses for
the boot script, the rollback script (in a U-Boot sandbox), and the update path:

```bash
sh os/test.sh            # the boot script rcS, every board command stubbed
sh boot/test.sh          # rollback.scr in a U-Boot 2022.04 sandbox
sh update/test.sh        # install into a disk image, boot in U-Boot sandbox, confirm/rollback
```

The update test is the important one for trusting a release: it installs into a disk image, boots
it in a U-Boot sandbox, and checks confirm *and* rollback — and that a wrong-key, a downgrade, and
a damaged environment are each **refused**. (Testing that the failure cases fail is as important as
testing that the success case passes — a check that passes everything is as broken as one that
fails everything.)

## Step 4 — package a signed update

```bash
python3 -I update/package.py os/out os/out/coffee.swu
#   optional: --key <pem>   --version V00.01-20261204
```

- Reads `rootfs.ext4.gz`, `rollback.scr`, `version` from `os/out`.
- Signs `sw-description` with your key (`~/.config/coffee/swupdate-key.pem` by default) — RSA
  PKCS#1 v1.5 over SHA-256. **The key is handed to OpenSSL by path and never read, copied or
  printed by the packager.**
- Produces a SWUpdate cpio (`sw-description`, `sw-description.sig`, `rootfs.ext4.gz`,
  `rollback.scr`) matching the stock container format, with two slot selections (`slot-a` →
  `/dev/mmcblk1p4`, `slot-b` → `/dev/mmcblk1p5`).

## Step 5 — verify the package before it ever touches the grinder

```bash
mkdir /tmp/swu && (cd /tmp/swu && cpio -id) < os/out/coffee.swu
openssl pkey -in ~/.config/coffee/swupdate-key.pem -pubout > /tmp/swu/public.pem
openssl dgst -sha256 -verify /tmp/swu/public.pem -signature /tmp/swu/sw-description.sig /tmp/swu/sw-description
grep sha256 /tmp/swu/sw-description
shasum -a 256 /tmp/swu/rootfs.ext4.gz /tmp/swu/rollback.scr
```

Plain tools, on your own computer: unpack the container (`cpio` writes only into `/tmp/swu`), check
the manifest's signature against the public half of your key (`Verified OK`, or stop), then compare
each file's SHA-256 with the one the manifest says. The grinder does the same again before it
writes a byte, `coffee-update check` (chapter 2), but a broken package is cheaper to catch here.

Next: [installing it on the grinder →](02-install.md)
