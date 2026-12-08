# SPDX-License-Identifier: GPL-2.0-only
# Out-of-tree build: make KERNEL_DIR=<built kernel tree> [ARCH=arm CROSS_COMPILE=...]
KERNEL_DIR ?= /lib/modules/$(shell uname -r)/build

modules modules_install clean:
	$(MAKE) -C $(KERNEL_DIR) M=$(CURDIR) $@

.PHONY: modules modules_install clean
