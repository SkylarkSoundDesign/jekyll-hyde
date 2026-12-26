/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef FM1_HOST_TEST
#pragma code_seg(".volatile_ram_code")
#pragma const_seg(".volatile_ram.fm1")
#endif
#include "mono10.h"

/* Waveform levels relative to the saw (+-1), fitted to recordings of the
 * original with the filter open: triangle 1.37, pulse 0.78. */
#ifndef TRI_STEP
#define TRI_STEP 0.138f
#endif
#ifndef TRI_P
#define TRI_P 0.465f
#endif
#define TRI_MEAN (-0.5f * TRI_STEP * (1.0f - TRI_P))   /* DC of the stepped triangle */
#define TRI_LEVEL 1.37f
#define PULSE_LEVEL 0.78f
#ifdef FM1_HOST_TEST
float jh_hyde_k = -100.0f;   /* host calibration hook: fixed loop gain */
#endif
#ifndef CUT0_OCT
#define CUT0_OCT 4.32f      /* CUTOFF 0: 20 Hz, fitted to the EG2 sweeps (static reading 12-16 Hz) */
#endif
#ifndef EG_OCT
#define EG_OCT 9.6f         /* EG2 at max */
#endif
#ifndef SUS_MAX
#define SUS_MAX 0.975f      /* SUSTAIN 100 % in units of the peak */
#endif
#ifndef VCA_TH
#define VCA_TH 0.015f      /* release tails, measured: 0.01-0.02 */
#endif
#define SAG_C 0.99997732f    /* exp(-4 / (44100 * 4.0)) per control tick: ~2.2 dB/s */
/* White noise level (tm_white is uniform, rms 0.577) so that it sits at the
 * measured level against the saw after the open filter. */
#define NOISE_LEVEL 1.55f
/* The VCO outputs are slewed: one pole at 3.4 kHz (noise is not). */
#define OSC_LP_G 0.19810f      /* tan(pi*3400/44100) / (1 + tan(...)) */

/* CUTOFF knob, measured on the original (saw, PEAK 0, no EG): 0/25/50/75/100 %
 * -> 16.5 / 91.9 / 496 / 3457 / 10250 Hz, log-linear between the points. */
/* With PEAK at 0 the original's filter is over-damped at low settings:
 * Q 0.40 / 0.40 / 0.44 / 0.50 / 0.52 at 0/25/50/75/100 % (0.40 also holds
 * while EG2 sweeps a closed filter open). Sallen-Key Q = 1/(2-k),
 * so the loop gain starts slightly negative there. */
TM_COLD static float hyde_k0(float u)
{
    static const float k0[5] = { -0.5f, -0.5f, -0.273f, 0.0f, 0.077f };
    float x = tm_clamp(u, 0.0f, 1.0f) * 4.0f;
    int i = (int)x; if (i > 3) i = 3;
    return k0[i] + (k0[i + 1] - k0[i]) * (x - (float)i);
}
#ifndef PRE_GAIN0
#define PRE_GAIN0 0.6f    /* GRIT 0: close to clean, like the original */
#endif

/* RELEASE, measured (sustain 100 %, filter open, tails after the key-up):
 * 10 / 25 / 50 / 75 / 100 % -> tau 0.054 / 0.129 / 0.364 / 0.515 / 3.47 s, log-linear
 * between the points, straight down to ~0 below 10 %. Returned as time to
 * -40 dB (4.6 tau). DECAY has its own law (hyde_decay_time). */
TM_COLD static float hyde_eg_time(float u)
{
    static const float lu[5] = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f };
    static const float lt[5] = { -4.2109f, -2.9546f, -1.4580f, -0.9574f, 1.7949f };  /* log2(tau) */
    u = tm_clamp(u, 0.0f, 1.0f);
    float tau;
    if (u < 0.1f) tau = 0.0004f + u * ((0.054f - 0.0004f) / 0.1f);
    else {
        int i = 0; while (i < 3 && u > lu[i + 1]) ++i;
        tau = tm_exp2_c(lt[i] + (lt[i + 1] - lt[i]) * (u - lu[i]) / (lu[i + 1] - lu[i]));
    }
    return 4.6f * tau;
}

/* DECAY, measured from EG2 sweeps of a closed filter (sustain 0, C1 and C3):
 * 10 / 25 / 50 / 75 / 100 % -> tau 0.044 / 0.125 / 0.44 / 1.11 / 5.96 s, log-linear
 * between, straight to ~0 below 10 %. Returned as time to -40 dB (4.6 tau). */
TM_COLD static float hyde_decay_time(float u)
{
    static const float lu[5] = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f };
    static const float lt[5] = { -4.5064f, -3.0000f, -1.1844f, 0.1506f, 2.5753f };  /* log2(tau) */
    u = tm_clamp(u, 0.0f, 1.0f);
    float tau;
    if (u < 0.1f) tau = 0.0005f + u * ((0.044f - 0.0005f) / 0.1f);
    else {
        int i = 0; while (i < 3 && u > lu[i + 1]) ++i;
        tau = tm_exp2_c(lt[i] + (lt[i + 1] - lt[i]) * (u - lu[i]) / (lu[i + 1] - lu[i]));
    }
    return 4.6f * tau;
}

/* ATTACK, measured from EG2 sweeps of a closed filter (C3): a LINEAR ramp,
 * 10 / 25 / 50 / 75 / 100 % -> 0.21 / 0.48 / 1.11 / 2.31 / ~14.7 s to the peak (as read
 * from the sweep; the table below is set so Hyde reads the same),
 * log-linear between, straight down to 1 ms below 10 %. */
TM_COLD static float hyde_attack_time(float u)
{
    static const float lu[5] = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f };
    static const float lt[5] = { -2.3733f, -1.1424f, 0.0963f, 1.1635f, 3.8176f };   /* log2(seconds) */
    u = tm_clamp(u, 0.0f, 1.0f);
    if (u < 0.1f) return 0.001f + u * ((0.193f - 0.001f) / 0.1f);
    int i = 0; while (i < 3 && u > lu[i + 1]) ++i;
    return tm_exp2_c(lt[i] + (lt[i + 1] - lt[i]) * (u - lu[i]) / (lu[i + 1] - lu[i]));
}

/* HOLD, measured: 10 / 25 / 50 / 75 % -> 0.49 / 1.12 / 2.51 / 4.57 s, log-linear
 * between the points, 8.0 s at the top (extrapolated), straight to 0 below 10 %. */
TM_COLD static float hyde_hold_time(float u)
{
    static const float lu[5] = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f };
    static const float lt[5] = { -1.0291f, 0.1635f, 1.3277f, 2.1922f, 3.0f };
    u = tm_clamp(u, 0.0f, 1.0f);
    if (u < 0.1f) return u * (0.49f / 0.1f);
    int i = 0; while (i < 3 && u > lu[i + 1]) ++i;
    return tm_exp2_c(lt[i] + (lt[i + 1] - lt[i]) * (u - lu[i]) / (lu[i + 1] - lu[i]));
}

/* PEAK, measured as the resonant peak over the PEAK 0 sweep (C1, closed filter,
 * EG2 max, decay 75 %): 10 / 25 / 50 / 75 / 100 % -> +7 / +9.8 / +13.1 / +22.7 /
 * +45.7 dB (self-oscillating). Sallen-Key loop gain matched to that, linear in
 * between; at 0 it is the over-damped k0 of the CUTOFF setting. */
TM_COLD static float hyde_k(float r, float k0)
{
    static const float ru[6] = { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 1.0f };
    float kt[6] = { k0, 0.85f, 1.20f, 1.48f, 1.87f, 2.25f };
    r = tm_clamp(r, 0.0f, 1.0f);
    int i = 0; while (i < 4 && r > ru[i + 1]) ++i;
    return kt[i] + (kt[i + 1] - kt[i]) * (r - ru[i]) / (ru[i + 1] - ru[i]);
}

/* MG FREQUENCY, measured on the original (pitch track at C3, triangle and both
 * ramps): 0 / 25 / 50 / 75 / 100 % -> 0.1 / 4.49 / 8.73 / 13.18 / 17.8 Hz,
 * nearly linear, straight lines between the points. Free-running. */
TM_COLD static float hyde_mg_hz(float u)
{
    static const float hz[5] = { 0.1f, 4.49f, 8.73f, 13.18f, 17.8f };
    float x = tm_clamp(u, 0.0f, 1.0f) * 4.0f;
    int i = (int)x; if (i > 3) i = 3;
    return hz[i] + (hz[i + 1] - hz[i]) * (x - (float)i);
}

/* PORTAMENTO, measured with two-octave jumps up and down (C1 <-> C3): an RC
 * glide in linear frequency, 10 / 25 / 50 / 75 % -> tau 20 / 38 / 125 / 288 ms,
 * log-linear between, 0.66 s at the top (extrapolated), straight to 0 below 10 %. */
TM_COLD static float hyde_glide_tau(float u)
{
    static const float lu[5] = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f };
    static const float lt[5] = { -5.6439f, -4.7179f, -3.0000f, -1.7959f, -0.5995f };   /* log2(tau) */
    u = tm_clamp(u, 0.0f, 1.0f);
    if (u < 0.1f) return 0.0005f + u * ((0.020f - 0.0005f) / 0.1f);
    int i = 0; while (i < 3 && u > lu[i + 1]) ++i;
    return tm_exp2_c(lt[i] + (lt[i + 1] - lt[i]) * (u - lu[i]) / (lu[i + 1] - lu[i]));
}

/* MG -> PITCH, measured (triangle MG at 4.5 Hz, C3): 25 / 50 / 75 / 100 % ->
 * +-0.65 / 4.5 / 15 / ~36 semitones (roughly cubic), log-log between the
 * points, proportional below 25 %. */
TM_COLD static float hyde_mg_pitch(float u)
{
    static const float lu[4] = { -2.0f, -1.0f, -0.41504f, 0.0f };     /* log2 u */
    static const float ls[4] = { -0.6215f, 2.1699f, 3.9069f, 5.1699f };                             /* log2 semitones */
    u = tm_clamp(u, 0.0f, 1.0f);
    if (u < 0.25f) return u * (0.65f / 0.25f) * (u * 4.0f) * (u * 4.0f);  /* cubic to 0 */
    float l = tm_log2_c(u);
    int i = 0; while (i < 2 && l > lu[i + 1]) ++i;
    return tm_exp2_c(ls[i] + (ls[i + 1] - ls[i]) * (l - lu[i]) / (lu[i + 1] - lu[i]));
}

TM_COLD static float hyde_cutoff_oct(float u)
{
    static const float lg[5] = { CUT0_OCT, 6.5220f, 8.9554f, 11.7553f, 13.3233f };
    float x = tm_clamp(u, 0.0f, 1.0f) * 4.0f;
    int i = (int)x; if (i > 3) i = 3;
    return lg[i] + (lg[i + 1] - lg[i]) * (x - (float)i);
}


TM_COLD void mono10_defaults(mono10_params_t *p)
{
    p->range = 2;            p->tune = 0.5f;          p->fine = 0.5f;          p->wave = M10_WAVE_SAW;
    p->noise_color = M10_NOISE_WHITE;
    p->pulse_width = 0.0f;   p->pwm = 0.0f;           p->drift = 0.3f;    p->drive = 0.35f;
    p->teeth = 0.0f;         p->teeth_post = 1;
    p->cutoff = 0.5f;        p->resonance = 0.35f;    p->env_amount = 0.4f;
    p->mg_amount = 0.0f;     p->key_track = 0.25f;
    p->attack = 0.0f;        p->hold = 0.0f;          p->decay = 0.45f;
    p->sustain = 0.5f;       p->release = 0.25f;
    p->mg_rate = 0.5f;       p->mg_shape = 0.5f;      p->mg_to_pitch = 0.0f; p->eg_to_pitch = 0.5f;
    p->glide = 0.2f;         p->glide_mode = TM_GLIDE_OFF;
    p->priority = M10_PRIORITY_LOW;
    p->bend_range = 2;       p->velocity = 0.0f;      p->volume = 0.8f;
}

TM_COLD TM_CODE void mono10_update(mono10_t *s)
{
    const mono10_params_t *p = &s->params;
    s->octave = (float)(p->range - 2) * 12.0f;
    /* PITCH +-13 semitones like the original (marked -5 .. +5), FINE +-50 cents
     * for the stepped encoders; CC 64 is the exact centre of both. */
    float dc = p->tune * 127.0f - 64.0f, df = p->fine * 127.0f - 64.0f;
    s->tune = dc * (dc >= 0.0f ? 13.0f / 63.0f : 13.0f / 64.0f)
            + df * (df >= 0.0f ? 0.5f / 63.0f : 0.5f / 64.0f);
    s->vib = hyde_mg_pitch(p->mg_to_pitch);
    float d = p->eg_to_pitch - 0.5f, m = tm_abs(d) - 0.02f;   /* centre detent */
    m = m > 0.0f ? m * (1.0f / 0.48f) : 0.0f;
    s->eg_pitch = (d < 0.0f ? -m : m) * m * 24.0f;
    s->glide_c = p->glide < 0.004f ? 1.0f
               : tm_one_pole(hyde_glide_tau(p->glide), TM_SR / TM_CONTROL_RATE);
    s->mg_inc = hyde_mg_hz(p->mg_rate) * (TM_CONTROL_RATE * TM_INV_SR);
    s->cutoff_oct = hyde_cutoff_oct(p->cutoff);                 /* 16.5 Hz .. 10.25 kHz */
    s->env_oct = p->env_amount * EG_OCT;
    s->mg_oct = p->mg_amount * 4.0f;
    s->kbd = p->key_track;
    s->k = hyde_k(p->resonance, hyde_k0(p->cutoff));
#ifdef FM1_HOST_TEST
    { extern float jh_hyde_k; if (jh_hyde_k > -50.0f) s->k = jh_hyde_k; }
#endif
    s->pre_gain = PRE_GAIN0 + p->drive * p->drive * 8.0f;       /* mixer runs hot */
    s->out_gain = (0.7f / 0.3f) / tm_tanh(s->pre_gain * 0.7f);
    s->teeth_gain = 1.0f + p->teeth * p->teeth * 14.0f;
    s->teeth_norm = 1.0f / (1.0f + p->teeth * 0.8f);
    /* High resonance thins the bass: a low cut that rises with Q. */
    float r4 = p->resonance * p->resonance; r4 *= r4;
    float hp_hz = 20.4f + 25.0f * r4;          /* PEAK 100 % loses ~2.5 dB of bass (C1) */
    float g = tm_tan(TM_PI * hp_hz * TM_INV_SR);
    s->hp_G = g / (1.0f + g);
    /* Triangle as measured on the original: peak at 46.5 % of the period and
     * a small upward step (0.138) at the bottom, where the core resets. */
    s->tri_peak = TRI_P;
    s->volume = p->volume * p->volume;
    /* EG2 as measured on the original (DECAY 50 %, SUSTAIN 0..100 %): a plain
     * RC decay towards the sustain level (tau ~0.4 s at 50 %, the same for
     * every sustain; no punch), SUSTAIN 100 % = 97.5 % of the peak. HOLD as
     * measured (hyde_hold_time). */
    s->sus_lvl = SUS_MAX * p->sustain;
    tm_env_set(&s->env, tm_attack_time(p->attack), hyde_hold_time(p->hold),
               hyde_decay_time(p->decay), s->sus_lvl, hyde_eg_time(p->release));
    tm_env_punch(&s->env, 0.0f);
    tm_env_linear_attack(&s->env, hyde_attack_time(p->attack));
}

TM_COLD void mono10_init(mono10_t *s)
{
    uint8_t *raw = (uint8_t *)s;
    for (unsigned i = 0; i < sizeof *s; ++i) raw[i] = 0;
    mono10_defaults(&s->params);
    s->rng = 0x9e3779b9U;
    s->pitch = s->target = 60.0f;
    s->note = 60;
    s->vel = 1.0f;
    mono10_update(s);
    s->cut_s = s->cutoff_oct;
}

TM_RARE static TM_CODE void play(mono10_t *s, int note, int legato)
{
    const mono10_params_t *p = &s->params;
    s->note = note;
    s->target = (float)note;
    if (p->glide_mode == TM_GLIDE_OFF || (p->glide_mode == TM_GLIDE_LEGATO && !legato))
        s->pitch = s->target;
    if (!legato) {
        tm_env_on(&s->env);
        s->note_offset = tm_white(&s->rng) * p->drift * 0.06f; /* up to +-6 cents per note */
        s->sag = 1.0f;
    }
    s->gate = 1;
    s->held_off = 0;
    s->active = 1;
}

TM_RARE TM_CODE void mono10_note_on(mono10_t *s, int note, int velocity)
{
    int low = s->params.priority == M10_PRIORITY_LOW;
    int legato = s->keys.count > 0;
    int old = tm_keys_current(&s->keys, low);
    tm_keys_push(&s->keys, note);
    int now = tm_keys_current(&s->keys, low);
    if (!legato) s->vel = 1.0f - s->params.velocity * (1.0f - (float)velocity * (1.0f / 127.0f));
    if (now != old) play(s, now, legato);
}

TM_RARE TM_CODE void mono10_note_off(mono10_t *s, int note)
{
    int low = s->params.priority == M10_PRIORITY_LOW;
    int old = tm_keys_current(&s->keys, low);
    tm_keys_remove(&s->keys, note);
    int now = tm_keys_current(&s->keys, low);
    if (now < 0) {
        s->gate = 0;
        /* HOLD runs to the end even after the key is up (measured), then the
         * envelope releases from wherever it is. */
        if (s->env.stage == TM_ENV_HOLD || (s->env.stage == TM_ENV_ATTACK && s->env.hold_samples)) s->held_off = 1;
        else tm_env_off(&s->env);
    }
    else if (now != old) play(s, now, 1);
}

TM_CODE void mono10_all_off(mono10_t *s) { s->keys.count = 0; s->gate = 0; s->held_off = 0; tm_env_off(&s->env); }
TM_CODE void mono10_bend(mono10_t *s, float bend) { s->bend = bend; }
TM_CODE void mono10_wheel(mono10_t *s, float wheel) { s->wheel = wheel * wheel; }

static TM_CODE void control(mono10_t *s)
{
    const mono10_params_t *p = &s->params;
    /* MG: one knob morphs ramp-down -> triangle -> ramp-up */
    s->mg_phase += s->mg_inc;
    if (s->mg_phase >= 1.0f) s->mg_phase -= 1.0f;
    float k = 0.02f + 0.96f * p->mg_shape, ph = s->mg_phase;
    s->mg = 2.0f * (ph < k ? ph / k : (1.0f - ph) / (1.0f - k)) - 1.0f;

    if (s->held_off && s->env.stage != TM_ENV_ATTACK && s->env.stage != TM_ENV_HOLD) {
        s->held_off = 0;
        tm_env_off(&s->env);
    }
    if (s->gate) s->sag *= SAG_C;                               /* level sag while held, tau 4 s */
    /* Slow random walk on pitch (~3 Hz low-passed noise) */
    s->drift_state += (tm_white(&s->rng) - s->drift_state) * 0.002f;

    if (s->pitch != s->target) {
        /* PORTAMENTO glides in linear frequency (measured: one RC time
         * constant fits both directions; in semitones the way down is slower). */
        float fr = tm_exp2((s->pitch - s->target) * (1.0f / 12.0f));
        fr = 1.0f + (fr - 1.0f) * (1.0f - s->glide_c);
        s->pitch = s->target + 12.0f * tm_log2(fr);
        if (tm_abs(s->pitch - s->target) < 0.0005f) s->pitch = s->target;
    }
    float semis = s->pitch + s->octave + s->tune + s->bend * (float)p->bend_range
                + s->mg * (s->vib + s->wheel) + s->eg_pitch * s->env.value
                + s->note_offset + s->drift_state * p->drift * 3.0f;
    s->dt = tm_clamp(440.0f * tm_exp2((semis - 69.0f) * (1.0f / 12.0f)) * TM_INV_SR, 0.0f, 0.45f);
    /* PW as measured: 0/25/50/75 % -> high for 50/65/79/93 % of the period at
     * C1. The comparator adds a fixed delay, so the pulse widens with pitch
     * (+1.2..2.3 % at C3, more for narrow pulses; capped). From ~85 % it is
     * all DC and silent, like the original. Narrow pulses are a bit quieter. */
    /* MG > PW, measured (pulse at PW 50 %, MG 4.5 Hz triangle): the width
     * swings both ways around the PW setting, +-0.019 / 0.075 / 0.17 / 0.29 of
     * the period at 25 / 50 / 75 / 100 % (square law), clipped to 50..100 %. */
    float w = p->pulse_width + 0.528f * p->pwm * p->pwm * s->mg;
    float wc = tm_clamp(w, 0.0f, 1.0f);
    float hz = s->dt * TM_SR, lag = hz * (0.000099f + 0.000159f * wc);
    s->pw = tm_clamp(0.4985f + 0.5685f * w + (lag < 0.05f ? lag : 0.05f), 0.5f, 1.0f);
    s->pulse_amp = PULSE_LEVEL * (1.0f - 0.19f * wc * wc);

    s->cut_s += (s->cutoff_oct - s->cut_s) * 0.08f;
    /* MS-10 quirk: only the part of the EG above the sustain level moves the
     * cutoff, so the filter always settles back on the CUTOFF knob (and dips
     * below it in the release). Measured: SUSTAIN 0/25/50/75/100 % opens a
     * closed filter to ~4.9 k / 1.4 k / 370 / 110 / 27 Hz at the peak. */
    float oct = s->cut_s + s->env_oct * (s->env.value - s->sus_lvl) * s->vel + s->mg_oct * s->mg
              + s->kbd * (s->pitch - 60.0f) * (1.0f / 12.0f);
    float fc = tm_clamp(tm_exp2(oct), 10.0f, 0.45f * TM_SR);
    float g = tm_tan(TM_PI * fc * TM_INV_SR);
    s->Gi = 1.0f / (1.0f + g);
    s->G = g * s->Gi;
    /* Sallen-Key TPT coefficients (Zavalishin / Pirkle form) */
    s->a0 = 1.0f / (1.0f - s->k * s->G + s->k * s->G * s->G);
    s->b2 = (s->k - s->k * s->G) * s->Gi;
    s->b3 = -s->Gi;
}

#define BIAS 0.1f
#define BIAS_TANH 0.09967f   /* tm_tanh(0.1) */
#define FILTER_IN 0.3f       /* diode knees sit well above the dry signal */

TM_CODE void mono10_process(mono10_t *s, float *out, int n)
{
    const mono10_params_t *p = &s->params;
    if (!s->active) { for (int i = 0; i < n; ++i) out[i] = 0.0f; return; }
    for (int i = 0; i < n; ++i) {
        if (--s->ctrl < 0) { control(s); s->ctrl = TM_CONTROL_RATE - 1; }
        float env = tm_env_next(&s->env);

        /* VCO, deliberately a little imperfect */
        float t = s->phase, dt = s->dt, x;
        switch (p->wave) {
        case M10_WAVE_TRI: {
            float P = s->tri_peak, tp = t - P;
            if (tp < 0.0f) tp += 1.0f;
            x = t < P ? -1.0f + 2.0f * t / P
                      : 1.0f - (2.0f + TRI_STEP) * (t - P) / (1.0f - P);
            float corner = 1.0f / P + (1.0f + 0.5f * TRI_STEP) / (1.0f - P);  /* half the slope change */
            x += corner * dt * (tm_blamp(t, dt) - tm_blamp(tp, dt));
            x += 0.5f * TRI_STEP * tm_blep(t, dt);              /* step up at the bottom */
            x = TRI_LEVEL * (x - TRI_MEAN);
            break;
        }
        case M10_WAVE_SAW:
            x = 1.0f - 2.0f * t + tm_blep(t, dt);               /* ramp down, +2 step at the wrap */
            break;
        case M10_WAVE_PULSE: {
            float tp = t - s->pw;
            if (tp < 0.0f) tp += 1.0f;
            x = (t < s->pw ? 1.0f : -1.0f) + tm_blep(t, dt) - tm_blep(tp, dt);
            x = s->pulse_amp * (x - (2.0f * s->pw - 1.0f));     /* AC coupled: DC removed */
            break;
        }
        default: {
            float w = tm_white(&s->rng);
            x = NOISE_LEVEL * (p->noise_color == M10_NOISE_PINK ? tm_pink(&s->pink, w) : w);  /* pink has ~2x the crest factor */
            break;
        }
        }
        if (p->wave != M10_WAVE_NOISE) {                       /* VCO slew, 3.4 kHz */
            float v1 = (x - s->olp) * OSC_LP_G, y0 = v1 + s->olp;
            s->olp = y0 + v1;
            x = y0;
        }
        t += dt;
        if (t >= 1.0f) t -= 1.0f;
        s->phase = t;

#ifdef FM1_HOST_TEST
        if (s->raw) { out[i] = x; continue; }
#endif
        /* Mixer driven hot into the filter: biased (asymmetric) soft clip */
        x = tm_tanh(0.8f * x * s->pre_gain + BIAS) - BIAS_TANH;
        if (p->teeth > 0.0f && !p->teeth_post)                   /* TEETH, pre-filter */
            x = tm_diode(x * s->teeth_gain) * s->teeth_norm;
        x *= FILTER_IN;                     /* leave headroom for the resonance */

        /* Sallen-Key Sallen-Key LPF, TPT. Linear zero-delay solve, then the
         * resonance part of the loop goes through the asymmetric diode pair:
         * past ~60 % it growls and compresses instead of ringing cleanly. */
        float v = (x - s->s1) * s->G, y1 = v + s->s1;
        s->s1 = y1 + v;
        float u = s->a0 * (y1 + s->b2 * s->s2 + s->b3 * s->s3);
        u = y1 + tm_diode(u - y1);
        v = (u - s->s2) * s->G;
        float lp = v + s->s2;
        s->s2 = lp + v;
        v = (s->k * lp - s->s3) * s->G;
        s->s3 = 2.0f * v + s->s3;                               /* HPF state in the loop */
        float y = lp;
        if (p->teeth > 0.0f && p->teeth_post)                    /* TEETH, post-filter */
            y = tm_diode(y * s->teeth_gain) * 0.7f;               /* clipper self-limits */
        /* Resonance-dependent low cut */
        v = (y - s->hp) * s->hp_G;
        float lo = v + s->hp;
        s->hp = lo + v;
        y = (y - lo) * s->out_gain;

        /* VCA with a small offset: it closes completely when the EG falls to
         * 1.5 % of the peak, so tails speed up at the very end and stop. While a note is held the
         * level sags slowly (~2.3 dB/s, measured during HOLD and SUSTAIN). */
        float va = (env - VCA_TH) * (1.0f / (1.0f - VCA_TH)) * s->sag;
        s->amp = va > 0.0f ? va : 0.0f;     /* direct: no lag on the transient */
        /* Output AC coupling, second 20.4 Hz pole (with the one above it
         * matches the two-pole low cut measured on the original) */
        float yo = y * s->amp * s->vel * s->volume;
        float dcy = yo - s->dc.x1 + 0.99710f * s->dc.y1;
        s->dc.x1 = yo; s->dc.y1 = dcy;
        out[i] = dcy;
    }
    if (!s->gate && s->env.stage == TM_ENV_IDLE && s->amp < 1e-5f && tm_abs(s->dc.y1) < 1e-5f) {
        s->active = 0;
        s->amp = 0.0f;
    }
}
