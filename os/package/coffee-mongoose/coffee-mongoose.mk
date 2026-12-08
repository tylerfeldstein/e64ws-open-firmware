################################################################################
# Mongoose, the HTTP, WebSocket and MQTT library of coffee-app, at release 7.24, its newest
# [github.com/cesanta/mongoose, releases/latest, 2026-12-05] and the version of Buildroot's own mongoose package. Only
# the source is taken here: coffee-programs builds it into coffee-app with OpenSSL for TLS
# (../../../programs/CMakeLists.txt). GPL-2.0, or Cesanta's commercial licence.
################################################################################

# The commit the tag 7.24 names at its publisher, exactly.
COFFEE_MONGOOSE_VERSION = 91b87a6bd8568f101680d4fc0db3d8773f74eb6c
COFFEE_MONGOOSE_SITE = https://github.com/cesanta/mongoose.git
COFFEE_MONGOOSE_SITE_METHOD = git
COFFEE_MONGOOSE_LICENSE = GPL-2.0
COFFEE_MONGOOSE_LICENSE_FILES = LICENSE
COFFEE_MONGOOSE_INSTALL_TARGET = NO

$(eval $(generic-package))
