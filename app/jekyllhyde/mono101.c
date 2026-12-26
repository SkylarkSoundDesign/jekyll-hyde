/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef FM1_HOST_TEST
#pragma code_seg(".volatile_ram_code")
#pragma const_seg(".volatile_ram.fm1")
#endif
#include "mono101.h"

#define JEKYLL_TRIM 3.9f
/* Envelope calibration against a recording of the original (C2, saw,
 * FREQ 4.6, ENV 4.6, KEYB 4.7, D 5.2, A/S/R 0):
 *  - The VCA has a threshold: it opens only once the envelope passes
 *    VCA_THRESH and closes as it falls below it. The decay is still an RC
 *    curve, but the note ends cleanly instead of tailing off forever
 *    (measured: exponential towards a target ~13 % below the VCA's zero,
 *    closing after ~2.1 time constants).
 *  - Decay/release slider = time until the VCA closes, measured on four
 *    recordings of the original: D 10 % closed after 0.105 s, 25 % after
 *    0.55 s, 52 % after 2.34 s, 75 % after 5.08 s. Three power-law segments
 *    pass exactly through those points (exponents 1.81 / 1.98 / 2.12):
 *    slider 0.05 / 0.1 / 0.25 / 0.52 / 0.75 / 1 -> 30 ms / 0.105 / 0.55 /
 *    2.34 / 5.08 / 9.3 s. Short plucks live in the bottom tenth, as on the
 *    original.
 *  - FREQ and ENV fitted to the same note's filter sweep (time-windowed
 *    harmonic levels, 2.1 dB rms): FREQ 0.46 -> 348 Hz, ENV 8.5 oct at full. */
#define JEKYLL_ENV_OCT 8.5f
/* Mixer balance, fitted to three recordings of the original with the
 * sliders at max and the filter open (saw + square + sub, square + sub,
 * saw + sub; C4): square 0.78 and sub 0.57 of the saw, mixer into the
 * ladder's input saturation at 0.60. Component levels then match within
 * 1.0 dB rms over 69 harmonics up to 10 kHz,
 * including the sub harmonics that the saturation suppresses when all three
 * sources play. The pulse is high while the saw is high (comparator), so
 * saw and square fundamentals add, as on the original. */
#define NOISE_GAIN_DEF 8.0f
#define NOISE_FC_DEF 3000.0f
#define NOISE_K_DEF 2.0f
/* NOISE: the original's noise is ~white up to 1 kHz and rolls off above
 * (two real poles at 3 kHz), and it is hot: the slider is linear in level
 * and from ~25 % up it drives the ladder input into saturation (crest
 * factor 12 dB at 10 %, 4 dB at 100 %, both reproduced). Fitted to octave
 * bands 125 Hz..16 kHz at 10/25/50/75/100 %: 1.7 dB rms, rms level within
 * ~1 dB at every step. */
#ifdef FM1_HOST_TEST
float jh_noise_gain = NOISE_GAIN_DEF, jh_noise_fc = NOISE_FC_DEF, jh_noise_k = NOISE_K_DEF;
#define NOISE_GAIN jh_noise_gain
#define NOISE_FC jh_noise_fc
#define NOISE_K jh_noise_k
#else
#define NOISE_GAIN NOISE_GAIN_DEF
#define NOISE_FC NOISE_FC_DEF
#define NOISE_K NOISE_K_DEF
#endif
#ifdef FM1_HOST_TEST
float jh_mix_pulse = 0.78f, jh_mix_sub = 0.57f, jh_mix_in = 0.60f;   /* tuning hooks */
#define MIX_PULSE jh_mix_pulse
#define MIX_SUB jh_mix_sub
#define MIX_IN jh_mix_in
#else
#define MIX_PULSE 0.78f
#define MIX_SUB 0.57f
#define MIX_IN 0.60f
#endif
/* FREQ: 12.1 Hz x 2^(10.54 u), 12 Hz .. 18 kHz; 0.46 -> 348 Hz (fitted) */
#define JEKYLL_CUT_LO 3.597f      /* log2(12.1) */
#define JEKYLL_CUT_OCT 10.54f
#define VCA_THRESH 0.127f
/* ATTACK, measured on the original (sustain full, C4): A 25 % reached
 * 10 / 50 / 90 % of full level after 10 / 70 / 180 ms, A 50 % after
 * 60 / 310 / 710 ms, A 75 % after 160 / 720 / 1640 ms. The RC attack
 * (target 1.25, comparator at 1.0) reproduces all three with two
 * power-law segments (exponent 1.97 up to 50 %, 2.09 above):
 *   time to peak: slider 0.05 / 0.1 / 0.25 / 0.5 / 0.75 / 1 ->
 *   10 ms / 40 ms / 0.24 / 0.94 / 2.2 / 4.0 s (the original's spec max). */
TM_COLD static float jekyll_attack_time(float u)
{
    if (u <= 0.0f) return 0.001f;
    if (u > 1.0f) u = 1.0f;
    if (u < 0.5f) return 0.001f + 3.68f * tm_exp2_c(1.966f * tm_log2_c(u));
    return 0.943f * tm_exp2_c(2.09f * tm_log2_c(u * 2.0f));               /* 0.5 -> 0.94 s, 0.75 -> 2.2 s */
}
TM_COLD static float jekyll_time(float u)
{
    if (u <= 0.0f) return 0.0015f;
    if (u > 1.0f) u = 1.0f;
    float t = u < 0.25f ? 0.105f * tm_exp2_c(1.806f * tm_log2_c(u * 10.0f))           /* 0.1  -> 0.105 s */
            : u < 0.52f ? 0.5495f * tm_exp2_c(1.978f * tm_log2_c(u * 4.0f))           /* 0.25 -> 0.55 s  */
            : u < 0.75f ? 2.34f * tm_exp2_c(2.117f * tm_log2_c(u * (1.0f / 0.52f)))   /* 0.52 -> 2.34 s, 0.75 -> 5.08 s */
                        : 5.0809f * tm_exp2_c(1.583f * tm_log2_c(u * (1.0f / 0.75f)));  /* full -> 8.01 s (RES 0 % recording, VCA and VCF) */
    return t < 0.0015f ? 0.0015f : t;
}
/* LFO RATE slider, measured on the original (triangle, C4 pitch track):
 * 0 / 25 / 50 / 75 / 100 % -> 0.094 / 1.06 / 7.14 / 16.7 / 38.5 Hz.
 * Straight lines between the points in log-frequency. */
TM_COLD static float jekyll_lfo_hz(float u)
{
    static const float lg[5] = { -3.4112f, 0.0807f, 2.8359f, 4.0609f, 5.2668f };
    float x = tm_clamp(u, 0.0f, 1.0f) * 4.0f;
    int i = (int)x; if (i > 3) i = 3;
    return tm_exp2_c(lg[i] + (lg[i + 1] - lg[i]) * (x - (float)i));
}
/* MOD slider (LFO -> VCO), measured on the original with the triangle at
 * 7.14 Hz, C4 pitch track. Peak deviation:
 * 1 / 10 / 25 / 50 / 75 / 100 % -> 4 / 40 / 118 / 496 / 1605 / 2662 cents
 * as read by the pitch tracker (the top two points carry +1.3 / +3.2 %
 * so the same tracker reads Jekyll the same).
 * Power-law segments between the points (log-log), proportional below 1 %. */
TM_COLD static float jekyll_mod_semis(float u)
{
    static const float lu[6] = { -6.6439f, -3.3219f, -2.0000f, -1.0000f, -0.4150f, 0.0000f };
    static const float ls[6] = { -4.6620f, -1.3219f, 0.2388f, 2.3103f, 4.0233f, 4.7798f };
    if (u <= 0.0f) return 0.0f;
    if (u < 0.01f) return u * 3.95f;
    float x = tm_log2_c(tm_clamp(u, 0.01f, 1.0f));
    int i = 0; while (i < 4 && x > lu[i + 1]) ++i;
    return tm_exp2_c(ls[i] + (ls[i + 1] - ls[i]) * (x - lu[i]) / (lu[i + 1] - lu[i]));
}
/* PORTAMENTO slider, measured on the original (two-octave jumps up and
 * down, RC time constant, the same in both directions):
 * 10 / 25 / 50 / 75 / 100 % -> 3.0 / 10.8 / 40 / 109 / 280 ms.
 * Straight lines in log-time between the points; below 10 % the first
 * segment continues down to ~1.3 ms, and under 0.4 % glide is off. */
TM_COLD static float jekyll_glide_tau(float u)
{
    static const float lu[5] = { 0.10f, 0.25f, 0.50f, 0.75f, 1.00f };
    static const float lt[5] = { -8.3808f, -6.5328f, -4.6439f, -3.1976f, -1.8365f };
    u = tm_clamp(u, 0.0f, 1.0f);
    int i = 0; while (i < 3 && u > lu[i + 1]) ++i;
    return tm_exp2_c(lt[i] + (lt[i + 1] - lt[i]) * (u - lu[i]) / (lu[i + 1] - lu[i]));
}
/* TEMPO sync note values, slider bottom to top as on the panel
 * (4 ... 1, 1/2 ... 1/16, with dotted and triplet values in between).
 * Lengths in beats (quarter notes); a "1" is a whole note. */
TM_DATA static const float jekyll_div_beats[M101_DIVISIONS] = {
    16.0f, 8.0f, 4.0f, 3.0f, 2.0f, 1.5f, 1.3333333f, 1.0f, 0.75f, 0.6666667f, 0.5f, 0.375f, 0.3333333f, 0.25f };
static const char *const jekyll_div_names[M101_DIVISIONS] = {
    "4", "2", "1", "1/2.", "1/2", "1/4.", "1/2T", "1/4", "1/8.", "1/4T", "1/8", "1/16.", "1/8T", "1/16" };
/* tm_env_set takes the time to -40 dB (4.6 time constants); the VCA here
 * closes after 2.07 time constants, so scale the slider time by 4.6/2.07. */
#define JEKYLL_TIME_TO_ENV 2.222f
/* RELEASE, measured on the original (from full sustain, C4): R 25 % closed
 * 0.40 s after note-off, R 50 % after 1.92 s, R 75 % after 4.95 s. Same RC
 * shape and VCA threshold as DECAY; two power-law segments through the
 * points (exponent 2.26 up to 50 %, 2.34 above):
 *   slider 0.1 / 0.25 / 0.5 / 0.75 / 1 -> 51 ms / 0.40 / 1.92 / 4.95 / 9.7 s */
TM_COLD static float jekyll_release_time(float u)
{
    if (u <= 0.0f) return 0.0015f;
    if (u > 1.0f) u = 1.0f;
    if (u < 0.5f) return 0.0015f + 9.2f * tm_exp2_c(2.26f * tm_log2_c(u));
    return 1.92f * tm_exp2_c(2.336f * tm_log2_c(u * 2.0f));              /* 0.5 -> 1.92 s, 0.75 -> 4.95 s */
}
/* Analog voicing of the VCO and mixer, ahead of the ladder, matched to a
 * scope traces of the original (square, pulse at 25/50/100 %, saw):
 *  - AC coupling, separate per output as on the hardware (one-pole
 *    high-pass), fitted at C2 (MIDI 36, the lowest key of a 61-key board):
 *    pulse and sub 2.12 Hz, so square tops sag ~9 % of the amplitude per half
 *    period and the -1 oct sub ~18 % over its (twice as long) half period;
 *    saw and noise 2.86 Hz, so the ramp is ~12 % steeper in its first half. Both double an octave
 *    down and halve an octave up, as a real coupling capacitor does.
 *  - Output stage (2-pole low-pass, VOICE_BW_HZ, Q = VOICE_BW_Q): edges get a
 *    finite slope and a short ~6 % overshoot that settles at once, like the
 *    slightly under-damped op-amp stage on the real thing. Above the corner
 *    the top octave rolls off, so the result is both milder and fuller.
 *  - The pulse comparator sits slightly off centre (high half ~49.4 %),
 *    adding faint even harmonics. */
#define PULSE_AC_R 0.999698f    /* exp(-2 pi 2.12 / 44100) */
#define SAW_AC_R 0.999593f      /* exp(-2 pi 2.86 / 44100) */
#define VOICE_BW_HZ 11000.0f
#define VOICE_BW_Q 0.68f        /* step overshoot ~6 %, matched to the reference traces */
#define PULSE_SKEW 0.988f       /* comparator off centre: 50 % -> 49.4 % */

TM_COLD void mono101_defaults(mono101_params_t *p)
{
    p->range = 1;            p->tune = 0.5f;        p->lfo_to_pitch = 0.0f;
    p->pulse_width = 0.0f;   p->pwm_source = M101_PWM_MANUAL;
    p->saw = 0.85f;          p->pulse = 0.0f;       p->sub = 0.0f;   p->noise = 0.0f;
    p->sub_mode = M101_SUB_OCT1;
    p->cutoff = 0.55f;       p->resonance = 0.25f;  p->env_amount = 0.45f;
    p->lfo_amount = 0.0f;    p->key_track = 0.5f;   p->drive = 0.15f;
    p->filter_fm = 0.0f;     p->fm_source = M101_FM_OSC;
    p->attack = 0.0f;        p->decay = 0.4f;       p->sustain = 0.55f; p->release = 0.2f;
    p->env_trigger = M101_TRIG_GATE_TRIG;           p->vca_mode = M101_VCA_ENV;
    p->lfo_rate = 0.5f;      p->lfo_wave = M101_LFO_TRI;
    p->glide = 0.25f;        p->glide_mode = TM_GLIDE_OFF;
    p->bend_range = 2;       p->velocity = 0.0f;    p->volume = 0.8f;
}

TM_COLD TM_CODE void mono101_update(mono101_t *s)
{
    const mono101_params_t *p = &s->params;
    s->octave = (float)(p->range - 1) * 12.0f;
    s->tune = p->tune - 0.5f;
    s->vib = jekyll_mod_semis(p->lfo_to_pitch);
    s->glide_c = p->glide < 0.004f ? 1.0f
               : tm_one_pole(jekyll_glide_tau(p->glide), TM_SR / TM_CONTROL_RATE);
    if (p->lfo_sync == M101_SYNC_TEMPO) {
        int d = (int)(p->lfo_rate * (float)(M101_DIVISIONS - 1) + 0.5f);
        s->div_beats = jekyll_div_beats[d < 0 ? 0 : d >= M101_DIVISIONS ? M101_DIVISIONS - 1 : d];
        /* lfo_inc is set from the tempo in mono101_tempo() */
    } else
        s->lfo_inc = jekyll_lfo_hz(p->lfo_rate) * (TM_CONTROL_RATE * TM_INV_SR);
    s->cutoff_oct = JEKYLL_CUT_LO + p->cutoff * JEKYLL_CUT_OCT; /* 12 Hz .. 18 kHz */
    s->env_oct = p->env_amount * JEKYLL_ENV_OCT;
    s->lfo_oct = p->lfo_amount * 4.0f;
    s->kbd = p->key_track;
    s->fm_oct = p->filter_fm * p->filter_fm * 4.0f;
    /* RES law fitted to the original at C2 and C4 (peak over the saw
     * slope): 25 % -> k 1.05 (+1.6 dB), 50 % -> k 2.52 (+9.5 dB),
     * 75 % -> k 3.88 (+25 dB). Power curve to 50 %, then straight lines;
     * self-oscillation (k 4) starts at ~79 %, full RES -> k 4.4 (level vs RES 0 % and peak over h1 matched within ~1 dB). */
    {
        float u = p->resonance;
        s->k = u <= 0.001f ? 0.0f
             : u <= 0.5f ? 2.52f * tm_exp2_c(1.263f * tm_log2_c(2.0f * u))
             : u <= 0.75f ? 2.52f + 5.44f * (u - 0.5f)
                          : 3.88f + 2.08f * (u - 0.75f);
    }
    s->comp = 1.0f + 0.3f * s->k;                              /* OTA ladder: keeps more bass */
    {   /* VCO/mixer bandwidth: one-pole at VOICE_BW_HZ */
        float g = tm_tan(TM_PI * VOICE_BW_HZ * TM_INV_SR), k = 1.0f / VOICE_BW_Q;
        s->bw_a1 = 1.0f / (1.0f + g * (g + k));
        s->bw_a2 = g * s->bw_a1;
        s->bw_a3 = g * s->bw_a2;
    }
    /* One source at full level = 1.0 into the ladder. WARMTH raises the
     * input gain into the soft clipper; out_gain undoes the clipper's level
     * so WARMTH changes colour, not loudness. JEKYLL_TRIM sets the engine
     * level to sit with Hyde (measured with host/level_probe). */
    s->in_gain = 1.0f + p->drive * p->drive * 5.0f;
    s->out_gain = JEKYLL_TRIM / tm_tanh(s->in_gain);
    s->saw = p->saw * p->saw;     s->pulse = p->pulse * p->pulse;
    s->sub = p->sub * p->sub;     s->noise = NOISE_GAIN * p->noise;
    {   /* noise colour: 2-pole (Butterworth) low-pass at NOISE_FC */
        float g = tm_tan(TM_PI * NOISE_FC * TM_INV_SR);
        s->nz_a1 = 1.0f / (1.0f + g * (g + NOISE_K));
        s->nz_a2 = g * s->nz_a1;
        s->nz_a3 = g * s->nz_a2;
    }
    s->volume = p->volume * p->volume;
    /* Pot law: lower half 1 (1.5) .. 150 ms, upper half to 4 s (10 s). */
    tm_env_set(&s->env, jekyll_attack_time(p->attack), 0.0f, JEKYLL_TIME_TO_ENV * jekyll_time(p->decay),
               p->sustain, JEKYLL_TIME_TO_ENV * jekyll_release_time(p->release));
}

TM_COLD void mono101_init(mono101_t *s)
{
    uint8_t *raw = (uint8_t *)s;
    for (unsigned i = 0; i < sizeof *s; ++i) raw[i] = 0;
    mono101_defaults(&s->params);
    s->rng = 0x2545f491U;
    s->pitch = s->target = 60.0f;
    s->note = 60;
    s->vel = 1.0f;
    mono101_update(s);
    s->cut_s = s->cutoff_oct;
}

TM_RARE static TM_CODE void play(mono101_t *s, int note, int legato)
{
    const mono101_params_t *p = &s->params;
    s->note = note;
    s->target = (float)note;
    if (p->glide_mode == TM_GLIDE_OFF || (p->glide_mode == TM_GLIDE_LEGATO && !legato))
        s->pitch = s->target;
    if (!legato || p->env_trigger == M101_TRIG_GATE_TRIG) tm_env_on(&s->env);
    if (!legato && p->env_trigger == M101_TRIG_LFO) s->lfo_phase = 0.0f;
    s->gate = 1;
    s->active = 1;
}

TM_RARE TM_CODE void mono101_note_on(mono101_t *s, int note, int velocity)
{
    int legato = s->keys.count > 0;
    int old = tm_keys_current(&s->keys, 0);
    tm_keys_push(&s->keys, note);
    int now = tm_keys_current(&s->keys, 0);
    if (!legato) s->vel = 1.0f - s->params.velocity * (1.0f - (float)velocity * (1.0f / 127.0f));
    if (now != old) play(s, now, legato);
}

TM_RARE TM_CODE void mono101_note_off(mono101_t *s, int note)
{
    int old = tm_keys_current(&s->keys, 0);
    tm_keys_remove(&s->keys, note);
    int now = tm_keys_current(&s->keys, 0);
    if (now < 0) { s->gate = 0; tm_env_off(&s->env); }
    else if (now != old) play(s, now, 1);
}

TM_CODE void mono101_all_off(mono101_t *s) { s->keys.count = 0; s->gate = 0; tm_env_off(&s->env); }
TM_CODE void mono101_bend(mono101_t *s, float bend) { s->bend = bend; }
TM_CODE void mono101_wheel(mono101_t *s, float wheel) { s->wheel = wheel * wheel; }

TM_CODE void mono101_tempo(mono101_t *s, float beat, float bpm)
{
    if (s->params.lfo_sync != M101_SYNC_TEMPO || s->div_beats <= 0.0f) return;
    float cycles = beat / s->div_beats;
    float target = cycles - (float)(int)cycles;
    float err = target - s->lfo_phase;
    if (err > 0.5f) err -= 1.0f; else if (err < -0.5f) err += 1.0f;
    s->lfo_inc = bpm * (1.0f / 60.0f) / s->div_beats * (TM_CONTROL_RATE * TM_INV_SR);
    /* Pull onto the grid: small errors glide out over a few blocks, so the
     * LFO never jumps audibly; a large one (start, new tempo) snaps. */
    if (err > 0.25f || err < -0.25f) s->lfo_phase = target;
    else {
        s->lfo_phase += 0.25f * err;
        if (s->lfo_phase < 0.0f) s->lfo_phase += 1.0f; else if (s->lfo_phase >= 1.0f) s->lfo_phase -= 1.0f;
    }
}

TM_COLD void mono101_rate_text(float rate, int sync, char out[12])
{
    if (sync == M101_SYNC_TEMPO) {
        int d = (int)(rate * (float)(M101_DIVISIONS - 1) + 0.5f);
        const char *n = jekyll_div_names[d < 0 ? 0 : d >= M101_DIVISIONS ? M101_DIVISIONS - 1 : d];
        int i = 0; while (n[i] && i < 11) { out[i] = n[i]; ++i; } out[i] = 0;
        return;
    }
    float hz = jekyll_lfo_hz(rate);
    int c = hz < 10.0f ? (int)(hz * 100.0f + 0.5f) : (int)(hz * 10.0f + 0.5f);  /* centi- or deci-Hz */
    int dec = hz < 10.0f ? 2 : 1;
    if (hz < 1.0f) { dec = 2; }
    int whole = c, frac = 0, div = dec == 2 ? 100 : 10;
    whole = c / div; frac = c % div;
    int i = 0; char tmp[8]; int n = 0;
    do { tmp[n++] = (char)('0' + whole % 10); whole /= 10; } while (whole && n < 4);
    while (n) out[i++] = tmp[--n];
    out[i++] = '.';
    if (dec == 2) { out[i++] = (char)('0' + frac / 10); out[i++] = (char)('0' + frac % 10); }
    else out[i++] = (char)('0' + frac);
    out[i++] = 'H'; out[i++] = 'Z'; out[i] = 0;
}

static TM_CODE float sub_value(uint32_t count, int mode)
{
    switch (mode) {
    case M101_SUB_OCT1: return (count & 1U) ? -1.0f : 1.0f;
    case M101_SUB_OCT2: return (count & 2U) ? -1.0f : 1.0f;
    default:            return (count & 3U) ? -1.0f : 1.0f;   /* 25 % pulse, -2 oct */
    }
}

/* Control-rate work: LFO, portamento, pitch, PWM and filter coefficients. */
static TM_CODE void control(mono101_t *s)
{
    const mono101_params_t *p = &s->params;
    s->lfo_phase += s->lfo_inc;
    int wrapped = s->lfo_phase >= 1.0f;
    if (wrapped) s->lfo_phase -= 1.0f;
    float ph = s->lfo_phase;
    switch (p->lfo_wave) {
    case M101_LFO_TRI:    s->lfo = 4.0f * tm_abs(ph - 0.5f) - 1.0f; break;
    case M101_LFO_SQUARE: s->lfo = ph < 0.5f ? 1.0f : -1.0f; break;
    case M101_LFO_RANDOM: if (wrapped) s->lfo_hold = tm_white(&s->rng); s->lfo = s->lfo_hold; break;
    default:              s->lfo = tm_white(&s->rng); break;
    }
    if (wrapped && s->gate && p->env_trigger == M101_TRIG_LFO) tm_env_on(&s->env);

    s->pitch += (s->target - s->pitch) * s->glide_c;           /* RC-style portamento */
    float semis = s->pitch + s->octave + s->tune + s->bend * (float)p->bend_range
                + s->lfo * (s->vib + s->wheel);
    s->dt = tm_clamp(440.0f * tm_exp2((semis - 69.0f) * (1.0f / 12.0f)) * TM_INV_SR, 0.0f, 0.45f);

    float depth = p->pulse_width;
    float mod = p->pwm_source == M101_PWM_MANUAL ? 1.0f
              : p->pwm_source == M101_PWM_LFO ? 0.5f * (s->lfo + 1.0f) : s->env.value;
    /* PW slider law fitted to scope traces of the original: slider 0 / 25 /
     * 50 / 100 % -> 49.5 / 38.5 / 24.3 / ~1 % duty, i.e. 50 % x (1 - slider).
     * At full travel only a ~1 % spike is left, as on the original. */
    s->pw = tm_clamp(0.5f - 0.5f * depth * mod, 0.01f, 0.5f);

    s->cut_s += (s->cutoff_oct - s->cut_s) * 0.08f;           /* de-zipper CC moves */
    float oct = s->cut_s + s->env_oct * s->env.value * s->vel + s->lfo_oct * s->lfo
              + s->kbd * (s->pitch - 60.0f) * (1.0f / 12.0f);
    s->oct_base = oct;                 /* the per-sample FM term is added in process() */
}

/* Per-sample ladder coefficients from a cutoff in log2(Hz). */
static TM_CODE inline void coefficients(mono101_t *s, float oct)
{
    float fc = tm_clamp(tm_exp2(oct), 20.0f, 0.45f * TM_SR);
    float g = tm_tan_fast(TM_PI * TM_INV_SR * fc);
    s->Gi = 1.0f / (1.0f + g);
    s->G = g * s->Gi;
    s->G2 = s->G * s->G; s->G3 = s->G2 * s->G; s->G4 = s->G3 * s->G;
    s->a0 = 1.0f / (1.0f + s->k * s->G4);
}

TM_CODE void mono101_process(mono101_t *s, float *out, int n)
{
    const mono101_params_t *p = &s->params;
    if (!s->active) { for (int i = 0; i < n; ++i) out[i] = 0.0f; return; }
    for (int i = 0; i < n; ++i) {
        if (--s->ctrl < 0) { control(s); s->ctrl = TM_CONTROL_RATE - 1; }
        float env = tm_env_next(&s->env);

        /* VCO: saw, pulse and a sub that is clocked by the main phase wrap,
         * so it is always phase-locked. Every edge is PolyBLEP-corrected. */
        float t = s->phase, dt = s->dt, pw = s->pw;
        float saw = 2.0f * t - 1.0f - tm_blep(t, dt);
        float pwo = pw * PULSE_SKEW;
#ifdef FM1_HOST_TEST
        if (s->raw == 2) pwo = pw;
#endif
        /* The pulse comes from a comparator on the saw core, as on the
         * original: it is high during the last 'pwo' of the ramp (while the
         * saw is high) and falls at the saw reset. Saw and pulse
         * fundamentals therefore add instead of cancelling. */
        float rise = 1.0f - pwo;
        float tp = t - rise; if (tp < 0.0f) tp += 1.0f;
        float pulse = (t >= rise ? 1.0f : -1.0f) + tm_blep(tp, dt) - tm_blep(t, dt);

        float sub = sub_value(s->sub_count, p->sub_mode);
        if (t < dt)
            sub += 0.5f * (sub - sub_value(s->sub_count - 1U, p->sub_mode)) * tm_blep(t, dt);
        else if (t > 1.0f - dt)
            sub += 0.5f * (sub_value(s->sub_count + 1U, p->sub_mode) - sub) * tm_blep(t, dt);
        t += dt;
        if (t >= 1.0f) { t -= 1.0f; ++s->sub_count; }
        s->phase = t;
        /* Audio-rate filter FM: exponential, from the raw saw core or the sub.
         * Coefficients are rebuilt every sample (tm_tan_fast), so deep FM
         * stays smooth instead of stepping at the control rate. */
        float fm = p->fm_source == M101_FM_SUB ? sub : saw;
        coefficients(s, s->oct_base + s->fm_oct * fm);
        float nz = 0.0f;
        if (s->noise > 0.0f) {                                    /* coloured noise */
            float w = tm_white(&s->rng) * 1.7320508f;             /* unit rms */
            float v3 = w - s->nz_s2;
            float v1 = s->nz_a1 * s->nz_s1 + s->nz_a2 * v3;
            float v2 = s->nz_s2 + s->nz_a2 * s->nz_s1 + s->nz_a3 * v3;
            s->nz_s1 = 2.0f * v1 - s->nz_s1;
            s->nz_s2 = 2.0f * v2 - s->nz_s2;
            nz = v2 * s->noise;
        }
        float rest = saw * s->saw + nz;                           /* ramp-type outputs */
        float pmix = MIX_PULSE * pulse * s->pulse + MIX_SUB * sub * s->sub;  /* square-type outputs */
        float mix = rest + pmix;
#ifdef FM1_HOST_TEST
        if (s->raw == 2) { out[i] = mix; continue; }      /* ideal, unvoiced */
#endif
        {
            float ac = rest - s->ac_x + SAW_AC_R * s->ac_y;     /* saw/noise coupling */
            s->ac_x = rest; s->ac_y = ac;
            float pa = pmix - s->pac_x + PULSE_AC_R * s->pac_y; /* pulse/sub coupling */
            s->pac_x = pmix; s->pac_y = pa;
            ac += pa;
            /* output stage: TPT state-variable low-pass, slightly under-damped */
            float v3 = ac - s->bw_s2;
            float v1 = s->bw_a1 * s->bw_s1 + s->bw_a2 * v3;
            float v2 = s->bw_s2 + s->bw_a2 * s->bw_s1 + s->bw_a3 * v3;
            s->bw_s1 = 2.0f * v1 - s->bw_s1;
            s->bw_s2 = 2.0f * v2 - s->bw_s2;
            mix = v2;
        }
#ifdef FM1_HOST_TEST
        if (s->raw) { out[i] = mix; continue; }
#endif

        /* VCF: 4-pole TPT ladder. Linear zero-delay solve for the output
         * estimate, then soft-clip only the resonance feedback, so high Q
         * settles into a round, sine-like self-oscillation. */
        float x = tm_tanh(MIX_IN * mix * s->in_gain);
        float S = (s->G3 * s->s[0] + s->G2 * s->s[1] + s->G * s->s[2] + s->s[3]) * s->Gi;
        float y4 = (s->G4 * x + S) * s->a0;
        float u = x - s->k * 0.5f * tm_tanh(2.0f * y4);       /* bounds self-oscillation */
        for (int st = 0; st < 4; ++st) {
            float v = (u - s->s[st]) * s->G;
            u = v + s->s[st];
            s->s[st] = u + v;
        }
        float y = u * s->comp * s->out_gain;

        /* VCA. The envelope is already continuous (RC curves, retriggers
         * start from the current level), so it drives the VCA directly:
         * no smoothing lag on the transient. Only GATE mode, a hard on/off,
         * gets a 0.25 ms de-click. */
        if (p->vca_mode == M101_VCA_GATE) s->amp += ((float)s->gate - s->amp) * 0.09f;
        else s->amp = env > VCA_THRESH ? (env - VCA_THRESH) * (1.0f / (1.0f - VCA_THRESH)) : 0.0f;
        out[i] = tm_dc(&s->dc, y * s->amp * s->vel * s->volume);
    }
    if (!s->gate && s->env.stage == TM_ENV_IDLE && s->amp < 1e-5f && tm_abs(s->dc.y1) < 1e-5f) {
        s->active = 0;
        s->amp = 0.0f;
    }
}
