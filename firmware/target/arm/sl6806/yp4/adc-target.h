/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef YP4_ADC_TARGET_H
#define YP4_ADC_TARGET_H
/* The key ladders: channel 0 on pad 1.9 (M, Back, Up), channel 9 on pad 1.0
 * (Down, Left, Right). Channels 2 and 3 (pads 1.2, 1.1) are unused. */
#define NUM_ADC_CHANNELS 10
#define ADC_KEYS_A 0
#define ADC_KEYS_B 9
#define ADC_UNREG_POWER ADC_KEYS_A      /* adc.h wants one; no battery ADC here */
#endif
