/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef FM1_AUDIO_OUTPUT_H
#define FM1_AUDIO_OUTPUT_H
#include "fm1.h"
/* Reset before start or while the audio ISR is excluded. */
void fm1_output_reset(void);
/* Finish one synthesized block: master gain, USB, Bluetooth, USB recording.
 * Audio ISR only; output holds FM1_BLOCK_WORDS Q23 samples. */
FM1_AUDIO_CODE void fm1_output_mix(int32_t *output);
/* Processor load. hot: the last block came close to its time limit (audio
 * side). load_read: the longest block since the last call, in percent of the
 * limit; at 100 a block is dropped. Control task. */
extern volatile uint8_t fm1_audio_hot;
unsigned fm1_audio_load_read(void);
#endif
