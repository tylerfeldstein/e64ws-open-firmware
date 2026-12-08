# The grinder's hardware

Every input and output of the Mahlkönig E64 WS's board, and how software reaches it. This is the map the firmware is written against; when the firmware and this map disagree, the map is checked on the grinder and one of them is fixed.

Tags: `[live]` read on the grinder running the stock system, 2026-12-03, through the stock system's own web interface, changing nothing; `[firmware]` read from the vendor's software, decompiled; a file named with it is one of the vendor's, or one of my notes on it; `[dt]` from the vendor's device tree for this board, `HEM-HSG-HMI-P01.100.dts`; `[open]` not settled.

The stock paths below are the stock kernel's. A kernel of ours numbers devices its own way, so the firmware finds every device by its name, never by its number.

## The board

| What | Value | Source |
|---|---|---|
| Board | `HEM-HSG-HMI-P01`, revision `c200`, which loads the device tree `HEM-HSG-HMI-P01.100` | `[live]` `/proc/device-tree/hde/` |
| Board EEPROM, its identity | U-Boot reads the board's EEPROM over I²C (`eeprom_i2c_read` in the stock U-Boot) and leaves what it holds in the device tree, `/proc/device-tree/hde/`: `bname`, `brev`, `sernr`, `proddate`, and the encrypted key `edpk`, which ours does not read. Linux has no EEPROM device: on I²C only the STPMIC1 at `0-0033`, in nvmem only `stm32-romem0`. The stock application reads these files (`At24c16Driver::readEepromData`), not the chip; its "HMI SN" is `sernr` up to its first NUL with its colons taken out. `sernr` is `35:65:9A`, so `35659A`, under the stock kernel and under ours with the stock U-Boot | `[live]`; `[firmware]` U-Boot and `libNgxUi.so` 0x222864; under our kernel `[live]` |
| Processor | **STM32MP151A**: one Cortex-A7, no GPU. The part-number word of the OTP reads `0x0000802f`, whose low byte `0x2F` is ST's code for the STM32MP151A; only CPU 0 exists. The stock device tree says `st,stm32mp157`, written for the family | `[live]` `/sys/bus/nvmem/devices/stm32-romem0`, `/sys/devices/system/cpu/possible` |
| Board maker | Ultratronik, "MMI_A7" | `[dt]` model |
| Memory | 512 MB (`MemTotal` 504640 kB) | `[live]` |
| Clock | **no real-time clock**: there is no `/dev/rtc`. Time comes from the network, or is lost at power-off | `[live]` |
| Grinder | type 5 (E64 WS), sub-type 1 (espresso), serial and assembly date in the stock `/db/HsgConfig.json` | `[live]` |

## Storage: the eMMC, `/dev/mmcblk1`

| Partition | Size | Label | Stock use |
|---|---|---|---|
| 1 | 200 MB | `boot` (FAT) | kernel, device trees, `boot.scr`, U-Boot's environment `env.bin` |
| 4 | 250 MB | `rootfs` | system A, which boots |
| 5 | 250 MB | `rootfs` | system B, a copy of A |
| 6 | 50 MB | `application` | application A |
| 7 | 50 MB | `application` | application B |
| 8 | 50 MB | `logdata` | logs |
| 9 | 150 MB | `storage` | |
| 10 | 2.7 GB | `db` | the stock grinder's data: `HsgSqlite.db`, `HsgConfig.json`, `lockedDdStore.json`, counters, Wi-Fi |

`[live]` U-Boot's environment holds only `ustate=0`; `bootsystem` unset boots A. The kernel's command line is `root=/dev/mmcblk1p4 rootwait ro booted_system=A`.

### The boot

| What | Value | Source |
|---|---|---|
| Boot loader | U-Boot 2022.04, the vendor's build, in the eMMC's boot partitions. It is never replaced | `[firmware]` |
| Its commands | `fatload`, `fatwrite`, `env import`, `env export`, `setexpr`, `test`, `wdt`; it knows the reset cause (`resetcause`, `WDOG` after the watchdog) and starts the IWDG watchdog | `[firmware]` strings of `u-boot.img` |
| Boot script | `boot.scr` on partition 1. Every boot it first sources `rollback.scr` from partition 1 when that file is there (today it is not); then imports `/env.bin`; then boots `bootsystem` (A, or unset: partition 4; B: partition 5). It is a legacy script image (`27 05 19 56`), so U-Boot takes legacy images | `[firmware]` the stock's `boot.scr`, `[live]` |
| What it loads from the chosen partition | `/boot/HEM-HSG-HMI-P01_scl_env.txt` (the revisions, `scl`), `/boot/HEM-HSG-HMI-P01.100.dtb`, `/boot/zImage`; the command line `console=ttySTM0,115200 root=/dev/mmcblk1p<4 or 5> rootwait ro booted_system=<A or B>` | `[firmware]` |
| `rollback.scr` in the stock system | written by the stock updater as a copy of the old `boot.scr`, and deleted by `S30verifyupdate` only while an update is tried (`ustate` 1) | `[firmware]` |
| The environment from Linux | `fw_setenv` and `fw_printenv` write and read `/env.bin` on partition 1 | `[live]` |

## Inputs

### Buttons, knob and switches: one `gpio-keys` device and one `rotary-encoder` device

`[live]` `/proc/bus/input/devices`: `rotary@0` on `event0`, `gpio-keys` on `event1` with keys 2, 3, 4, 6, 7, 8. Under our kernel the knob's device is named `rotary-encoder`, after its node in our device tree; the numbers of `eventN` are not relied on. `[open]` until seen on the grinder.

| Input | Pin | Event | Active | Source |
|---|---|---|---|---|
| Top button | PZ6 `#BUTTON1` | `gpio-keys`, `KEY_1` (2) | low, wakes the board | `[dt]` |
| Bottom button | PZ7 `#BUTTON2` | `KEY_2` (3) | low, wakes | `[dt]` |
| Knob pressed | PG13 `#ENCODER_BTN` | `KEY_3` (4) | low, wakes | `[dt]` |
| Disc sensor configuration | PG3 `DDD_CONF` | `KEY_5` (6) | high | `[dt]`; its meaning `[open]` |
| Hopper switch | PB11 `HOPPER_SWITCH` | `KEY_6` (7) | high; the stock reads 1 with the hopper off | `[dt]`, `[firmware]` |
| Adjustment driver fault | PI8 `#AGSA_DRV_nFAULT` | `KEY_7` (8) | high in the tree, though the line is active low by its name | `[dt]`; the level `[open]` |
| Knob turned | PA4 `#ENCODER_B`, PA14 | `rotary-encoder`, relative axis 0, gray code, 2 steps a period | | `[dt]` |

- A gpio-key's state at start is not sent as an event: it is read with `EVIOCGKEY`.
- `[live, 2026-11-26]` Clockwise moves the highlight down; the device reports clockwise as −1.

### The load cell: `adc@0`, one differential channel

| What | Value | Source |
|---|---|---|
| Converter | ADC1, `48003000.adc:adc@0`, `iio:device3` on the stock kernel | `[live]` |
| Channel | `in_voltage1-voltage1`, differential (`st,adc-diff-channels = <1 1>`) | `[live]`, `[dt]` |
| Sample | `le:u16/16>>0`, one channel a scan | `[live]` |
| Trigger | `tim3_trgo`, buffer length 580, scale 0.076293945 mV, offset −32768 | `[live]` |
| Oversampling | 64 (`adcOversampling`); the stock `adc_setup.sh` writes CFGR2 `0x003F00C1` | `[live]` config, `[firmware]` |
| Who reads it | the stock application, from `/dev/iio:device3`, through its single-channel reader, into the grind controller | `[live]` its open files |
| Counts to grams | grams = C0 + counts × C1; this grinder's pair is C0 2316.4773611327214, C1 −0.0777967947720554 (zero at about 29,776 counts) | `[live]` `/db/HsgConfig.json` |
| Rate, stock | continuous once its trigger has started it (CFGR `0x80002483`: CONT, EXTSEL 4, EXTEN rising, DMA circular), channel 1 sampling 8.5 cycles (SMPR1 `0x10`), CKMODE 0 (CCR `0x01C00000`); the stock counts every time in values at 37,124,992 / (8.5 + 8.5) / 64 = 34,121 a second. Its `tim3_trgo` is at 3187 Hz. That the real rate is that one is `[inferred]`: the stock arms the motor's timer, in real ticks, from times counted in these values, and its grinds by weight run as timed | `[live]` registers 2026-12-03, `[firmware]` the arithmetic, `notes/grinding-2.md` 2.1 |
| Under our kernel | `oversampling_ratio` 64 through sysfs, the trigger `tim3_trgo` at its `sampling_frequency`, read from `/dev/iio:deviceN` in blocks. One conversion of 64 takes about 45 µs: 22 kHz holds and 24 kHz loses every other trigger. At 20 kHz it costs about 4 % of the CPU. An empty scale reads about 29,803 counts, −2 g with this grinder's pair; one sample spreads 2.0 g (1 sd), a mean of 10 0.64 g; without oversampling, 12.5 g | `[live]` 2026-12-03 |
| Under our kernel, as grams | 20 conversions averaged into each of 1000 values a second, then the stock's 0.08 s sliding mean: the empty scale, tared, held between 0.02 and 0.06 g for 5 s, its 1.2 s trend under 0.1 g/s | `[live]` 2026-12-03, `coffee-scale` |
| Under our kernel, a warning | enabling the buffer logs a kernel warning from `__setup_irq` (`kernel/irq/manage.c`) as the trigger's interrupt is requested; the samples come all the same | `[live]`; its cause `[open]` |

The vendor's binary names this device `iio:device5`, and the other `iio:device6`, for its other board (NG2); on this board the same two are 3 and 4.

### Four slow analog inputs: `adc@100`

| What | Value | Source |
|---|---|---|
| Converter | ADC2, registers at `0x48003100`, `48003000.adc:adc@100`, `iio:device4` on the stock kernel | `[live]` |
| Trigger | `tim6_trgo`, about 199 scans a second; buffer 100, watermark 50 | `[live]` |
| Scale | 0.038146972 mV a count, offset 0 | `[live]` |
| Oversampling | CFGR2 `0x001F00A1`, by `S52adc2` | `[firmware]` |

One scan is four `le:u16` values, in this order:

| Index | Channel | Pin | What | Source |
|---|---|---|---|---|
| 0 | `in_voltage2` | PF13 `AGSA_DRV_VPROPI` | the adjustment motor's current | `[live]` index, `[dt]` pin |
| 1 | `in_voltage9` | PB0 `DDD_IN_A` | the disc sensor's analog value | `[live]`, `[dt]` |
| 2 | `in_voltage10` | PC0 `NTC1` | the board's temperature, an NTC (3300 mV, B 3984, 10 kΩ at 25 °C, 2.2 kΩ divider) | `[live]`, `[dt]`, `[firmware]` |
| 3 | `in_voltage12` | internal | the processor's temperature sensor, calibrated by `TS_CAL1`/`TS_CAL2` in the OTP | `[live]`; the meaning `[firmware]` |

The common register is at `0x48003308`; its bit 23 switches the temperature sensor on.

### The disc sensor's signal

| What | Value | Source |
|---|---|---|
| Pin | PB8 `DDD_IN_PWM` | `[dt]` |
| Capture | TIM4 (`40002000`; PB8 is TIM4 channel 3 on alternate function 2), `pwmchip0`, channel index 2: `pwm2/capture` gives period and duty in ns | `[live]` the stock application holds it open, `[dt]` |
| Sensor | Allegro A1330 angle sensor (`AllegroA1330Driver`) | `[firmware]` |
| Under our kernel | mainline's `pwm-stm32` captures only for callers inside the kernel: no sysfs `capture`. How ours reads it is not settled; the E64 WS does not need it for the disc distance | `[open]` |

On the E64 WS the stock disc distance comes from the hall counter below, not from this sensor (`AgsaDdSensorType` `EncoderStorage`). `[firmware]`

### The adjustment's position: TIM8 as a quadrature counter

| What | Value | Source |
|---|---|---|
| Counter | `44001000.timer:counter`, `counter2/count0`: `count`, `function` = `quadrature x2 b`, `enable` | `[live]` |
| Pins | PC6 `AGSA_SENSOR_A`, PC7 | `[dt]` |
| Scale | 45 counts a micrometre | `[firmware]` |
| Persistence | the counter starts at 0 at every boot. The stock keeps the distance in `/db/lockedDdStore.json` (`ddValue` in tenths of a micrometre: 688 = 68.8 µm on 2026-12-03) and carries it forward | `[live]`, `[firmware]` |
| Across a reboot | the stock saves the distance, `locked` false, when a drive ends, and locks the store when one starts; at its start it adds the counter's counts to the saved distance. So a reboot keeps the place only if no drive is under way and nothing turns the discs while the stock application is not running | `[firmware]` `notes/burr-distance-2.md` 3.4 |
| Under our system | the counter starts at 0 there too, at the stored distance; the stock at its next start knows nothing of what ours moved. So ours brings the counter back to 0, the last approach toward finer, before it returns to the stock system. `coffee-adjust to 0` came back to −3 counts (0.07 µm); a `reboot` from a shell with the counter at 48 came back to −1 in five pulses before the stock system started, which found its distance unchanged. Once ours replaces the stock (`guide/00-from-stock.md`, "Phase 2: the replacement") there is no stock system to come back to: ours keeps the distance itself as the stock does, locked while a drive runs, and adds the counter to it at its start, the discs left where they are | `[live]` 2026-12-03; alone `[bench]` |
| The stock's start | it drives to the selected recipe's distance only when `Agsa.AgsaStartWithRecipeDd` is on, and otherwise moves only a distance outside its limits (`Grinding.Agsa.LimitLower1um`, default 5 µm, up to 391 µm). On this grinder neither setting has a row, so both are their defaults: off, and 5 µm | `[firmware]`, `[live]` 2026-12-03 |

## Outputs

### The grind motor

| What | Value | Source |
|---|---|---|
| Pin | PA2 `MOTOR_ON`, alternate function 1: TIM2 channel 3 (the vendor's `output-channel = <2>` counts from 0; stock CCER `0x100` is CC3E). Pulled down. High runs the motor | `[dt]`, `[firmware]`, `[live]` 2026-12-03 |
| Stock driver | the vendor's own `st,stm32-one-pulse`, in no open kernel: `40000000.timer:op/{prepare,pulse_length,disable}`; its device tree gives prescaler `0xd1`, start-compare 6, slave mode 5 on trigger 2, `continues-count` | `[firmware]` `kernel/the_vendor_s_own.c`, `[dt]` |
| Tick | about 1 µs: the stock writes seconds × 999415.93 to `pulse_length` | `[firmware]` `notes/grinding-2.md` |
| Stock's pulse | `prepare`: CEN, channel 3 forced inactive, then PWM mode 2, the count 1, CCR3 6; TIM3's counter enabled opens TIM2's gate; `pulse_length v`: the channel frozen, CCR3 = v, PWM mode 1, so the pin is high while the count is below v; `disable`: CEN off. The pulse is re-armed on every load-cell read, so the motor stops when the software stops; the stock hard limit is 130 s | `[firmware]` |
| Registers seen | TIM2 CR1 `0x88`, SMCR `0x25` (gated by trigger 2), CCER `0x100`, PSC `0xd1`, ARR `0xFFFFFFFF`; TIM3 CR1 `0x83`, CR2 `0x10`, SMCR `0x70` | `[live]` 2026-12-03, at rest |
| PWM mode's catch | in PWM mode the output changes only when the comparison's result changes, or when the mode passes from frozen into PWM. Straight from forced inactive into PWM mode 1, with the count already below CCR3, the pin stayed low for a whole run; through frozen, it went high | `[live]` 2026-12-03, RM0436 |
| Motor current | none measured on this board | `[open]` |
| Under our kernel | no open driver: `coffee-grind` writes TIM2's registers through `/dev/mem`. TIM2's clock is on only while something holds it: writing `1` to the `count0/enable` of its counter (found by its parent, `40000000.timer`) holds it, with no output enabled, so the pin stays low. TIM2 counts on its own clock, ungated: TIM3's output is the load cell's 20 kHz trigger under ours. A run: channel 3 forced inactive, the count 0, CCR3 0.25 s ahead, one-pulse mode and CEN, the channel frozen, then PWM mode 1; CCR3 is moved on to 0.25 s ahead of the count every 20 ms, never past the run's end. A run of 1 s ran 1.012 s; the scale shook from its start to the spin-down. Killed with `kill -9` half a second into a run, the pin went low by itself 0.2 to 0.3 s later | `[live]` 2026-12-03, the hopper empty |

### The adjustment motor (AGSA): a DC motor through a driver chip

| Line | Path (stock) | Use | Source |
|---|---|---|---|
| Sleep | PF7 `#AGSA_DRV_nSLEEP`, `/sys/class/leds/AGSA_DRV_nSLEEP` | 1 to wake the driver | `[live]`, `[dt]` |
| Mode | PF5, PF6: `AGSA_DRV_MODE1` 1, `MODE2` 0, once | | `[live]` |
| Direction | `/sys/class/leds/AGSA_DRV_PHASE`, on PA12 | high grows the distance (the counter rises), low shrinks it: the stock's levels with `agsaMotorInvertDirection` true, as on this grinder | `[live]` 2026-12-03, under our kernel, `[dt]`, `[firmware]` |
| Run | TIM1 (`44000000`) PWM, channel index 3 (TIM1_CH4, PA11), period 20000 ns: the pin high runs the motor at full power, low stops it. The stock writes `duty_cycle` = period − its duty, so its "duty 0" is `duty_cycle` 20000. `pwmchip4` on the stock kernel, `pwmchip1` under ours | `[live]`, `[firmware]` |
| Motion | at full power about 1.5 counts a millisecond (33 µm/s); 10 ms on moves 3 counts and coasts 10 more; 60 ms moves 69 and coasts 23; the coast toward finer is shorter (3 then 2 counts) | `[live]` 2026-12-03, under our kernel |
| A stop toward finer | about 45 counts (1 µm) finer than the stored distance, the motor pushes against something: a pulse of 200 ms reached −45 or −46 counts and the discs sprang back to −30, twice; coarser moves, and finer ones above it, ran as before. What it is (grounds left between the discs, the adjustment's own end, or the discs nearer than the stored distance says) | `[live]` 2026-12-03, under our kernel, the hopper empty; the cause `[open]` |
| Current | `adc@100` index 0; the stock limit is 2000 mA | `[live]` config |
| Blockage | the stock stops after 3000 ms without counts | `[live]` config |
| Fault | `#AGSA_DRV_nFAULT`, a gpio-key: it reads 1 at rest, asleep, and did not change in the pulses | `[dt]`, `[live]` 2026-12-03; its active level `[open]` |

### The screen

| What | Value | Source |
|---|---|---|
| Panel | Sitronix ST7796U, 320 × 480, shown turned to 480 × 320 | `[dt]`, `[firmware]` |
| Pixels | through the display controller (LTDC) as a DRM device; the stock framebuffer is `stmdrmfb`, 320 × 480, 32 bits. Under our kernel it is `stmdrmfb`, 320 × 480, **16 bits** (RGB565, stride 640), once the panel is on the controller's endpoint 0 | `[live]`, ours `[live]` 2026-12-03 |
| The console on the panel | under our kernel the framebuffer console is bound to `stmdrmfb` (`/sys/class/vtconsole/vtcon1`, "frame buffer device"), and its cursor blinks in the panel's corner (0, 0) over whatever a program draws, until `/dev/tty0` is put in graphics mode | `[live]` 2026-12-03 |
| Commands | a bit-banged SPI on PZ0–PZ3 (clock, MISO, MOSI, chip select), reset PD13 `DISPLAY_RESET`, power `#DISP_POW` PF3 | `[dt]` |
| Panel driver | the vendor's own, in its kernel, `the_vendor_s_own.c`: its initialisation sequence is what a driver of ours repeats | `[firmware]` |
| Under our kernel | our driver `panel-sitronix-st7796u` and mainline's LTDC show a picture on the panel | `[live]` 2026-12-03 |
| Backlight | `pwm-backlight` on PB9 `BKL_PWM`, 200 Hz; `/sys/class/backlight/backlight/brightness` takes a level 0–7, mapped by the tree to duties 0, 4, 8, 16, 32, 64, 128, 255; `bl_power` 1 puts it out | `[live]` max 7, at 7 |
| Stock brightness | Low 5, Medium 6, High 7 | `[firmware]` |

### The radio module and the nozzle light

| What | Value | Source |
|---|---|---|
| Module | ESP32 on SDIO through SDMMC3 at `48004000` (`mmc2:0001`, type SDIO); the vendor's driver `esp32_sdio.ko` | `[live]` |
| Network | `ethsta0` (station), `ethap0` (access point) | `[live]` |
| Control channel | `/dev/esps0`, protobuf, `EspWifiConfig`. The device is character 221:0, which the driver registers but does not make: the stock `S50esp` makes it with `mknod`. FG's driver registers it only once the module's INIT event is in, so it does not open straight after the driver loads | `[firmware]`, ESP-Hosted's source |
| Messages | `/dev/ttySTM1`, 576000 baud 8N1, one JSON object a line: ping, version (`01.11`), SDIO status, and the nozzle light's `StartFunction` | `[firmware]` |
| Reset and boot | PD12 `#ESP_RES` (gpio 60), PD11 `#ESP_BOOT` (gpio 59) | `[dt]`, `[firmware]` |
| Flashing | `/dev/ttySTM5` at 115200 with esptool | `[firmware]` |
| The driver, in the open | the vendor's radio software is Espressif's ESP-Hosted, its first generation (FG), as at release `fg-v0.0.5` (`3769eea2` of `espressif/esp-hosted`; `ng-v1.0.2` carries the same host code). `esp32_sdio.ko` has that driver's name, description, authors and version (`0.4`, which FG's driver still says), and checks and writes the packets' checksum only when the module's capabilities have bit `0x80`, as FG's does and release 0.4's does not. `EspWifiConfig` speaks FG's control protocol: endpoints `ctrlResp` and `ctrlEvnt`, and the same 53 `CtrlMsgId` values. The module answers in it: its INIT event comes about 0.08 s after the driver's probe and says capabilities `0x01` (WLAN, no checksum), and its first control message is on `ctrlEvnt`. Asked to set station mode straight after, it answers FAILURE; the stock `EspWifiConfig` does not stop on that answer, and the module's connect sets the mode itself. The driver speaks to the module as it is, with no change to the module's flash | `[live]` 2026-12-03, `[firmware]` |
| Under our kernel | SDIO card `vendor 0x6666 device 0x2222` on `48004000.mmc`, and the module answers on `ttySTM1` (`versionNo` 01.11) | `[live]` 2026-12-03 |
| The card's interrupt | The vendor's device tree has no `cap-sdio-irq` for SDMMC3, so a kernel polls the card (`ksdioirqd/mmc2`). The stock's 5.10 does so and still moved 4 MB in 3.9 s, pings to the router 7 to 22 ms; Linux 7.3 polling every 10 ms moved 140 KB/s, pings 24 to 59 ms. With `cap-sdio-irq` (the card's interrupt on DAT1, which 7.3's `stm32_sdmmcv2` variant takes) no thread polls, 4 MB took 4.5 s and pings 5 to 44 ms | `[live]` 2026-12-04 |
| Network settings | `/db/wifiConfig.json`: `mode`, `staSsid`, `staPassword`, `staDhcp`, `staStaticIp`, `staStaticNetmask`, `staStaticGateway`, `staStaticDns`, `apSsid`, `apPassword`, `apIp`; the stock applies them with `EspWifiConfig -f` over `/dev/esps0`. The station is `ethsta0`, `10.250.250.105/24`, and takes the module's own MAC address. This grinder's settings: mode `Sta`, by DHCP | `[live]` field names, mode and addressing only, `[firmware]` |
| Nozzle light | a WS2812 strip driven by the module; colour as `0xGGRRBB`; functions Off, On, FadeIn, FadeOut, Triangle, SawTooth, ColorFade | `[firmware]` |
| The module, read from itself | ESP32 revision v3, package 1 (D0WD), 40 MHz crystal, factory MAC `04:83:08:14:fe:a4` (the station's), the three XPD_SDIO eFuses burnt; its flash **8 MB** (JEDEC id `0x1740a1`), though every image on it says 4 MB, nothing beyond 4 MB written. It runs `Ng2EspApp` compiled 13 March 2026 and a bootloader that differ from the stock system's own copies in `/usr/local/esp` (compiled 5 June 2026), with the same partition table; its NVS holds data. The whole flash is kept on the grinder in `/data/coffee/module/flash.bin` and on the Mac in `~/Documents/coffee-module-backups/`, MD5 `fd27b7398848a55ff140cb036e42e765`. Read by `coffee-module` in download mode at 921600 baud on `ttySTM5`; reset into its own firmware after, the Wi-Fi came back with `coffee-wifi` in about 3.5 minutes | `[live]` 2026-12-04 |
| The module's own pins | the JSON line on its UART2, TX GPIO33 and RX GPIO25, 576000 8N1, no flow control; a message ends after 5 ms of silence, and its answers are cJSON's formatted text with no end of line. The light on GPIO16, 7 WS2812 LEDs through RMT at 10 MHz (0: 0.3 µs high, 0.9 µs low; 1: 0.9, 0.3), G R B, each channel × brightness / 100 then a gamma 2.8 table. GPIO23 a debug LED, GPIO17 a button input that is only logged. The SDIO slave on the ESP32's fixed pins (CLK 14, CMD 15, D0 2, D1 4, D2 12, D3 13), default speed; its ROM's console, UART0 (GPIO1 and 3), is the host's `ttySTM5` | `[firmware]` (the stock module image `Ng2EspApp.bin`, decompiled) |
| The module's firmware | the vendor's C++ around ESP-Hosted FG's slave (pre-1.0: INIT event `04 00 08 00 0c 00 …`, capability `0x01` as a constant, no Bluetooth controller in it), on ESP-IDF 5.0 (its Wi-Fi library is the one 5.0 pins); 4 MB flash, DIO, 40 MHz; partitions nvs `0x9000`, phy_init `0xf000`, factory `0x10000` (2 MiB), an unused FAT `0x210000`. It starts SDIO only when the three XPD_SDIO eFuses are burnt. It answers `pong` to each ping, `versionNo` `01.11` and `versionDate` to `RequestVersion`, `sdioStatus`, `sdioError` and `fuseFailed` together (and `requestConfig` once Running), `wifiRssi` and `wifiApConnected` every 5 s while alive; alive from the first ping until 10.5 s without one, when the light breathes red; at its start the light breathes white | `[firmware]` (same) |

### The rest

| What | Value | Source |
|---|---|---|
| Watchdog | `/dev/watchdog`, the STM32 Independent Watchdog, 32 s; the stock writes `1` every second | `[firmware]`; under our kernel `[live]`; there is no `/sys/class/watchdog` `[live]` |
| Serial console | `ttySTM0`, 115200 | `[live]` command line |
| USB | three host buses; a USB network gadget `usb0`; `USB_OTG_PWR` PH3, `USB_OTG_OC` PH5, `OTG_ID` PA10 | `[live]`, `[dt]` |
| Coffee machine | `/dev/ttyUSB0`, a USB serial adapter when one is plugged in; none is now | `[firmware]`, `[live]` |
| `GBW_RDY` | PA1: named, unused by the stock software as far as it was read | `[dt]`, `[open]` |
| PMIC | STPMIC1 on I²C, `#PMIC_IRQ` PA0, `PMIC_WAKEUP` PC13 | `[dt]` |
| Not on this board | fans, a USB power switch, a portafilter switch, a second NTC | `[firmware]` |
