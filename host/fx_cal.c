/* Calibration render: feeds a dry segment of a WAV into the master effects
 * (echo or spring send) with the given CCs and writes the wet+dry result.
 *   ./fx_cal in.wav dry_seconds out.wav echo|spring CC=VAL ...  */
#include "../app/jekyllhyde/jh_fx.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(FILE *f, uint32_t v) { for (int i = 0; i < 4; ++i) fputc((int)((v >> (8 * i)) & 255), f); }
static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }

int main(int argc, char **argv)
{
    if (argc < 5) return 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    unsigned char h[4096]; size_t got = fread(h, 1, sizeof h, f);
    int pos = 12, ch = 2, bits = 24; long at = 0, sz = 0;
    while (pos < (int)got - 8) {
        int s = h[pos + 4] | h[pos + 5] << 8 | h[pos + 6] << 16 | h[pos + 7] << 24;
        if (!memcmp(h + pos, "fmt ", 4)) { ch = h[pos + 10]; bits = h[pos + 22]; }
        if (!memcmp(h + pos, "data", 4)) { at = pos + 8; sz = s; break; }
        pos += 8 + s + (s & 1);
    }
    int fr = bits / 8 * ch; long n = sz / fr;
    double dry_s = atof(argv[2]);
    long nd = (long)(dry_s * 44100); if (nd > n) nd = n;
    float *x = calloc((size_t)n, sizeof(float));
    unsigned char *b = malloc((size_t)sz); fseek(f, at, SEEK_SET); if (fread(b, 1, (size_t)sz, f)) {}
    for (long i = 0; i < nd; ++i) {
        unsigned char *p = b + i * fr;
        int v = bits == 16 ? (short)(p[0] | p[1] << 8) : ((int)(p[0] << 8 | p[1] << 16 | p[2] << 24)) >> 8;
        x[i] = bits == 16 ? v / 32768.0f : v / 8388608.0f;
    }
    fclose(f);
    jh_fx_init();
    int to_spring = !strcmp(argv[4], "spring");
    for (int a = 5; a < argc; ++a) { unsigned c, v; if (sscanf(argv[a], "%u=%u", &c, &v) == 2) jh_fx_set(c, v); }
    /* let the tape transport settle on the new speed (0.7 s of silence) */
    { float z[128] = {0}, zl[128], zr[128]; for (int k = 0; k < 240; ++k) jh_fx_process(z, z, zl, zr, 128); }
    /* the plugin's dry level -> our send level: unity */
    FILE *o = fopen(argv[3], "wb");
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, o);
    put32(o, 16); put16(o, 1); put16(o, 2); put32(o, 44100); put32(o, 44100 * 4); put16(o, 4); put16(o, 16);
    fwrite("data\0\0\0\0", 1, 8, o);
    float zero[128] = {0}, l[128], r[128];
    long frames = n / 128 * 128;
    for (long s = 0; s < frames; s += 128) {
        for (int i = 0; i < 128; ++i) l[i] = r[i] = x[s + i];
        jh_fx_process(to_spring ? zero : x + s, to_spring ? x + s : zero, l, r, 128);
        for (int i = 0; i < 128; ++i) {
            float vl = l[i] > 1 ? 1 : l[i] < -1 ? -1 : l[i], vr = r[i] > 1 ? 1 : r[i] < -1 ? -1 : r[i];
            put16(o, (unsigned)(int16_t)lrintf(vl * 32767)); put16(o, (unsigned)(int16_t)lrintf(vr * 32767));
        }
    }
    put32(o, 0);
    fseek(o, 4, SEEK_SET); put32(o, 36 + (uint32_t)frames * 4);
    fseek(o, 40, SEEK_SET); put32(o, (uint32_t)frames * 4);
    fclose(o);
    return 0;
}
