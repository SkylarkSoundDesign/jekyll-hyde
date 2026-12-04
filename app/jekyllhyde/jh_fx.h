/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Master effects for Jekyll/Hyde: a multi-head tape echo and a two-spring
 * reverb, fed by per-engine sends, both running at half the sample rate. */
#ifndef JH_FX_H
#define JH_FX_H
#include "tm_dsp.h"

/* Global effect CCs (the same on both channels) */
enum {
    JH_FX_ECHO_MODE = 106,   /* heads 1, 2, 3, 1+2, 2+3, 1+3, 1+2+3 */
    JH_FX_ECHO_RATE = 107,   /* tape speed: head 3 at 600 .. 150 ms, or a note value (SYNC) */
    JH_FX_ECHO_INTENSITY = 108,
    JH_FX_ECHO_VOLUME = 109,
    JH_FX_ECHO_TONE = 110,   /* dark .. bright repeats */
    JH_FX_ECHO_WOW = 111,    /* wow and flutter */
    JH_FX_SPRING_DECAY = 112,
    JH_FX_SPRING_TONE = 113,
    JH_FX_SPRING_VOLUME = 114,
    JH_FX_SPRING_DRIP = 115, /* how much the springs chirp */
    JH_FX_ECHO_SYNC = 116,   /* OFF / ON: RATE picks a note value of the tempo */
    JH_FX_ECHO_PINGPONG = 117, /* OFF / ON: repeats alternate left / right */
};
/* Per-engine sends */
enum { JH_FX_SEND_SPRING = 91, JH_FX_SEND_ECHO = 94 };
#define JH_FX_ECHO_MODES 7

/* Longest head-3 delay in ms; sets the tape buffer (int16 at 22.05 kHz). */
#ifndef JH_FX_ECHO_MAX_MS
#define JH_FX_ECHO_MAX_MS 600
#endif

void jh_fx_init(void);
int jh_fx_is_global(unsigned cc);
void jh_fx_set(unsigned cc, unsigned value);           /* global CCs only */
unsigned jh_fx_default(unsigned cc);                   /* power-on value of a global CC */
/* echo_in / spring_in: mono sends (n frames). Adds the stereo returns to
 * out_l / out_r. Returns nonzero while anything is still sounding. */
int jh_fx_process(const float *echo_in, const float *spring_in, float *out_l, float *out_r, int n);
unsigned jh_fx_memory_bytes(void);
void jh_fx_tempo(float bpm);                           /* for SYNC; call once per block */
void jh_fx_rate_text(unsigned value, int sync, char out[12]);   /* "485 MS" or "1/8." */
#endif
