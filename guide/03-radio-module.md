# 3 · The radio module

[← Installing it](02-install.md) · [Index](README.md) · [Next: Grind by Sync →](04-grind-by-sync.md)

The grinder's Wi-Fi and Bluetooth are not on the main SoC — they're on a **separate ESP32 module**
on the board, over SDIO. This matters because:

- **The module is the grinder's only Wi-Fi, and Wi-Fi is the only way in** once our system is
  running (there's no reachable USB port and SSH rides over Wi-Fi). So re-flashing the module is
  the one operation that could cut off your own access — it is handled with extreme care.
- **The stock module firmware has no Bluetooth LE.** Grind by Sync (chapter 4) needs BLE, so we
  wrote our own module firmware with **Wi-Fi *and* Bluetooth**. Where the stock module reports
  capabilities with no Bluetooth bit, ours reports both.

**The ESP32's boot ROM is in silicon and cannot be overwritten.** No matter what is in the module's
flash, you can always drop it into ROM download mode and write a good image back. The module
**cannot be bricked**, which is why touching it is safe at all.

## How the module is wired

- ESP32 on SDIO (SDMMC3); the host driver is Espressif's **ESP-Hosted FG** at release
  `fg-v0.0.5`, built as the `esp32_sdio` kernel module with two patches for newer kernels.
- **ROM download mode:** boot line PD11 held low through a reset pulse on PD12 (exactly as the
  stock's flasher does it), then spoken to over **USART3 (`ttySTM5`**, found by its device node
  `4000f000.serial`).
- A separate JSON line on the module's UART2 (TX GPIO33 / RX GPIO25, 576000 8N1) carries pings,
  version and the **nozzle light** (a 7-LED WS2812 strip on GPIO16).
- The module's flash is physically **8 MB** (though every image on it is sized 4 MB).

## `coffee-module` — read and write the flash, with no network

```
coffee-module [--bench PORT] [--baud N] [--dry-run] identify
coffee-module [--bench PORT] [--baud N] [--dry-run] backup FILE      # whole flash → FILE, MD5-checked
coffee-module [--bench PORT] [--baud N] [--dry-run] write FILE ADDRESS   # FILE at ADDRESS, MD5-checked
coffee-module [--bench PORT] run                                     # reset the module into its own firmware
```

- `--baud N`: the rate after the first sync (default 921600; `115200` is the safe fallback).
- `--dry-run`: says what it would do and touches neither line.
- `--bench PORT`: use a development ESP32 on a USB serial line instead of the module — put in
  download mode via DTR/RTS like `esptool` — so you can rehearse the whole thing on a bare board
  on your Mac before going near the grinder.
- A full backup restored is simply `write FILE 0`.

Every step is bounded (the ROM's own reply timeouts, the whole bounded by the flash size). The ROM
can't be written, so a restore always works.

### Before you flash: back the module up

The module's whole flash is kept **on the grinder** at `/data/coffee/module/flash.bin` and
**on your computer** under `~/Documents/coffee-module-backups/`, identified by MD5. Read it with
`coffee-module backup` (in download mode at 921600 on `ttySTM5`); `coffee-module run` resets it
back into its firmware afterward. (On this grinder the stock module backup's MD5 is
`fd27b7398848a55ff140cb036e42e765`.) **Make this backup before writing anything.**

## `coffee-radio-trial` — flash ours so a bad flash heals itself

Because the module is your only way in, you can't just flash new firmware and hope: if it hangs the
module, the driver or the kernel, you'd lose Wi-Fi and SSH with no way to recover remotely. So new
module firmware is installed as a **self-restoring trial**: the
grinder itself puts the known-good backup back, over the local wire, with no network, if the new
firmware doesn't prove itself.

```
coffee-radio-trial start FILE MD5   # write FILE (the app) at 0x10000, reboot; MD5 is the backup's
coffee-radio-trial before           # (boot, before coffee-wifi) a 4th unproven boot restores the backup
coffee-radio-trial after            # (boot, after coffee-wifi) unproven restores (exit 3 → rerun wifi);
                                    #                            proven at 3 boots ends the trial
coffee-radio-trial status
```

![The self-restoring trial](diagrams/radio-trial.svg)

How it protects you, boot by boot:

- `start` writes just the **application** region (at `0x10000`), leaving the ROM and bootloader
  alone, and reboots.
- On each boot, **`before`** runs *ahead of the driver load* and counts the boot. If the module
  has failed to prove itself by the **fourth** boot, `before` writes the backup back **before the
  driver even loads** — so a firmware that hangs the module/driver/kernel (and never reaches
  `after`) is still recovered automatically.
- **`after`** runs post-Wi-Fi. "Proven" means the module's single SDIO link is carrying **both**
  its Wi-Fi (`ethsta0`) *and* its Bluetooth controller (`hci0`) — the host driver builds both from
  what the module says it can do, and only *our* firmware offers Bluetooth. Three proven boots end
  the trial and keep our firmware. An unproven `after` restores the backup (exit 3 tells `rcS` to
  re-run `coffee-wifi` on the restored firmware).
- The restore verifies the backup's MD5 before writing a byte, writes the whole flash, checks it
  against the chip's own MD5, and resets the module into it. If it can't write in three tries, it
  leaves the boot counter maxed so the next boot tries again.

Whether the network actually *joins* is deliberately **not** part of "proven" — a router that's
off says nothing about the module. The trial log is `/data/coffee/module/trial.log`; its state is
`/data/coffee/module/trial`.

There's a bench rehearsal (`rehearse.sh`) and a `ROOT=DIR` mode that runs the whole logic against
a fake tree without touching a real module, for the test suite.

## The order to do it in

1. `coffee-module backup /data/coffee/module/flash.bin` and copy it to your computer. Verify its
   MD5.
2. Rehearse `coffee-module`/the trial on a bench ESP32 with `--bench` if you want certainty.
3. `coffee-radio-trial start <our-module-app> <backup-MD5>` and let the grinder reboot.
4. Let it boot a few times; `coffee-radio-trial status` and the trial log tell you whether it
   proved itself (Wi-Fi + BLE both up) or self-restored.

If it self-restores, you're back on the stock module firmware with Wi-Fi intact — no harm done,
and nothing you had to do by hand.

Next: [Grind by Sync with the Data S →](04-grind-by-sync.md)
