cmake_minimum_required(VERSION 3.25)
project(coffee-programs LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Werror -O2)
find_package(Threads REQUIRED)

# What every program needs of the board.
add_library(coffee-board STATIC board/board.cpp board/termios2.cpp)

add_executable(coffee-bringup bringup/main.cpp)
target_link_libraries(coffee-bringup coffee-board Threads::Threads)
install(TARGETS coffee-bringup DESTINATION bin)

# The radio module's flash, read and written over its ROM loader with no network (module/main.cpp).
add_executable(coffee-module module/main.cpp module/esp-rom.cpp)
target_link_libraries(coffee-module coffee-board)
install(TARGETS coffee-module DESTINATION bin)
# New firmware for the module tried, and the backup put back by the grinder itself if it does not hold (module/radio-trial.sh).
install(PROGRAMS module/radio-trial.sh DESTINATION bin RENAME coffee-radio-trial)

# ESP-Hosted's control library, from its source at the release the radio module speaks (os/package/coffee-esp-hosted
# says which and why), given as ESP_HOSTED_SOURCE: by Buildroot on the way to the grinder, by test.sh on the bench.
set(ESP_HOSTED_SOURCE "" CACHE PATH "ESP-Hosted's source at release fg-v0.0.5")
set(FG ${ESP_HOSTED_SOURCE}/esp_hosted_fg)
if(NOT EXISTS "${FG}/host/control_lib/src/ctrl_api.c")
    message(FATAL_ERROR "ESP_HOSTED_SOURCE must be ESP-Hosted's source at release fg-v0.0.5")
endif()
find_library(PROTOBUF_C protobuf-c REQUIRED)
add_library(esp-hosted-control STATIC
    ${FG}/common/esp_hosted_config.pb-c.c
    ${FG}/host/control_lib/src/ctrl_core.c
    ${FG}/host/control_lib/src/ctrl_api.c
    ${FG}/host/virtual_serial_if/src/serial_if.c
    ${FG}/host/components/src/esp_queue.c
    ${FG}/host/linux/port/src/platform_wrapper.c)
target_include_directories(esp-hosted-control PUBLIC
    ${FG}/common/include ${FG}/host/control_lib/include ${FG}/host/control_lib/src/include
    ${FG}/host/virtual_serial_if/include ${FG}/host/components/include ${FG}/host/linux/port/include)
# Espressif's code as it is: our warnings are not its.
set_property(TARGET esp-hosted-control PROPERTY COMPILE_OPTIONS -O2 -w)
target_link_libraries(esp-hosted-control PUBLIC ${PROTOBUF_C} Threads::Threads rt)

find_package(nlohmann_json 3 REQUIRED)
# The Wi-Fi's settings and interfaces, as the control program reads and changes them.
add_library(coffee-wifi-settings STATIC wifi/settings.cpp)
target_link_libraries(coffee-wifi-settings PUBLIC coffee-board nlohmann_json::nlohmann_json)
add_executable(coffee-wifi wifi/main.cpp)
target_link_libraries(coffee-wifi coffee-board coffee-wifi-settings esp-hosted-control nlohmann_json::nlohmann_json)
install(TARGETS coffee-wifi DESTINATION bin)

# The adjustment of the disc distance, and coffee-adjust, to try it by hand within my window.
add_library(coffee-adjustment STATIC adjustment/adjustment.cpp)
target_link_libraries(coffee-adjustment PUBLIC coffee-board)
add_executable(coffee-adjust adjustment/main.cpp)
target_link_libraries(coffee-adjust coffee-adjustment nlohmann_json::nlohmann_json)
install(TARGETS coffee-adjust DESTINATION bin)

# The scale, and coffee-scale, to read it by hand.
add_library(coffee-scale-lib STATIC scale/scale.cpp)
target_link_libraries(coffee-scale-lib PUBLIC coffee-board nlohmann_json::nlohmann_json)
add_executable(coffee-scale scale/main.cpp)
target_link_libraries(coffee-scale coffee-scale-lib)
install(TARGETS coffee-scale DESTINATION bin)

# The grind motor, and coffee-grind, to run it by hand.
add_library(coffee-grind-motor STATIC grind/motor.cpp)
target_link_libraries(coffee-grind-motor PUBLIC coffee-board)
add_executable(coffee-grind grind/main.cpp)
target_link_libraries(coffee-grind coffee-grind-motor)
install(TARGETS coffee-grind DESTINATION bin)

# Our database: SQLite, the stock's tables, the one-time import of the stock's data.
find_package(SQLite3 REQUIRED)
add_library(coffee-database STATIC database/database.cpp)
target_link_libraries(coffee-database PUBLIC coffee-board nlohmann_json::nlohmann_json SQLite::SQLite3)

# The stock's grinding controller, its routine and its portafilter detection, and their checks (not installed).
add_library(coffee-grinding STATIC grinding/controller.cpp grinding/weigh.cpp grinding/routine.cpp grinding/portafilter.cpp)
target_link_libraries(coffee-grinding PUBLIC nlohmann_json::nlohmann_json)
add_executable(coffee-grinding-test grinding/test.cpp)
target_link_libraries(coffee-grinding-test coffee-grinding)
add_executable(coffee-routine-test grinding/routine-test.cpp)
target_link_libraries(coffee-routine-test coffee-grinding)
# Grind by Sync's rule, the stock's GbS3 (grinding/gbs.hpp), and its checks.
add_executable(coffee-gbs-test grinding/gbs-test.cpp)
target_link_libraries(coffee-gbs-test nlohmann_json::nlohmann_json)

# The control program: the one owner of the watchdog, the scale, the adjustment, the grind motor and the database, on a socket.
add_executable(coffee-control control/control.cpp control/alerts.cpp control/radio.cpp control/calibration.cpp control/devices.cpp control/records.cpp control/settings.cpp control/clock.cpp control/network.cpp control/trace.cpp control/dd-store.cpp control/bookoo.cpp control/main.cpp)
target_link_libraries(coffee-control coffee-database coffee-wifi-settings coffee-grinding coffee-scale-lib coffee-adjustment coffee-grind-motor nlohmann_json::nlohmann_json Threads::Threads)
# Our firmware's version, in the stock's form "V%1-%2" (PackageVersionReader::fullVersion, "V01.16-24"): its number,
# MM.mm as the stock's VERSION_NO, set here by hand at a release; its build, the day it was built, YYYYMMDD. The
# control program gives it to Info's "Software Version", with release-notes.txt, which comes with it in the image.
set(COFFEE_VERSION_NO "00.01")
string(TIMESTAMP COFFEE_BUILD_NO "%Y%m%d" UTC)
target_compile_definitions(coffee-control PRIVATE COFFEE_VERSION="V${COFFEE_VERSION_NO}-${COFFEE_BUILD_NO}"
                           COFFEE_RELEASE_NOTES="/usr/share/coffee/release-notes.txt")
install(TARGETS coffee-control DESTINATION bin)
# The control program's alerts, the stock's AlertManager, and their checks on a database of their own (not installed).
add_executable(coffee-alerts-test control/alerts-test.cpp control/alerts.cpp)
target_link_libraries(coffee-alerts-test coffee-database)
add_executable(coffee-devices-test control/devices-test.cpp control/radio.cpp control/calibration.cpp)
target_link_libraries(coffee-devices-test coffee-board nlohmann_json::nlohmann_json)
# The network's watch of its gateway, and its checks (not installed).
add_executable(coffee-network-test control/network-test.cpp control/network.cpp)
target_link_libraries(coffee-network-test coffee-wifi-settings nlohmann_json::nlohmann_json Threads::Threads)
install(FILES release-notes.txt DESTINATION share/coffee)
# The same version as a file, for the update: coffee-update refuses a package older than it, and the package carries it.
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/version "V${COFFEE_VERSION_NO}-${COFFEE_BUILD_NO}\n")
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/version DESTINATION share/coffee)

# LVGL, from its source at the release os/package/coffee-lvgl pins, given as LVGL_SOURCE: by Buildroot on the way to
# the grinder, by test.sh on the bench; built with our own lv_conf.h (screen/lv_conf.h).
set(LVGL_SOURCE "" CACHE PATH "LVGL's source at release v9.6.0")
if(NOT EXISTS "${LVGL_SOURCE}/lvgl.h")
    message(FATAL_ERROR "LVGL_SOURCE must be LVGL's source at release v9.6.0")
endif()
file(GLOB_RECURSE LVGL_FILES CONFIGURE_DEPENDS ${LVGL_SOURCE}/src/*.c)
add_library(lvgl STATIC ${LVGL_FILES})
target_include_directories(lvgl PUBLIC ${LVGL_SOURCE} ${CMAKE_CURRENT_SOURCE_DIR}/screen)
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE)
# LVGL's code as it is: our warnings are not its.
set_property(TARGET lvgl PROPERTY COMPILE_OPTIONS -O2 -w)

# The screen program, and its checks (not installed).
# The one connection to the control program's socket, which the screen and the web interface each keep.
add_library(coffee-link STATIC screen/link.cpp)
target_link_libraries(coffee-link PUBLIC nlohmann_json::nlohmann_json)
# Bluetooth LE on the kernel's sockets, the radio module's controller (bluetooth/hci.hpp), which both of the next share.
add_library(coffee-bluetooth STATIC bluetooth/hci.cpp)
# The grinder as a Wendougee ARES over Bluetooth LE (ares/main.cpp), and its checks with no radio (not installed).
add_library(coffee-ares-lib STATIC ares/att.cpp ares/link.cpp)
add_executable(coffee-ares ares/main.cpp ares/radio.cpp)
target_link_libraries(coffee-ares coffee-ares-lib coffee-bluetooth coffee-link)
install(TARGETS coffee-ares DESTINATION bin)
add_executable(coffee-ares-test ares/test.cpp)
target_link_libraries(coffee-ares-test coffee-ares-lib)
# The grinder's link to a Bookoo scale, as a central (bookoo/main.cpp), and its checks with no radio (not installed).
add_library(coffee-bookoo-lib STATIC bookoo/gatt.cpp)
target_link_libraries(coffee-bookoo-lib PUBLIC coffee-bluetooth)
add_executable(coffee-bookoo bookoo/main.cpp)
target_link_libraries(coffee-bookoo coffee-bookoo-lib coffee-link)
install(TARGETS coffee-bookoo DESTINATION bin)
add_executable(coffee-bookoo-test bookoo/test.cpp)
target_link_libraries(coffee-bookoo-test coffee-bookoo-lib)
add_library(coffee-screen-lib STATIC screen/clicks.cpp screen/display.cpp screen/inputs.cpp screen/list.cpp screen/menu.cpp
            screen/recipes.cpp screen/alerts.cpp screen/info.cpp screen/disc-distance.cpp screen/portafilters.cpp screen/style.cpp screen/ui.cpp
            screen/updates.cpp screen/standby.cpp screen/editors.cpp screen/settings.cpp screen/service.cpp
            screen/connectivity.cpp screen/wizards.cpp)
target_link_libraries(coffee-screen-lib PUBLIC coffee-board coffee-link lvgl nlohmann_json::nlohmann_json)
add_executable(coffee-screen screen/main.cpp)
target_link_libraries(coffee-screen coffee-screen-lib)
install(TARGETS coffee-screen DESTINATION bin)
# The font and the stock's icons, which the menus draw with (screen/art/README.md).
install(DIRECTORY screen/art/fonts screen/art/icons DESTINATION share/coffee-screen)
add_executable(coffee-screen-test screen/test.cpp screen/test-editors.cpp screen/test-settings.cpp
               screen/test-service.cpp screen/test-connectivity.cpp screen/test-wizards.cpp)
target_link_libraries(coffee-screen-test coffee-screen-lib)

find_package(OpenSSL 3 REQUIRED)

# Mongoose, from its source at the release os/package/coffee-mongoose pins, given as MONGOOSE_SOURCE: one C file, with
# OpenSSL for TLS.
set(MONGOOSE_SOURCE "" CACHE PATH "Mongoose's source at release 7.24")
if(NOT EXISTS "${MONGOOSE_SOURCE}/mongoose.c")
    message(FATAL_ERROR "MONGOOSE_SOURCE must be Mongoose's source at release 7.24")
endif()
add_library(mongoose STATIC ${MONGOOSE_SOURCE}/mongoose.c)
target_include_directories(mongoose PUBLIC ${MONGOOSE_SOURCE})
target_compile_definitions(mongoose PUBLIC MG_TLS=MG_TLS_OPENSSL)
# Mongoose's code as it is: our warnings are not its.
set_property(TARGET mongoose PROPERTY COMPILE_OPTIONS -O2 -w)
target_link_libraries(mongoose PUBLIC OpenSSL::SSL OpenSSL::Crypto)

# The web app's server: the app's files, its API and its WebSocket, on the control program's socket (app/README.md).
add_executable(coffee-app app/main.cpp app/server.cpp app/auth.cpp app/system.cpp)
target_link_libraries(coffee-app coffee-board coffee-link coffee-wifi-settings mongoose SQLite::SQLite3 nlohmann_json::nlohmann_json)
install(TARGETS coffee-app DESTINATION bin)

# The little of the web app's that needs root, asked for over a socket of its own by coffee-app alone (app/root.cpp).
add_executable(coffee-app-root app/root.cpp app/system.cpp)
target_link_libraries(coffee-app-root coffee-board coffee-wifi-settings SQLite::SQLite3 OpenSSL::Crypto nlohmann_json::nlohmann_json)
install(TARGETS coffee-app-root DESTINATION bin)
