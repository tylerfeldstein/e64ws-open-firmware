################################################################################
# LVGL, the graphics library of the screen program [my decision, 2026-12-03: C++ and LVGL], at release v9.6.0, its newest
# [github.com/lvgl/lvgl, releases/latest, 2026-12-03]. Buildroot 2026.11 has no package of it. Only its source is
# taken here; coffee-programs builds it into the screen program with our own lv_conf.h
# (../../../programs/screen/lv_conf.h), as it builds ESP-Hosted's control library from coffee-esp-hosted's source.
################################################################################

# The commit the tag v9.6.0 names at its publisher, exactly.
COFFEE_LVGL_VERSION = 80ca777e37a2b176770726a02e07a6fb79ef0b39
COFFEE_LVGL_SITE = https://github.com/lvgl/lvgl.git
COFFEE_LVGL_SITE_METHOD = git
COFFEE_LVGL_LICENSE = MIT
COFFEE_LVGL_LICENSE_FILES = LICENCE.txt
COFFEE_LVGL_INSTALL_TARGET = NO

$(eval $(generic-package))
