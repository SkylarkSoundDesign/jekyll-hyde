/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Shared DSP building blocks for the Jekyll/Hyde engines.
 *
 * Target: JieLi AC791N (PI32v2, single-precision FPU), 44.1 kHz.
 *  - float only (the build adds -cl-single-precision-constant anyway),
 *  - no libc/libm on the audio path: it runs from SRAM, also during Flash writes,
 *  - every engine is a plain struct with an explicit init function. */
#ifndef TM_DSP_H
#define TM_DSP_H
#include <stdint.h>

#ifndef FM1_HOST_TEST
#define TM_CODE __attribute__((section(".volatile_ram_code")))
/* Parameter maths and setup, run on control changes only: build for size. */
#define TM_COLD __attribute__((minsize))
/* The same for code run per key, step, load or save, and never copied into a
 * caller built for speed (one caller is enough for -O2 to do that). */
#define TM_RARE __attribute__((minsize, noinline))
#define TM_DATA __attribute__((section(".volatile_ram.fm1"), aligned(4)))
#else
#define TM_CODE
#define TM_COLD
#define TM_RARE
#define TM_DATA
#endif

#define TM_SR 44100.0f
#define TM_INV_SR (1.0f / 44100.0f)
#define TM_PI 3.14159265f
#define TM_CONTROL_RATE 4   /* modulation is recomputed every 4 samples */

static inline float tm_clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline float tm_abs(float x) { return x < 0.0f ? -x : x; }

/* 2^x: round to the nearest integer exponent, 6th-order Taylor series on the
 * remaining [-0.5, 0.5], then write the float exponent bits directly.
 * Relative error < 2e-6; about 12 multiplies, no table. */
static inline float tm_exp2(float x)
{
    x = tm_clamp(x, -60.0f, 60.0f);
    int n = (int)(x + (x < 0.0f ? -0.5f : 0.5f));
    float a = (x - (float)n) * 0.69314718f;
    float p = 1.0f + a * (1.0f + a * (0.5f + a * (0.16666667f + a * (0.04166667f + a * 0.00833333f))));
    union { uint32_t u; float f; } s;
    s.u = (uint32_t)(n + 127) << 23;
    return p * s.f;
}

/* log2(x) for x > 0: exponent from the float bits, mantissa folded into
 * [0.707, 1.414) and the atanh series 2/ln2 * (z + z^3/3 + ...), z = (m-1)/(m+1).
 * Error < 1e-6. Control-rate use only (pot laws). */
static inline float tm_log2(float x)
{
    if (x <= 1e-30f) return -100.0f;
    union { float f; uint32_t u; } v = { x };
    int e = (int)((v.u >> 23) & 255) - 127;
    v.u = (v.u & 0x007fffffU) | 0x3f800000U;          /* mantissa in [1, 2) */
    float m = v.f;
    if (m > 1.41421356f) { m *= 0.5f; ++e; }
    float z = (m - 1.0f) / (m + 1.0f), q = z * z;
    return (float)e + 2.8853900817779268f * z * (1.0f + q * (0.33333333f + q * (0.2f + q * (0.14285714f + q * 0.11111111f))));
}

/* The same two as one shared copy each, for the pot laws in the parameter
 * code: inlined there they cost several kB of Flash and SRAM. */
TM_RARE TM_CODE static inline float tm_exp2_c(float x) { return tm_exp2(x); }
TM_RARE TM_CODE static inline float tm_log2_c(float x) { return tm_log2(x); }

/* tanh approximation: rational x(27+x^2)/(27+9x^2). Very close to tanh up to
 * |x|~2 and exactly +-1 at |x|=3, where it is clamped, so it stays smooth.
 * One divide, no exp. */
static inline float tm_tanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    float q = x * x;
    return x * (27.0f + q) / (27.0f + 9.0f * q);
}

/* Asymmetric "diode pair": the positive half clips earlier and harder than
 * the negative half, which adds even harmonics and the gritty, compressing
 * behaviour of mismatched diodes. Same rational tanh, two knee voltages. */
static inline float tm_diode(float x)
{
    return x >= 0.0f ? 0.55f * tm_tanh(x * (1.0f / 0.55f))
                     : 0.95f * tm_tanh(x * (1.0f / 0.95f));
}

/* tan(x) for the bilinear prewarp, 0 <= x <= ~1.42 (fc <= 0.45 fs).
 * Polynomial sin/cos and one divide, evaluated at control rate only. */
static inline float tm_tan(float x)
{
    float q = x * x;
    float s = x * (1.0f + q * (-0.16666667f + q * (0.00833333f + q * (-0.00019841f + q * 2.7557e-6f))));
    float c = 1.0f + q * (-0.5f + q * (0.04166667f + q * (-0.00138889f + q * (2.4802e-5f - q * 2.7557e-7f))));
    return s / c;
}

/* Per-sample tan(x) for the bilinear prewarp: Pade (5,4) rational,
 * x(945 - 105x^2 + x^4) / (945 - 420x^2 + 15x^4). Valid 0 <= x <= ~1.45
 * (fc <= 0.46 fs), relative error < 1e-3 at the top, ~1e-7 below 1 kHz.
 * Five multiplies and one divide: cheap enough for audio-rate filter FM. */
static inline float tm_tan_fast(float x)
{
    float q = x * x;
    return x * (945.0f + q * (-105.0f + q)) / (945.0f + q * (-420.0f + 15.0f * q));
}

/* sin(x) for 0 <= x <= pi/2 (pan law). */
static inline float tm_sin_quarter(float x)
{
    float q = x * x;
    return x * (1.0f + q * (-0.16666667f + q * (0.00833333f - q * 0.00019841f)));
}

/* Exponential control law: lo at u=0, lo*2^octaves at u=1. */
static inline float tm_exp_map(float u, float lo, float octaves) { return lo * tm_exp2_c(u * octaves); }

/* One-pole coefficient for time constant tau (seconds) at 'rate'. */
TM_RARE TM_CODE static inline float tm_one_pole(float tau, float rate)
{
    if (tau <= 0.0f) return 1.0f;
    return 1.0f - tm_exp2_c(-1.44269504f / (tau * rate));
}

/* 2-point PolyBLEP residual for a +2 step at phase 0. */
static inline float tm_blep(float t, float dt)
{
    if (t < dt) { float x = t / dt; return x + x - x * x - 1.0f; }
    if (t > 1.0f - dt) { float x = (t - 1.0f) / dt; return x * x + x + x + 1.0f; }
    return 0.0f;
}
/* Integrated PolyBLEP (PolyBLAMP) for slope corners (triangle). */
static inline float tm_blamp(float t, float dt)
{
    if (t < dt) { float x = t / dt - 1.0f; return -(1.0f / 3.0f) * x * x * x; }
    if (t > 1.0f - dt) { float x = (t - 1.0f) / dt + 1.0f; return (1.0f / 3.0f) * x * x * x; }
    return 0.0f;
}

/* xorshift32 white noise, -1..1 */
static inline float tm_white(uint32_t *state)
{
    uint32_t n = *state; n ^= n << 13; n ^= n >> 17; n ^= n << 5; *state = n;
    return (float)(n >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

/* Paul Kellet's "economy" pink filter: three one-poles, +-0.5 dB above 40 Hz. */
typedef struct { float b0, b1, b2; } tm_pink_t;
static inline float tm_pink(tm_pink_t *p, float white)
{
    p->b0 = 0.99765f * p->b0 + white * 0.0990460f;
    p->b1 = 0.96300f * p->b1 + white * 0.2965164f;
    p->b2 = 0.57000f * p->b2 + white * 1.0526913f;
    return (p->b0 + p->b1 + p->b2 + white * 0.1848f) * 0.25f;
}

typedef struct { float x1, y1; } tm_dc_t;
static inline float tm_dc(tm_dc_t *d, float x)
{
    float y = x - d->x1 + 0.9986f * d->y1;           /* ~10 Hz */
    d->x1 = x; d->y1 = y;
    return y;
}

/* Two-segment exponential ("audio taper") pot law for envelope times.
 * The lower half of the knob spans lo .. mid, the upper half mid .. hi, each
 * exponentially, so 0-50 % gives fine control over tight plucks.
 * oct_lo = log2(mid/lo), oct_hi = log2(hi/mid). */
static inline float tm_pot_time(float u, float lo, float oct_lo, float oct_hi)
{
    u = tm_clamp(u, 0.0f, 1.0f);
    return u < 0.5f ? lo * tm_exp2_c(2.0f * u * oct_lo)
                    : lo * tm_exp2_c(oct_lo + (2.0f * u - 1.0f) * oct_hi);
}
/* Attack 1 ms .. 150 ms (lower half) .. 4 s */
static inline float tm_attack_time(float u) { return tm_pot_time(u, 0.001f, 7.2288f, 4.7370f); }
/* Decay / release 1.5 ms .. 150 ms (lower half) .. 10 s */
static inline float tm_decay_time(float u) { return tm_pot_time(u, 0.0015f, 6.6439f, 6.0589f); }

/* Exponential AHDSR modelled on an analog RC envelope with a comparator
 * (IR3R01 style):
 *  - ATTACK charges towards 1.25 and is cut by the comparator at 1.0. The
 *    curve is still steep when it hits the top, so there is no slow
 *    approach to the peak: a hard, crisp transient.
 *  - DECAY / RELEASE are true one-pole curves, current += c * (target -
 *    current): steepest right after the peak, percussive.
 *  - Optional PUNCH steepens the first 30 % of the decay drop (rate x
 *    (1 + punch) at the peak, easing back to x1 at 30 %), for a more
 *    aggressive, "snappier than RC" knee.
 *  - Retrigger starts the attack from the CURRENT value (no reset to 0),
 *    like the capacitor in an analog envelope; fast 16ths keep their body.
 * Times: attack = time to reach the peak, decay/release = time to fall
 * about 40 dB (4.6 time constants). */
#define TM_ENV_ATTACK_TARGET 1.25f
#define TM_ENV_ATTACK_TAUS 1.6094379f            /* ln(1.25 / (1.25 - 1)) */
enum { TM_ENV_IDLE, TM_ENV_ATTACK, TM_ENV_HOLD, TM_ENV_DECAY, TM_ENV_RELEASE };
typedef struct {
    uint32_t stage, hold_left, hold_samples;
    float value, attack_c, decay_c, release_c, sustain, punch, inv_range;
    float attack_lin;                            /* > 0: linear attack, step per sample */
} tm_env_t;
static inline void tm_env_set(tm_env_t *e, float attack_s, float hold_s, float decay_s,
                              float sustain, float release_s)
{
    e->attack_c = tm_one_pole(attack_s * (1.0f / TM_ENV_ATTACK_TAUS), TM_SR);
    e->decay_c = tm_one_pole(decay_s * (1.0f / 4.6f), TM_SR);
    e->release_c = tm_one_pole(release_s * (1.0f / 4.6f), TM_SR);
    e->sustain = sustain;
    e->inv_range = sustain < 0.999f ? 1.0f / (1.0f - sustain) : 0.0f;
    e->hold_samples = (uint32_t)(hold_s * TM_SR);
}
static inline void tm_env_punch(tm_env_t *e, float punch) { e->punch = punch; }
/* Linear attack ramp of attack_s seconds from 0 to 1 (0 = the RC attack). */
static inline void tm_env_linear_attack(tm_env_t *e, float attack_s)
{
    e->attack_lin = attack_s > 0.0f ? 1.0f / (attack_s * TM_SR) : 0.0f;
}
/* Retrigger keeps e->value: the attack continues from wherever it is. */
static inline void tm_env_on(tm_env_t *e) { e->stage = TM_ENV_ATTACK; e->hold_left = e->hold_samples; }
static inline void tm_env_off(tm_env_t *e) { if (e->stage != TM_ENV_IDLE) e->stage = TM_ENV_RELEASE; }
static inline float tm_env_next(tm_env_t *e)
{
    switch (e->stage) {
    case TM_ENV_ATTACK:
        if (e->attack_lin > 0.0f) e->value += e->attack_lin;
        else e->value += (TM_ENV_ATTACK_TARGET - e->value) * e->attack_c;
        if (e->value >= 1.0f) {                  /* comparator trips */
            e->value = 1.0f;
            e->stage = e->hold_left ? TM_ENV_HOLD : TM_ENV_DECAY;
        }
        break;
    case TM_ENV_HOLD:
        if (--e->hold_left == 0) e->stage = TM_ENV_DECAY;
        break;
    case TM_ENV_DECAY: {                         /* also the sustain phase */
        float c = e->decay_c;
        if (e->punch > 0.0f) {
            float k = ((e->value - e->sustain) * e->inv_range - 0.7f) * (1.0f / 0.3f);
            if (k > 0.0f) c *= 1.0f + e->punch * (k > 1.0f ? 1.0f : k);
            if (c > 1.0f) c = 1.0f;
        }
        e->value += (e->sustain - e->value) * c;
        break;
    }
    case TM_ENV_RELEASE:
        e->value += (0.0f - e->value) * e->release_c;
        if (e->value < 1e-5f) { e->value = 0.0f; e->stage = TM_ENV_IDLE; }
        break;
    default: break;
    }
    return e->value;
}

/* Monophonic key stack with last- or low-note priority. */
#define TM_STACK 16
typedef struct { uint8_t notes[TM_STACK], count; } tm_keys_t;
static inline void tm_keys_remove(tm_keys_t *k, int note)
{
    int j = 0;
    for (int i = 0; i < k->count; ++i) if (k->notes[i] != note) k->notes[j++] = k->notes[i];
    k->count = (uint8_t)j;
}
static inline void tm_keys_push(tm_keys_t *k, int note)
{
    tm_keys_remove(k, note);
    if (k->count == TM_STACK) {
        for (int i = 1; i < TM_STACK; ++i) k->notes[i - 1] = k->notes[i];
        --k->count;
    }
    k->notes[k->count++] = (uint8_t)note;
}
static inline int tm_keys_current(const tm_keys_t *k, int low_priority)
{
    if (!k->count) return -1;
    if (!low_priority) return k->notes[k->count - 1];
    int low = k->notes[0];
    for (int i = 1; i < k->count; ++i) if (k->notes[i] < low) low = k->notes[i];
    return low;
}

/* Glide modes shared by both engines. */
enum { TM_GLIDE_OFF, TM_GLIDE_ON, TM_GLIDE_LEGATO };

#endif
