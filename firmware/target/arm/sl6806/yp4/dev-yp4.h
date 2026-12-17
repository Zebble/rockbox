/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 dev builds (YP4_DEV): the dev block, the top 64 KiB of SRAM, which
 * no image links into and the return to ROM USB leaves alone. The layout
 * is shared with the host (auto-rockbox targets/yp4/devblock.py):
 *   +0x000  run config, written by the host before a launch, consumed once:
 *           magic "Y4DC", then "key=value" lines and a NUL
 *   +0x400  log header: magic "Y4LG", bytes ever written, ring size, boots;
 *           the ring follows to the end of SRAM
 */
#ifndef DEV_YP4_H
#define DEV_YP4_H

#define YP4_DEV_BLOCK       0x008f0000
#define YP4_DEV_BLOCK_SIZE  0x00010000
#define YP4_DEV_CFG         YP4_DEV_BLOCK
#define YP4_DEV_CFG_MAGIC   0x43443459u     /* "Y4DC" */
#define YP4_DEV_CFG_RUNNING 0x52443459u     /* "Y4DR": taken, the run is on */
#define YP4_DEV_CFG_BYTES   0x400
#define YP4_DEV_LOG         (YP4_DEV_BLOCK + YP4_DEV_CFG_BYTES)
#define YP4_DEV_LOG_MAGIC   0x474c3459u     /* "Y4LG" */
#define YP4_DEV_LOG_HEADER  16
#define YP4_DEV_RING_BYTES  (YP4_DEV_BLOCK_SIZE - YP4_DEV_CFG_BYTES - YP4_DEV_LOG_HEADER)

/* A hung run (no thread runs, the tick does) goes back this long after its time */
#define YP4_DEV_HANG_S 20
/* Return to the host after this long when the run config has no return= */
#define YP4_DEV_DEFAULT_RETURN_S 60
#define YP4_DEV_RETURN_LINE "returning to ROM USB at tick"

#if !defined(__ASSEMBLER__) && !defined(YP4_DEV_LAYOUT_ONLY)
#include <stdbool.h>
#include <stdint.h>
/* The log, the run config and the return time; first thing after kernel_init */
void yp4_dev_init(void);
/* The host started this run (a run config was there at boot) */
bool yp4_dev_from_host(void);
/* The run's return time has come (or dev_return() asked): from a thread */
bool yp4_dev_return_due(void);
/* Log the return line and go back to ROM USB */
void yp4_dev_return_to_host(void) __attribute__((noreturn));
/* Play the run config's key script (keys=...) in a thread */
void yp4_dev_start_keys(void);
/* Main build: start the thread that returns to the host when due, and
 * the key script */
void yp4_dev_start_watch(void);

/* PCM driver counters, for the tone test */
struct yp4_pcm_stats {
    bool ready;             /* the codec came up */
    uint32_t status;        /* the codec's playback status word now */
    unsigned irqs, chunks;
    unsigned long bytes;
    unsigned no_done;       /* IRQs without the done event */
    unsigned starts;        /* playback (re)starts from the PCM core */
    unsigned dry;           /* the PCM core had nothing more: playback stops */
    uint32_t last_start, last_audio_us; /* the running transfer */
    long late_max;          /* latest start past the last transfer's audio, us */
    unsigned gaps;          /* starts over 0.5 ms late */
    unsigned long callback_max; /* longest PCM core callback, us */
    unsigned long start_max;    /* longest transfer start, us */
    unsigned long handler_total; /* all handler time, us */
    unsigned long handler_max;  /* longest handler, us */
};
const struct yp4_pcm_stats *yp4_pcm_stats(void);
#endif

#endif
