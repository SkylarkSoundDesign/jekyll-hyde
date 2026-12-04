/* Master effects probe: renders notes through the real bridge with the tape
 * echo and spring sends, writes WAVs, and times the DSP with and without the
 * effects.   make -C host fx */
#include "../app/jekyllhyde/jh_bridge.h"
#include "../app/jekyllhyde/jh_fx.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static void midi(unsigned s, unsigned a, unsigned b)
{
    uint8_t m[3] = {(uint8_t)s, (uint8_t)a, (uint8_t)b};
    jh_midi_in(m, (s & 0xf0) == 0xc0 ? 2 : 3);
}
static void put32(FILE *f, uint32_t v) { for (int i = 0; i < 4; ++i) fputc((int)((v >> (8 * i)) & 255), f); }
static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }

typedef struct { double t; unsigned s, a, b; } ev_t;
static double render(const char *path, const ev_t *ev, unsigned nev, double seconds)
{
    FILE *f = path ? fopen(path, "wb") : NULL;
    unsigned blocks = (unsigned)(seconds * 44100 / 128);
    if (f) {
        fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
        put32(f, 16); put16(f, 1); put16(f, 2); put32(f, 44100); put32(f, 44100 * 4); put16(f, 4); put16(f, 16);
        fwrite("data\0\0\0\0", 1, 8, f);
    }
    int32_t out[256];
    unsigned k = 0;
    double peak = 0, cpu = 0;
    for (unsigned b = 0; b < blocks; ++b) {
        double t = b * 128 / 44100.0;
        while (k < nev && ev[k].t <= t) { midi(ev[k].s, ev[k].a, ev[k].b); ++k; }
        memset(out, 0, sizeof out);
        clock_t c0 = clock();
        jh_render_add(out, 128);
        cpu += (double)(clock() - c0);
        for (unsigned i = 0; i < 256; ++i) {
            double x = out[i] / 8388608.0;
            if (fabs(x) > peak) peak = fabs(x);
            if (f) put16(f, (unsigned)(int16_t)lrint((x > 1 ? 1 : x < -1 ? -1 : x) * 32767));
        }
    }
    if (f) {
        put32(f, 0);
        fseek(f, 4, SEEK_SET); put32(f, 36 + blocks * 512);
        fseek(f, 40, SEEK_SET); put32(f, blocks * 512);
        fclose(f);
        printf("  %s: peak %.1f dBFS\n", path, 20 * log10(peak + 1e-12));
    }
    return cpu / CLOCKS_PER_SEC / blocks * 1e6;   /* us per block */
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    char p[512];
    printf("FX memory: %u bytes (tape %d ms)\n", jh_fx_memory_bytes(), JH_FX_ECHO_MAX_MS);
    /* scene 2 (MR. SCREAM, Hyde) with the echo, short stabs */
    ev_t echo[] = {
        {0.0, 0xc0 | 2, 1, 0}, {0.01, 0xb3, 94, 110}, {0.01, 0xb3, 72, 20},
        {0.1, 0x93, 57, 110}, {0.25, 0x83, 57, 0}, {0.9, 0x93, 60, 110}, {1.0, 0x83, 60, 0},
        {1.6, 0x93, 64, 110}, {1.7, 0x83, 64, 0},
    };
    snprintf(p, sizeof p, "%s/FX_echo_hyde.wav", dir);
    render(p, echo, sizeof echo / sizeof echo[0], 5.0);
    /* echo speed change while repeating, then runaway intensity */
    ev_t dub[] = {
        {0.0, 0xc0 | 2, 1, 0}, {0.01, 0xb3, 94, 110}, {0.01, 0xb2, 108, 100},
        {0.1, 0x93, 57, 110}, {0.2, 0x83, 57, 0}, {1.5, 0xb2, 107, 110}, {3.0, 0xb2, 107, 20},
        {4.5, 0xb2, 108, 30},
    };
    snprintf(p, sizeof p, "%s/FX_echo_dub.wav", dir);
    render(p, dub, sizeof dub / sizeof dub[0], 7.0);
    midi(0xb2, 108, 44); midi(0xb2, 107, 51);
    /* scene 1 (DR. BASS, Jekyll) and scene 9 (BEDSIDE MANNER, Hyde) into the springs */
    ev_t spring[] = {
        {0.0, 0xc0 | 2, 0, 0}, {0.01, 0xb2, 91, 120}, {0.01, 0xb2, 72, 10},
        {0.1, 0x92, 48, 110}, {0.18, 0x82, 48, 0}, {1.2, 0x92, 36, 110}, {1.5, 0x82, 36, 0},
        {2.6, 0xc0 | 2, 8, 0}, {2.61, 0xb3, 91, 127}, {2.7, 0x93, 72, 100}, {3.4, 0x83, 72, 0},
    };
    snprintf(p, sizeof p, "%s/FX_spring.wav", dir);
    render(p, spring, sizeof spring / sizeof spring[0], 6.0);

    /* CPU: LAYER scene with both engines playing, sends off vs both FX on */
    ev_t on[] = {{0.0, 0xc0 | 2, 3, 0}, {0.01, 0x92, 48, 100}};
    ev_t fxon[] = {{0.0, 0xc0 | 2, 3, 0}, {0.01, 0xb2, 94, 100}, {0.01, 0xb2, 91, 100},
                   {0.01, 0xb3, 94, 100}, {0.01, 0xb3, 91, 100}, {0.02, 0x92, 48, 100}};
    double t0 = 0, t1 = 0;
    for (int r = 0; r < 5; ++r) {
        t0 += render(NULL, on, 2, 6.0);
        midi(0xb2, 123, 0);
        t1 += render(NULL, fxon, 6, 6.0);
        midi(0xb2, 123, 0);
    }
    t0 /= 5; t1 /= 5;
    printf("Host CPU per 128-frame block (2.9 ms of audio): engines %.1f us, engines + FX %.1f us -> FX adds %.0f %%\n",
           t0, t1, 100 * (t1 - t0) / t0);
    return 0;
}
