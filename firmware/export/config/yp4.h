/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4: SmartLink SL6806 MP3 player (docs/yp4/hardware.md). Bring-up
 * stage: the build runs from SRAM, loaded through the boot ROM's USB
 * download mode (arb yp4 load); only the display, the tick and the
 * backlight are real so far. */
#define MODEL_NAME   "YP4 SL6806 (experimental)"
#define MODEL_NUMBER 254

#define CONFIG_CPU SL6806

/* Bring-up: every build is a dev build (dev-yp4.c): run config and log
 * ring in the dev block, return to ROM USB after the run's time. */
#define YP4_DEV
#ifdef YP4_DEV
#define HAVE_DEVLOG
#define DEV_KEYS_MENU_BACK      /* key scripts: M and B */
#endif
/* The clock the boot ROM leaves (measured 64.0 MHz in ROM USB). */
#define CPU_FREQ 64000000
#ifndef SIMULATOR
#define TIMER_FREQ CPU_FREQ
#endif

#define CONFIG_KEYPAD YP4_PAD

/* Buffers for the main build (codecs and plugins), not used yet. */
#define CODEC_SIZE (128 * 1024)
#define PLUGIN_BUFFER_SIZE (128 * 1024)

/* GC9307, 240 x 296, RGB565 high byte first on the wire (lcd-yp4.c). */
#define CONFIG_LCD LCD_YP4
#define LCD_WIDTH  240
#define LCD_HEIGHT 296
#define LCD_DPI    160      /* GUESS: ~1.9" panel */
#define LCD_DEPTH  16
#define LCD_PIXELFORMAT RGB565
#define HAVE_LCD_COLOR
#define HAVE_LCD_BITMAP
#define HAVE_LCD_ENABLE
#define IRAM_LCDFRAMEBUFFER __attribute__((section(".framebuffer")))

/* Backlight: pad 1.3, on when high; PWM later (hardware.md, Panel). */
#define HAVE_BACKLIGHT

/* No card driver yet: a RAM disk keeps the storage layer linkable. */
#define CONFIG_STORAGE STORAGE_RAMDISK
#define RAMDISK_SECTORS 64

#define CONFIG_BATTERY_MEASURE 0
/* No battery reading yet: never shut down for a low cell. */
#define NO_LOW_BATTERY_SHUTDOWN
#define CONFIG_CHARGING 0
#define BATTERY_CAPACITY_DEFAULT 300    /* GUESS */
#define BATTERY_CAPACITY_MIN     300
#define BATTERY_CAPACITY_MAX     300
#define BATTERY_CAPACITY_INC     0
#define BATTERY_TYPES_COUNT      1

#define BOOTFILE_EXT "yp4"
#define BOOTFILE     "rockbox." BOOTFILE_EXT
#define BOOTDIR      "/.rockbox"
