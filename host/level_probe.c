/* Loudness probe: plays held notes through the real bridge (jh_midi_in /
 * jh_render_add) and reports per-engine RMS, peak and low-end share.
 *   make -C host levels
 */
#include "../app/jekyllhyde/jh_bridge.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void midi(unsigned s, unsigned a, unsigned b)
{
    uint8_t m[3] = {(uint8_t)s, (uint8_t)a, (uint8_t)b};
    jh_midi_in(m, (s & 0xf0) == 0xc0 ? 2 : 3);
}
/* Render n blocks; measure mono RMS, peak and the share of energy below
 * ~120 Hz (one-pole low-pass), skipping the first 'skip' blocks. */
static void measure(unsigned blocks, unsigned skip, double *rms_db, double *peak_db, double *low_pct)
{
    int32_t out[256];
    double e = 0, lo = 0, pk = 0, y = 0, a = 1 - exp(-2 * M_PI * 120 / 44100.0);
    unsigned n = 0;
    for (unsigned b = 0; b < blocks; ++b) {
        memset(out, 0, sizeof out);
        jh_render_add(out, 128);
        if (b < skip) continue;
        for (unsigned i = 0; i < 128; ++i) {
            double x = (out[2 * i] + out[2 * i + 1]) / 2.0 / 8388608.0;
            y += a * (x - y);
            e += x * x; lo += y * y; ++n;
            if (fabs(x) > pk) pk = fabs(x);
        }
    }
    *rms_db = 10 * log10(e / n + 1e-20);
    *peak_db = 20 * log10(pk + 1e-12);
    *low_pct = 100 * lo / (e + 1e-20);
}
static void note_test(const char *label, unsigned scene, unsigned ch, unsigned note, unsigned morph)
{
    double r, p, l;
    midi(0xc0 | 2, scene, 0);
    if (morph < 128) midi(0xb0 | 2, 104, morph);
    midi(0xb0 | 2, 123, 0);
    measure(40, 40, &r, &p, &l);                   /* let tails die */
    midi(0x90 | ch, note, 110);
    measure(120, 6, &r, &p, &l);                   /* ~0.35 s held, skip 17 ms */
    midi(0x80 | ch, note, 0);
    printf("  %-34s note %3u  rms %6.1f dBFS  peak %6.1f dBFS  <120 Hz %3.0f %%\n", label, note, r, p, l);
}

int main(void)
{
    printf("Held-note levels through the real bridge (both engines at MORPH 64 = full)\n");
    note_test("05 SPLIT PERSONALITY  Jekyll bass", 4, 2, 33, 200);
    note_test("05 SPLIT PERSONALITY  Jekyll bass", 4, 2, 45, 200);
    note_test("05 SPLIT PERSONALITY  Hyde lead", 4, 2, 69, 200);
    note_test("01 DR. BASS", 0, 2, 28, 200);
    note_test("01 DR. BASS", 0, 2, 40, 200);
    note_test("03 POLITE ACID", 2, 2, 36, 200);
    note_test("02 MR. SCREAM (Hyde)", 1, 2, 57, 200);
    note_test("12 TRANSFORMATION  Jekyll only", 11, 2, 48, 0);
    note_test("12 TRANSFORMATION  Hyde only", 11, 2, 48, 127);
    return 0;
}
