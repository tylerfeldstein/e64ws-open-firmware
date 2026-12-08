# Made-up trees for the checks, laid out as ../research/hardware.md says our kernel shows each part. Sourced by a test.sh,
# which sets $tree first; each function adds its part to $tree.

made() { mkdir -p "$(dirname "$tree$1")"; printf '%s\n' "$2" > "$tree$1"; }

# The adjustment: TIM8's counter at $1, TIM1's PWM, the driver's lines, the fault key, the current, the stored distance.
adjustment_tree() {
	soc=/sys/devices/platform/soc/5c007000.bus
	made $soc/44001000.timer/44001000.timer:counter/counter2/count0/count "$1"
	made $soc/44001000.timer/44001000.timer:counter/counter2/count0/function "quadrature x2 b"
	made $soc/44001000.timer/44001000.timer:counter/counter2/count0/enable 1
	mkdir -p $tree/sys/bus/counter/devices && ln -s ../../../devices/platform/soc/5c007000.bus/44001000.timer/44001000.timer:counter/counter2 $tree/sys/bus/counter/devices/counter2
	for f in period duty_cycle enable; do made $soc/44000000.timer/44000000.timer:pwm/pwm/pwmchip1/pwm3/$f 0; done
	made $soc/44000000.timer/44000000.timer:pwm/pwm/pwmchip1/export ""
	mkdir -p $tree/sys/class/pwm && ln -s ../../devices/platform/soc/5c007000.bus/44000000.timer/44000000.timer:pwm/pwm/pwmchip1 $tree/sys/class/pwm/pwmchip1
	for l in AGSA_DRV_nSLEEP AGSA_DRV_PHASE AGSA_DRV_MODE1 AGSA_DRV_MODE2; do made /sys/class/leds/$l/brightness 0; done
	made /sys/class/input/event1/device/name gpio-keys
	made /dev/input/event1 0
	made /sys/bus/iio/devices/iio:device2/name "48003000.adc:adc@100"
	made /sys/bus/iio/devices/iio:device2/in_voltage2_raw 5000
	made /sys/bus/iio/devices/iio:device2/in_voltage_scale 0.038146972
	made /store/lockedDdStore.json '{"ddValue":688,"locked":false}'
}
adjustment_count() { cat $tree/sys/devices/platform/soc/5c007000.bus/44001000.timer/44001000.timer:counter/counter2/count0/count; }

# The radio module's line: uart5, 40011000.serial [dt], as ttySTM1, and the console's uart4, 40010000.serial, as
# ttySTM0, so that the line is found by its device and not by its number. Its /dev/ttySTM1 is control/radio-sim.py's.
radio_tree() {
	mkdir -p $tree/sys/class/tty
	for t in 40010000.serial/tty/ttySTM0 40011000.serial/tty/ttySTM1; do
		mkdir -p $tree/sys/devices/platform/soc/$t
		ln -s ../../devices/platform/soc/$t $tree/sys/class/tty/${t##*/}
	done
}

# The grind motor: TIM2's counter, and dev/mem, a file as long as TIM2's address and its registers.
grind_tree() {
	counter=/sys/devices/platform/soc/40000000.timer/40000000.timer:counter/counter0
	made $counter/count0/enable 0
	mkdir -p $tree/sys/bus/counter/devices
	ln -s ../../../devices/platform/soc/40000000.timer/40000000.timer:counter/counter0 $tree/sys/bus/counter/devices/counter0
	mkdir -p $tree/dev && truncate -s $((0x40001000)) $tree/dev/mem
}

# The scale: the converter as iio:device1 and its trigger, and this grinder's calibration [live] in /config.json:
# 29,776 counts is 0 g, a gram 12.85 counts fewer. Its samples, tree/dev/iio:device1, are the caller's.
scale_tree() {
	d=/sys/bus/iio/devices/iio:device1
	made $d/name "48003000.adc:adc@0"
	made $d/scan_elements/in_voltage1-voltage1_type "le:u16/16>>0"
	for f in scan_elements/in_voltage1-voltage1_en trigger/current_trigger oversampling_ratio buffer/length buffer/watermark buffer/enable; do made $d/$f 0; done
	made /sys/bus/iio/devices/trigger0/name tim3_trgo
	made /sys/bus/iio/devices/trigger0/sampling_frequency 0
	made /config.json '{"gbwAdcToWeightC0": 2316.4773611327214, "gbwAdcToWeightC1": -0.0777967947720554}'
}

# The stock's /db as rcS mounts it, /run/stock-db: HsgSqlite.db with the stock's schema 31 [live], in WAL mode, its
# last recipe only in its -wal, as the grinder's newest rows are; its settings with secrets and the cloud's; and
# HsgConfig.json, machineCounters.json and lockedDdStore.json. $1 "old" leaves recipe_brew_weight out of recipe_data,
# as a stock schema older than 13 would.
stock_tree() {
	made /run/stock-db/lockedDdStore.json '{"ddValue":688,"locked":false}'
	made /run/stock-db/HsgConfig.json '{"configVersion": 27, "gbwAdcToWeightC0": 2316.4773611327214, "gbwAdcToWeightC1": -0.0777967947720554, "productionWifiPassword": "factory-secret", "cloudBaseUrl": "https://cloud.invalid", "noneGbwPostGrindDurationSec": 1}'
	made /run/stock-db/machineCounters.json '{"discUsageTime100ms": 84777, "motorRunsCount": 134, "motorTime100ms": 9000, "powerOnCycles": 40}'
	python3 -I - "$tree/run/stock-db/HsgSqlite.db" "${1:-}" <<'PY'
import os, sqlite3, sys
path, old = sys.argv[1], sys.argv[2] == "old"
db = sqlite3.connect(path, isolation_level=None)
db.execute("PRAGMA journal_mode = WAL")
db.execute("PRAGMA wal_autocheckpoint = 0")
brew_weight = "" if old else ', "recipe_brew_weight" INTEGER'
for sql in [
    'CREATE TABLE "settings" ( "key" varchar(30) NOT NULL UNIQUE, "value" varchar(30), PRIMARY KEY("key") )',
    'CREATE TABLE "recipe_data" ( "recipe_data_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "recipe_uuid" VARCHAR(37) NOT NULL UNIQUE, "recipe_mode_id" INTEGER NOT NULL, "recipe_amount" INTEGER, "recipe_type_id" INTEGER NOT NULL, "recipe_icon_id" INTEGER NOT NULL, "recipe_coarseness" INTEGER NOT NULL, "recipe_brew_time" INTEGER' + brew_weight + ')',
    'CREATE TABLE "recipe_entries" ( "recipe_index" INTEGER NOT NULL, "recipe_data_id" INTEGER NOT NULL, "recipe_active" INTEGER NOT NULL, "recipe_cpr_id" INTEGER NOT NULL DEFAULT 0, "recipe_gbs_data" BLOB, PRIMARY KEY("recipe_index") ) WITHOUT ROWID',
    'CREATE TABLE "portafilters" ( "portafilter_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "weight" INTEGER, "weight_tolerance" INTEGER, "recipe_index" INTEGER DEFAULT NULL )',
    'CREATE TABLE "grind_log" ( "grind_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "grind_uuid" TEXT NOT NULL, "grind_date_time" TEXT NOT NULL, "recipe_index" INTEGER, "recipe_data_id" INTEGER, "recipe_cpr_id" INTEGER NOT NULL DEFAULT 0, "grind_ddd" INTEGER NOT NULL, "grind_duration" INTEGER NOT NULL, "grind_duration_noload" INTEGER NOT NULL, "grind_weight" INTEGER NOT NULL, "grind_successfull" INTEGER NOT NULL, "grind_trigger_id" INTEGER NOT NULL, "recipe_gbs_enabled" INTEGER, "grind_debug_data" BLOB )',
    'CREATE TABLE "event_types" ( "event_type_id" INTEGER NOT NULL, "event_type_name" VARCHAR(20) NOT NULL UNIQUE, PRIMARY KEY("event_type_id") )',
    'CREATE TABLE "event_log" ( "event_id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT, "event_type_id" INTEGER NOT NULL, "event_date_time" TEXT NOT NULL, "event_details" TEXT )',
    'CREATE TABLE "alert_types" ( "alert_type_id" INTEGER NOT NULL, "alert_type_name" VARCHAR(20) NOT NULL UNIQUE, PRIMARY KEY("alert_type_id") )',
    'CREATE TABLE "alert_log" ( "alert_id" INTEGER NOT NULL, "alert_type_id" INTEGER NOT NULL, "alert_uuid" TEXT NOT NULL, "alert_date_time" TEXT NOT NULL, "alert_details" TEXT, "alert_active" INTEGER, "alert_related_id" INTEGER, PRIMARY KEY("alert_id" AUTOINCREMENT) )',
]:
    db.execute(sql)
row = lambda *v: v if old else v + (36000,)
q = "INSERT INTO recipe_data VALUES (?,?,?,?,?,?,?,?" + ("" if old else ",?") + ")"
db.execute(q, row(1, "uuid-1", 2, 18000, 2, 4, 70, 28000))     # 18 g by weight, 70 µm
db.execute(q, row(2, "uuid-2", 3, 6500, 1, 6, 65, 25000))      # 6.5 s by time
db.executemany("INSERT INTO recipe_entries VALUES (?,?,?,0,NULL)", [(1, 1, 1), (2, 2, 1)])
db.executemany("INSERT INTO portafilters VALUES (?,?,?,?)", [(1, 520000, 3000, 1), (2, 610000, 3000, 2)])
db.execute("INSERT INTO grind_log VALUES (1,'g-1','2026-12-01T08:00:00',1,1,0,688,4100,300,18050,1,1,0,NULL)")
db.execute("INSERT INTO event_types VALUES (1,'FactoryReset')")
db.execute("INSERT INTO event_log VALUES (1,1,'2026-11-01T08:00:00','')")
db.execute("INSERT INTO alert_types VALUES (1,'HopperEmpty')")
db.execute("INSERT INTO alert_log VALUES (1,1,'a-1','2026-11-02T08:00:00','',0,NULL)")
# A made-up Owner's password hash in the stock's form, "1$rounds$salt$hash" (checkLogin.php) [firmware]: taken with
# the settings and never given out, though ours asks for no password.
login_data = "1$1000$made-up-salt$made-up-hash"
db.executemany("INSERT INTO settings VALUES (?,?)", [("Version", "31"), ("Grinding.OvershootWeight", "116"),
    ("Role.Owner.LoginData", login_data), ("Wifi.StaPassword", "wifi-secret"), ("Wifi.StaSsid", "net"),
    ("Cloud.ConnectionEnabled", "true"), ("Gbs.State.EffectiveGrindSizePrediction", "1"), ("System.Language", "en_US")])
db.execute("PRAGMA wal_checkpoint(TRUNCATE)")
# The newest recipe, only in the -wal: left there by ending without closing.
db.execute(q, row(3, "uuid-3", 1, None, 4, 5, 72, None))
db.execute("INSERT INTO recipe_entries VALUES (3, 3, 0, 0, NULL)")
os._exit(0)
PY
}
