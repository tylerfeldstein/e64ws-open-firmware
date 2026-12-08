# The grinder's panel driver, a kernel module of ours (src/).
COFFEE_PANEL_VERSION = 1
COFFEE_PANEL_SITE = $(BR2_EXTERNAL_COFFEE_PATH)/package/coffee-panel/src
COFFEE_PANEL_SITE_METHOD = local
COFFEE_PANEL_LICENSE = GPL-2.0-only

$(eval $(kernel-module))
$(eval $(generic-package))
