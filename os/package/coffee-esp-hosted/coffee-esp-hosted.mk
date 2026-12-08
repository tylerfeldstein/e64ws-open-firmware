################################################################################
# The radio module's driver: Espressif's ESP-Hosted, its first generation ("FG"), at release fg-v0.0.5.
#
# The stock's radio software is this generation: its esp32_sdio.ko checks and writes the packets' checksum only when
# the module's capabilities have bit 0x80, as FG's driver does and release 0.4's does not [firmware], and its
# EspWifiConfig speaks FG's control protocol, the endpoints ctrlResp and ctrlEvnt and the same 53 CtrlMsgId values
# as this release's esp_hosted_config.proto [firmware]; the module answers in it [live]
# (the hardware map, "The radio module"). Release ng-v1.0.2 carries the same host code; the releases after it
# change the protocol, so this one package is held here, not at Espressif's newest. The module's own firmware is left
# as it is. Its control library, which joins a network over /dev/esps0, is built from this same source by
# coffee-programs (../../../programs/CMakeLists.txt).
################################################################################

# The commit the tag release/fg-v0.0.5 names at its publisher, exactly.
COFFEE_ESP_HOSTED_VERSION = 3769eea28bbbc59d8ea2aff425d62564b7fb3e68
COFFEE_ESP_HOSTED_SITE = https://github.com/espressif/esp-hosted.git
COFFEE_ESP_HOSTED_SITE_METHOD = git
COFFEE_ESP_HOSTED_LICENSE = GPL-2.0 (driver), Apache-2.0 (control library)
COFFEE_ESP_HOSTED_LICENSE_FILES = esp_hosted_fg/host/LICENSES/GPL-2.0 esp_hosted_fg/host/LICENSES/Apache-2.0

COFFEE_ESP_HOSTED_MODULE_SUBDIRS = esp_hosted_fg/host/linux/host_driver/esp32
COFFEE_ESP_HOSTED_MODULE_MAKE_OPTS = CONFIG_SUPPORT_ESP_SERIAL=y

$(eval $(kernel-module))
$(eval $(generic-package))
