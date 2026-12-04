/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Mono-10: one slightly unstable VCO (tri/saw/pulse/noise) driven hot into a
 * 2-pole Sallen-Key low-pass with an asymmetric diode clipper in
 * the resonance path, AHDSR, morphing MG, EG/MG to pitch, low-note priority.
 * Inspired by the character of a classic 1970s semi-modular mono synth. */
#ifndef MONO10_H
#define MONO10_H
#include "tm_dsp.h"

enum { M10_WAVE_TRI, M10_WAVE_SAW, M10_WAVE_PULSE, M10_WAVE_NOISE };
enum { M10_NOISE_WHITE, M10_NOISE_PINK };
enum { M10_PRIORITY_LOW, M10_PRIORITY_LAST };

/* Every float is a 0..1 control unless noted. Call mono10_update() after
 * changing fields. */
typedef struct {
    /* VCO */
    int   range;          /* 0..3 = 32' 16' 8' 4' */
    float tune;           /* PITCH: 0.5 = A440, +-13 semitones (panel -5 .. +5) */
    float fine;           /* FINE: 0.5 = centre, +-50 cents */
    int   wave;
    int   noise_color;
    float pulse_width;    /* 50 % .. 100 % high (DC, silent) from ~85 % */
    float pwm;            /* MG -> pulse width, +-0.29 of the period at full (square law) */
    float drift;          /* analog pitch instability and waveform asymmetry */
    float drive;          /* mixer -> filter overdrive (hot by default) */
    float teeth;          /* extra asymmetric clipper stage */
    int   teeth_post;     /* 0 = before the filter (stacked on GRIT), 1 = after it */
    /* VCF */
    float cutoff;         /* 16.5 Hz .. 10.25 kHz, measured knob law */
    float resonance;      /* screams from ~60 %, self-oscillates at the top */
    float env_amount;     /* EG -> cutoff, 0 .. +8.32 octaves, above the sustain level only */
    float mg_amount;      /* MG -> cutoff, 0 .. +-4 octaves */
    float key_track;
    /* EG (VCA and modulation) */
    float attack, hold, decay, sustain, release;
    /* MG */
    float mg_rate;        /* 0.1 .. 17.8 Hz, measured (nearly linear) */
    float mg_shape;       /* 0 ramp down .. 0.5 triangle .. 1 ramp up */
    float mg_to_pitch;    /* up to ~+-36 semitones, measured (roughly cubic) */
    float eg_to_pitch;    /* 0.5 = none, 0 = -24 st, 1 = +24 st */
    /* Controller */
    float glide;
    int   glide_mode;     /* TM_GLIDE_* */
    int   priority;
    int   bend_range;     /* semitones */
    float velocity;
    float volume;
} mono10_params_t;

typedef struct {
    mono10_params_t params;
    /* derived */
    float octave, tune, vib, eg_pitch, glide_c, mg_inc, cutoff_oct, env_oct, mg_oct, kbd;
    float k, pre_gain, out_gain, volume, tri_peak, pulse_amp, sus_lvl, hp_G, teeth_gain, teeth_norm;
    /* state */
    tm_keys_t keys;
    tm_env_t env;
    tm_dc_t dc;
    tm_pink_t pink;
    float pitch, target, phase, dt, pw, bend, wheel, vel, note_offset, drift_state;
    float mg_phase, mg, amp, cut_s, sag;
    float G, Gi, a0, b2, b3, s1, s2, s3, hp, olp;
    uint32_t rng;
    int note, gate, active, ctrl, held_off;
#ifdef FM1_HOST_TEST
    int raw;            /* host tests only: output the oscillator mix, bypassing drive/VCF/VCA */
#endif
} mono10_t;

void mono10_defaults(mono10_params_t *p);
void mono10_init(mono10_t *s);
void mono10_update(mono10_t *s);
void mono10_note_on(mono10_t *s, int note, int velocity);
void mono10_note_off(mono10_t *s, int note);
void mono10_all_off(mono10_t *s);
void mono10_bend(mono10_t *s, float bend);
void mono10_wheel(mono10_t *s, float wheel);
/* Overwrites buffer with numSamples mono samples (nominal +-1). */
void mono10_process(mono10_t *s, float *buffer, int num_samples);
#endif
