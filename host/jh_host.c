/* Host test for JEKYLL/HYDE. Uses the exact FM1 entry points:
 *   jh_midi_in()     (what midi_router.c calls)
 *   jh_render_add()  (what audio_output.c calls, 128 stereo Q23 frames)
 *   jh_ui_draw_band  (what the panel UI paints)
 * Outputs demo WAVs, screen previews (PPM; the Makefile converts to PNG),
 * a CC fuzz run and render timing.
 *
 *   make -C host run
 */
#include "../app/jekyllhyde/jh_bridge.h"
#include "../app/jekyllhyde/jh_ui.h"
#include "../app/jekyllhyde/jh_fx.h"
#include "../app/jekyllhyde/jh_presets.h"
#include "instrument.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- stubs for the FM1 SDK calls the UI makes ---- */
void fm1_led_set(unsigned key, int on) { (void)key; (void)on; }
int fm1_screen_blit(unsigned x, unsigned y, unsigned w, unsigned h, const uint16_t *p, size_t n)
{ (void)x; (void)y; (void)w; (void)h; (void)p; (void)n; return 0; }
int fm1_screen_pending(void) { return 0; }
uint32_t fm1_millis(void) { return 0; }
void jh_ui_host_toast(const char *s);

#define SR 44100
#define BLOCK 128
enum { A = 2, B = 3 };   /* zero-based MIDI channels 3 and 4 */

typedef struct { FILE *f; unsigned frames; } wav_t;
static void put32(FILE *f, uint32_t v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); fputc((int)((v >> 16) & 255), f); fputc((int)(v >> 24), f); }
static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }
static int wav_open(wav_t *w, const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    w->f = fopen(path, "wb"); w->frames = 0;
    if (!w->f) { perror(path); return -1; }
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, w->f);
    put32(w->f, 16); put16(w->f, 1); put16(w->f, 2); put32(w->f, SR); put32(w->f, SR * 4); put16(w->f, 4); put16(w->f, 16);
    fwrite("data\0\0\0\0", 1, 8, w->f);
    return 0;
}
static void wav_close(wav_t *w)
{
    fseek(w->f, 4, SEEK_SET); put32(w->f, 36 + w->frames * 4);
    fseek(w->f, 40, SEEK_SET); put32(w->f, w->frames * 4);
    fclose(w->f);
}

static double peak, render_ns, worst_ns;
static unsigned blocks, clipped, bad;
static void midi(unsigned status, unsigned a, unsigned b)
{
    uint8_t m[3] = {(uint8_t)status, (uint8_t)a, (uint8_t)b};
    jh_midi_in(m, (status & 0xf0) == 0xc0 ? 2 : 3);
}
static void render(wav_t *w, unsigned count)
{
    int32_t out[BLOCK * 2];
    while (count) {
        memset(out, 0, sizeof out);
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        jh_render_add(out, BLOCK);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double ns = (double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec);
        render_ns += ns; if (ns > worst_ns) worst_ns = ns; ++blocks;
        for (unsigned i = 0; i < BLOCK * 2; ++i) {
            double x = out[i] / 8388608.0;
            if (x != x) { ++bad; x = 0; }
            if (fabs(x) > peak) peak = fabs(x);
            if (x > 1) { x = 1; ++clipped; } else if (x < -1) { x = -1; ++clipped; }
            if (w) put16(w->f, (unsigned)(int16_t)lrint(x * 32767));
        }
        if (w) w->frames += BLOCK;
        count = count > BLOCK ? count - BLOCK : 0;
    }
}
#define S16 5512   /* one sixteenth at 120 BPM */
static void note(wav_t *w, unsigned ch, unsigned n, unsigned len16)
{
    midi(0x90 | ch, n, 100);
    render(w, len16 * S16 * 3 / 5);
    midi(0x80 | ch, n, 0);
    render(w, len16 * S16 - len16 * S16 * 3 / 5);
}

static void demos(const char *dir)
{
    wav_t w;
    /* 1: POLITE ACID on Jekyll with slides and a cutoff sweep */
    if (wav_open(&w, dir, "1_jekyll_polite_acid.wav")) return;
    midi(0xc0 | A, 2, 0);
    static const unsigned line[16] = {36, 36, 48, 36, 39, 36, 46, 48, 36, 36, 51, 36, 43, 41, 39, 36};
    for (int bar = 0; bar < 4; ++bar)
        for (int i = 0; i < 16; ++i) {
            midi(0xb0 | A, 74, (unsigned)(20 + (bar * 16 + i) * 80 / 64));
            if (i == 3 || i == 9 || i == 13) {          /* overlapping notes = slide */
                midi(0x90 | A, line[i], 100); render(&w, S16);
                midi(0x90 | A, line[i + 1], 100); midi(0x80 | A, line[i], 0);
                render(&w, S16 * 3 / 5); midi(0x80 | A, line[i + 1], 0); render(&w, S16 * 2 / 5);
                ++i;
            } else note(&w, A, line[i], 1);
        }
    render(&w, SR / 2); wav_close(&w);

    /* 2: MR. SCREAM on Hyde, resonance swept into the diode */
    if (wav_open(&w, dir, "2_hyde_mr_scream.wav")) return;
    midi(0xc0 | B, 1, 0);
    static const unsigned lead[8] = {57, 60, 64, 67, 69, 67, 64, 62};
    for (int rep = 0; rep < 4; ++rep)
        for (int i = 0; i < 8; ++i) {
            midi(0xb0 | B, 71, (unsigned)(50 + (rep * 8 + i) * 77 / 31));
            note(&w, B, lead[i], 2);
        }
    render(&w, SR / 2); wav_close(&w);

    /* 3: SPLIT PERSONALITY played from one channel: bass below C4, lead above */
    if (wav_open(&w, dir, "3_split_personality.wav")) return;
    midi(0xc0 | A, 4, 0);
    midi(0xb0 | A, 10, 50); midi(0xb0 | B, 10, 80);
    static const unsigned top[4] = {69, 72, 76, 74}, bass[4] = {33, 33, 41, 43};
    for (int bar = 0; bar < 4; ++bar) {
        midi(0x90 | A, top[bar], 100);
        for (int i = 0; i < 8; ++i) note(&w, A, bass[bar] + ((i & 3) == 3 ? 12 : 0), 2);
        midi(0x80 | A, top[bar], 0);
    }
    render(&w, SR / 2); wav_close(&w);

    /* 4: THE TRANSFORMATION: LAYER, morph swept Jekyll -> Hyde */
    if (wav_open(&w, dir, "4_the_transformation.wav")) return;
    midi(0xc0 | A, 11, 0);
    static const unsigned mel[8] = {48, 55, 58, 60, 63, 60, 58, 55};
    for (int rep = 0; rep < 4; ++rep)
        for (int i = 0; i < 8; ++i) {
            midi(0xb0 | A, 104, (unsigned)(16 + (rep * 8 + i) * 111 / 31));
            note(&w, A, mel[i], 2);
        }
    render(&w, SR / 2); wav_close(&w);

    /* 5: Jekyll filter FM: TOKYO RIOT (sub-driven FM), FM depth sweep */
    if (wav_open(&w, dir, "5_jekyll_filter_fm.wav")) return;
    midi(0xc0 | A, 0, 0);                                  /* DR. BASS = Jekyll mode */
    midi(0xb0 | A, 18, 0); midi(0xb0 | A, 16, 110); midi(0xb0 | A, 71, 90);
    midi(0xb0 | A, 74, 50); midi(0xb0 | A, 79, 110); midi(0xb0 | A, 23, 96); /* FM source SUB */
    for (int i = 0; i < 16; ++i) {
        midi(0xb0 | A, 22, (unsigned)(i * 127 / 15));
        note(&w, A, (i & 4) ? 43 : 36, 2);
    }
    render(&w, SR / 2); wav_close(&w);

    /* 6: Hyde TEETH, pre vs post */
    if (wav_open(&w, dir, "6_hyde_teeth_pre_post.wav")) return;
    midi(0xc0 | A, 1, 0);                                  /* MR. SCREAM = Hyde mode */
    for (int pos = 0; pos < 2; ++pos) {
        midi(0xb0 | B, 23, pos ? 96 : 32);
        for (int i = 0; i < 8; ++i) {
            midi(0xb0 | B, 28, (unsigned)(i * 127 / 7));
            note(&w, A, 45 + (i & 1) * 7, 2);
        }
    }
    render(&w, SR / 2); wav_close(&w);
}

/* ---- low register and short, fast sounds (125 BPM) ---- */
#define T16 5292
#define T32 2646
static void hit(wav_t *w, unsigned ch, unsigned n, unsigned vel, unsigned gate, unsigned total)
{
    midi(0x90 | ch, n, vel); render(w, gate);
    midi(0x80 | ch, n, 0);   render(w, total - gate);
}
static void cc(unsigned ch, unsigned c, unsigned v) { midi(0xb0 | ch, c, v); }

static void demos_low_short(const char *dir)
{
    wav_t w;
    /* 7: Jekyll deep sub bass, E1..A1 region, short gated 16ths + ghost 32nds */
    if (wav_open(&w, dir, "7_jekyll_low_sub_bass.wav")) return;
    midi(0xc0 | A, 0, 0);                                   /* DR. BASS */
    cc(A, 19, 21);                                          /* sub -1 oct: 20-55 Hz */
    cc(A, 75, 10); cc(A, 79, 30); cc(A, 72, 6); cc(A, 71, 30); cc(A, 24, 64);  /* keep the preset's open cutoff */
    static const unsigned low[16] = {28, 0, 28, 40, 0, 28, 31, 0, 33, 0, 33, 45, 0, 31, 28, 26};
    for (int bar = 0; bar < 4; ++bar)
        for (int i = 0; i < 16; ++i) {
            if (!low[i]) { hit(&w, A, 28, 50, T32 / 2, T16); continue; }     /* ghost blip */
            hit(&w, A, low[i], 120, T16 / 2, T16);
        }
    render(&w, SR / 2); wav_close(&w);

    /* 8: Hyde 16' growl: very low notes, fast decay, GRIT + post TEETH */
    if (wav_open(&w, dir, "8_hyde_low_growl.wav")) return;
    midi(0xc0 | A, 1, 0);                                   /* MR. SCREAM = HYDE mode */
    cc(B, 14, 48); cc(B, 74, 38); cc(B, 71, 80); cc(B, 24, 75); cc(B, 75, 50); cc(B, 79, 0);
    cc(B, 72, 35); cc(B, 73, 0); cc(B, 28, 50); cc(B, 23, 96);
    static const unsigned growl[8] = {36, 36, 39, 36, 41, 36, 34, 36};  /* 16': C1 = 33 Hz */
    for (int bar = 0; bar < 4; ++bar)
        for (int i = 0; i < 8; ++i) {
            hit(&w, B, growl[i], 120, T16 / 2, T16);
            hit(&w, B, growl[i] + ((i & 1) ? 12 : 0), 90, T32 / 2, T16);
        }
    render(&w, SR / 2); wav_close(&w);

    /* 9: fast 32nd-note plucks: Jekyll acid blips (ch 3) against Hyde zaps (ch 4) */
    if (wav_open(&w, dir, "9_fast_plucks_and_zaps.wav")) return;
    midi(0xc0 | A, 2, 0);                                   /* POLITE ACID, JEKYLL mode */
    cc(A, 75, 7); cc(A, 72, 5); cc(A, 74, 37); cc(A, 71, 95); cc(A, 24, 101);
    cc(B, 15, 16); cc(B, 78, 120); cc(B, 75, 40); cc(B, 79, 0); cc(B, 72, 25); cc(B, 74, 70); cc(B, 71, 60);
    static const unsigned arp[8] = {33, 45, 40, 45, 36, 48, 43, 48};
    for (int bar = 0; bar < 4; ++bar)
        for (int i = 0; i < 32; ++i) {
            if (i % 8 == 6) midi(0x90 | B, 72 + (unsigned)(bar & 1) * 7, 110);
            midi(0x90 | A, arp[i & 7], 110); render(&w, T32 / 2);
            midi(0x80 | A, arp[i & 7], 0);
            if (i % 8 == 6) midi(0x80 | B, 72 + (unsigned)(bar & 1) * 7, 0);
            render(&w, T32 - T32 / 2);
        }
    render(&w, SR / 2); wav_close(&w);

    /* 10: drums from synths: Hyde kick/tom (EG->pitch), Jekyll noise hats and snare */
    if (wav_open(&w, dir, "10_synth_drums.wav")) return;
    midi(0xc0 | A, 0, 0);                                   /* JEKYLL mode: ch3 Jekyll, ch4 Hyde */
    /* Hyde kick: triangle, 32', big EG->pitch, short decay, no sustain */
    cc(B, 15, 16); cc(B, 14, 16); cc(B, 78, 127); cc(B, 75, 45); cc(B, 79, 0); cc(B, 72, 40);
    cc(B, 73, 0); cc(B, 74, 90); cc(B, 71, 20); cc(B, 24, 0); cc(B, 27, 70); cc(B, 17, 0);
    /* Jekyll hats: noise only, bright, very short */
    cc(A, 16, 0); cc(A, 17, 0); cc(A, 18, 0); cc(A, 20, 127); cc(A, 74, 116); cc(A, 71, 40);
    cc(A, 24, 0); cc(A, 26, 0); cc(A, 73, 0); cc(A, 79, 0); cc(A, 75, 3); cc(A, 72, 5);
    for (int bar = 0; bar < 4; ++bar)
        for (int i = 0; i < 16; ++i) {
            int kick = (i % 4 == 0) || (bar & 1 && i == 14);
            int snare = i == 4 || i == 12;
            if (kick) midi(0x90 | B, 52, 127);                /* 32': ends at 41 Hz */
            if (snare) { cc(A, 75, 8); cc(A, 74, 88); }    /* longer, darker noise burst = snare */
            midi(0x90 | A, 84, i % 2 ? 70 : 110);
            render(&w, T32 / 2);
            midi(0x80 | A, 84, 0);
            if (kick) midi(0x80 | B, 52, 0);
            if (snare) { cc(A, 75, 3); cc(A, 74, 116); }
            render(&w, T16 - T32 / 2);
        }
    render(&w, SR / 2); wav_close(&w);
}

static void fuzz(void)
{
    static const unsigned ccs[] = {1, 5, 7, 10, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
                                   65, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 85, 86, 87, 102, 103, 104, 105};
    srand(1);
    for (unsigned round = 0; round < 400; ++round) {
        unsigned ch = 2 + (round & 1);
        midi(0xc0 | ch, (unsigned)rand() % 12, 0);
        midi(0x90 | ch, 12 + (unsigned)rand() % 100, 1 + (unsigned)rand() % 127);
        for (unsigned k = 0; k < 40; ++k) {
            unsigned cc = ccs[(unsigned)rand() % (sizeof ccs / sizeof ccs[0])];
            unsigned v = (rand() & 1) ? ((rand() & 1) ? 127 : 0) : (unsigned)rand() % 128;
            midi(0xb0 | ch, cc, v);
            if (rand() % 5 == 0) midi(0xe0 | ch, (unsigned)rand() & 127, (unsigned)rand() & 127);
            if (rand() % 7 == 0) midi(0x90 | ch, (unsigned)rand() % 128, 100);
            if (rand() % 9 == 0) midi(0x80 | ch, (unsigned)rand() % 128, 0);
            render(NULL, BLOCK);
        }
        midi(0xb0 | ch, 123, 0);
        render(NULL, BLOCK * 4);
    }
}

/* ---- screen previews ---- */
static void shot(const char *dir, const char *name)
{
    static uint16_t fb[240 * 240];
    for (unsigned y = 0; y < 240; y += 8) jh_ui_draw_band(fb + y * 240, y, 8);
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n480 480\n255\n");                     /* 2x for legibility */
    for (unsigned y = 0; y < 480; ++y)
        for (unsigned x = 0; x < 480; ++x) {
            uint16_t p = fb[(y / 2) * 240 + x / 2];
            unsigned r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
            fputc((int)(r * 255 / 31), f); fputc((int)(g * 255 / 63), f); fputc((int)(b * 255 / 31), f);
        }
    fclose(f);
}
static void screens(const char *dir)
{
    /* power-on intro: key frames, plus every 40 ms frame raw for the GIF preview */
    {
        static const unsigned at[5] = {300, 1000, 1540, 2400, 3500};
        static const char *const nm[5] = {"screen_0a_intro_jekyll", "screen_0b_intro_hyde", "screen_0c_intro_flash",
                                          "screen_0d_intro_skylark", "screen_0e_intro_end"};
        for (int i = 0; i < 5; ++i) { jh_ui_host_view(JH_VIEW_INTRO, 0, at[i]); shot(dir, nm[i]); }
        char path[512];
        snprintf(path, sizeof path, "%s/intro_frames.rgb565", dir);
        FILE *rf = fopen(path, "wb");
        static uint16_t fb[240 * 240];
        for (unsigned ms = 0; ms <= 3600; ms += 40) {
            jh_ui_host_view(JH_VIEW_INTRO, 0, ms);
            for (unsigned y = 0; y < 240; y += 8) jh_ui_draw_band(fb + y * 240, y, 8);
            if (rf) fwrite(fb, sizeof fb, 1, rf);
        }
        if (rf) fclose(rf);
    }
    /* Sequencer / arpeggiator / global pages (fake pattern from fm1_stub.c) */
    jh_ui_host_view(JH_VIEW_ARP, 0, 0); shot(dir, "screen_1b_arp");
    jh_ui_host_view(JH_VIEW_GLOBAL, 0, 0); shot(dir, "screen_1c_global");
    jh_nseq(1, JH_NS_ENTRY, 1);                                        /* a Hyde riff, step entry */
    { static const uint8_t r[] = {40, 52, 43, 0, 40, 47, 50, 52, 55, 0, 52, 50};
      for (unsigned i = 0; i < sizeof r; ++i) { if (r[i]) { jh_nseq(1, JH_NS_KEY_ON, r[i]); jh_nseq(1, JH_NS_KEY_OFF, r[i]); } else jh_nseq(1, JH_NS_REST, 0); } }
    render(NULL, BLOCK);
    jh_ui_host_view(JH_VIEW_SEQ, 1, 0); shot(dir, "screen_1a_seq_entry");
    jh_nseq(1, JH_NS_ENTRY, 0); jh_nseq(1, JH_NS_RUN, 1); render(NULL, BLOCK * 200);
    jh_ui_host_view(JH_VIEW_SEQ, 1, 0); shot(dir, "screen_1d_seq_run");
    jh_nseq(1, JH_NS_RUN, 0); render(NULL, BLOCK * 300);
    midi(0xc0 | A, 0, 0); render(NULL, BLOCK);                        /* back to empty sequences */
    /* SEND SCENE round trip: scene 4, a few tweaks, dump the four parts */
    {
        extern uint8_t stub_usb[512];
        extern unsigned stub_usb_len;
        midi(0xc0 | A, 3, 0); cc(A, 74, 33); cc(B, 71, 99); cc(A, 109, 120); render(NULL, BLOCK * 2);
        uint8_t m[80];
        stub_usb_len = 0;
        for (unsigned part = 0; part < 4; ++part) { unsigned n = jh_scene_dump(part, m); fm1_midi_send_port(FM1_MIDI_USB, m, n); }
        char path[512]; snprintf(path, sizeof path, "%s/scene_test.txt", dir);
        FILE *f = fopen(path, "w");
        if (f) {                                      /* what the receiver page prints */
            fprintf(f, "TEST TOKYO|JHSCENE1 ");
            unsigned at = 0;
            for (unsigned part = 0; part < 4; ++part) {
                unsigned n = part ? 72U : 75U, start = at + 6U;
                for (unsigned i = start; i < at + n - 1U; ++i) fprintf(f, "%02x", stub_usb[i]);
                at += n;
            }
            fprintf(f, "\n");
            fclose(f);
        }
        printf("scene dump: %u bytes -> %s\n", stub_usb_len, path);
    }
    /* MIDI on Jekyll's channel stays on Jekyll in HYDE mode (a Circuit track recorded with Jekyll) */
    {
        struct jh_status s0;
        midi(0xb0 | A, 102, 48); render(NULL, BLOCK);                      /* mode HYDE */
        midi(0x90 | A, 60, 100); midi(0x90 | B, 67, 100); render(NULL, BLOCK * 4); jh_status_read(&s0);
        printf("midi in HYDE mode: Jekyll channel -> jekyll %d hyde %d (want 60 67), mode %u\n", s0.note[0], s0.note[1], s0.mode);
        midi(0x80 | A, 60, 0); midi(0x80 | B, 67, 0);
        midi(0xb0 | A, 102, 112); render(NULL, BLOCK);                     /* LAYER: as before */
        midi(0x90 | A, 62, 100); render(NULL, BLOCK * 4); jh_status_read(&s0);
        printf("midi in LAYER mode: Jekyll channel -> jekyll %d hyde %d (want 62 62)\n", s0.note[0], s0.note[1]);
        midi(0x80 | A, 62, 0); midi(0xb0 | A, 102, 16); render(NULL, BLOCK * 8);
    }
    /* Sequencer: step entry C3, D#3, G3 tied to D#3, a rest; play at 1/16, transpose +5 */
    {
        struct jh_status s0; struct jh_nseq_view nv;
        midi(0xb0 | A, 102, 16); render(NULL, BLOCK);                      /* mode JEKYLL */
        jh_nseq(0, JH_NS_ENTRY, 1);
        jh_nseq(0, JH_NS_KEY_ON, 48); jh_nseq(0, JH_NS_KEY_OFF, 48);
        jh_nseq(0, JH_NS_KEY_ON, 51); jh_nseq(0, JH_NS_KEY_ON, 55); jh_nseq(0, JH_NS_KEY_OFF, 51); jh_nseq(0, JH_NS_KEY_OFF, 55);
        jh_nseq(0, JH_NS_REST, 0);
        jh_nseq(0, JH_NS_LENGTH, 4); jh_nseq(0, JH_NS_ENTRY, 0); render(NULL, BLOCK * 2);
        jh_nseq_read(0, &nv);
        printf("seq: default 16 -> len %u steps", nv.len);
        for (unsigned i = 0; i < nv.len; ++i) printf(" %u%s", nv.step[i] & 127U, nv.step[i] & 128U ? "~" : "");
        printf("\n");
        jh_nseq(0, JH_NS_RUN, 1);
        int last = -2; unsigned t0 = 0;
        for (unsigned b = 0; b < 600; ++b) {
            if (b == 300) midi(0x90 | A, 53, 100);                         /* key F3 while running: +5 */
            if (b == 301) midi(0x80 | A, 53, 0);
            render(NULL, BLOCK);
            jh_status_read(&s0);
            int n = s0.gate[0] ? s0.note[0] : -1;
            if (n != last) { printf("seq: %6.1f ms note %d (+%u ms)\n", b * 128.0 / 44.1, n, (unsigned)((b - t0) * 128.0 / 44.1)); last = n; t0 = b; }
            if (b > 500 && b < 502) break;
        }
        /* live recording: keys go into the nearest step and play at once */
        jh_nseq(0, JH_NS_TRANSPOSE, 0); jh_nseq(0, JH_NS_RUN, 0); render(NULL, BLOCK);
        jh_nseq(0, JH_NS_LENGTH, 8); jh_nseq(0, JH_NS_RUN, 1); jh_nseq(0, JH_NS_LIVE, 1); render(NULL, BLOCK);
        /* 1/16 at 120 BPM = 125 ms = ~43 blocks per step */
        unsigned hits = 0; int prev = -1;
        for (unsigned b = 0; b < 344 * 2; ++b) {
            if (b == 5 * 43 + 10) midi(0x90 | A, 72, 100);                 /* early in step 6 */
            if (b == 6 * 43 + 35) midi(0x90 | A, 74, 100);                 /* late in step 7: goes to step 8 */
            render(NULL, BLOCK);
            jh_status_read(&s0);
            int n = s0.gate[0] ? s0.note[0] : -1;
            if (n != prev && (n == 72 || n == 74)) ++hits;
            prev = n;
        }
        jh_nseq_read(0, &nv);
        printf("seq live: len %u steps", nv.len);
        for (unsigned i = 0; i < nv.len; ++i) { unsigned n = nv.step[i] & 127U; if (n == JH_NSEQ_REST) printf(" -"); else printf(" %u", n); }
        printf("  (want 48 51 55 - - 72 - 74), onsets of 72/74 over 2 bars: %u (want 4)\n", hits);
        jh_nseq(0, JH_NS_RUN, 0); render(NULL, BLOCK * 4);
        jh_nseq_read(0, &nv); jh_status_read(&s0);
        printf("seq: stopped, gate %u, live %u\n", s0.gate[0], nv.live);
        /* stored with the sound: pack, load another scene, load it back */
        uint8_t q[128], q2[128], snd[128] = {0};
        jh_seq_pack(q);
        snd[0] = 0x4a; snd[2] = 0; snd[3] = 60; snd[4] = 64;
        for (unsigned i = 0; i < 12; ++i) snd[5 + i] = (uint8_t)jh_fx_default(106 + i);
        { unsigned at = JH_SOUND_FIRST; for (unsigned e = 0; e < 2; ++e) for (unsigned i = 0; i < JH_DEFAULT_PAIRS && jh_defaults[e][2 * i]; ++i) snd[at++] = jh_defaults[e][2 * i + 1]; }
        midi(0xc0 | A, 2, 0); render(NULL, BLOCK);
        jh_nseq_read(0, &nv);
        printf("seq: factory scene -> len %u, first step %s\n", nv.len, (nv.step[0] & 127U) == JH_NSEQ_REST ? "rest" : "note");
        jh_sound_load(snd, q, 21); render(NULL, BLOCK);
        jh_seq_pack(q2);
        printf("seq: stored and loaded back, %s\n", memcmp(q, q2, 126) ? "DIFFERENT" : "identical");
        /* step entry buttons: C, E, TIE, G, REST, A, BACK, B -> C E~ G - B */
        jh_nseq(0, JH_NS_ENTRY, 1);
        static const int seq[] = {60, 64, -1, 67, -2, 69, -3, 71};
        for (unsigned i = 0; i < sizeof seq / sizeof seq[0]; ++i) {
            if (seq[i] > 0) { jh_nseq(0, JH_NS_KEY_ON, (unsigned)seq[i]); jh_nseq(0, JH_NS_KEY_OFF, (unsigned)seq[i]); }
            else jh_nseq(0, seq[i] == -1 ? JH_NS_TIE : seq[i] == -2 ? JH_NS_REST : JH_NS_BACK, 0);
        }
        jh_nseq(0, JH_NS_ENTRY, 0); render(NULL, BLOCK * 2);
        jh_nseq_read(0, &nv);
        printf("seq buttons:");
        for (unsigned i = 0; i < 5; ++i) { unsigned n = nv.step[i] & 127U; if (n == JH_NSEQ_REST) printf(" -"); else printf(" %u%s", n, nv.step[i] & 128U ? "~" : ""); }
        printf("  (want 60 64~ 67 - 71)\n");
        midi(0xc0 | A, 0, 0); render(NULL, BLOCK);
    }
    /* CC MAP CIRCUIT: the Circuit Tracks macros on channel 3 (Jekyll) and 4 (Hyde) */
    {
        jh_ccmap = 1;
        midi(0xb0 | A, 102, 16); render(NULL, BLOCK);                      /* mode JEKYLL */
        static const unsigned mac[8] = {1, 2, 5, 11, 12, 13, 71, 74};
        static const unsigned vals[6] = {0, 32, 48, 64, 96, 127};
        for (unsigned k = 0; k < 6; ++k) {
            midi(0xb0 | A, 1, vals[k]); render(NULL, BLOCK);
            printf("circuit: macro1 %3u -> jekyll saw %u square %u sub %u\n", vals[k],
                   jh_cc_value(0, 16), jh_cc_value(0, 17), jh_cc_value(0, 18));
        }
        for (unsigned k = 1; k < 8; ++k) midi(0xb0 | A, mac[k], 10 + k);
        for (unsigned k = 0; k < 8; ++k) midi(0xb0 | 3, mac[k], 20 + k);
        render(NULL, BLOCK);
        printf("circuit: jekyll PW %u SUS %u DEC %u CUT %u RES %u LFO>P %u ECHO %u SPRING %u\n",
               jh_cc_value(0, 21), jh_cc_value(0, 79), jh_cc_value(0, 75), jh_cc_value(0, 74),
               jh_cc_value(0, 71), jh_cc_value(0, 77), jh_cc_value(0, 94), jh_cc_value(0, 91));
        printf("circuit: hyde WAVE %u PW %u SUS %u DEC %u CUT %u RES %u MG>P %u ECHO %u SPRING %u\n",
               jh_cc_value(1, 15), jh_cc_value(1, 21), jh_cc_value(1, 79), jh_cc_value(1, 75), jh_cc_value(1, 74),
               jh_cc_value(1, 71), jh_cc_value(1, 77), jh_cc_value(1, 94), jh_cc_value(1, 91));
        static const unsigned pos[5] = {0, 32, 64, 96, 127};
        for (unsigned k = 0; k < 5; ++k) {
            midi(0xb0 | A, 5, pos[k]); midi(0xb0 | A, 11, 64); render(NULL, BLOCK);
            printf("circuit: knob3 %3u -> sustain %3u (attack %u)\n", pos[k], jh_cc_value(0, 79), jh_cc_value(0, 73));
        }
        midi(0xb0 | A, 11, 100); render(NULL, BLOCK);
        printf("circuit: knob4 100 -> decay %u\n", jh_cc_value(0, 75));
        { char t[12]; jh_fx_rate_text(jh_fx_default(107), jh_fx_default(116) >= 64U, t); printf("echo default: SYNC %s, RATE %s\n", jh_fx_default(116) >= 64U ? "ON" : "OFF", t); }
        jh_ccmap = 0;
        midi(0xb0 | A, 74, 99); render(NULL, BLOCK);
        printf("circuit: STANDARD, CC74 99 -> jekyll cutoff %u\n", jh_cc_value(0, 74));
    }
    /* user sound: capture, change everything, load it back */
    {
        struct jh_status s0; jh_status_read(&s0);
        uint8_t r[128] = {0}, before[2][128];
        r[0] = 0x4a; r[2] = s0.mode; r[3] = s0.split; r[4] = s0.morph;
        for (unsigned i = 0; i < 12; ++i) r[5 + i] = (uint8_t)jh_cc_value(0, 106 + i);
        unsigned at = JH_SOUND_FIRST;
        for (unsigned e = 0; e < 2; ++e) {
            for (unsigned c = 0; c < 128; ++c) before[e][c] = (uint8_t)jh_cc_value(e, c);
            for (unsigned i = 0; i < JH_DEFAULT_PAIRS && jh_defaults[e][2 * i]; ++i) r[at++] = (uint8_t)jh_cc_value(e, jh_defaults[e][2 * i]);
        }
        printf("sound: record uses %u of 126 bytes\n", at);
        {   /* the same sound as a SEND ALL line and a SEND SCENE line, for scene_import */
            uint8_t u[128]; memcpy(u, r, 128); unsigned sum = 0;
            u[126] = 0x48; for (unsigned i = 0; i < 127; ++i) sum += u[i]; u[127] = (uint8_t)(sum & 127U);
            char path[512]; snprintf(path, sizeof path, "%s/sendall_check.txt", dir);
            FILE *f = fopen(path, "w");
            if (f) {
                fprintf(f, "CHECK|JHUSER1 "); for (unsigned i = 0; i < 128; ++i) fprintf(f, "%02x", u[i]);
                fprintf(f, "\nCHECK|JHSCENE1 ");
                for (unsigned part = 0; part < 4; ++part) { uint8_t m[80]; unsigned n = jh_scene_dump(part, m); for (unsigned i = 6; i + 1 < n; ++i) fprintf(f, "%02x", m[i]); }
                fprintf(f, "\n"); fclose(f);
            }
        }
        midi(0xc0 | A, 7, 0); render(NULL, BLOCK);              /* another factory scene */
        if (jh_sound_load(r, NULL, 20) != 0) printf("sound: load refused\n");
        render(NULL, BLOCK);
        unsigned diff = 0;
        for (unsigned e = 0; e < 2; ++e)
            for (unsigned i = 0; i < JH_DEFAULT_PAIRS && jh_defaults[e][2 * i]; ++i) diff += jh_cc_value(e, jh_defaults[e][2 * i]) != before[e][jh_defaults[e][2 * i]];
        for (unsigned i = 0; i < 12; ++i) diff += jh_cc_value(0, 106 + i) != before[0][106 + i];
        jh_status_read(&s0);
        printf("sound: restored with %u differences, place %u, mode %u\n", diff, s0.scene + 1U, s0.mode);
        midi(0xc0 | A, 20, 0); render(NULL, BLOCK); jh_status_read(&s0);
        printf("sound: MIDI program 20 -> place %u (%s)\n", s0.scene + 1U, jh_scene_name(s0.scene));
    }
    /* FM-1 sequencer notes on tracks 3 / 4 reach Jekyll / Hyde */
    {
        struct jh_status s0;
        jh_status_read(&s0);
        printf("seq: mode %u\n", s0.mode);
        midi(0xb0 | A, 102, 16); render(NULL, BLOCK);                     /* mode JEKYLL */
        jh_seq_note(0, 48, 100); jh_seq_note(1, 67, 100); render(NULL, BLOCK * 2);
        jh_status_read(&s0);
        printf("seq: track 3 -> jekyll note %d, track 4 -> hyde note %d\n", s0.note[0], s0.note[1]);
        jh_seq_note(0, 48, 0); jh_seq_reset(1); render(NULL, BLOCK * 2);
        jh_status_read(&s0);
        printf("seq: after off/reset gates %d %d\n", s0.gate[0], s0.gate[1]);
        /* LAYER: the arpeggiator tracks still play one engine each */
        midi(0xb0 | A, 102, 112); render(NULL, BLOCK);
        jh_seq_note(0, 50, 100); render(NULL, BLOCK * 2); jh_status_read(&s0);
        printf("seq layer: track 3 note 50 -> jekyll %d hyde %d (mode %u)\n", s0.note[0], s0.note[1], s0.mode);
        jh_seq_note(0, 50, 0); render(NULL, BLOCK * 2);
        /* SPLIT (split 60): track 3 plays Jekyll only, even above the split; track 4 Hyde only */
        midi(0xb0 | A, 102, 80); render(NULL, BLOCK);
        jh_seq_note(0, 72, 100); render(NULL, BLOCK * 2); jh_status_read(&s0);
        printf("seq split: track 3 note 72 -> jekyll %d hyde %d (mode %u)\n", s0.note[0], s0.note[1], s0.mode);
        jh_seq_note(0, 72, 0); jh_seq_note(1, 40, 100); render(NULL, BLOCK * 2); jh_status_read(&s0);
        printf("seq split: track 4 note 40 -> jekyll %d hyde %d\n", s0.note[0], s0.note[1]);
        jh_seq_note(1, 40, 0); render(NULL, BLOCK * 2);
        midi(0xb0 | A, 102, 16); render(NULL, BLOCK);
        render(NULL, BLOCK * 400);
    }
    /* a SPLIT scene (05) with a chord held across the split */
    midi(0xc0 | A, 4, 0);
    midi(0x90 | A, 36, 100); midi(0x90 | A, 69, 100);
    render(NULL, BLOCK * 30);
    jh_ui_host_view(JH_VIEW_PLAY, 0, 0); shot(dir, "screen_2_play_split");
    midi(0x80 | A, 36, 0); midi(0x80 | A, 69, 0);
    /* LAYER scene, morph leaning to Hyde, transform toast */
    midi(0xc0 | A, 2, 0); midi(0xb0 | A, 104, 92); midi(0xb0 | A, 105, 127);   /* 03 DUALITY */
    midi(0x90 | A, 45, 100); render(NULL, BLOCK * 30);
    jh_ui_host_view(JH_VIEW_PLAY, 0, 0); jh_ui_host_toast("FOCUS: HYDE"); shot(dir, "screen_3_play_layer_toast");
    midi(0x80 | A, 45, 0); render(NULL, BLOCK * 200);
    /* Jekyll edit pages */
    midi(0xc0 | A, 2, 0); render(NULL, BLOCK);
    jh_ui_host_view(JH_VIEW_EDIT, 3, 0); shot(dir, "screen_4_edit_jekyll_vcf");
    jh_ui_host_view(JH_VIEW_EDIT, 4, 0); shot(dir, "screen_5_edit_jekyll_liquid");
    jh_ui_host_view(JH_VIEW_EDIT, 5, 0); shot(dir, "screen_6_edit_jekyll_env");
    jh_ui_host_view(JH_VIEW_EDIT, 6, 0); shot(dir, "screen_6b_edit_jekyll_lfo_free");
    midi(0xb0 | A, 82, 127); midi(0xb0 | A, 76, 117); render(NULL, BLOCK);   /* SYNC TEMPO, 1/8T */
    jh_ui_host_view(JH_VIEW_EDIT, 6, 0); shot(dir, "screen_6c_edit_jekyll_lfo_tempo");
    jh_ui_host_view(JH_VIEW_EDIT, 9, 0); shot(dir, "screen_6d_edit_jekyll_gate");
    midi(0xb0 | A, 82, 0); render(NULL, BLOCK);
    /* Hyde edit pages */
    midi(0xc0 | A, 17, 0); render(NULL, BLOCK);                        /* 18 SINGLES NIGHT, HYDE mode */
    jh_ui_host_view(JH_VIEW_EDIT, 2, 0); shot(dir, "screen_7_edit_hyde_chaos");
    jh_ui_host_view(JH_VIEW_EDIT, 4, 0); shot(dir, "screen_8_edit_hyde_eg");
    jh_ui_host_view(JH_VIEW_EDIT, 8, 0); shot(dir, "screen_9_edit_hyde_teeth");
    cc(B, 86, 96); cc(B, 81, 51); render(NULL, BLOCK);                 /* PITCH +2.5 (6.6 st), FINE -10 ct */
    jh_ui_host_view(JH_VIEW_EDIT, 1, 0); shot(dir, "screen_9b_edit_hyde_vco");
    cc(B, 86, 64); cc(B, 81, 64); render(NULL, BLOCK);
    cc(A, 118, 48); cc(A, 102, 112); render(NULL, BLOCK);              /* VOICES 1:3, LAYER */
    midi(0x90 | A, 48, 100); midi(0x90 | A, 60, 100); midi(0x90 | A, 63, 100); midi(0x90 | A, 67, 100); render(NULL, BLOCK * 30);
    jh_ui_host_view(JH_VIEW_PLAY, 0, 0); shot(dir, "screen_3b_play_voices");
    midi(0xb0 | A, 123, 0); cc(A, 102, 48); render(NULL, BLOCK * 400);
    jh_ui_host_view(JH_VIEW_EDIT, 9, 0); shot(dir, "screen_9h_edit_voices");
    cc(A, 118, 0); render(NULL, BLOCK);
    cc(B, 94, 90); cc(B, 91, 40); render(NULL, BLOCK);
    jh_ui_host_view(JH_VIEW_EDIT, 10, 0); shot(dir, "screen_9c_edit_hyde_fx");
    jh_ui_host_view(JH_VIEW_EDIT, 11, 0); shot(dir, "screen_9d_edit_hyde_echo");
    jh_ui_host_view(JH_VIEW_EDIT, 12, 0); shot(dir, "screen_9e_edit_hyde_tape");
    jh_ui_host_view(JH_VIEW_EDIT, 13, 0); shot(dir, "screen_9f_edit_hyde_spring");
    cc(B, 116, 127); cc(B, 107, 70); render(NULL, BLOCK);
    jh_ui_host_view(JH_VIEW_EDIT, 11, 0); shot(dir, "screen_9g_edit_hyde_echo_sync");
    cc(B, 116, 0); cc(B, 107, 19); render(NULL, BLOCK);
    cc(B, 94, 0); cc(B, 91, 0); render(NULL, BLOCK);
}

/* The panel flow, with buttons and keys as the FM-1 reports them */
static struct fm1_controls ctl;
static uint32_t clk = 1000;
static void poll(unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        render(NULL, BLOCK * 3);
        (void)jh_ui_control(&ctl, clk);
        clk += 10;
        memset(ctl.encoders, 0, sizeof ctl.encoders);
    }
}
static void tap(unsigned b) { ctl.buttons |= 1U << b; poll(2); ctl.buttons &= ~(1U << b); poll(2); }
static void key(unsigned k) { ctl.keys |= 1U << k; poll(2); ctl.keys &= ~(1U << k); poll(2); }
static void turn(unsigned e, int d) { ctl.encoders[e] = (int16_t)d; poll(2); }
static void show(const char *what)
{
    struct jh_nseq_view j, h; struct jh_status s;
    jh_nseq_read(0, &j); jh_nseq_read(1, &h); jh_status_read(&s);
    printf("panel %-22s place %2u mode %u | J run %u live %u entry %u cur %2u:", what, s.scene + 1U, s.mode, j.run, j.live, j.entry, j.cursor);
    for (unsigned i = 0; i < 8; ++i) { unsigned n = j.step[i] & 127U; if (n == JH_NSEQ_REST) printf(" -"); else printf(" %u", n); }
    printf(" | H entry %u:", h.entry);
    for (unsigned i = 0; i < 4; ++i) { unsigned n = h.step[i] & 127U; if (n == JH_NSEQ_REST) printf(" -"); else printf(" %u", n); }
    printf(" | arp J %u H %u\n", groove_arp_enabled(2), groove_arp_enabled(3));
}
enum { B_ENV = 4, B_EDIT = 6, B_SAVE = 9, B_ARP = 10, B_SEQ = 11, B_PLAY = 12, B_REC = 13 };
static void panel_flow(void)
{
    midi(0xc0 | A, 0, 0); midi(0xb0 | A, 102, 16); render(NULL, BLOCK);   /* place 01, JEKYLL */
    poll(600);                                                           /* boot, intro, 3 s load */
    show("after boot");
    tap(B_SEQ); key(7); key(11); key(14); tap(B_ENV); show("SEQ, C4 E4 G4 REST");
    tap(B_SEQ); show("SEQ again: back");
    tap(B_EDIT); poll(2); tap(B_SEQ); key(0); key(2); tap(B_SEQ); show("HYDE: SEQ F3 G3");
    tap(B_ARP); show("ARP tap (Hyde)");
    tap(B_SAVE); turn(6, 1); turn(6, 1); tap(B_SAVE); show("SAVE to place 03");
    tap(B_EDIT); poll(2); tap(B_PLAY); poll(20); tap(B_REC); poll(30); key(19); poll(60); show("PLAY, REC, key C5");
    tap(B_REC); tap(B_PLAY); show("REC off, PLAY stop");
    turn(6, 1); poll(5); show("E7: place 04 (factory)");
    turn(6, -1); poll(5); show("E7: place 03 (saved)");
    {   /* a sequence on Jekyll only; while it runs, keys still play Hyde (empty sequence) */
        struct jh_status s0;
        turn(6, 1); poll(5);                                              /* place 04: empty sequences */
        groove_arp_set(JH_TRACK_PERFORM, 0); groove_arp_set(JH_TRACK_HYDE, 0);   /* its arpeggios off: plain keys */
        midi(0xb0 | A, 102, 80); midi(0xb0 | A, 103, 60); poll(3);        /* SPLIT at C4 */
        tap(B_SEQ); key(0); key(4); tap(B_SEQ); tap(B_PLAY); poll(10);
        ctl.keys |= 1U << 20; poll(3); jh_status_read(&s0);
        printf("panel Jekyll seq running, key above split: hyde note %d (want 73)\n", s0.note[1]);
        ctl.keys &= ~(1U << 20); poll(3); tap(B_PLAY);
    }
    {   /* every way to reach Hyde while Jekyll's sequence runs: play page and SEQ page */
        static const char *const how[] = {"JEKYLL mode, EDIT -> HYDE", "SPLIT, key above split", "LAYER"};
        for (unsigned page = 0; page < 2; ++page)
            for (unsigned m = 0; m < 3; ++m) {
                struct jh_status s0;
                if (ctl.buttons & 1U) {}
                midi(0xb0 | A, 102, m == 0 ? 16 : m == 1 ? 80 : 112); midi(0xb0 | A, 103, 60); poll(3);
                if (m) { jh_status_read(&s0); if (s0.focus != 0) { tap(B_EDIT); poll(2); } }
                tap(B_SEQ); key(0); key(4); key(7);                       /* Jekyll's sequence: F3 A3 C4 */
                if (!page) tap(B_SEQ);
                tap(B_PLAY); poll(10);
                if (m == 0) { tap(B_EDIT); poll(3); }                    /* to HYDE mode */
                ctl.keys |= 1U << 20; poll(3); jh_status_read(&s0);
                struct jh_nseq_view j; jh_nseq_read(0, &j);
                printf("panel %-4s page, %-26s hyde note %3d (want 73), jekyll running %u\n", page ? "SEQ" : "PLAY", how[m], s0.note[1], j.run);
                ctl.keys &= ~(1U << 20); poll(3); tap(B_PLAY);
                if (page) tap(B_SEQ);
                midi(0xb0 | A, 102, 16); poll(2);
            }
    }
    {   /* an arpeggiator key while a sequence runs waits for the grid */
        extern uint8_t stub_posts[64][3]; extern unsigned stub_nposts;
        turn(6, -1); poll(5);                                             /* place 03: HYDE, Hyde arp on */
        tap(B_PLAY); poll(7);
        stub_nposts = 0;
        ctl.keys |= 1U << 5; poll(1);
        unsigned at_press = stub_nposts, waited = 0;
        while (stub_nposts == at_press && waited < 100) { poll(1); ++waited; }
        printf("panel arp key while running: %u posts at the press (want 0), note-on after %u polls (%s)\n",
               at_press, waited, stub_nposts > at_press && (stub_posts[at_press][0] & 0xf0) == 0x90 ? "note on" : "none");
        ctl.keys &= ~(1U << 5); poll(2);
        stub_nposts = 0;
        ctl.keys |= 1U << 7; poll(1); ctl.keys &= ~(1U << 7); poll(1);
        printf("panel arp key tapped before the grid: %u posts (want 0)\n", stub_nposts);
        poll(40);
        printf("panel ... and later: %u posts (want 0)\n", stub_nposts);
        tap(B_PLAY); poll(40);
        stub_nposts = 0; ctl.keys |= 1U << 5; poll(1);
        printf("panel arp key, nothing running: %u posts at once (want 1)\n", stub_nposts);
        ctl.keys &= ~(1U << 5); poll(2);
    }
    {   /* SEND ALL: GLOBAL page, SAVE held 1 s; every message a whole SysEx */
        extern uint8_t stub_usb[512]; extern unsigned stub_usb_len;
        stub_usb_len = 0;
        tap(7); ctl.buttons |= 1U << B_SAVE; poll(110); ctl.buttons &= ~(1U << B_SAVE); poll(20);
        unsigned msgs = 0, whole = 0, sounds = 0;
        for (unsigned i = 0; i < stub_usb_len; ) {
            unsigned j = i + 1; while (j < stub_usb_len && stub_usb[j] != 0xf7 && stub_usb[j] != 0xf0) ++j;
            ++msgs; whole += stub_usb[i] == 0xf0 && j < stub_usb_len && stub_usb[j] == 0xf7;
            if (j - i + 1 == 72 && stub_usb[i + 4] == 0x02) sounds += stub_usb[i + 6] == 1;
            i = j < stub_usb_len && stub_usb[j] == 0xf7 ? j + 1 : j;
        }
        printf("panel SEND ALL: %u bytes, %u messages, %u whole (F0..F7), %u sounds, ends %02x\n", stub_usb_len, msgs, whole, sounds, stub_usb_len ? stub_usb[stub_usb_len - 1] : 0);
        tap(7);
    }
    {   /* factory scenes bring their arpeggiators, over MIDI and from E7 */
        unsigned ok = 0, on = 0;
        for (unsigned sc = 0; sc < JH_SCENES; ++sc) {
            const uint8_t *a = jh_presets[sc].arp;
            midi(0xc0 | A, sc, 0); poll(3);
            unsigned same = 1;
            for (unsigned e = 0; e < 2; ++e) {
                unsigned t = e ? JH_TRACK_HYDE : JH_TRACK_PERFORM;
                same &= groove_arp_enabled(t) == a[7 * e];
                for (unsigned k = 0; k < 6; ++k) same &= groove_arp_setting(t, k) == a[7 * e + 1 + k];
                on += a[7 * e];
            }
            ok += same;
        }
        printf("panel factory arps over MIDI: %u of %u scenes match (%u arps on)\n", ok, JH_SCENES, on);
        struct jh_status s0; jh_status_read(&s0);
        while (s0.scene != 2) { turn(6, s0.scene > 2 ? -1 : 1); poll(5); jh_status_read(&s0); }
        turn(6, 1); poll(5); jh_status_read(&s0);
        printf("panel E7 to place %02u (%s): arp J %u H %u (want 1 1)\n", s0.scene + 1U, jh_scene_name(s0.scene), groove_arp_enabled(JH_TRACK_PERFORM), groove_arp_enabled(JH_TRACK_HYDE));
        midi(0xc0 | A, 0, 0); poll(3);
        printf("panel place 01 after it: arp J %u H %u (want 0 0)\n", groove_arp_enabled(JH_TRACK_PERFORM), groove_arp_enabled(JH_TRACK_HYDE));
    }
    {   /* VOICES: page 9, E3; stored with the sound */
        struct jh_status s0;
        midi(0xc0 | A, 0, 0); poll(3); tap(8); turn(0, 9); turn(2, 1); turn(2, 1); poll(30);
        unsigned set = jh_cc_value(0, 118) >> 5;
        tap(8); tap(B_SAVE);
        turn(6, 1); turn(6, 1); turn(6, 1); turn(6, 1); tap(B_SAVE); poll(5); jh_status_read(&s0);
        unsigned place = s0.scene; turn(6, 1); poll(5); unsigned other = jh_cc_value(0, 118) >> 5;
        turn(6, -1); poll(5);
        printf("panel VOICES: set %u, saved in place %u, next place %u, back %u (want 2 5 0 2)\n", set, place + 1U, other, jh_cc_value(0, 118) >> 5);
        tap(7); ctl.keys = 1U << 7; poll(60); ctl.keys = 0;
        for (unsigned y = 0; y < 240; y += 8) { static uint16_t px[240 * 8]; jh_ui_draw_band(px, y, 8); }
        turn(1, -1); printf("panel GLOBAL E2: click %u (want 0)\n", jh_click); turn(1, 1); tap(7);
    }
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    jh_ccmap = 0;                     /* the demos and fuzz speak the standard CC table */
    demos(dir);
    demos_low_short(dir);
    printf("demo:  %u blocks, peak %.2f dBFS, clipped %u, NaN %u\n", blocks, 20 * log10(peak > 0 ? peak : 1e-9), clipped, bad);
    printf("time:  mean %.1f us, worst %.1f us per 128-frame block (budget 2902 us) on this Mac\n",
           render_ns / blocks / 1000, worst_ns / 1000);
    peak = 0; bad = clipped = blocks = 0; render_ns = worst_ns = 0;
    fuzz();
    struct jh_status s; jh_status_read(&s);
    printf("fuzz:  %u blocks, peak %.2f dBFS, clipped %u, NaN %u, queue drops %u\n",
           blocks, 20 * log10(peak > 0 ? peak : 1e-9), clipped, bad, s.dropped);
    screens(dir);
    panel_flow();
    return bad ? 1 : 0;
}
