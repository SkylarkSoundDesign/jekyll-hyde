/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Mono-101: one VCO (saw + pulse/PWM + phase-locked sub + noise) into a
 * 4-pole OTA-style ladder, exponential ADSR, 4-wave LFO, portamento.
 * Inspired by the character of a classic 1980s single-VCO mono synth. */
#ifndef MONO101_H
#define MONO101_H
#include "tm_dsp.h"

enum { M101_PWM_LFO, M101_PWM_MANUAL, M101_PWM_ENV };            /* front-panel order */
enum { M101_SUB_OCT1, M101_SUB_OCT2, M101_SUB_OCT2_PULSE };
enum { M101_TRIG_GATE_TRIG, M101_TRIG_GATE, M101_TRIG_LFO };
enum { M101_VCA_ENV, M101_VCA_GATE };
enum { M101_LFO_TRI, M101_LFO_SQUARE, M101_LFO_RANDOM, M101_LFO_NOISE };
enum { M101_FM_OSC, M101_FM_SUB };
enum { M101_SYNC_FREE, M101_SYNC_TEMPO };
#define M101_DIVISIONS 14

/* Every float is a 0..1 control unless noted. Call mono101_update() after
 * changing fields. */
typedef struct {
    /* VCO */
    int   range;          /* 0..3 = 16' 8' 4' 2' */
    float tune;           /* 0.5 = A440, +-50 cents */
    float lfo_to_pitch;   /* "MOD": up to +-26.6 semitones, measured law */
    float pulse_width;    /* MANUAL: width 50%..5%. LFO/ENV: modulation depth */
    int   pwm_source;
    /* Mixer */
    float saw, pulse, sub, noise;
    int   sub_mode;
    /* VCF */
    float cutoff;         /* 20 Hz .. 18 kHz, exponential */
    float resonance;      /* self-oscillates near the top */
    float env_amount;     /* 0 .. +9 octaves */
    float lfo_amount;     /* 0 .. +-4 octaves */
    float key_track;      /* 0 .. 100 % */
    float drive;          /* input level into the ladder */
    float filter_fm;      /* audio-rate cutoff FM depth, 0 .. 4 octaves */
    int   fm_source;      /* M101_FM_OSC (saw core) or M101_FM_SUB */
    /* ENV / VCA */
    float attack, decay, sustain, release;
    int   env_trigger;
    int   vca_mode;
    /* LFO */
    float lfo_rate;       /* FREE: 0.094 .. 38.5 Hz (measured law). TEMPO: note value 4 .. 1/16 */
    int   lfo_wave;
    int   lfo_sync;       /* M101_SYNC_FREE or M101_SYNC_TEMPO */
    /* Controller */
    float glide;          /* 0 = off, else ~1.3 ms .. 0.28 s RC time constant (measured law) */
    int   glide_mode;     /* TM_GLIDE_* */
    int   bend_range;     /* semitones, 0..12 */
    float velocity;       /* 0 = organ-like, 1 = full velocity to VCA and VCF env */
    float volume;
} mono101_params_t;

typedef struct {
    mono101_params_t params;
    /* derived */
    float octave, tune, vib, glide_c, lfo_inc, cutoff_oct, env_oct, lfo_oct, kbd;
    float k, comp, in_gain, out_gain, saw, pulse, sub, noise, volume, fm_oct;
    /* state */
    tm_keys_t keys;
    tm_env_t env;
    tm_dc_t dc;
    float ac_x, ac_y, pac_x, pac_y; /* analog voicing: saw/sub and pulse AC coupling */
    float bw_s1, bw_s2, bw_a1, bw_a2, bw_a3;   /* and the output stage */
    float nz_s1, nz_s2, nz_a1, nz_a2, nz_a3;   /* noise colour */
    float pitch, target, phase, dt, pw, bend, wheel, vel;
    float lfo_phase, lfo, lfo_hold, amp, cut_s, oct_base;
    float div_beats;    /* TEMPO: LFO cycle length in beats */
    float G, G2, G3, G4, Gi, a0, s[4];
    uint32_t rng, sub_count;
    int note, gate, active, ctrl;
#ifdef FM1_HOST_TEST
    int raw;            /* host tests only: 1 = voiced oscillator mix, 2 = ideal (unvoiced) mix */
#endif
} mono101_t;

void mono101_defaults(mono101_params_t *p);
void mono101_init(mono101_t *s);              /* defaults + reset */
void mono101_update(mono101_t *s);            /* recompute after params change */
void mono101_note_on(mono101_t *s, int note, int velocity);
void mono101_note_off(mono101_t *s, int note);
void mono101_all_off(mono101_t *s);
void mono101_bend(mono101_t *s, float bend); /* -1..1 */
void mono101_wheel(mono101_t *s, float wheel);/* 0..1, adds vibrato */
/* Once per block, before process: song position in beats (quarter notes)
 * and tempo. In TEMPO sync the LFO runs at the tempo and is pulled onto the
 * beat grid, so it lines up with the clock source. */
void mono101_tempo(mono101_t *s, float beat, float bpm);
/* RATE as shown on screen: "7.1HZ" in FREE, "1/8T" in TEMPO. */
void mono101_rate_text(float rate, int sync, char out[12]);
/* Overwrites buffer with numSamples mono samples (nominal +-1). */
void mono101_process(mono101_t *s, float *buffer, int num_samples);
#endif
