/* Raw oscillator renders for A/B comparison with the original instruments.
 * Uses the engines' real oscillator code with the host-only bypass
 * (s->raw), so there is no drive, filter, envelope or modulation.
 * Each file: C2, C3, C4, C5 (8' / normal pitch), 1.5 s each, 0.25 s gaps,
 * mono duplicated to stereo, waveform at +-1 written at -6 dBFS.
 *   make -C host raw     (writes WAVs to out/raw)
 */
#include "../app/jekyllhyde/mono101.h"
#include "../app/jekyllhyde/mono10.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SR 44100
static const int notes[4] = {36, 48, 60, 72};

static void put32(FILE *f, uint32_t v) { for (int i = 0; i < 4; ++i) fputc((int)((v >> (8 * i)) & 255), f); }
static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }

typedef void (*setup_fn)(void *engine);
static mono101_t j;
static mono10_t h;
static double file_peak;
static int raw_mode = 1;          /* 1 = voiced (as shipped), 2 = ideal (no analog voicing) */
static double out_scale = 0.42;  /* +-1 waveform -> -7.5 dBFS (an AC-coupled thin pulse peaks near 2) */

static void write_wav(const char *dir, const char *name, int hyde, void (*setup)(void))
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.wav", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    unsigned frames = 0;
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, SR); put32(f, SR * 4); put16(f, 4); put16(f, 16);
    fwrite("data\0\0\0\0", 1, 8, f);
    if (hyde) { mono10_init(&h); h.raw = 1; } else { mono101_init(&j); j.raw = raw_mode; }
    setup();
    if (hyde) mono10_update(&h); else mono101_update(&j);
    file_peak = 0;
    for (int n = 0; n < 4; ++n) {
        if (hyde) mono10_note_on(&h, notes[n], 100); else mono101_note_on(&j, notes[n], 100);
        for (int i = 0; i < SR * 3 / 2; ++i) {
            float x;
            if (hyde) mono10_process(&h, &x, 1); else mono101_process(&j, &x, 1);
            /* 5 ms fades at the note edges so the cut itself does not click */
            float fade = 1.0f;
            int edge = SR / 200;
            if (i < edge) fade = (float)i / (float)edge;
            if (i > SR * 3 / 2 - edge) fade = (float)(SR * 3 / 2 - i) / (float)edge;
            double y = out_scale * (double)(x * fade);
            if (fabs(y) > file_peak) file_peak = fabs(y);
            int v = (int)lrint((y > 1 ? 1 : y < -1 ? -1 : y) * 32767);
            put16(f, (unsigned)(int16_t)v); put16(f, (unsigned)(int16_t)v);
            ++frames;
        }
        if (hyde) mono10_note_off(&h, notes[n]); else mono101_note_off(&j, notes[n]);
        for (int i = 0; i < SR / 4; ++i) { put16(f, 0); put16(f, 0); ++frames; }
    }
    fseek(f, 4, SEEK_SET); put32(f, 36 + frames * 4);
    fseek(f, 40, SEEK_SET); put32(f, frames * 4);
    fclose(f);
    printf("  %-34s peak %5.1f dBFS\n", name, 20 * log10(file_peak > 0 ? file_peak : 1e-9));
}

/* Jekyll: only the named source at full level */
static void j_only(float saw, float pulse, float sub, float noise)
{ j.params.saw = saw; j.params.pulse = pulse; j.params.sub = sub; j.params.noise = noise; }
static void j_saw(void)        { j_only(1, 0, 0, 0); }
static void j_square(void)     { j_only(0, 1, 0, 0); j.params.pulse_width = 0.0f; }       /* 50 % */
static void j_pulse25(void)    { j_only(0, 1, 0, 0); j.params.pulse_width = 0.50f; }      /* ~25 % duty */
static void j_pw_knob25(void)  { j_only(0, 1, 0, 0); j.params.pulse_width = 0.25f; }      /* slider at 25 % */
static void j_pw_knob50(void)  { j_only(0, 1, 0, 0); j.params.pulse_width = 0.50f; }      /* slider at 50 % */
static void j_pw_knob100(void) { j_only(0, 1, 0, 0); j.params.pulse_width = 1.00f; }      /* slider at 100 % */
static void j_pulse10(void)    { j_only(0, 1, 0, 0); j.params.pulse_width = 0.80f; }      /* ~10 % duty */
static void j_sub1(void)       { j_only(0, 0, 1, 0); j.params.sub_mode = M101_SUB_OCT1; }
static void j_sub2(void)       { j_only(0, 0, 1, 0); j.params.sub_mode = M101_SUB_OCT2; }
static void j_sub2p(void)      { j_only(0, 0, 1, 0); j.params.sub_mode = M101_SUB_OCT2_PULSE; }
static void j_saw_sub(void)    { j_only(0.85f, 0, 0.75f, 0); j.params.sub_mode = M101_SUB_OCT1; }
static void j_noise(void)      { j_only(0, 0, 0, 1); }
/* saw + sub (-1 oct) at three balances; levels follow the u^2 slider law */
static void j_mix_sub_quiet(void) { j_only(1, 0, 0.537f, 0); j.params.sub_mode = M101_SUB_OCT1; } /* sub RMS 6 dB under saw */
static void j_mix_equal_rms(void) { j_only(1, 0, 0.760f, 0); j.params.sub_mode = M101_SUB_OCT1; } /* same loudness */
static void j_mix_equal_pk(void)  { j_only(1, 0, 1.000f, 0); j.params.sub_mode = M101_SUB_OCT1; } /* both sliders full */

/* Hyde: one waveform; drift 0 unless named */
static void h_wave(int w)      { h.params.wave = w; h.params.drift = 0.0f; }
static void h_tri(void)        { h_wave(M10_WAVE_TRI); }
static void h_saw(void)        { h_wave(M10_WAVE_SAW); }
static void h_square(void)     { h_wave(M10_WAVE_PULSE); h.params.pulse_width = 0.0f; }
static void h_pulse25(void)    { h_wave(M10_WAVE_PULSE); h.params.pulse_width = 0.5556f; }
static void h_pulse10(void)    { h_wave(M10_WAVE_PULSE); h.params.pulse_width = 0.8889f; }
static void h_white(void)      { h_wave(M10_WAVE_NOISE); h.params.noise_color = M10_NOISE_WHITE; }
static void h_pink(void)       { h_wave(M10_WAVE_NOISE); h.params.noise_color = M10_NOISE_PINK; }
static void h_saw_drift(void)  { h_wave(M10_WAVE_SAW); h.params.drift = 0.6f; }
static void h_tri_drift(void)  { h_wave(M10_WAVE_TRI); h.params.drift = 0.6f; }

/* Sub on/off A/B: one held note, the sub slider flips between 0 and full
 * every second (saw stays full). C3 then C4, 8 s each. */
static void sub_toggle(const char *dir)
{
    char path[512];
    snprintf(path, sizeof path, "%s/jekyll_MIX_4_sub_on_off_every_second.wav", dir);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    unsigned frames = 0;
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, SR); put32(f, SR * 4); put16(f, 4); put16(f, 16);
    fwrite("data\0\0\0\0", 1, 8, f);
    static const int tn[2] = {48, 60};
    for (int n = 0; n < 2; ++n) {
        mono101_init(&j); j.raw = 1; j_only(1, 0, 0, 0); j.params.sub_mode = M101_SUB_OCT1; mono101_update(&j);
        mono101_note_on(&j, tn[n], 100);
        for (int sec = 0; sec < 8; ++sec) {
            j.params.sub = (sec & 1) ? 1.0f : 0.0f;          /* odd seconds: sub on */
            mono101_update(&j);
            for (int i = 0; i < SR; ++i) {
                float x;
                mono101_process(&j, &x, 1);
                int v = (int)lrint(0.33 * (double)x * 32767);
                put16(f, (unsigned)(int16_t)v); put16(f, (unsigned)(int16_t)v); ++frames;
            }
        }
        for (int i = 0; i < SR / 2; ++i) { put16(f, 0); put16(f, 0); ++frames; }
    }
    fseek(f, 4, SEEK_SET); put32(f, 36 + frames * 4);
    fseek(f, 40, SEEK_SET); put32(f, frames * 4);
    fclose(f);
    printf("  %-34s C3 then C4, sub off/on each second\n", "jekyll_MIX_4_sub_on_off_every_second");
}

/* Saw alone -> sub alone -> both, 2 s each, on C4 then C3: the clearest
 * way to hear what the sub adds. */
static void saw_sub_steps(const char *dir)
{
    char path[512];
    snprintf(path, sizeof path, "%s/jekyll_MIX_5_saw_then_sub_then_both.wav", dir);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    unsigned frames = 0;
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, SR); put32(f, SR * 4); put16(f, 4); put16(f, 16);
    fwrite("data\0\0\0\0", 1, 8, f);
    static const int tn[2] = {60, 48};
    static const float lv[3][2] = {{1, 0}, {0, 1}, {1, 1}};   /* saw, sub slider */
    for (int n = 0; n < 2; ++n)
        for (int st = 0; st < 3; ++st) {
            mono101_init(&j); j.raw = 1; j_only(lv[st][0], 0, lv[st][1], 0);
            j.params.sub_mode = M101_SUB_OCT1; mono101_update(&j);
            mono101_note_on(&j, tn[n], 100);
            for (int i = 0; i < 2 * SR; ++i) {
                float x;
                mono101_process(&j, &x, 1);
                float fade = i < 220 ? (float)i / 220.0f : i > 2 * SR - 220 ? (float)(2 * SR - i) / 220.0f : 1.0f;
                int v = (int)lrint(0.33 * (double)(x * fade) * 32767);
                put16(f, (unsigned)(int16_t)v); put16(f, (unsigned)(int16_t)v); ++frames;
            }
            for (int i = 0; i < SR / 4; ++i) { put16(f, 0); put16(f, 0); ++frames; }
        }
    fseek(f, 4, SEEK_SET); put32(f, 36 + frames * 4);
    fseek(f, 40, SEEK_SET); put32(f, frames * 4);
    fclose(f);
    printf("  %-34s C4 then C3: saw, sub, both (2 s each)\n", "jekyll_MIX_5_saw_then_sub_then_both");
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    printf("JEKYLL raw oscillator (no drive, filter, envelope or modulation)\n");
    write_wav(dir, "jekyll_01_saw", 0, j_saw);
    write_wav(dir, "jekyll_02_square_50", 0, j_square);
    write_wav(dir, "jekyll_03_pulse_duty25", 0, j_pulse25);
    write_wav(dir, "jekyll_03b_pulse_slider25", 0, j_pw_knob25);
    write_wav(dir, "jekyll_03c_pulse_slider50", 0, j_pw_knob50);
    write_wav(dir, "jekyll_03d_pulse_slider100", 0, j_pw_knob100);
    write_wav(dir, "jekyll_04_pulse_duty10", 0, j_pulse10);
    write_wav(dir, "jekyll_05_sub_minus1oct_square", 0, j_sub1);
    write_wav(dir, "jekyll_06_sub_minus2oct_square", 0, j_sub2);
    write_wav(dir, "jekyll_07_sub_minus2oct_pulse", 0, j_sub2p);
    write_wav(dir, "jekyll_08_saw_plus_sub", 0, j_saw_sub);
    write_wav(dir, "jekyll_09_noise", 0, j_noise);
    printf("JEKYLL before/after analog voicing (AC coupling + bandwidth)\n");
    raw_mode = 2;
    write_wav(dir, "jekyll_AB_saw_1_ideal", 0, j_saw);
    write_wav(dir, "jekyll_AB_square_1_ideal", 0, j_square);
    raw_mode = 1;
    write_wav(dir, "jekyll_AB_saw_2_analog", 0, j_saw);
    write_wav(dir, "jekyll_AB_square_2_analog", 0, j_square);
    printf("JEKYLL saw + sub (-1 oct) balance, written 3.5 dB lower so the sum fits\n");
    out_scale = 0.33;
    write_wav(dir, "jekyll_MIX_1_sub_6dB_under_saw", 0, j_mix_sub_quiet);
    write_wav(dir, "jekyll_MIX_2_sub_equal_loudness", 0, j_mix_equal_rms);
    write_wav(dir, "jekyll_MIX_3_both_sliders_full", 0, j_mix_equal_pk);
    out_scale = 0.42;
    sub_toggle(dir);
    saw_sub_steps(dir);
    printf("HYDE raw oscillator (drift 0 unless named)\n");
    write_wav(dir, "hyde_01_triangle", 1, h_tri);
    write_wav(dir, "hyde_02_saw", 1, h_saw);
    write_wav(dir, "hyde_03_square_50", 1, h_square);
    write_wav(dir, "hyde_04_pulse_25", 1, h_pulse25);
    write_wav(dir, "hyde_05_pulse_10", 1, h_pulse10);
    write_wav(dir, "hyde_06_white_noise", 1, h_white);
    write_wav(dir, "hyde_07_pink_noise", 1, h_pink);
    write_wav(dir, "hyde_08_saw_with_drift", 1, h_saw_drift);
    write_wav(dir, "hyde_09_triangle_with_drift", 1, h_tri_drift);
    return 0;
}
