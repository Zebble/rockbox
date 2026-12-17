/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4: SmartLink SL6806 MP3 player (docs/yp4/hardware.md). Bring-up
 * stage: the build runs from SRAM, loaded through the boot ROM's USB
 * download mode (arb yp4 load); only the display, the tick and the
 * backlight are real so far. */
#define MODEL_NAME   "YP4 SL6806 (experimental)"
#define MODEL_NUMBER 254

#define CONFIG_CPU SL6806

/* Dev builds (dev-yp4.c), `make EXTRA_DEFINES=-DYP4_DEV`: run config and
 * log ring in the dev block, return to ROM USB after a host run's time.
 * Their modules differ from a release's, so they have their own codecs. */
#ifdef YP4_DEV
#define HAVE_DEVLOG
#define HAVE_DEV_SHELL          /* apps/dev_shell.c: run settings (play=, ls=, ...) */
#define DEV_CARD_DIR "/yp4dev"  /* the dev shell's files on the card */
#define DEV_CODECS_DIR DEV_CARD_DIR "/codecs"
#define DEV_KEYS_MENU_BACK      /* key scripts: M and B */
/* CPU time per thread and in WFI, for the run setting load= (dev-yp4.c;
 * core_sleep() in system-target.h) */
#define HAVE_THREAD_CPU_ACCOUNTING
#endif
/* Bluetooth: the generic host stack (firmware/bluetooth/) on the boot
 * ROM's controller, through the YP3's driver (sl6801/yp3/bt-*.c with
 * sl6806/yp4/bt-target.h, bt-yp4.c). The heap (~370 KiB) holds it easily
 * (the YP3's whole heap is ~120 KiB); the controller's own RAM is below
 * our image (0x80129c..0x804548). Dev tests bt=version, bt=scan. */
#define HAVE_BLUETOOTH
#define BT_SBC_HIGH_RATE            /* SBC dual channel, up to ~550 kbit/s */
#define BT_LOCAL_NAME "Rockbox YP4"     /* the controller keeps 32 bytes */
/* Long-lived pinned blocks (Bluetooth's) go to the heap's top, so they do
 * not split it when a short-lived block below is freed (core_alloc_top.h) */
#define HAVE_CORE_ALLOC_TOP
/* Fixes to shared code found on the SmartLink players of this port (the
 * YP3 first): playback, codecs, metadata. Kept off upstream's targets */
#define SL_PORT_FIXES
#ifndef SIMULATOR
#define HAVE_BLUETOOTH_DRV_CAL      /* the RF calibration is reused */
#endif
/* The clock the boot ROM leaves (measured 64.0 MHz in ROM USB). */
#define CPU_FREQ 64000000
#ifndef SIMULATOR
#define TIMER_FREQ CPU_FREQ
#endif

#define CONFIG_KEYPAD YP4_PAD

/* Codecs and plugins share one arena at the top (app.lds). */
#define CODEC_SIZE (128 * 1024)
#define PLUGIN_BUFFER_SIZE CODEC_SIZE
/* The PCM ring: by default one second of audio (176 KB at 44.1 kHz), more
 * than the whole audio buffer (175 KB free with the default theme); 32 KiB,
 * as the YP3, leaves the rest for file data */
#define TARGET_PCM_BUFFER_SIZE (32 * 1024)
/* With that ring, as the YP3: the codec commits 4 KiB pieces (with 8 KiB
 * the ring holds up to a piece that can't play yet) and re-checks a full
 * ring every tick, not every 50 ms. A 96 kHz FLAC played ~10% silence with
 * the defaults and the CPU 75% idle (2026-12-14). */
#define TARGET_PCMBUF_CHUNK_SIZE 4096u
#define CODEC_PCMBUF_FULL_WAIT 1
/* FLAC frames up to 8192 samples (common in hi-res files; the small-memory
 * default is 4608): stereo buffers of 2 x 32 KiB in the 128 KiB codec arena */
#define TARGET_FLAC_MAX_BLOCKSIZE 8192
/* The file buffer hands a codec up to this much in one piece: a 24-bit
 * stereo FLAC frame of 8192 samples is up to 48 KiB plus headers (the
 * default 32 KiB stopped a 96 kHz track: "frame overran") */
#define TARGET_GUARD_BUFSIZE (52 * 1024)
/* Smallest buffering size the playback buffer may shrink to when another
 * allocation needs heap. Upstream's 256 KiB is more than our whole buffer
 * (~168 KB with a 192 kHz FLAC), so it never shrank: Bluetooth could not
 * be switched on while playing (measured). Shrinking stops and resumes
 * playback, as on the YP3. */
#define TARGET_AUDIO_BUFFER_RESERVE (TARGET_GUARD_BUFSIZE + 8 * 1024)
#define HAVE_SHARED_CODEC_PLUGIN_BUFFER
/* Codecs and plugins must come from this exact build (apps.make) */
#define HAVE_EXACT_MODULE_API
/* SRAM map: core from SL6806_LOAD_BASE, then the audio buffer, then this
 * arena up to the end of SRAM; in dev builds up to the dev block, SRAM's
 * last 64 KiB (dev-yp4.h: YP4_DEV_BLOCK). */
#ifdef YP4_DEV
#define YP4_MODULE_END  0x008f0000
#else
#define YP4_MODULE_END  0x00900000
#endif
#define YP4_MODULE_BASE (YP4_MODULE_END - CODEC_SIZE)
/* The core's code and constants run from flash (app.lds): flash offset
 * 0x20000 up to the end of the stock FIRM slot (hardware.md, Flash). The
 * dev loop writes it before each run; 0x10000-0x1ffff stays for the header
 * and boot stub the stock bootloader will start. */
#define YP4_CODE_FLASH_BASE 0x00c20000
#define YP4_CODE_FLASH_END  0x00d00000
/* Codecs too big for the arena run from flash (XIP, as on the YP3:
 * firmware/target/arm/sl6801/xip-codecs/): code and rodata in this area
 * (flash 0x100000 to the end of the stock FIRM slot), data, bss and hot
 * code in the arena, the rest of the arena is their heap */
#ifndef SIMULATOR
#define HAVE_XIP_CODECS
#define XIP_CODEC_AREA_START YP4_CODE_FLASH_END
#define XIP_CODEC_AREA_SIZE  0x000bb000  /* to flash offset 0x1bb000 */
#endif

/* GC9307, 240 x 296, RGB565 high byte first on the wire (lcd-yp4.c). */
#define CONFIG_LCD LCD_YP4
#define LCD_WIDTH  240
#define LCD_HEIGHT 296
#define LCD_DPI    160      /* GUESS: ~1.9" panel */
#define LCD_DEPTH  16

/* The visible area has rounded corners, radius ~60-64 px (hardware.md,
 * Panel): the built-in layout keeps the status bar and the UI viewport
 * clear of them (apps/gui/statusbar-skinned.c) */
#define LCD_SB_INSET_X 44   /* hidden width 4 px below the edge: 42 */
#define LCD_SB_INSET_Y 4
#define LCD_UI_INSET_X 14   /* hidden width 20 px from the edge: 18 */
#define LCD_UI_INSET_Y 20
#define LCD_PIXELFORMAT RGB565
#define HAVE_LCD_COLOR
#define HAVE_LCD_BITMAP
#define HAVE_LCD_ENABLE
#define IRAM_LCDFRAMEBUFFER __attribute__((section(".framebuffer")))

/* Backlight: pad 1.3, on when high; PWM later (hardware.md, Panel). */
#define HAVE_BACKLIGHT

/* Hold centre (the PMU power key, POWEROFF_BUTTON) ~2.5 s to shut down:
 * the PMU's own long press (MEASURED 5-7 s) cuts power and starts again
 * on release, so Rockbox must act first. */
#define HAVE_SW_POWEROFF

/* No audio driver yet: a placeholder volume range, software volume. */
#define HAVE_DUMMY_CODEC
#define HAVE_SW_VOLUME_CONTROL

/* SD card on SD host B (sd-yp4.c) */
#define CONFIG_STORAGE STORAGE_SD
#define HAVE_FLASH_STORAGE

#ifndef SIMULATOR
/* USB: the SL6801's MUSB core (sl6801/yp3/usb-drv-yp3.c) at full speed,
 * EP1 bulk IN/OUT, EP2 interrupt IN; board side usb-yp4.c. Settings as the
 * YP3's (config/yp3.h), without its serial shell. */
#define HAVE_USBSTACK
#define USB_HAS_BULK
#define USB_NUM_ENDPOINTS 3
#define USB_DEVBSS_ATTR __attribute__((aligned(4)))
#define USB_VENDOR_ID  0x1209   /* pid.codes test ID; not the ROM's 301a */
#define USB_PRODUCT_ID 0x0001
#define HAVE_USB_POWER          /* "USB mode": mass storage or charge only */
/* External power is the only cable signal: attach at once and enter USB
 * mode on the first host request */
#define USB_DETECT_BY_REQUEST
#define USB_READ_BUFFER_SIZE  (16*1024)
#define USB_WRITE_BUFFER_SIZE (16*1024)
#define USB_STORAGE_ALLOC_HARD  /* playback gives up its buffer for them */
#endif

/* Battery and charger through the PMU (power-yp4.c), with the measured
 * discharge curve: shutdown at 3300 mV, ~6 min before the PMU cuts out
 * (MEASURED). With CHARGING_MONITOR,
 * Rockbox refuses to power off while USB power is present (USB power
 * starts the player again, MEASURED). */
#define CONFIG_BATTERY_MEASURE VOLTAGE_MEASURE
#define CONFIG_CHARGING CHARGING_MONITOR
/* apps/battlog.c: once a minute to /battlog.csv, only if that file exists
 * (an empty one arms it); for the YP4's own battery curves */
#define HAVE_BATTLOG
#define BATTERY_CAPACITY_DEFAULT 300    /* GUESS */
#define BATTERY_CAPACITY_MIN     300
#define BATTERY_CAPACITY_MAX     300
#define BATTERY_CAPACITY_INC     0
#define BATTERY_TYPES_COUNT      1

#define BOOTFILE_EXT "yp4"
#define BOOTFILE     "rockbox." BOOTFILE_EXT
#define BOOTDIR      "/.rockbox"
