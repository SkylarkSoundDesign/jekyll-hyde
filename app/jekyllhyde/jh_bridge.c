/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* MIDI routing (JEKYLL / HYDE / SPLIT / LAYER), parameter map, scenes and
 * the stereo mix of both engines. All state changes happen on the audio
 * side, fed by two single-producer queues (MIDI routing task, panel UI). */
#ifndef FM1_HOST_TEST
#pragma code_seg(".volatile_ram_code")
#pragma const_seg(".volatile_ram.fm1")
#ifndef JH_BARRIER
#define JH_BARRIER() __asm__ volatile("csync" ::: "memory")   /* PI32 */
#endif
#else
#define JH_BARRIER() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif
#include "jh_bridge.h"
#include "jh_presets.h"
#include "mono101.h"
#include "mono10.h"
#include "jh_fx.h"
#include "audio_output.h"

#define FRAMES 128U
#define QUEUE 256U

typedef struct {
    uint32_t data[QUEUE];
    volatile uint32_t write, read, lost;
} queue_t;

/* VOICES: 1:1 (two mono synths, the original), 1:3, 2:2 or 3:1. Voice 0 of
 * each engine is the mono synth itself; the others copy its parameters. At
 * most four play at once. An engine with one voice runs exactly the mono
 * code; with more, each voice holds one key (see poly_note). */
#define VOICES 3U
static mono101_t jv[VOICES];
static mono10_t hv[VOICES];
static const uint8_t alloc_voices[JH_ALLOCS][2] = {{1, 1}, {1, 3}, {2, 2}, {3, 1}};
static const float poly_trim[VOICES + 1U] = {1.0f, 1.0f, 0.84f, 0.71f};   /* a chord sits near a mono note's level */
static uint8_t alloc, nv[2] = {1, 1};
static uint8_t vnote[2][VOICES] = {{0xff, 0xff, 0xff}, {0xff, 0xff, 0xff}};   /* key each voice holds, 0xff none */
static uint32_t vage[2][VOICES], vclock;
static uint8_t vcut[2], vdirty = 3;     /* voices to fade out in this block; engines whose copies are stale */
static float trim_now[2] = {1.0f, 1.0f};
static float buf_j[FRAMES], buf_h[FRAMES], buf_v[FRAMES];
static float pan_l[2], pan_r[2], gain[2];
static float send_echo[2], send_spring[2];       /* per-engine effect sends */
static float fx_e[FRAMES], fx_s[FRAMES], fx_l[FRAMES], fx_r[FRAMES];
static int fx_running;
static uint8_t cc[2][128];          /* what each engine currently has */
static uint8_t routed[128];         /* perform-channel note -> engine mask (bit 0 J, bit 1 H) */
static queue_t midi_queue, local_queue, seq_queue[2];
volatile uint8_t jh_ch[2] = {2, 3};
volatile uint8_t jh_ccmap = 1;
static uint8_t from_midi;            /* the event being handled came from MIDI in */
static uint8_t from_seq0;            /* ... from FM-1 track 3 (sequencer / arpeggiator) */
void jh_channels_set(unsigned perform, unsigned hyde)
{
    if (perform < 16U) jh_ch[0] = (uint8_t)perform;
    if (hyde < 16U) jh_ch[1] = (uint8_t)hyde;
}
static struct jh_status status;

/* ------------------------------------------------------------- helpers */
static inline int step(unsigned v, int n) { return (int)((v * (unsigned)n) >> 7); }

TM_RARE static TM_CODE void set_pan(unsigned e, unsigned value)
{
    float angle = (float)value * (1.0f / 127.0f) * (TM_PI * 0.5f);
    pan_l[e] = 1.4142136f * tm_sin_quarter(TM_PI * 0.5f - angle);   /* centre = unity */
    pan_r[e] = 1.4142136f * tm_sin_quarter(angle);
}
/* MORPH: 0 = Jekyll only, 64 = both at full level, 127 = Hyde only. */
TM_RARE static TM_CODE void set_morph(unsigned value)
{
    status.morph = (uint8_t)value;
    float m = (float)value * (1.0f / 127.0f);
    gain[JH_JEKYLL] = tm_clamp(2.0f * (1.0f - m), 0.0f, 1.0f);
    gain[JH_HYDE] = tm_clamp(2.0f * m, 0.0f, 1.0f);
}

/* ------------------------------------------------------------- parameters */
TM_RARE static TM_CODE int jekyll_cc(mono101_params_t *p, unsigned c, unsigned v)
{
    float u = (float)v * (1.0f / 127.0f);
    switch (c) {
    case 5:  p->glide = u; break;
    case 7:  p->volume = u; break;
    case 14: p->range = step(v, 4); break;
    case 15: p->pwm_source = step(v, 3); break;
    case 16: p->saw = u; break;
    case 17: p->pulse = u; break;
    case 18: p->sub = u; break;
    case 19: p->sub_mode = step(v, 3); break;
    case 20: p->noise = u; break;
    case 21: p->pulse_width = u; break;
    case 22: p->filter_fm = u; break;
    case 23: p->fm_source = step(v, 2); break;
    case 24: p->env_amount = u; break;
    case 25: p->lfo_amount = u; break;
    case 26: p->key_track = u; break;
    case 27: p->drive = u; break;
    case 28: p->vca_mode = step(v, 2); break;
    case 29: p->lfo_wave = step(v, 4); break;
    case 30: p->glide_mode = step(v, 3); break;
    case 82: p->lfo_sync = step(v, 2); break;
    case 31: p->env_trigger = step(v, 3); break;
    case 71: p->resonance = u; break;
    case 72: p->release = u; break;
    case 73: p->attack = u; break;
    case 74: p->cutoff = u; break;
    case 75: p->decay = u; break;
    case 76: p->lfo_rate = u; break;
    case 77: p->lfo_to_pitch = u; break;
    case 79: p->sustain = u; break;
    case 85: p->velocity = u; break;
    case 86: p->tune = u; break;
    case 87: p->bend_range = step(v, 13); break;
    default: return 0;
    }
    return 1;
}

TM_RARE static TM_CODE int hyde_cc(mono10_params_t *p, unsigned c, unsigned v)
{
    float u = (float)v * (1.0f / 127.0f);
    switch (c) {
    case 5:  p->glide = u; break;
    case 7:  p->volume = u; break;
    case 14: p->range = step(v, 4); break;
    case 15: p->wave = step(v, 4); break;
    case 16: p->noise_color = step(v, 2); break;
    case 17: p->drift = u; break;
    case 21: p->pulse_width = u; break;
    case 22: p->pwm = u; break;
    case 23: p->teeth_post = step(v, 2); break;
    case 24: p->env_amount = u; break;
    case 25: p->mg_amount = u; break;
    case 26: p->key_track = u; break;
    case 27: p->drive = u; break;
    case 28: p->teeth = u; break;
    case 29: p->mg_shape = u; break;
    case 30: p->glide_mode = step(v, 3); break;
    case 31: p->priority = step(v, 2); break;
    case 71: p->resonance = u; break;
    case 72: p->release = u; break;
    case 73: p->attack = u; break;
    case 74: p->cutoff = u; break;
    case 75: p->decay = u; break;
    case 76: p->mg_rate = u; break;
    case 77: p->mg_to_pitch = u; break;
    case 78: p->eg_to_pitch = u; break;
    case 79: p->sustain = u; break;
    case 80: p->hold = u; break;
    case 85: p->velocity = u; break;
    case 81: p->fine = u; break;
    case 86: p->tune = u; break;
    case 87: p->bend_range = step(v, 13); break;
    default: return 0;
    }
    return 1;
}

/* Apply one parameter CC without recomputing coefficients. */
TM_RARE static TM_CODE int param(unsigned e, unsigned c, unsigned v)
{
    if (c == 10) { set_pan(e, v); cc[e][c] = (uint8_t)v; return 0; }
    if (jh_fx_is_global(c)) {                                   /* master effects: one set for both */
        jh_fx_set(c, v); cc[0][c] = cc[1][c] = (uint8_t)v; return 0;
    }
    if (c == JH_FX_SEND_ECHO || c == JH_FX_SEND_SPRING) {
        float u = (float)v * (1.0f / 127.0f);
        if (c == JH_FX_SEND_ECHO) send_echo[e] = u * u; else send_spring[e] = u * u;
        cc[e][c] = (uint8_t)v; return 0;
    }
    if (c == 65) { c = 30; v = v >= 64 ? 64 : 0; }              /* portamento switch */
    int known = e == JH_JEKYLL ? jekyll_cc(&jv[0].params, c, v) : hyde_cc(&hv[0].params, c, v);
    if (known) cc[e][c] = (uint8_t)v;
    return known;
}
TM_RARE static TM_CODE void update(unsigned e)
{
    if (e == JH_JEKYLL) mono101_update(&jv[0]); else mono10_update(&hv[0]);
    vdirty |= (uint8_t)(1U << e);
}
TM_RARE static TM_CODE void apply_list(unsigned e, const uint8_t *list, unsigned pairs)
{
    for (unsigned i = 0; i < pairs && list[2 * i]; ++i) param(e, list[2 * i], list[2 * i + 1]);
}

/* ------------------------------------------------------------- notes */
TM_RARE static TM_CODE void v_on(unsigned e, unsigned i, unsigned note, unsigned velocity)
{
    if (e == JH_JEKYLL) mono101_note_on(&jv[i], (int)note, (int)velocity); else mono10_note_on(&hv[i], (int)note, (int)velocity);
}
TM_RARE static TM_CODE void v_off(unsigned e, unsigned i, unsigned note)
{
    if (e == JH_JEKYLL) mono101_note_off(&jv[i], (int)note); else mono10_note_off(&hv[i], (int)note);
}
static TM_CODE unsigned v_active(unsigned e, unsigned i) { return (unsigned)(e == JH_JEKYLL ? jv[i].active : hv[i].active); }
/* Bring the extra voices' parameters up to date: once per block at most,
 * however many controllers moved. (volatile: no memcpy call from SRAM code) */
typedef uint32_t __attribute__((may_alias)) word_t;
TM_COLD static TM_CODE __attribute__((noinline)) void copy_words(void *to, const void *from, unsigned bytes)
{
    volatile word_t *d = to; const word_t *s = from;
    for (unsigned i = 0; i < bytes / 4U; ++i) d[i] = s[i];
}
TM_COLD static TM_CODE __attribute__((noinline)) void voices_sync(void)
{
    for (unsigned e = 0; e < 2; ++e) {
        if (nv[e] < 2U || !((vdirty >> e) & 1U)) continue;
        vdirty &= (uint8_t)~(1U << e);
        for (unsigned i = 1; i < nv[e]; ++i) {
            if (e == JH_JEKYLL) { copy_words(&jv[i].params, &jv[0].params, sizeof jv[0].params); mono101_update(&jv[i]); }
            else { copy_words(&hv[i].params, &hv[0].params, sizeof hv[0].params); mono10_update(&hv[i]); }
        }
    }
}
/* Chords: a key takes the voice already holding it, else an idle voice, else
 * the one released longest ago, else the oldest key gives up its voice. */
TM_COLD static TM_CODE __attribute__((noinline)) void poly_note(unsigned e, unsigned note, unsigned velocity)
{
    unsigned best = 0, best_rank = 0;
    if (!velocity) {
        for (unsigned i = 0; i < nv[e]; ++i)
            if (vnote[e][i] == note) { v_off(e, i, note); vnote[e][i] = 0xff; vage[e][i] = ++vclock; }
        return;
    }
    voices_sync();
    for (unsigned i = 0; i < nv[e]; ++i) {
        unsigned rank = vnote[e][i] == note ? 4U : vnote[e][i] != 0xffU ? 1U : v_active(e, i) ? 2U : 3U;
        if (rank > best_rank || (rank == best_rank && vclock - vage[e][i] > vclock - vage[e][best])) { best = i; best_rank = rank; }
    }
    if (vnote[e][best] != 0xffU) v_off(e, best, vnote[e][best]);
    /* one LFO / MG for the whole chord: join the voices already sounding */
    for (unsigned i = 0; i < nv[e]; ++i)
        if (i != best && v_active(e, i)) {
            if (e == JH_JEKYLL) jv[best].lfo_phase = jv[i].lfo_phase; else hv[best].mg_phase = hv[i].mg_phase;
            break;
        }
    v_on(e, best, note, velocity);
    vnote[e][best] = (uint8_t)note; vage[e][best] = ++vclock; vcut[e] &= (uint8_t)~(1U << best);
}
TM_COLD static TM_CODE __attribute__((noinline)) void engine_note(unsigned e, unsigned note, unsigned velocity)
{
    if (nv[e] > 1U) poly_note(e, note, velocity);
    else if (velocity) v_on(e, 0, note, velocity);
    else v_off(e, 0, note);
}
/* A tied step: the new note first, then the old one released, on one voice,
 * so it slides instead of starting a second voice. */
TM_COLD static TM_CODE __attribute__((noinline)) void engine_slide(unsigned e, unsigned from, unsigned to)
{
    unsigned i = 0;
    if (nv[e] > 1U) {
        while (i < nv[e] && vnote[e][i] != from) ++i;
        if (i == nv[e]) { poly_note(e, to, 100); return; }
        vnote[e][i] = (uint8_t)to; vage[e][i] = ++vclock;
    }
    v_on(e, i, to, 100); v_off(e, i, from);
}
TM_COLD static TM_CODE __attribute__((noinline)) void all_off(unsigned mask)
{
    for (unsigned i = 0; i < VOICES; ++i) {
        if (mask & 1U) { mono101_all_off(&jv[i]); vnote[0][i] = 0xff; }
        if (mask & 2U) { mono10_all_off(&hv[i]); vnote[1][i] = 0xff; }
    }
    if (mask == 3U) for (unsigned i = 0; i < 128; ++i) routed[i] = 0;
}
TM_COLD static TM_CODE __attribute__((noinline)) void set_alloc(unsigned a)
{
    a &= 3U;
    cc[0][JH_CC_VOICES] = cc[1][JH_CC_VOICES] = (uint8_t)(a * 32U + 16U);
    if (a == alloc) return;
    all_off(3U);
    alloc = (uint8_t)a; vdirty = 3;
    for (unsigned e = 0; e < 2; ++e) {
        nv[e] = alloc_voices[a][e];
        vcut[e] = (uint8_t)(7U & ~((1U << nv[e]) - 1U));   /* tails of voices this engine no longer has */
    }
}
/* The processor is nearly out of time: fade out one voice, a released one
 * first, then the oldest. Never below the two of 1:1. */
TM_COLD static TM_CODE __attribute__((noinline)) void voice_shed(void)
{
    static uint8_t rest;
    if (rest) { --rest; return; }
    if (!alloc || !fm1_audio_hot) return;
    unsigned count = 0, be = 2, bi = 0, rank = 0;
    for (unsigned e = 0; e < 2; ++e)
        for (unsigned i = 0; i < VOICES; ++i) {
            if (!v_active(e, i)) continue;
            ++count;
            if (nv[e] < 2U) continue;
            unsigned k = vnote[e][i] == 0xffU ? 2U : 1U;
            if (k > rank || (k == rank && vclock - vage[e][i] > vclock - vage[be][bi])) { rank = k; be = e; bi = i; }
        }
    if (count < 3U || be > 1U) return;
    if (vnote[be][bi] != 0xffU) { v_off(be, bi, vnote[be][bi]); vnote[be][bi] = 0xff; }
    vcut[be] |= (uint8_t)(1U << bi);
    rest = 4;
}
TM_RARE static TM_CODE unsigned route(unsigned note)
{
    switch (status.mode) {
    case JH_MODE_JEKYLL: return 1U;
    case JH_MODE_HYDE:   return 2U;
    case JH_MODE_SPLIT:  return note < status.split ? 1U : 2U;
    default:             return 3U;
    }
}
/* ------------------------------------------------------------- note sequencer
 * One per engine, in the classic mono-synth style: a row of steps (16 by
 * default, up to 32), each a note, a rest or a note tied into the next.
 * Played at a note value of the FM-1 tempo / MIDI clock. Step entry (the
 * SEQ page, stopped) writes each key at the cursor; live recording (REC
 * while it runs) writes each key into the nearest step and plays it at
 * once; otherwise a key transposes it (KEY TR): the first note of the
 * sequence is "no transposition". Stored with the sound (jh_ui.c). */
typedef struct {
    uint8_t step[JH_NSEQ_STEPS];     /* bits 0..6 note (127 = rest), bit 7 tie to the next */
    uint8_t len, run, live, entry, keys, rate, gate, pos, cursor, sounding, xpose_on, tied, skip;
    uint8_t cnt, wait;               /* ticks into the current step; started, waiting for the grid */
    int8_t xpose;
    float left;                      /* time left of the sounding note, in steps */
} nseq_t;
static nseq_t ns[2];
/* The shared grid: 24 ticks per beat, counted exactly like the FM-1's own
 * arpeggiator (phase += BPM * 24 * frames, a tick every 44100 * 60), or the
 * MIDI clock's F8. The sequences step on it, and an arpeggiator started
 * while it is in use is put on it, so all of them stay in time. */
#define TICK 2646000U
static volatile uint16_t tempo_bpm;   /* the FM-1 tempo (jh_tempo_set) */
static volatile uint8_t clock_midi;   /* the FM-1 follows MIDI clock (jh_clock_mode) */
static const uint8_t ns_tps[JH_NSEQ_RATES] = {12, 8, 6, 4};   /* 1/8 1/8T 1/16 1/16T in ticks */
static uint32_t g_acc;
static volatile uint32_t g_ticks;
static uint8_t g_fresh, arp_set[2], arp_age[2] = {255, 255};
static volatile uint8_t arp_on[2];
TM_RARE static TM_CODE void ns_silence(unsigned e)
{
    if (ns[e].sounding < 128) engine_note(e, ns[e].sounding, 0);
    ns[e].sounding = 0xff;
}
TM_RARE static TM_CODE void ns_play(unsigned e, unsigned k, float left)
{
    nseq_t *s = &ns[e];
    if (s->sounding < 128) engine_note(e, s->sounding, 0);
    engine_note(e, k, 100);
    s->sounding = (uint8_t)k; s->tied = 0; s->left = left;
}
TM_RARE static TM_CODE void ns_trigger(unsigned e)
{
    nseq_t *s = &ns[e];
    unsigned v = s->step[s->pos], n = v & 127U, was = s->sounding;
    s->left = 0.25f * (float)((s->gate & 3U) + 1U);
    if (n == JH_NSEQ_REST) { if (!s->tied) ns_silence(e); s->tied = 0; return; }
    int k = (int)n + s->xpose;
    k = k < 0 ? 0 : k > 126 ? 126 : k;
    if (s->tied && was < 128) {                    /* legato: new note first, then release the old one */
        if ((unsigned)k != was) engine_slide(e, was, (unsigned)k);
    } else {
        if (was < 128) engine_note(e, was, 0);
        engine_note(e, (unsigned)k, 100);
    }
    s->sounding = (uint8_t)k;
    s->tied = (uint8_t)((v >> 7) & 1U);
}
TM_RARE static TM_CODE void ns_step(unsigned e, unsigned quiet)
{
    nseq_t *s = &ns[e];
    s->pos = (uint8_t)((s->pos + 1U) % s->len);
    if (s->skip) s->skip = 0;                      /* a live note already plays this step */
    else if (!quiet) ns_trigger(e);
}
/* Metronome, heard while live recording runs: a click on every beat of the
 * grid counted from the start of the sequences, accented on beat one of 4/4. */
static uint8_t met, met_hit;            /* ticks into the bar; click due: 1 beat, 2 beat one */
static float met_y1, met_y2, met_c;
static uint32_t met_left;
volatile uint8_t jh_click = 1;
static TM_CODE unsigned ns_running(unsigned e) { return ns[e].run && !ns[e].wait; }
static TM_CODE void met_start(unsigned e) { if (!ns_running(e ^ 1U)) { met = 0; met_hit = 2; } }
TM_COLD static TM_CODE __attribute__((noinline)) void met_render(int32_t *output)
{
    unsigned hit = met_hit;
    met_hit = 0;
    if (hit && jh_click && ((ns[0].run && ns[0].live) || (ns[1].run && ns[1].live))) {
        /* a decaying sine as a two-term recursion: 1.8 kHz on beat one, 1.2 kHz else */
        met_c = 0.99717f * 2.0f * (hit == 2U ? 0.967293f : 0.985420f);
        met_y1 = 0.0f; met_y2 = hit == 2U ? -0.30f * 0.253658f : -0.16f * 0.170139f;
        met_left = 20U * FRAMES;
    }
    if (!met_left) return;
    met_left -= FRAMES;
    for (unsigned i = 0; i < FRAMES; ++i) {
        float y = met_c * met_y1 - (0.99717f * 0.99717f) * met_y2;
        met_y2 = met_y1; met_y1 = y;
        int32_t v = (int32_t)(y * 8388607.0f);
        output[2 * i] += v; output[2 * i + 1] += v;
    }
}
TM_RARE static TM_CODE void g_tick(unsigned quiet)
{
    ++g_ticks;
    if (ns_running(0) || ns_running(1)) {
        if (++met >= 96U) met = 0;
        if (!quiet && met % 24U == 0U) met_hit = met ? 1U : 2U;
    }
    for (unsigned e = 0; e < 2; ++e) {
        nseq_t *s = &ns[e];
        if (arp_age[e] < 255U) ++arp_age[e];
        if (!s->run || !s->len) continue;
        unsigned tps = ns_tps[s->rate & 3U];
        if (s->wait) { if (!(g_ticks % tps)) { met_start(e); s->wait = 0; s->cnt = 0; ns_trigger(e); } }
        else if (++s->cnt >= tps) { s->cnt = 0; ns_step(e, quiet); }
    }
}
static TM_CODE unsigned arp_busy(unsigned e) { return arp_age[e] <= 2U * (24U >> (arp_set[e] & 3U)); }
static TM_CODE unsigned g_used(void) { return ns[0].run || ns[1].run || arp_busy(0) || arp_busy(1); }
TM_RARE static TM_CODE void g_origin(void) { g_ticks = 0; g_acc = 0; g_fresh = 1; }
/* An arpeggiator started in this block on a boundary of base ticks (the
 * panel held its key for the grid): move the grid there, the last few ms,
 * so this block's tick is that boundary. Running sequences move with it. */
static uint32_t clk_new, idle_blocks;
static TM_CODE TM_COLD __attribute__((noinline)) void g_snap(unsigned base)
{
    unsigned midi = clock_midi && (clk_new || idle_blocks < 200U);
    uint32_t now = g_ticks + (midi ? clk_new : 0U), acc = midi ? 0U : g_acc;   /* where this block's ticks lead */
    if (acc >= TICK) { ++now; acc -= TICK; }
    unsigned r = now % base;
    uint32_t want = now - r + (2U * (r * TICK + acc) >= base * TICK ? base : 0U) - (midi ? clk_new : 1U);
    int dt = (int)(want - g_ticks);
    g_ticks = want; g_acc = midi ? 0U : TICK;
    met = (uint8_t)((unsigned)((int)met + dt + 960) % 96U);
    for (unsigned e = 0; e < 2; ++e) {
        nseq_t *s = &ns[e];
        if (!s->run || !s->len || s->wait) continue;
        int tps = ns_tps[s->rate & 3U], c = (int)s->cnt + dt;
        while (c < 0) { c += tps; s->pos = (uint8_t)((s->pos + s->len - 1U) % s->len); s->skip = 1; }
        while (c >= tps) { c -= tps; ns_step(e, 0); }
        s->cnt = (uint8_t)c;
    }
}
/* An arpeggiator note from FM-1 track 3 / 4, heard in this block. */
static TM_CODE TM_COLD __attribute__((noinline)) void arp_onset(unsigned e)
{
    arp_age[e] = 0;
    if (!(arp_set[e] & 8U)) return;
    arp_set[e] &= 7U;                              /* it has just started */
    if (ns[0].run || ns[1].run || arp_busy(e ^ 1U)) g_snap(24U >> (arp_set[e] & 3U));
    else g_origin();                               /* the first one sets the grid */
}
TM_RARE static TM_CODE unsigned ns_base(unsigned e)
{
    for (unsigned i = 0; i < ns[e].len; ++i) if ((ns[e].step[i] & 127U) != JH_NSEQ_REST) return ns[e].step[i] & 127U;
    return 128U;                                   /* no notes */
}
/* A sequence from a stored sound (see jh_bridge.h), or the empty default:
 * 16 rests at 1/16, full gate, KEY TR on. A running sequence keeps running. */
TM_RARE static TM_CODE void ns_load(unsigned e, const uint8_t *r)
{
    nseq_t *s = &ns[e];
    ns_silence(e);
    for (unsigned i = 0; i < JH_NSEQ_STEPS; ++i) s->step[i] = JH_NSEQ_REST;
    s->len = 16; s->rate = 2; s->gate = 3; s->xpose_on = 1;
    if (r) {
        r += 1U + 39U * e;
        if (r[0] >= 1U && r[0] <= JH_NSEQ_STEPS) s->len = r[0];
        s->rate = r[1] & 3U; s->gate = (r[1] >> 2) & 3U; s->xpose_on = (r[1] >> 4) & 1U;
        for (unsigned i = 0; i < JH_NSEQ_STEPS; ++i)
            s->step[i] = (uint8_t)((r[2 + i] & 127U) | (((r[34 + i / 7U] >> (i % 7U)) & 1U) << 7));
    }
    s->xpose = 0; s->tied = 0; s->skip = 0; s->keys = 0;
    if (s->cursor >= s->len) s->cursor = 0;
    if (s->pos >= s->len) s->pos = 0;
}
/* Every key that reaches an engine goes through here. */
TM_RARE static TM_CODE void voice(unsigned e, unsigned note, unsigned velocity)
{
    nseq_t *s = &ns[e];
    if (note > 126) note = 126;
    if (s->run && s->live && s->len) {            /* live recording: nearest step, played now */
        if (!velocity) return;
        int k = (int)note - s->xpose;
        unsigned at = s->pos;
        float left = 0.25f * (float)((s->gate & 3U) + 1U);
        s->skip = 0;
        float ph = ((float)s->cnt + (float)g_acc * (1.0f / (float)TICK)) / (float)ns_tps[s->rate & 3U];
        if (ph >= 0.5f) { at = (at + 1U) % s->len; s->skip = 1; left += 1.0f - ph; }
        s->step[at] = (uint8_t)(k < 0 ? 0 : k > 126 ? 126 : k);
        ns_play(e, note, left);
        return;
    }
    if (s->run && s->len && s->xpose_on && ns_base(e) < 128U) {   /* an empty sequence lets the keys play */
        if (velocity) s->xpose = (int8_t)((int)note - (int)ns_base(e));
        return;
    }
    if (s->entry && !s->run) {                     /* step entry at the cursor */
        if (velocity) {
            if (s->keys) s->step[(s->cursor + s->len - 1U) % s->len] |= 0x80U;   /* previous key still held: tie */
            s->step[s->cursor] = (uint8_t)note;
            s->cursor = (uint8_t)((s->cursor + 1U) % s->len);
            ++s->keys;
        } else if (s->keys) --s->keys;
    }
    engine_note(e, note, velocity);
}
TM_RARE static TM_CODE void ns_command(unsigned e, unsigned cmd, unsigned v)
{
    nseq_t *s = &ns[e];
    unsigned editing = s->entry && !s->run, prev = (s->cursor + s->len - 1U) % s->len;
    switch (cmd) {
    case JH_NS_RUN:
        if (v) {   /* the grid in use: start on its next boundary; else it starts here */
            unsigned wait = g_used() && !g_fresh;
            if (!wait && !g_fresh) g_origin();
            s->pos = 0; s->cnt = 0; s->tied = 0; s->skip = 0; s->xpose = 0; s->wait = (uint8_t)wait; s->run = 1;
            if (!wait) { met_start(e); ns_trigger(e); }
        }
        else if (s->run) { s->run = 0; s->live = 0; ns_silence(e); }
        break;
    case JH_NS_LIVE:      s->live = (uint8_t)(v != 0); break;
    case JH_NS_ENTRY:     s->entry = (uint8_t)(v != 0); s->cursor = 0; s->keys = 0; break;
    case JH_NS_RATE:      s->rate = (uint8_t)(v & 3U); break;
    case JH_NS_GATE:      s->gate = (uint8_t)(v & 3U); break;
    case JH_NS_TRANSPOSE: s->xpose_on = (uint8_t)(v != 0); if (!v) s->xpose = 0; break;
    case JH_NS_KEY_ON:    voice(e, v, 100); break;
    case JH_NS_ARP:       arp_set[e] = (uint8_t)(v & 15U); break;
    case JH_NS_KEY_OFF:   voice(e, v, 0); break;
    case JH_NS_LENGTH:
        if (v >= 1U && v <= JH_NSEQ_STEPS) {
            s->len = (uint8_t)v;
            if (s->cursor >= v) s->cursor = 0;
            if (s->pos >= v) s->pos = 0;
        }
        break;
    case JH_NS_CURSOR:    if (v < s->len) s->cursor = (uint8_t)v; break;
    case JH_NS_REST:      if (editing) { s->step[s->cursor] = JH_NSEQ_REST; s->cursor = (uint8_t)((s->cursor + 1U) % s->len); } break;
    case JH_NS_TIE:       if (editing) s->step[prev] ^= 0x80U; break;
    case JH_NS_BACK:      if (editing) { s->cursor = (uint8_t)prev; s->step[prev] = JH_NSEQ_REST; } break;
    default: break;
    }
}

/* Perform-channel notes remember where they went, so a mode change or a
 * split move never leaves a hanging note. */
TM_RARE static TM_CODE void perform_note(unsigned note, unsigned velocity)
{
    if (velocity) {
        /* FM-1 track 3 (Jekyll's arpeggiator) plays Jekyll only; so does MIDI
         * on Jekyll's channel in JEKYLL / HYDE mode (selecting Hyde on the
         * panel must not move a recorded Circuit track over to Hyde) */
        unsigned mask = from_seq0 || (from_midi && status.mode < JH_MODE_SPLIT) ? 1U : route(note);
        routed[note] |= (uint8_t)mask;
        if (mask & 1U) voice(JH_JEKYLL, note, velocity);
        if (mask & 2U) voice(JH_HYDE, note, velocity);
    } else {
        unsigned mask = routed[note];
        routed[note] = 0;
        if (mask & 1U) voice(JH_JEKYLL, note, 0);
        if (mask & 2U) voice(JH_HYDE, note, 0);
    }
}

/* ------------------------------------------------------------- modes */
TM_RARE static TM_CODE void set_mode(unsigned mode)
{
    if (mode >= JH_MODES) mode = JH_MODES - 1;
    status.mode = (uint8_t)mode;
    if (mode == JH_MODE_JEKYLL) status.focus = JH_JEKYLL;
    if (mode == JH_MODE_HYDE) status.focus = JH_HYDE;
}
/* TRANSFORM: in a single mode, drink the potion (swap personality);
 * in SPLIT/LAYER, flip which engine the panel and channel-3 CCs edit. */
TM_RARE static TM_CODE void transform(void)
{
    if (status.mode == JH_MODE_JEKYLL) set_mode(JH_MODE_HYDE);
    else if (status.mode == JH_MODE_HYDE) set_mode(JH_MODE_JEKYLL);
    else status.focus = (uint8_t)(status.focus ^ 1U);
}
static TM_DATA const jh_preset_t init_scene = { "INIT", JH_MODE_JEKYLL, 60, 64, 0, 0, { 0 } };
TM_RARE static TM_CODE void load_scene(unsigned scene)
{
    if (scene >= JH_SLOTS) return;
    const jh_preset_t *p = scene < JH_SCENES ? &jh_presets[scene] : &init_scene;
    all_off(3U);
    /* A scene is a whole sound: the shared effects start from their defaults too. */
    for (unsigned c = JH_FX_ECHO_MODE; c <= JH_FX_ECHO_PINGPONG; ++c) param(0, c, jh_fx_default(c));
    for (unsigned e = 0; e < 2; ++e) {
        apply_list(e, jh_defaults[e], JH_DEFAULT_PAIRS);
        apply_list(e, jh_preset_pool + (e == JH_JEKYLL ? p->jekyll : p->hyde), JH_PRESET_PAIRS);
        update(e);
    }
    set_mode(p->mode);
    if (p->mode >= JH_MODE_SPLIT) status.focus = JH_JEKYLL;
    status.split = p->split;
    set_morph(p->morph);
    set_alloc(0);                                          /* factory scenes: two mono synths */
    status.scene = (uint8_t)scene;
    ns_load(JH_JEKYLL, NULL); ns_load(JH_HYDE, NULL);      /* factory scenes: empty sequences */
}
/* A user sound, handed over by the panel (control task writes, audio reads). */
static uint8_t sound_rec[128], seq_rec[128], seq_valid;
static volatile uint8_t sound_pending;      /* slot + 1 */
int jh_sound_busy(void) { return sound_pending != 0; }
TM_RARE int jh_sound_load(const uint8_t rec[128], const uint8_t *seq, unsigned slot)
{
    if (sound_pending || slot >= JH_SLOTS) return -1;
    for (unsigned i = 0; i < 128; ++i) { sound_rec[i] = rec[i]; seq_rec[i] = seq ? seq[i] : 0; }
    seq_valid = seq != NULL;
    JH_BARRIER();
    sound_pending = (uint8_t)(slot + 1U);
    return 0;
}
TM_RARE static TM_CODE void load_sound(void)
{
    const uint8_t *r = sound_rec;
    all_off(3U);
    for (unsigned i = 0; i < 12U; ++i) param(0, JH_FX_ECHO_MODE + i, r[5 + i] & 127U);
    unsigned at = JH_SOUND_FIRST;
    for (unsigned e = 0; e < 2; ++e) {
        apply_list(e, jh_defaults[e], JH_DEFAULT_PAIRS);
        for (unsigned i = 0; i < JH_DEFAULT_PAIRS && jh_defaults[e][2 * i] && at < 110U; ++i)
            param(e, jh_defaults[e][2 * i], r[at++] & 127U);
        update(e);
    }
    set_mode(r[2] & 3U);
    if ((r[2] & 3U) >= JH_MODE_SPLIT) status.focus = JH_JEKYLL;
    set_alloc(r[125] & 3U);
    status.split = r[3] & 127U;
    set_morph(r[4] & 127U);
    status.scene = (uint8_t)(sound_pending - 1U);
    for (unsigned e = 0; e < 2; ++e) ns_load(e, seq_valid ? seq_rec : NULL);
}

/* Circuit Tracks default MIDI template: macros 1..8 send CC 1, 2, 5, 11,
 * 12, 13, 71, 74. With CC MAP = CIRCUIT they play this instead (MIDI in
 * only; the FM-1 panel and its sequencer are unaffected):
 *   1 OSC  Jekyll: saw, +square up to 50 %, then square -> sub; Hyde: wave
 *   2 pulse width   3 sustain   4 decay
 *   5 cutoff   6 resonance
 *   7 LFO / MG -> pitch         8 echo send */
TM_RARE static TM_CODE int circuit_cc(unsigned e, unsigned c, unsigned v)
{
    switch (c) {
    case 1:
        if (e == JH_HYDE) { param(e, 15, v); break; }
        {   /* saw / saw+sub / sub + half saw+square / all three / square only */
            static const uint8_t mix[5][3] = {{127, 0, 0}, {127, 0, 127}, {64, 64, 127}, {127, 127, 127}, {0, 127, 0}};
            unsigned seg = v >= 96U ? 3U : v / 32U, x0 = seg * 32U, span = seg == 3U ? 31U : 32U, t = v - x0;
            for (unsigned m = 0; m < 3; ++m) {
                int a = mix[seg][m], b = mix[seg + 1][m];
                param(e, 16 + m, (unsigned)(a + ((b - a) * (int)t + (b >= a ? (int)span / 2 : -(int)span / 2)) / (int)span));
            }
        }
        break;
    case 2:  param(e, 21, v); break;
    case 5:  param(e, 79, v); break;
    case 11: param(e, 75, v); break;
    case 12: param(e, 74, v); break;
    case 13: param(e, 71, v); break;
    case 71: param(e, 77, v); break;
    case 74: param(e, JH_FX_SEND_ECHO, v); break;
    default: return 0;
    }
    update(e);
    return 1;
}
TM_COLD static TM_CODE __attribute__((noinline)) void handle(uint32_t event)
{
    unsigned st = event & 0xffU, d1 = (event >> 8) & 0x7fU, d2 = (event >> 16) & 0x7fU;
    if (st == 0xffU) { all_off(3U); return; }
    if (st == 0xf4U) { ns_command(d1 & 1U, d1 >> 1, d2); return; }   /* panel: note sequencer */
    unsigned type = st & 0xf0U, ch = st & 15U;
    unsigned direct = ch == JH_CHANNEL_HYDE;               /* channel 4 -> Hyde */
    unsigned solo = from_midi && status.mode < JH_MODE_SPLIT;   /* MIDI on Jekyll's channel: Jekyll (see perform_note) */
    unsigned e = direct ? JH_HYDE : solo ? JH_JEKYLL : status.focus;   /* CC/bend/wheel target */
    if (type == 0x90U && !d2) type = 0x80U;
    switch (type) {
    case 0x90U:
    case 0x80U:
        if (direct) voice(JH_HYDE, d1, type == 0x90U ? d2 : 0);
        else perform_note(d1, type == 0x90U ? d2 : 0);
        break;
    case 0xb0U:
        if (from_midi && jh_ccmap && circuit_cc(e, d1, d2)) return;
        switch (d1) {
        case JH_CC_MODE:      set_mode((unsigned)step(d2, JH_MODES)); return;
        case JH_CC_SPLIT:     status.split = (uint8_t)d2; return;
        case JH_CC_MORPH:     set_morph(d2); return;
        case JH_CC_VOICES:    set_alloc((unsigned)step(d2, JH_ALLOCS)); return;
        case JH_CC_TRANSFORM: if (d2 >= 64) transform(); return;
        case 1: {
            float w = (float)d2 * (1.0f / 127.0f);
            for (unsigned i = 0; i < VOICES; ++i) if (e == JH_JEKYLL) mono101_wheel(&jv[i], w); else mono10_wheel(&hv[i], w);
            return;
        }
        case 120: case 123:
            all_off(direct ? 2U : solo || status.mode == JH_MODE_JEKYLL ? 1U : status.mode == JH_MODE_HYDE ? 2U : 3U);
            return;
        case 121:
            for (unsigned i = 0; i < VOICES; ++i)
                if (e == JH_JEKYLL) { mono101_bend(&jv[i], 0); mono101_wheel(&jv[i], 0); }
                else { mono10_bend(&hv[i], 0); mono10_wheel(&hv[i], 0); }
            return;
        default:
            if (param(e, d1, d2)) update(e);
            return;
        }
    case 0xc0U: load_scene(from_midi ? d1 % JH_SCENES : d1 % JH_SLOTS); status.midi_pc = (uint8_t)(status.midi_pc + from_midi); break;
    case 0xe0U: {
        float bend = (float)((int)(d1 | (d2 << 7)) - 8192) * (1.0f / 8192.0f);
        /* Bend follows the notes: on the perform channel it bends whatever plays. */
        unsigned mask = direct ? 2U : solo || status.mode == JH_MODE_JEKYLL ? 1U
                      : status.mode == JH_MODE_HYDE ? 2U : 3U;
        for (unsigned i = 0; i < VOICES; ++i) {
            if (mask & 1U) mono101_bend(&jv[i], bend);
            if (mask & 2U) mono10_bend(&hv[i], bend);
        }
        break;
    }
    default: break;
    }
}

/* ------------------------------------------------------------- queues */
TM_RARE static int push(queue_t *q, const uint8_t *m, size_t n)
{
    uint32_t w = q->write;
    if (w - q->read >= QUEUE) { ++q->lost; return -1; }
    q->data[w & (QUEUE - 1U)] = m[0] | ((uint32_t)(n > 1 ? m[1] : 0) << 8) | ((uint32_t)(n > 2 ? m[2] : 0) << 16);
    JH_BARRIER();
    q->write = w + 1U;
    return 0;
}
TM_RARE static TM_CODE void drain(queue_t *q)
{
    uint32_t r = q->read, w = q->write;
    JH_BARRIER();
    while (r != w) handle(q->data[r++ & (QUEUE - 1U)]);
    JH_BARRIER();
    q->read = r;
}
TM_RARE static int ours(const uint8_t *m, size_t n)
{
    if (!m || !n || n > 3) return 0;
    unsigned type = m[0] & 0xf0U, ch = m[0] & 15U;
    return m[0] == 0xffU || (type >= 0x80U && type <= 0xe0U &&
                             (ch == JH_CHANNEL_PERFORM || ch == JH_CHANNEL_HYDE));
}
/* MIDI clock is only watched, never consumed: the stock sequencer and
 * MIDI thru still get it. Counters are written here and read by audio. */
static volatile uint32_t clk_ticks, clk_starts;
void jh_clock_mode(unsigned midi) { clock_midi = (uint8_t)(midi != 0U); }
void jh_tempo_set(unsigned bpm) { tempo_bpm = (uint16_t)(bpm > 999U ? 999U : bpm); }
TM_RARE int jh_midi_in(const uint8_t *m, size_t n)
{
    if (m && n) {
        if (m[0] == 0xf8U) { clk_ticks = clk_ticks + 1U; return 0; }
        if (m[0] == 0xfaU) { clk_starts = clk_starts + 1U; return 0; }
        if (m[0] >= 0xf8U && m[0] != 0xffU) return 0;
    }
    if (!ours(m, n)) return 0;
    unsigned type = m[0] & 0xf0U;
    if (type != 0xa0U && type != 0xd0U) (void)push(&midi_queue, m, n); /* no aftertouch target yet */
    return m[0] != 0xffU;   /* System Reset also reaches the stock instrument */
}
TM_RARE void jh_seq_note(unsigned which, unsigned note, unsigned velocity)
{
    which &= 1U;
    if (velocity) arp_on[which] = 1;
    uint8_t m[3] = {(uint8_t)((velocity ? 0x90U : 0x80U) | jh_ch[which]), (uint8_t)(note & 127U), (uint8_t)(velocity & 127U)};
    (void)push(&seq_queue[which], m, 3);
}
TM_RARE void jh_seq_reset(unsigned which)
{
    which &= 1U;
    uint8_t m[3] = {(uint8_t)(0xb0U | jh_ch[which]), 123, 0};
    (void)push(&seq_queue[which], m, 3);
}
TM_RARE int jh_nseq(unsigned engine, unsigned cmd, unsigned value)
{
    uint8_t m[3] = {0xf4, (uint8_t)(((cmd & 63U) << 1) | (engine & 1U)), (uint8_t)(value & 127U)};
    return push(&local_queue, m, 3);
}
uint32_t jh_grid_ticks(void) { return g_ticks; }
TM_RARE unsigned jh_grid_busy(unsigned engine) { return ns[0].run || ns[1].run || arp_busy((engine & 1U) ^ 1U); }
TM_RARE void jh_nseq_read(unsigned engine, struct jh_nseq_view *out)
{
    const volatile nseq_t *s = &ns[engine & 1U];
    out->len = s->len; out->run = s->run; out->live = s->live; out->entry = s->entry; out->rate = s->rate; out->gate = s->gate;
    out->pos = s->pos; out->cursor = s->cursor; out->xpose_on = s->xpose_on; out->xpose = s->xpose;
    for (unsigned i = 0; i < JH_NSEQ_STEPS; ++i) out->step[i] = s->step[i];
}
TM_RARE void jh_seq_pack(uint8_t r[128])
{
    for (unsigned i = 0; i < 128; ++i) r[i] = 0;
    r[0] = 0x53;
    for (unsigned e = 0; e < 2; ++e) {
        struct jh_nseq_view v;
        jh_nseq_read(e, &v);
        uint8_t *p = r + 1U + 39U * e;
        p[0] = v.len; p[1] = (uint8_t)((v.rate & 3U) | (v.gate & 3U) << 2 | (v.xpose_on & 1U) << 4);
        for (unsigned i = 0; i < JH_NSEQ_STEPS; ++i) {
            p[2 + i] = v.step[i] & 127U;
            if (v.step[i] & 128U) p[34 + i / 7U] |= (uint8_t)(1U << (i % 7U));
        }
    }
    r[126] = 0x51;
}
TM_RARE int jh_local_in(const uint8_t *m, size_t n)
{
    return ours(m, n) ? push(&local_queue, m, n) : -1;
}

/* ------------------------------------------------------------- audio */
static TM_CODE float meter(float level, const float *b)
{
    float peak = 0.0f;
    for (unsigned i = 0; i < FRAMES; ++i) { float a = tm_abs(b[i]); if (a > peak) peak = a; }
    return peak > level ? peak : level * 0.93f;
}

/* Full-scale fraction of the bus. 0.2812 = 0.5 x -5 dB (the old staging was 0.5). */
#define BUS_GAIN 0.2812f
#define BUS_KNEE 0.7079f                         /* -3 dBFS */
static TM_CODE inline float bus_limit(float s)
{
    float a = tm_abs(s);
    if (a <= BUS_KNEE) return s;
    float y = BUS_KNEE + (1.0f - BUS_KNEE) * tm_tanh((a - BUS_KNEE) * (1.0f / (1.0f - BUS_KNEE)));
    return s < 0.0f ? -y : y;
}

/* Song position for TEMPO-synced LFOs. With MIDI clock (24 ticks per
 * beat) the position follows the ticks and the tempo is measured from them;
 * Start (FA) puts it back on beat 1. Without clock it free-runs at the
 * FM-1's own tempo (jh_tempo_set), 120 BPM until one is known. */
static float song_beat, clk_bpm = 120.0f;
static uint32_t seen_ticks, seen_starts, base_ticks, meas_ticks, meas_frames;
TM_RARE static TM_CODE void clock_follow(void)
{
    uint32_t t = clk_ticks, st = clk_starts;
    if (st != seen_starts) {                    /* MIDI Start: running sequences restart on beat 1 */
        /* the stock arpeggiators restart too: on the next F8 with MIDI clock, at
         * once with the FM-1 tempo. Tick 0 (step 1) is that moment. */
        g_ticks = 0xffffffffU; g_acc = clock_midi ? 0U : TICK;
        for (unsigned e = 0; e < 2; ++e) if (ns[e].run && ns[e].len) { ns[e].pos = (uint8_t)(ns[e].len - 1U); ns[e].cnt = (uint8_t)(ns_tps[ns[e].rate & 3U] - 1U); ns[e].wait = 0; ns[e].skip = 0; }
        met = 95;
        seen_starts = st; base_ticks = t; song_beat = 0.0f; meas_ticks = t; meas_frames = 0; }
    float bpm = idle_blocks < 200U ? clk_bpm : tempo_bpm ? (float)tempo_bpm : 120.0f;
    song_beat += bpm * (1.0f / 60.0f) * (float)FRAMES * TM_INV_SR;
    meas_frames += FRAMES;
    clk_new = 0;
    if (t != seen_ticks) {
        clk_new = t - seen_ticks;
        if (idle_blocks >= 200U) { meas_ticks = t; meas_frames = 0; }    /* clock (re)appeared */
        seen_ticks = t; idle_blocks = 0;
        uint32_t d = t - meas_ticks;
        if (d >= 24U && meas_frames) {                                    /* one beat measured */
            float m = (float)d * (60.0f / 24.0f) * TM_SR / (float)meas_frames;
            if (m > 20.0f && m < 400.0f) clk_bpm += 0.5f * (m - clk_bpm);
            meas_ticks = t; meas_frames = 0;
        }
        float tb = (float)((t - base_ticks) % 1152U) * (1.0f / 24.0f);   /* 48-beat cycle */
        float err = tb - song_beat;
        if (err > 24.0f) err -= 48.0f; else if (err < -24.0f) err += 48.0f;
        song_beat += 0.5f * err;
    } else if (idle_blocks < 1000U) ++idle_blocks;
    if (song_beat >= 48.0f) song_beat -= 48.0f; else if (song_beat < 0.0f) song_beat += 48.0f;
    for (unsigned i = 0; i < nv[0]; ++i) mono101_tempo(&jv[i], song_beat, idle_blocks < 200U ? clk_bpm : bpm);
    jh_fx_tempo(idle_blocks < 200U ? clk_bpm : bpm);
}

/* Once per block: this block's ticks, MIDI clock or the FM-1 tempo. */
TM_RARE static TM_CODE void ns_clock(void)
{
    for (unsigned e = 0; e < 2; ++e) if (arp_on[e]) { arp_on[e] = 0; arp_onset(e); }
    unsigned n = 0;
    float d;                                       /* block length in ticks */
    if (clock_midi && (clk_new || idle_blocks < 200U)) { n = clk_new; d = (float)n; g_acc = 0; }   /* as the arpeggiator: F8 only in MIDI clock mode */
    else {
        unsigned inc = (tempo_bpm ? tempo_bpm : 120U) * 24U * FRAMES;
        while (g_acc >= TICK) { g_acc -= TICK; ++n; }   /* test, then advance: as the arpeggiator does */
        g_acc += inc;
        d = (float)inc * (1.0f / (float)TICK);
    }
    /* after a stall (saving to Flash) the clock may arrive in a burst: catch up quietly */
    for (unsigned i = 0; i < n; ++i) g_tick(i + 2U < n);
    g_fresh = 0;
    for (unsigned e = 0; e < 2; ++e) {
        nseq_t *s = &ns[e];
        if (!s->run || s->tied || s->sounding >= 128) continue;
        s->left -= d / (float)ns_tps[s->rate & 3U];
        if (s->left <= ((s->gate & 3U) == 3U ? -0.5f : 0.0f)) ns_silence(e);   /* full gate: legato into the next step */
    }
}
/* Nothing of Jekyll/Hyde runs until the panel says so (after its power-on
 * check for SAFE MODE). The host tests start at once. */
#ifdef FM1_HOST_TEST
static volatile uint8_t started = 1;
#else
static volatile uint8_t started;
#endif
void jh_start(void) { started = 1; }
/* The extra voices of an engine on top of voice 0 (already in b). A voice in
 * vcut fades out over this block and is put to rest. */
TM_COLD static TM_CODE __attribute__((noinline)) void voices_add(unsigned e, float *b)
{
    if (vcut[e] & 1U) for (unsigned i = 0; i < FRAMES; ++i) b[i] *= 1.0f - (float)(i + 1U) * (1.0f / (float)FRAMES);
    for (unsigned v = 1; v < VOICES; ++v) {
        if (!v_active(e, v)) continue;
        if (e == JH_JEKYLL) mono101_process(&jv[v], buf_v, (int)FRAMES); else mono10_process(&hv[v], buf_v, (int)FRAMES);
        if ((vcut[e] >> v) & 1U) for (unsigned i = 0; i < FRAMES; ++i) b[i] += buf_v[i] * (1.0f - (float)(i + 1U) * (1.0f / (float)FRAMES));
        else for (unsigned i = 0; i < FRAMES; ++i) b[i] += buf_v[i];
    }
    for (unsigned v = 0; v < VOICES; ++v) {
        if (!((vcut[e] >> v) & 1U)) continue;
        tm_env_t *env = e == JH_JEKYLL ? &jv[v].env : &hv[v].env;
        tm_dc_t *dc = e == JH_JEKYLL ? &jv[v].dc : &hv[v].dc;
        env->stage = TM_ENV_IDLE; env->value = 0.0f; dc->x1 = dc->y1 = 0.0f;
        if (e == JH_JEKYLL) { jv[v].active = 0; jv[v].amp = 0.0f; } else { hv[v].active = 0; hv[v].amp = 0.0f; hv[v].held_off = 0; }
    }
    vcut[e] = 0;
    float to = poly_trim[nv[e]], g = trim_now[e];
    if (g != 1.0f || to != 1.0f) {
        float d = (to - g) * (1.0f / (float)FRAMES);
        for (unsigned i = 0; i < FRAMES; ++i) { g += d; b[i] *= g; }
        trim_now[e] = to;
    }
}
/* Newest held key of an engine for the panel, and all of them for its keyboard. */
TM_COLD static TM_CODE __attribute__((noinline)) void status_notes(unsigned e)
{
    unsigned gate = 0; int note = -1; uint32_t age = 0;
    for (unsigned i = 0; i < VOICES; ++i) {
        unsigned on = i < nv[e] && (unsigned)(e == JH_JEKYLL ? jv[i].gate : hv[i].gate);
        int n = on ? (e == JH_JEKYLL ? jv[i].note : hv[i].note) : -1;
        status.chord[e][i] = (int8_t)n;
        if (on && (!gate || vage[e][i] > age)) { note = n; age = vage[e][i]; }
        gate |= on;
    }
    status.note[e] = (int8_t)note; status.gate[e] = (uint8_t)gate;
}
TM_RARE static TM_CODE void power_on(void)
{
    for (unsigned i = 0; i < VOICES; ++i) {
        mono101_init(&jv[i]); mono10_init(&hv[i]);
        jv[i].rng += i * 0x6d2b79f5U; hv[i].rng += i * 0x6d2b79f5U;   /* own noise and drift per voice */
        jv[i].phase = hv[i].phase = (float)i * 0.37f;
    }
    jh_fx_init();
    for (unsigned c = JH_FX_ECHO_MODE; c <= JH_FX_ECHO_PINGPONG; ++c)
        cc[0][c] = cc[1][c] = (uint8_t)jh_fx_default(c);
    ns[0].sounding = ns[1].sounding = 0xff;
    load_scene(0);
    status.ready = 1;
}
TM_CODE void jh_render_add(int32_t *output, unsigned frames)
{
    if (!output || frames != FRAMES || !started) return;
    if (!status.ready) power_on();
    from_midi = 1; drain(&midi_queue); from_midi = 0;
    drain(&local_queue);
    if (sound_pending) { load_sound(); JH_BARRIER(); sound_pending = 0; }
    from_seq0 = 1; drain(&seq_queue[0]); from_seq0 = 0;
    drain(&seq_queue[1]);
    voices_sync();
    clock_follow();
    ns_clock();
    met_render(output);
    voice_shed();
    status_notes(0); status_notes(1);
    status.dropped = midi_queue.lost + local_queue.lost + seq_queue[0].lost + seq_queue[1].lost;
    unsigned sounding = 0;
    for (unsigned i = 0; i < VOICES; ++i) sounding |= v_active(0, i) | v_active(1, i);
    if (!sounding) {
        vcut[0] = vcut[1] = 0;
        status.level[0] *= 0.93f; status.level[1] *= 0.93f;
        if (!fx_running) return;
        for (unsigned i = 0; i < FRAMES; ++i) buf_j[i] = buf_h[i] = 0.0f;   /* let the tails ring */
    } else {
        mono101_process(&jv[0], buf_j, (int)FRAMES);
        mono10_process(&hv[0], buf_h, (int)FRAMES);
        voices_add(0, buf_j); voices_add(1, buf_h);
    }
    /* Engine balance: at the same settings (INIT, notes 36-72) Jekyll measured
     * ~6 LU louder than Hyde (K-weighted), so Jekyll -3 dB, Hyde +3 dB. The
     * factory scenes carry a matching VOL, so they sound as before. */
    float gj = gain[JH_JEKYLL] * 0.7079f, gh = gain[JH_HYDE] * 1.4125f;
    for (unsigned i = 0; i < FRAMES; ++i) { buf_j[i] *= gj; buf_h[i] *= gh; }
    status.level[0] = meter(status.level[0], buf_j);
    status.level[1] = meter(status.level[1], buf_h);
    for (unsigned i = 0; i < FRAMES; ++i) {
        fx_e[i] = buf_j[i] * send_echo[0] + buf_h[i] * send_echo[1];
        fx_s[i] = buf_j[i] * send_spring[0] + buf_h[i] * send_spring[1];
        fx_l[i] = fx_r[i] = 0.0f;
    }
    fx_running = jh_fx_process(fx_e, fx_s, fx_l, fx_r, (int)FRAMES);
    for (unsigned i = 0; i < FRAMES; ++i) {
        /* Bus: engine 1.0 -> -11 dBFS (5 dB of headroom below the old
         * staging, room for full-resonance peaks), then a knee limiter that
         * is linear up to -3 dBFS and only rounds off what is above it. */
        float l = bus_limit(BUS_GAIN * (buf_j[i] * pan_l[0] + buf_h[i] * pan_l[1] + fx_l[i]));
        float r = bus_limit(BUS_GAIN * (buf_j[i] * pan_r[0] + buf_h[i] * pan_r[1] + fx_r[i]));
        output[2 * i] += (int32_t)(l * 8388607.0f);
        output[2 * i + 1] += (int32_t)(r * 8388607.0f);
    }
}

/* ------------------------------------------------------------- UI side */
TM_RARE void jh_status_read(struct jh_status *out)
{
    if (!out) return;
    uint8_t *d = (uint8_t *)out;
    const volatile uint8_t *s = (const volatile uint8_t *)&status;
    for (unsigned i = 0; i < sizeof *out; ++i) d[i] = s[i];
}
TM_RARE unsigned jh_scene_dump(unsigned part, uint8_t out[80])
{
    unsigned n = 0, e = (part >> 1) & 1U, first = (part & 1U) * 64U;
    out[n++] = 0xf0; out[n++] = 0x7d; out[n++] = 0x4a; out[n++] = 0x48; out[n++] = 0x01; out[n++] = (uint8_t)(part & 3U);
    if (part == 0) { out[n++] = status.mode & 3U; out[n++] = status.split & 127U; out[n++] = status.morph & 127U; }
    for (unsigned i = 0; i < 64; ++i) out[n++] = cc[e][first + i] & 127U;
    out[n++] = 0xf7;
    return n;
}
unsigned jh_cc_value(unsigned engine, unsigned c) { return engine < 2 && c < 128 ? cc[engine][c] : 0; }
const char *jh_scene_name(unsigned scene) { return scene < JH_SCENES ? jh_presets[scene].name : init_scene.name; }
