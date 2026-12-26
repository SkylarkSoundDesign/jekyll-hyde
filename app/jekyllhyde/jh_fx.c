/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Master effects: multi-head tape echo + two-spring reverb.
 *
 * Both run at 22.05 kHz (every other frame): the sends are low-passed and
 * decimated, the returns are linearly interpolated back up. That halves the
 * CPU cost and the tape memory, and both effects are dark anyway.
 *
 * Calibrated against recordings of a multi-head tape echo (a 0.25 s saw
 * burst at C3, mode settings and feedback 50 / 70 / 100 %):
 *  - heads at 0.371 / 0.690 / 1 of the head-3 delay (0.180 / 0.335 / 0.485 s)
 *  - every pass through the tape: a one-pole low-pass (1.6 kHz at TONE 50 %)
 *    and a low cut (~150 Hz), then a soft saturator. INTENSITY 50 % loses
 *    ~7 dB per repeat, 70 % fades slowly (~-0.7 dB), 100 % grows 2-3 dB per
 *    repeat until the tape saturates ~6 dB under a full-level note.
 *  - wow and flutter: +-15 / +-5 cents at TAPE WOW 30 %.
 * Options: SYNC sets head 3 to a note value of the tempo (heads 1/2 keep their
 * tape spacing; use HEADS 3 for a plain tempo delay). PING PONG throws every
 * other repeat of the longest active head to the other side.
 *
 * SPRING: two springs, each a cascade of stretched first-order allpasses
 * (the dispersion that makes a spring drip and chirp) inside a delay loop.
 * Calibrated on the same recordings' reverb-only setting: ~3 s decay, highs
 * dying faster, all of it between ~400 Hz and ~1.6 kHz (steep bass cut, dark
 * top). One spring feeds each side. */
#ifndef FM1_HOST_TEST
#pragma code_seg(".volatile_ram_code")
#pragma const_seg(".volatile_ram.fm1")
#endif
#include "jh_fx.h"

#define FS2 22050.0f
#define TAPE_LEN (JH_FX_ECHO_MAX_MS * 441 / 20 + 400)     /* 22.05 samples per ms, + wow */
#define TAPE_SCALE 16384.0f                 /* +-2.0 full scale on the tape */
#ifndef TAPE_DRIVE
#define TAPE_DRIVE 2.9f                     /* saturation sets the runaway level */
#endif
#define QUIET_BLOCKS (JH_FX_ECHO_MAX_MS * 441 / 1280 + 40)    /* tape length in 128-frame blocks + margin */
#define HEAD23 0.45f                        /* heads 2 and 3 play back ~7 dB under head 1 (measured) */
#define SPR_M 20                            /* allpass stages per spring */
/* 680 Hz peaking SVF at 22.05 kHz: g = tan(pi 680 / 22050), k = 1 / 2 */
#define SVF_G 0.09719f
#define SVF_K 0.50000f
#define SVF_A1 (1.0f / (1.0f + SVF_G * (SVF_G + SVF_K)))
#define SVF_A2 (SVF_G * SVF_A1)
#define SVF_A3 (SVF_G * SVF_A2)
#define SVF_PEAK (2.981f * SVF_K)                /* (10^(12/20) - 1) k */
#define SPR_LEN 900                         /* longest spring delay (41 ms) */
#define N_GLOBAL (JH_FX_ECHO_PINGPONG - JH_FX_ECHO_MODE + 1)

static int16_t tape[TAPE_LEN];
static int tape_w;

typedef struct {
    float ax[SPR_M][2], ay[SPR_M][2];
    float dl[SPR_LEN];
    int len, di;
    float lp, hp1, hp2, ic1, ic2, olp, fb;
} spring_t;
static spring_t spr[2];

static struct {
    /* echo */
    unsigned mask, heads, sync, pingpong;
    float out_g;                     /* playback gain: the loudest active head at head-1 level */
    float rate_u, bpm, d3_t, d3, fbg, vol, tone_c, wow_a, flut_a, wph, fph, elp, ehp;
    float pp_ph, pp_pan;
    /* spring */
    float s_g, s_c, s_a, s_vol, s_lp1, s_lp2;
    /* resampling */
    float dec_e, dec_s, prev_l, prev_r;
    int quiet;
    uint8_t value[N_GLOBAL];
} fx;

static const uint8_t defaults[N_GLOBAL] = {
    /* HEADS 3 (a plain tempo delay), RATE 1/4 (SYNC), INTENSITY 35 %, ECHO VOL 70 %,
     * TONE 50 %, WOW 30 %, SPRING DECAY (~3.1 s), TONE 50 %, VOLUME 70 %, DRIP 55 %,
     * SYNC on, PING PONG on */
    2 * 18 + 9, 108, 44, 89, 64, 38, 100, 64, 89, 70, 127, 127,
};

/* SYNC note values (beats); a value longer than the tape is halved until it fits */
#define N_DIV 10
static const float div_beats[N_DIV] = { 0.125f, 0.16667f, 0.25f, 0.33333f, 0.375f, 0.5f, 0.66667f, 0.75f, 1.0f, 1.33333f };
static const char *const div_name[N_DIV] = { "1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/2T" };

static float sinp(float ph)             /* one sine period over ph in [0, 1) */
{
    float x = 2.0f * ph - 1.0f;
    return 4.0f * x * (1.0f - tm_abs(x));
}

int jh_fx_is_global(unsigned cc) { return cc >= JH_FX_ECHO_MODE && cc <= JH_FX_ECHO_PINGPONG; }
unsigned jh_fx_default(unsigned cc) { return jh_fx_is_global(cc) ? defaults[cc - JH_FX_ECHO_MODE] : 0U; }
unsigned jh_fx_memory_bytes(void) { return (unsigned)(sizeof tape + sizeof spr + sizeof fx); }

static unsigned div_index(float u) { unsigned i = (unsigned)(u * (float)N_DIV); return i >= N_DIV ? N_DIV - 1U : i; }

/* head-3 delay in seconds for the current RATE / SYNC / tempo */
TM_COLD static float head3_seconds(void)
{
    const float max_s = (float)JH_FX_ECHO_MAX_MS * 0.001f;
    if (!fx.sync) return max_s * tm_exp2_c(-2.0f * fx.rate_u);
    float s = div_beats[div_index(fx.rate_u)] * 60.0f / (fx.bpm > 20.0f ? fx.bpm : 120.0f);
    while (s > max_s) s *= 0.5f;
    return s;
}

/* INTENSITY -> loop gain (measured per repeat: 50 % -7 dB, 70 % -0.7 dB, 100 % +2.5 dB) */
TM_COLD static float loop_gain(float u)
{
    /* the record EQ takes ~1.6 dB per pass on top of this */
    return u < 0.5f ? 1.08f * u : u < 0.7f ? 0.54f + 2.8f * (u - 0.5f) : 1.10f + 1.6667f * (u - 0.7f);
}

TM_COLD TM_CODE void jh_fx_set(unsigned cc, unsigned v)
{
    if (!jh_fx_is_global(cc)) return;
    fx.value[cc - JH_FX_ECHO_MODE] = (uint8_t)v;
    float u = (float)v * (1.0f / 127.0f);
    switch (cc) {
    case JH_FX_ECHO_MODE: {
        static const uint8_t masks[JH_FX_ECHO_MODES] = { 1, 2, 4, 3, 6, 5, 7 };
        unsigned m = masks[(v * JH_FX_ECHO_MODES) >> 7];
        fx.mask = m;
        fx.heads = (m & 1U) + ((m >> 1) & 1U) + ((m >> 2) & 1U);
        /* heads 2/3 alone played ~7 dB under head 1, which made the default
         * (head 3 for 1/4 note) far too quiet: bring them up to head-1 level */
        fx.out_g = m & 1U ? 1.0f : 1.0f / HEAD23;
        break;
    }
    case JH_FX_ECHO_RATE:      fx.rate_u = u; fx.d3_t = head3_seconds() * FS2; break;
    case JH_FX_ECHO_INTENSITY: fx.fbg = loop_gain(u); break;
    case JH_FX_ECHO_VOLUME:    fx.vol = u * u * 1.4f; break;
    case JH_FX_ECHO_TONE:      fx.tone_c = tm_one_pole(1.0f / (2.0f * TM_PI * (1600.0f * tm_exp2_c(2.0f * (u - 0.5f)))), FS2); break;
    case JH_FX_ECHO_WOW:       fx.wow_a = u * 0.0083f * FS2; fx.flut_a = u * 0.00023f * FS2; break;
    case JH_FX_SPRING_DECAY: {
        float t60 = 0.6f * tm_exp2_c(3.0f * u);                     /* 0.6 .. 4.8 s */
        fx.s_g = tm_exp2_c(-9.966f * (0.036f / t60));                /* 10^(-3 L / T60) */
        break;
    }
    case JH_FX_SPRING_TONE: {                                      /* loop damping, 9 kHz at 50 % */
        float fc = 9000.0f * tm_exp2_c(2.0f * (u - 0.5f));
        fx.s_c = tm_one_pole(1.0f / (2.0f * TM_PI * (fc < 10000.0f ? fc : 10000.0f)), FS2);
        break;
    }
    case JH_FX_SPRING_VOLUME:  fx.s_vol = u * u * 2.6f; break;
    case JH_FX_SPRING_DRIP:    fx.s_a = 0.30f + 0.42f * u; break;
    case JH_FX_ECHO_SYNC:      fx.sync = v >= 64U; fx.d3_t = head3_seconds() * FS2; break;
    case JH_FX_ECHO_PINGPONG:  fx.pingpong = v >= 64U; break;
    }
}

TM_CODE void jh_fx_tempo(float bpm)
{
    if (bpm == fx.bpm) return;
    fx.bpm = bpm;
    if (fx.sync) fx.d3_t = head3_seconds() * FS2;
}

TM_COLD void jh_fx_rate_text(unsigned v, int sync, char out[12])
{
    float u = (float)v * (1.0f / 127.0f);
    if (sync) {
        const char *s = div_name[div_index(u)];
        int i = 0; while (s[i] && i < 11) { out[i] = s[i]; ++i; } out[i] = 0;
        return;
    }
    int ms = (int)((float)JH_FX_ECHO_MAX_MS * tm_exp2_c(-2.0f * u) + 0.5f);
    char tmp[6]; int n = 0;
    do { tmp[n++] = (char)('0' + ms % 10); ms /= 10; } while (ms && n < 5);
    int o = 0; while (n) out[o++] = tmp[--n];
    out[o++] = ' '; out[o++] = 'M'; out[o++] = 'S'; out[o] = 0;
}

TM_COLD void jh_fx_init(void)
{
    uint8_t *raw = (uint8_t *)&fx;
    for (unsigned i = 0; i < sizeof fx; ++i) raw[i] = 0;
    for (int i = 0; i < TAPE_LEN; ++i) tape[i] = 0;
    raw = (uint8_t *)spr;
    for (unsigned i = 0; i < sizeof spr; ++i) raw[i] = 0;
    spr[0].len = 706;                      /* 32 ms */
    spr[1].len = 860;                      /* 39 ms */
    tape_w = 0;
    fx.bpm = 120.0f;
    for (unsigned c = JH_FX_ECHO_MODE; c <= JH_FX_ECHO_PINGPONG; ++c) jh_fx_set(c, jh_fx_default(c));
    fx.d3 = fx.d3_t;
    fx.pp_pan = 0.5f;
}

static inline float tape_read(float delay)
{
    float pos = (float)tape_w - delay;
    while (pos < 0.0f) pos += (float)TAPE_LEN;
    int i = (int)pos;
    float f = pos - (float)i;
    int j = i + 1 >= TAPE_LEN ? 0 : i + 1;
    return ((float)tape[i] + f * (float)(tape[j] - tape[i])) * (1.0f / TAPE_SCALE);
}

static inline float spring_tick(spring_t *s, float x, int p)
{
    float v = x + s->fb, a = fx.s_a;
    for (int m = 0; m < SPR_M; ++m) {       /* y = a x + x[n-2] - a y[n-2] */
        float y = a * (v - s->ay[m][p]) + s->ax[m][p];
        s->ax[m][p] = v;
        s->ay[m][p] = y;
        v = y;
    }
    s->dl[s->di] = v;
    int r = s->di - s->len;
    if (r < 0) r += SPR_LEN;
    if (++s->di >= SPR_LEN) s->di = 0;
    float t = s->dl[r];
    s->lp += (t - s->lp) * fx.s_c;          /* loop damping: highs die faster (TONE) */
    s->fb = fx.s_g * s->lp;
    /* output voicing, as measured: bass cut (two poles at ~350 Hz), the tank's
     * resonance (+12 dB at ~680 Hz, Q 2) and a darker top (~1.5 kHz) */
    s->hp1 += (t - s->hp1) * 0.0950f;  t -= s->hp1;
    s->hp2 += (t - s->hp2) * 0.0950f;  t -= s->hp2;
    float v3 = t - s->ic2;
    float v1 = SVF_A1 * s->ic1 + SVF_A2 * v3;
    float v2 = s->ic2 + SVF_A2 * s->ic1 + SVF_A3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    t += SVF_PEAK * v1;
    s->olp += (t - s->olp) * 0.348f;
    return s->olp;
}

TM_CODE int jh_fx_process(const float *echo_in, const float *spring_in, float *out_l, float *out_r, int n)
{
    float peak_in = 0.0f, peak_out = 0.0f;
    for (int i = 0; i < n; ++i) {
        peak_in = tm_abs(echo_in[i]) > peak_in ? tm_abs(echo_in[i]) : peak_in;
        peak_in = tm_abs(spring_in[i]) > peak_in ? tm_abs(spring_in[i]) : peak_in;
    }
    /* tails gone: silent for longer than the tape (repeats may still be on it) */
    if (peak_in < 1e-7f && fx.quiet > QUIET_BLOCKS && fx.fbg < 0.9f) return 0;

    const float d1k = 0.371f, d2k = 0.690f;
    const float wow_inc = 0.55f / FS2, flut_inc = 6.8f / FS2;
    float dlong = fx.mask & 4U ? 1.0f : fx.mask & 2U ? d2k : d1k;   /* ping-pong spacing */
    for (int i = 0; i + 1 < n; i += 2) {
        /* decimate: one-pole (~7 kHz at 44.1 kHz) then every other sample */
        fx.dec_e += (echo_in[i] - fx.dec_e) * 0.63f;  fx.dec_e += (echo_in[i + 1] - fx.dec_e) * 0.63f;
        fx.dec_s += (spring_in[i] - fx.dec_s) * 0.63f; fx.dec_s += (spring_in[i + 1] - fx.dec_s) * 0.63f;

        /* ---- tape echo */
        fx.d3 += (fx.d3_t - fx.d3) * 0.0002f;        /* transport glides (~0.2 s) */
        fx.wph += wow_inc; if (fx.wph >= 1.0f) fx.wph -= 1.0f;
        fx.fph += flut_inc; if (fx.fph >= 1.0f) fx.fph -= 1.0f;
        float mod = fx.wow_a * (1.0f + sinp(fx.wph)) + fx.flut_a * (1.0f + sinp(fx.fph));
        float h1 = 0.0f, h2 = 0.0f, h3 = 0.0f;
        if (fx.mask & 1U) h1 = tape_read(fx.d3 * d1k + 2.0f + mod);
        if (fx.mask & 2U) h2 = tape_read(fx.d3 * d2k + 2.0f + mod);
        if (fx.mask & 4U) h3 = tape_read(fx.d3 + 2.0f + mod);
        float sum = (h1 + h2 + h3) * (fx.heads > 1U ? 0.75f : 1.0f);
        /* record path: tape loss (TONE) and low cut on every pass, then saturation */
        float x = fx.dec_e + fx.fbg * sum;
        fx.elp += (x - fx.elp) * fx.tone_c;
        fx.ehp += (fx.elp - fx.ehp) * 0.0418f;        /* ~150 Hz */
        float rec = tm_tanh(TAPE_DRIVE * (fx.elp - fx.ehp)) * (1.0f / TAPE_DRIVE);
        tape[tape_w] = (int16_t)(rec * TAPE_SCALE);
        if (++tape_w >= TAPE_LEN) tape_w = 0;
        float el, er;
        if (fx.pingpong) {
            /* repeats of the longest head are dlong apart: alternate sides on that grid */
            fx.pp_ph += 1.0f / (fx.d3 * dlong);
            if (fx.pp_ph >= 2.0f) fx.pp_ph -= 2.0f;
            fx.pp_pan += ((fx.pp_ph < 1.0f ? 0.0f : 1.0f) - fx.pp_pan) * 0.03f;   /* ~1.5 ms crossfade */
            float e = fx.vol * fx.out_g * (h1 + HEAD23 * (h2 + h3));
            /* one side at a time: +4.5 dB so a repeat sounds as loud as a mono one */
            el = e * (1.0f - fx.pp_pan) * 1.68f;
            er = e * fx.pp_pan * 1.68f;
        } else {   /* mono, like the original */
            el = er = fx.vol * fx.out_g * (h1 + HEAD23 * (h2 + h3));
        }

        /* ---- springs: dark input (two poles at ~1.5 kHz) */
        fx.s_lp1 += (fx.dec_s - fx.s_lp1) * 0.348f;
        fx.s_lp2 += (fx.s_lp1 - fx.s_lp2) * 0.348f;
        int p = tape_w & 1;
        float sl = spring_tick(&spr[0], 0.5f * fx.s_lp2, p);
        float sr = spring_tick(&spr[1], 0.5f * fx.s_lp2, p);
        float yl = el + fx.s_vol * (sl + 0.25f * sr);
        float yr = er + fx.s_vol * (sr + 0.25f * sl);

        /* back to 44.1 kHz: linear interpolation */
        out_l[i] += 0.5f * (fx.prev_l + yl); out_r[i] += 0.5f * (fx.prev_r + yr);
        out_l[i + 1] += yl;                  out_r[i + 1] += yr;
        fx.prev_l = yl; fx.prev_r = yr;
        float a = tm_abs(yl) + tm_abs(yr);
        if (a > peak_out) peak_out = a;
    }
    fx.quiet = (peak_in < 1e-7f && peak_out < 1e-5f) ? fx.quiet + 1 : 0;
    return 1;
}
