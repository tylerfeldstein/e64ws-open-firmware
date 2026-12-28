# Contributing

Issues and pull requests are welcome. This is firmware that drives motors on a real grinder, so a change only goes in
once it has run on one.

Everybody who takes part here follows the [Code of Conduct](CODE_OF_CONDUCT.md). A security problem goes to me
[privately](SECURITY.md), not into an issue.

## Before you write code

- **Open an issue first** for anything bigger than a typo or a small fix, so we agree on what to do before you spend
  time on it.
- **Read [the architecture](research/architecture.md) and [the hardware map](research/hardware.md).** Code reaches the
  hardware only as the map says. A pin, register or level the map doesn't have yet is settled on a grinder first, and
  written into the map with where it was learnt.
- **One change per pull request.**

## Rules the code keeps

- **The control program owns the hardware.** The screen, the web app and the Bluetooth links ask it over its socket.
  None of them drives a motor.
- **The discs stay in the stock's range,** 5 to 391 µm on my grinder. Every install and every boot reads the stored
  distance before and after.
- **Devices are found by name,** never by a kernel's number (`/dev/iio:deviceN`, `eventN` and the like).
- **Nothing reads the stock firmware to build or run.** What the stock does is written into this code, its origin in a
  comment.
- **No cloud.** Nothing phones home.
- **Every claim in the docs is tagged** with where it came from: `[live]` measured on a grinder, `[firmware]` read
  from the stock's software, `[dt]` from its device tree, `[bench]` seen on the virtual grinder, `[community]` reported
  by others and not checked, `[open]` not settled. Docs describe the current state only.
- **Every command is bounded:** anything that can hang has a time limit.

## Test it

On the bench, from this folder. Each runs in Docker and touches nothing on your machine:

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

A check that passes everything is as broken as one that fails everything: try a new check on a case that must fail.

The web app runs against a virtual grinder (`sh virtual-grinder/run.sh start`, then `npm run dev` in
`programs/app/ui`); its pages follow [its design rules](programs/app/design.md).

The bench proves the logic, not the hardware. If you have an E64 WS running this firmware, say in the pull request what
you tried on it and what you saw. If you don't, say so. I run every change on my grinder before it goes in.

## What I can't take

- Anything that sends data off the grinder.
- Code or files copied from the maker's firmware, beyond what is already here and named in [NOTICE](NOTICE).
- Signing keys, passwords or a grinder's serial number in a commit.

By sending a pull request you agree that your change is released under the [Unlicense](LICENSE), as the rest of my code
is.
