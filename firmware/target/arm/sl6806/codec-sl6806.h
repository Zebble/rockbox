/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SL6806 audio codec: DAC, audio PLL and analog outputs (codec-sl6806.c).
 * Facts: docs/yp4/hardware.md, Audio. */
#ifndef CODEC_SL6806_H
#define CODEC_SL6806_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SL6806_CODEC_IRQ        30

/* Status bits in the playback control word (write back to clear) */
#define SL6806_CODEC_EV_A       (1u << 8)
#define SL6806_CODEC_EV_B       (1u << 10)

/* Gates, clocks, codec RAM clear and the reset strobe; false on a timeout */
bool sl6806_codec_init(void);
/* Audio PLL for RATE's family, the DAC for RATE, 16-bit stereo on the
 * headphone channels; false on a timeout or an unknown rate */
bool sl6806_codec_set_rate(unsigned long rate);
/* Playback transfers: the codec reads BYTES (a multiple of 4, at most
 * 65532) from word-aligned RAM at ADDR by itself */
void sl6806_codec_enable(bool on);
void sl6806_codec_start(const void *addr, size_t bytes);
void sl6806_codec_stop(void);
/* The status word; write back what was read to clear events */
uint32_t sl6806_codec_status(void);
void sl6806_codec_ack(uint32_t status);
/* Headphone outputs on (after the DAC runs) or off */
void sl6806_codec_analog(bool on);
/* Digital volume, all channels: 0 = unity, negative = quieter */
void sl6806_codec_volume(int code);

#endif
