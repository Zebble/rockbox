/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 PCM: no audio driver yet. A silent sink that takes buffers at the
 * playback rate from the tick, so playback runs and keeps its timing. */
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "pcm_sink.h"

#define BYTES_PER_TICK (44100 * 4 / HZ)   /* 16-bit stereo */

static const unsigned long frequencies[] = { SAMPR_44 };
static size_t left;             /* bytes of the current buffer still "playing" */
static bool running;
static int locked;              /* the tick skips its turn while set */

static void sink_tick(void)
{
    if (!running || locked)
        return;
    size_t budget = BYTES_PER_TICK;
    while (left <= budget) {
        budget -= left;
        const void *addr;
        size_t size;
        if (!pcm_play_dma_complete_callback(PCM_DMAST_OK, &addr, &size)) {
            running = false;
            left = 0;
            return;
        }
        pcm_play_dma_status_callback(PCM_DMAST_STARTED);
        left = size;
    }
    left -= budget;
}

static void sink_init(void)
{
    tick_add_task(sink_tick);
}

static void sink_postinit(void) {}
static void sink_set_freq(uint16_t freq) { (void)freq; }

static void sink_lock(void)
{
    int old = disable_irq_save();
    locked++;
    restore_irq(old);
}

static void sink_unlock(void)
{
    int old = disable_irq_save();
    locked--;
    restore_irq(old);
}

static void sink_play(const void *addr, size_t size)
{
    (void)addr;
    int old = disable_irq_save();
    left = size;
    running = true;
    restore_irq(old);
}

static void sink_stop(void)
{
    int old = disable_irq_save();
    running = false;
    left = 0;
    restore_irq(old);
}

struct pcm_sink builtin_pcm_sink = {
    .caps = {
        .samprs = frequencies,
        .num_samprs = 1,
        .default_freq = 0,
#ifdef WANT_SWVOL
        .volume_type = PCM_SINK_SWVOL,
#else
        .volume_type = PCM_SINK_HWVOL,
#endif
    },
    .ops = {
        .init = sink_init,
        .postinit = sink_postinit,
        .set_freq = sink_set_freq,
        .lock = sink_lock,
        .unlock = sink_unlock,
        .play = sink_play,
        .stop = sink_stop,
    },
};
