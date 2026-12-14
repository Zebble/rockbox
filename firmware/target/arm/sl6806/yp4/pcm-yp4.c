/* SPDX-License-Identifier: GPL-2.0-or-later */
/* YP4 PCM: 44.1 kHz 16-bit stereo to the headphone jack. The codec fetches
 * each transfer from RAM by itself (codec-sl6806.c); its "transfer done"
 * event (measured ~0.8 ms before the last sample plays) queues the next
 * chunk from IRQ 30. Volume is in software (pcm_sw_volume). */
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "pcm_sink.h"
#include "codec-sl6806.h"
#ifdef YP4_DEV
#include "dev-yp4.h"
#endif

/* Bounce buffers: the codec plays one while the other is filled. The PCM
 * core may reuse a buffer as soon as it is asked for the next one, and the
 * next one is needed before the codec has finished reading the current;
 * so each piece is copied out first. 11.6 ms of audio each. */
#define CHUNK_BYTES 2048u
static uint32_t bounce[2][CHUNK_BYTES / 4];
static unsigned fill;           /* the bounce buffer prepare_next fills */

static const unsigned long frequencies[] = { SAMPR_44 };
static uint32_t silence[4];
static const uint8_t *next;     /* the rest of the current buffer */
static size_t remaining;
static bool playing;
static bool ready;              /* the codec came up */
static int locked;
#ifdef YP4_DEV
static struct yp4_pcm_stats stats;

const struct yp4_pcm_stats *yp4_pcm_stats(void)
{
    stats.ready = ready;
    stats.status = sl6806_codec_status();
    return &stats;
}
#endif

static void nvic_codec(bool on)
{
    uint32_t bit = 1u << (SL6806_CODEC_IRQ & 31);
    uint32_t reg = (on ? SL6806_NVIC_ISER0 : SL6806_NVIC_ICER0) + 4 * (SL6806_CODEC_IRQ >> 5);
    *(volatile uint32_t *)reg = bit;
}

/* The chunk after the running one, copied into the free bounce buffer
 * while the running one plays, so that "done" starts it at once: the PCM
 * core's callback (software volume included) then runs while audio plays,
 * not in the gap */
static const uint8_t *pend;
static size_t pend_bytes;       /* 0: nothing more to play */

static void prepare_next(void)
{
    pend_bytes = 0;
    if (!remaining) {
        const void *addr;
        size_t size;
#ifdef YP4_DEV
        uint32_t t = sl6806_usec();
#endif
        bool more = pcm_play_dma_complete_callback(PCM_DMAST_OK, &addr, &size);
#ifdef YP4_DEV
        uint32_t spent = sl6806_usec() - t;
        if (spent > stats.callback_max)
            stats.callback_max = spent;
#endif
        if (!more) {
#ifdef YP4_DEV
            stats.dry++;
#endif
            return;
        }
        next = addr;
        remaining = size & ~3u;
        pcm_play_dma_status_callback(PCM_DMAST_STARTED);
    }
    pend = (const uint8_t *)bounce[fill];
    pend_bytes = MIN(remaining, CHUNK_BYTES);
    memcpy(bounce[fill], next, pend_bytes);
    fill ^= 1;
    next += pend_bytes;
    remaining -= pend_bytes;
}

/* Start the prepared chunk, then prepare the one after */
static void start_next(void)
{
    if (!pend_bytes) {
        playing = false;
        return;
    }
#ifdef YP4_DEV
    stats.chunks++;
    stats.bytes += pend_bytes;
#endif
#ifdef YP4_DEV
    uint32_t t = sl6806_usec();
    /* this start past the end of the last transfer's audio: a gap */
    if (stats.last_start) {
        long late = (long)(t - stats.last_start) - (long)stats.last_audio_us;
        if (late > stats.late_max)
            stats.late_max = late;
        if (late > 500)
            stats.gaps++;
    }
    stats.last_start = t;
    stats.last_audio_us = pend_bytes / 4 * 1000000ull / 44100;
#endif
    sl6806_codec_start(pend, pend_bytes);
#ifdef YP4_DEV
    uint32_t spent = sl6806_usec() - t;
    if (spent > stats.start_max)
        stats.start_max = spent;
#endif
    prepare_next();
}

void sl6806_codec_irq(void)
{
    uint32_t status = sl6806_codec_status();
    sl6806_codec_ack(status);
#ifdef YP4_DEV
    uint32_t t = sl6806_usec();
    stats.irqs++;
    if (!(status & SL6806_CODEC_EV_A))
        stats.no_done++;
#endif
    if ((status & SL6806_CODEC_EV_A) && playing)
        start_next();
#ifdef YP4_DEV
    uint32_t spent = sl6806_usec() - t;
    if (spent > stats.handler_max)
        stats.handler_max = spent;
    stats.handler_total += spent;
#endif
}

/* Bring the codec up at 44.1 kHz: the DAC on silence first, then the
 * analog outputs, so they power up on a steady signal */
static void sink_init(void)
{
    bool ok = sl6806_codec_init() && sl6806_codec_set_rate(SAMPR_44);
    if (ok) {
        sl6806_codec_volume(0);
        sl6806_codec_ack(sl6806_codec_status());
        sl6806_codec_enable(true);
        sl6806_codec_start(silence, sizeof silence);
        uint32_t t0 = sl6806_usec();
        while (!(sl6806_codec_status() & SL6806_CODEC_EV_A))
            if (sl6806_usec() - t0 > 10000) {
                ok = false;
                break;
            }
        sl6806_codec_ack(sl6806_codec_status());
    }
    if (ok) {
        sl6806_codec_analog(true);
        sl6806_codec_enable(true);
        nvic_codec(true);
    }
    ready = ok;
}

static void sink_postinit(void) {}
static void sink_set_freq(uint16_t freq) { (void)freq; }

static void sink_lock(void)
{
    int old = disable_irq_save();
    if (locked++ == 0)
        nvic_codec(false);
    restore_irq(old);
}

static void sink_unlock(void)
{
    int old = disable_irq_save();
    if (--locked == 0 && ready)
        nvic_codec(true);
    restore_irq(old);
}

static void sink_play(const void *addr, size_t size)
{
    if (!ready)
        return;
#ifdef YP4_DEV
    stats.starts++;
    stats.last_start = 0;
#endif
    int old = disable_irq_save();
    next = addr;
    remaining = size & ~3u;
    playing = true;
    sl6806_codec_enable(true);
    prepare_next();
    start_next();
    restore_irq(old);
}

static void sink_stop(void)
{
    int old = disable_irq_save();
    playing = false;
    remaining = 0;
    pend_bytes = 0;
    if (ready) {
        sl6806_codec_stop();
        sl6806_codec_ack(sl6806_codec_status());
    }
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
