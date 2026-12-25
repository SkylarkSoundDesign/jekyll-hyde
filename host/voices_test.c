/* VOICES (1:1, 1:3, 2:2, 3:1) and the metronome, with the bridge's insides
 * in view. Prints one line per check; returns the number that failed. */
#include "../app/jekyllhyde/jh_bridge.c"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
volatile uint8_t fm1_audio_hot;
static int fails;
static int32_t out[256];
static double peak; static unsigned bad;
static FILE *wav; static uint32_t wav_n;
static void check(int ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); fails += !ok; }
static void blocks(unsigned n)
{
    while (n--) {
        memset(out, 0, sizeof out);
        jh_render_add(out, 128);
        for (unsigned i = 0; i < 256; ++i) {
            double v = out[i] / 8388608.0; if (v < 0) v = -v;
            if (v > peak) peak = v;
            if (v > 1.0) ++bad;
            int16_t s = (int16_t)(out[i] / 256);
            if (wav) { fwrite(&s, 2, 1, wav); wav_n += 2; }
        }
        for (unsigned i = 0; i < 128; ++i) if (!isfinite(buf_j[i]) || !isfinite(buf_h[i])) ++bad;
    }
}
static void m(unsigned a, unsigned b, unsigned c) { uint8_t x[3] = {(uint8_t)a, (uint8_t)b, (uint8_t)c}; jh_local_in(x, 3); }
static void on(unsigned n) { m(0x92, n, 100); }
static void off(unsigned n) { m(0x82, n, 0); }
static unsigned act(unsigned e) { return v_active(e, 0) + v_active(e, 1) + v_active(e, 2); }
static unsigned held(unsigned e) { unsigned k = 0; for (unsigned i = 0; i < 3; ++i) k += status.chord[e][i] >= 0; return k; }
static void wav_begin(const char *dir, const char *name)
{
    char p[512]; snprintf(p, sizeof p, "%s/%s.wav", dir, name);
    wav = fopen(p, "wb"); wav_n = 0;
    if (wav) for (int i = 0; i < 44; ++i) fputc(0, wav);
}
static void wav_end(void)
{
    uint32_t h[11] = {0x46464952, wav_n + 36, 0x45564157, 0x20746d66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, wav_n};
    if (!wav) return;
    fseek(wav, 0, SEEK_SET); fwrite(h, 4, 11, wav); fclose(wav); wav = NULL;
}
int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    static const unsigned want[4][2] = {{1, 1}, {1, 3}, {2, 2}, {3, 1}}, chord[4] = {48, 55, 60, 64};
    static const char *const nm[4] = {"1:1", "1:3", "2:2", "3:1"};
    char t[160];
    blocks(1);
    /* chords in LAYER, every allocation */
    for (unsigned a = 0; a < 4; ++a) {
        m(0xc2, 25, 0); m(0xb2, JH_CC_MODE, 112); m(0xb2, JH_CC_VOICES, a * 32 + 16); blocks(2);
        for (unsigned i = 0; i < 4; ++i) { on(chord[i]); blocks(4); }
        snprintf(t, sizeof t, "%s: four keys -> Jekyll %u, Hyde %u voices", nm[a], act(0), act(1));
        check(act(0) == want[a][0] && act(1) == want[a][1] && held(0) == want[a][0] && held(1) == want[a][1], t);
        if (a == 3) { int d = 0; for (unsigned i = 1; i < 3; ++i) d |= fabsf(jv[i].lfo_phase - jv[0].lfo_phase) > 0.002f; check(!d, "3:1: one LFO phase for the chord"); }
        clock_t c0 = clock(); blocks(4000); double us = (double)(clock() - c0) / CLOCKS_PER_SEC * 1e6 / 4000;
        for (unsigned i = 0; i < 4; ++i) off(chord[i]);
        blocks(4000);
        snprintf(t, sizeof t, "%s: silent after release (%.1f us per block while held)", nm[a], us);
        check(!act(0) && !act(1), t);
    }
    /* a stolen key's release leaves the others alone */
    m(0xb2, JH_CC_MODE, 16); m(0xb2, JH_CC_VOICES, 112); blocks(2);
    for (unsigned i = 0; i < 4; ++i) { on(chord[i]); blocks(2); }
    off(chord[0]); blocks(2); check(held(0) == 3, "3:1: releasing a key that lost its voice");
    off(chord[1]); blocks(2); check(held(0) == 2, "3:1: releasing one key of a chord");
    m(0xb2, 74, 33); blocks(2);
    check(jv[1].params.cutoff == jv[0].params.cutoff && jv[2].cutoff_oct == jv[0].cutoff_oct, "CUTOFF reaches every voice");
    /* processor nearly full: down to two voices, not below */
    m(0xb2, JH_CC_MODE, 112); m(0xb2, JH_CC_VOICES, 80); blocks(2);
    for (unsigned i = 0; i < 4; ++i) on(chord[i]);
    blocks(4); fm1_audio_hot = 1; blocks(1); unsigned first = act(0) + act(1); blocks(60);
    snprintf(t, sizeof t, "load guard: 4 -> %u -> %u voices", first, act(0) + act(1));
    check(first == 3 && act(0) + act(1) == 2, t);
    fm1_audio_hot = 0; for (unsigned i = 0; i < 4; ++i) off(chord[i]);
    blocks(1000);
    /* switching while a chord rings: no jump in the output */
    m(0xb2, JH_CC_VOICES, 48); blocks(2); for (unsigned i = 0; i < 4; ++i) on(chord[i]); blocks(100);
    m(0xb2, JH_CC_VOICES, 112); blocks(1); check(act(1) <= 1 && !vcut[0] && !vcut[1], "1:3 -> 3:1 while sounding: old voices gone after one block");
    blocks(1000);
    /* a tied step slides on one voice */
    m(0xb2, JH_CC_VOICES, 112); m(0xb2, JH_CC_MODE, 16); blocks(1000);
    jh_nseq(0, JH_NS_LENGTH, 2); jh_nseq(0, JH_NS_ENTRY, 1); jh_nseq(0, JH_NS_KEY_ON, 48); jh_nseq(0, JH_NS_KEY_OFF, 48); jh_nseq(0, JH_NS_TIE, 0);
    jh_nseq(0, JH_NS_KEY_ON, 55); jh_nseq(0, JH_NS_KEY_OFF, 55); jh_nseq(0, JH_NS_ENTRY, 0); blocks(4000);
    jh_nseq(0, JH_NS_RUN, 1); blocks(1); int v0 = vnote[0][0] == 48 ? 0 : vnote[0][1] == 48 ? 1 : 2; blocks(50);
    check(vnote[0][v0] == 55 && held(0) == 1, "3:1: a tied step slides on its own voice");
    jh_nseq(0, JH_NS_RUN, 0); blocks(500);
    /* stored with the sound; older sounds and factory scenes are 1:1 */
    {
        uint8_t r[128] = {0x4a}; r[125] = 2;
        jh_sound_load(r, NULL, 5); blocks(1); check(alloc == 2 && jh_cc_value(0, JH_CC_VOICES) >> 5 == 2, "a sound saved with 2:2 loads as 2:2");
        r[125] = 0; jh_sound_load(r, NULL, 5); blocks(1); check(alloc == 0 && nv[0] == 1 && nv[1] == 1, "an older sound loads as 1:1");
        r[125] = 1; jh_sound_load(r, NULL, 5); blocks(1); m(0xc2, 3, 0); blocks(1); check(alloc == 0, "a factory scene is 1:1");
    }
    /* random playing with everything moving */
    srand(7); peak = 0; bad = 0; jh_click = 0;      /* the click is added after the limiter */
    unsigned most = 0;
    for (unsigned i = 0; i < 60000; ++i) {
        unsigned x = (unsigned)rand() % 100, n = 30 + (unsigned)rand() % 60;
        if (x < 30) on(n); else if (x < 60) off(n);
        else if (x < 61) m(0xb2, JH_CC_VOICES, (unsigned)rand() % 128);
        else if (x < 62) m(0xb2, JH_CC_MODE, (unsigned)rand() % 128);
        else if (x < 70) { unsigned c = 5 + (unsigned)rand() % 90; if (c != 7) m(0xb2 + (x & 1U), c, (unsigned)rand() % 128); }
        else if (x < 71) m(0xe2, 0, (unsigned)rand() % 128);
        else if (x < 72) jh_nseq((unsigned)rand() & 1U, 1 + (unsigned)rand() % 13, (unsigned)rand() % 32);
        blocks(1);
        if (act(0) + act(1) > most) most = act(0) + act(1);
    }
    snprintf(t, sizeof t, "random: peak %.2f, %u bad samples, at most %u voices", peak, bad, most);
    check(!bad && most <= 4, t);
    jh_nseq(0, JH_NS_RUN, 0); jh_nseq(1, JH_NS_RUN, 0); jh_nseq(0, JH_NS_ENTRY, 0); jh_nseq(1, JH_NS_ENTRY, 0);
    m(0xc2, 25, 0); blocks(8000); check(!act(0) && !act(1), "random: silent afterwards");
    jh_click = 1;
    /* metronome: 120 BPM, a beat is 172.27 blocks */
    jh_tempo_set(120);
    for (unsigned pass = 0; pass < 4; ++pass) {
        static const char *const what[4] = {"armed, then PLAY", "PLAY, then REC in the middle", "MIDI clock and Start", "REC off"};
        unsigned clicks = 0, accents = 0, firstb = 0, last = 0, even = 1, wrong = 0;
        jh_clock_mode(pass == 2);
        if (pass != 1 && pass != 3) { jh_nseq(0, JH_NS_LIVE, 1); jh_nseq(1, JH_NS_LIVE, 1); }
        jh_nseq(0, JH_NS_RUN, 1); jh_nseq(1, JH_NS_RUN, 1);
        double clk = 0; uint8_t f8 = 0xf8, fa = 0xfa;
        if (pass == 2) jh_midi_in(&fa, 1);
        for (unsigned b = 0; b < 1400; ++b) {
            if (pass == 1 && b == 300) { jh_nseq(0, JH_NS_LIVE, 1); jh_nseq(1, JH_NS_LIVE, 1); }
            if (pass == 2) for (clk += 128.0 * 48 / 44100; clk >= 1; clk -= 1) jh_midi_in(&f8, 1);
            blocks(1);
            if (met_left == 19U * FRAMES && !(pass == 2 && b < 5)) {   /* Start restarts the bar */
                unsigned acc = met_c < 1.94f;
                if (!clicks) firstb = b; else if (b - last < 171 || b - last > 174) even = 0;
                unsigned beat = (unsigned)((double)(b + (pass == 2 ? 0 : 1)) / 172.27 + 0.1);
                if (acc != (beat % 4 == 0)) ++wrong;
                last = b; ++clicks; accents += acc;
            }
        }
        jh_nseq(0, JH_NS_RUN, 0); jh_nseq(1, JH_NS_RUN, 0); blocks(300);
        snprintf(t, sizeof t, "click, %s: %u clicks, %u accented, first at block %u, %s, %u misplaced accents", what[pass], clicks, accents, firstb, even ? "even" : "uneven", wrong);
        check(pass == 3 ? !clicks : even && !wrong && clicks >= 6 && accents >= 1, t);
    }
    jh_clock_mode(0); blocks(300);
    /* to listen to */
    for (unsigned a = 1; a < 4; ++a) {
        static const unsigned prog[4][4] = {{36, 60, 63, 67}, {32, 60, 63, 68}, {39, 58, 63, 67}, {34, 58, 62, 65}};
        char n[32]; snprintf(n, sizeof n, "voices_%c_%c", nm[a][0], nm[a][2]);
        m(0xc2, 0, 0); m(0xb2, JH_CC_VOICES, a * 32 + 16); m(0xb2, JH_CC_MODE, 80); m(0xb2, JH_CC_SPLIT, a == 1 ? 50 : 61); m(0xb2, JH_CC_MORPH, 64);
        if (a == 3) m(0xb2, JH_CC_MODE, 16);
        blocks(1); peak = 0; wav_begin(dir, n);
        for (unsigned i = 0; i < 8; ++i) { const unsigned *p = prog[i & 3]; for (unsigned k = a == 3; k < 4; ++k) on(p[k]); blocks(300); for (unsigned k = 0; k < 4; ++k) off(p[k]); blocks(40); }
        blocks(400); wav_end();
        printf("      %s.wav, peak %.1f dBFS\n", n, 20 * log10(peak));
    }
    m(0xc2, 0, 0); m(0xb2, JH_CC_MODE, 16); blocks(1);
    wav_begin(dir, "metronome");
    jh_nseq(0, JH_NS_LIVE, 1); jh_nseq(0, JH_NS_RUN, 1); blocks(700);
    static const unsigned line[4] = {36, 48, 39, 43};
    for (unsigned i = 0; i < 8; ++i) { jh_nseq(0, JH_NS_KEY_ON, line[i & 3]); jh_nseq(0, JH_NS_KEY_OFF, line[i & 3]); blocks(86); }
    blocks(700); jh_nseq(0, JH_NS_RUN, 0); blocks(300); wav_end();
    printf("%d failed\n", fails);
    return fails;
}
