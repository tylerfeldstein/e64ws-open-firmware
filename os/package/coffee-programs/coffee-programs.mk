# Our programs, from ../../../programs: the control program, the screen program and the tools beside them; coffee-wifi
# builds ESP-Hosted's control library from the radio driver's own source, coffee-screen LVGL from coffee-lvgl's,
# coffee-app Mongoose from coffee-mongoose's.
COFFEE_PROGRAMS_VERSION = 1
COFFEE_PROGRAMS_SITE = $(BR2_EXTERNAL_COFFEE_PATH)/../programs
COFFEE_PROGRAMS_SITE_METHOD = local
COFFEE_PROGRAMS_DEPENDENCIES = coffee-esp-hosted coffee-lvgl coffee-mongoose openssl protobuf-c json-for-modern-cpp sqlite
COFFEE_PROGRAMS_CONF_OPTS = -DESP_HOSTED_SOURCE=$(COFFEE_ESP_HOSTED_SRCDIR) -DLVGL_SOURCE=$(COFFEE_LVGL_SRCDIR) \
	-DMONGOOSE_SOURCE=$(COFFEE_MONGOOSE_SRCDIR)

$(eval $(cmake-package))
