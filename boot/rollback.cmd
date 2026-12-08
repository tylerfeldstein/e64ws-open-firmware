# Our failsafe, as rollback.scr on the boot partition. The stock boot.scr sources this file at every boot,
# before it imports /env.bin and boots `bootsystem` (the hardware map, "The boot").
#
# An update being tried, `ustate` 1 (SWUpdate sets it when it has written the other slot and set `bootsystem` to it,
# ../update/package.py): the slot gets one boot, as the stock's update does [firmware]. Its first boot counts in
# `coffee_tries`; our system, once it has started well, confirms the update and sets `ustate` 2 (coffee-update
# confirm). A second boot with `ustate` still 1, after a hang the watchdog reset, a kernel that did not start or a
# power cut, sends `bootsystem` back to the other slot and sets `ustate` 3: the system that installed the update.
#
# Otherwise, while `bootsystem` is B it counts each boot in `coffee_boots`, and writes the count back into /env.bin.
# Our system sets the count back to 0 once it has started well. A boot that never gets there, a hang the watchdog
# resets, or a power cycle, counts. After three such boots it sets `bootsystem` back to A: the stock system, while
# ours is tried in B beside it. With `bootsystem` A or unset it changes nothing, and the stock boot goes on as if
# this file were not here.
#
# Made into rollback.scr with: mkimage -A arm -O linux -T script -C none -d rollback.cmd rollback.scr

if fatload mmc ${bootdev}:1 ${loadaddr} /env.bin && env import -c ${loadaddr} ${filesize}; then
	coffee_write=no
	if test "${ustate}" = "1"; then
		test -n "${coffee_tries}" || setenv coffee_tries 0
		setexpr coffee_tries ${coffee_tries} + 1
		if test ${coffee_tries} -gt 1; then
			echo "coffee: the update in ${bootsystem} did not start: back to the other slot"
			if test "${bootsystem}" = "A"; then setenv bootsystem B; else setenv bootsystem A; fi
			setenv ustate 3
			setenv coffee_tries 0
		else
			echo "coffee: trying the update in ${bootsystem}"
		fi
		coffee_write=yes
	elif test "${bootsystem}" = "B"; then
		test -n "${coffee_boots}" || setenv coffee_boots 0
		setexpr coffee_boots ${coffee_boots} + 1
		if test ${coffee_boots} -gt 3; then
			echo "coffee: system B did not start well in three boots: back to A"
			setenv bootsystem A
			setenv coffee_boots 0
		else
			echo "coffee: system B, boot ${coffee_boots} of 3"
		fi
		coffee_write=yes
	fi
	if test "${coffee_write}" = "yes"; then
		# Every variable written must be set: env export refuses a name it does not have.
		test -n "${ustate}" || setenv ustate 0
		test -n "${coffee_boots}" || setenv coffee_boots 0
		test -n "${coffee_tries}" || setenv coffee_tries 0
		test -n "${dest_dev}" || setenv dest_dev none
		# Written back only when the whole environment was made anew: a failed export leaves the old one in memory.
		if env export -c -s 0x20000 ${loadaddr} ustate bootsystem coffee_boots coffee_tries dest_dev; then
			fatwrite mmc ${bootdev}:1 ${loadaddr} /env.bin 0x20000
		fi
	fi
	setenv coffee_write
fi
setenv filesize
