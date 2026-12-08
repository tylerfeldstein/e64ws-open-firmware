/* LVGL's configuration for the screen program: what differs from LVGL 9.6's own defaults (lv_conf_internal.h). */
#ifndef LV_CONF_H
#define LV_CONF_H

/* 16 bits a pixel, as the panel's framebuffer under our kernel (the hardware map, "The display"). */
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

/* The C library's allocator and strings; no operating-system layer: one thread draws. */
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_OS LV_OS_NONE

#define LV_DEF_REFR_PERIOD 20
#define LV_USE_LOG 0
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1

/* Every text in D-DIN Condensed through the TrueType renderer; LVGL's own default font, Montserrat
 * 14, is drawn by nothing of ours. */
#define LV_USE_TINY_TTF 1
#define LV_TINY_TTF_FILE_SUPPORT 0
#define LV_TINY_TTF_CACHE_GLYPH_CNT 256

/* The stock's icons, its own PNG files under art/icons, read through the POSIX file system as "A:<path>" and decoded
 * once into LVGL's image cache (4 MiB: the menus' icons with room to spare). */
#define LV_USE_LODEPNG 1
#define LV_USE_FS_POSIX 1
#define LV_FS_POSIX_LETTER 'A'
#define LV_FS_POSIX_PATH ""
#define LV_CACHE_DEF_SIZE (4 * 1024 * 1024)

/* QrCodeScreen.qml's QRCodeItem (connectivity.cpp): LVGL's QR code widget. */
#define LV_USE_QRCODE 1

/* LVGL's own drivers are not used: the framebuffer and the inputs are ours (display.hpp, inputs.hpp). */
#define LV_USE_LINUX_FBDEV 0
#define LV_USE_EVDEV 0

#endif
