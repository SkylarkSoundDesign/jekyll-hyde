/* Render one note through the complete JEKYLL engine (VCO, voicing, ladder,
 * envelope, VCA) with any parameters, to a WAV for A/B against the original.
 *
 *   ./jh_note out.wav note=36 gate=1.5 tail=1.0 saw=1 cutoff=0.5 env=0.5 \
 *             reso=0 kbd=0.5 decay=0.5 sustain=0 attack=0 release=0.3
 *
 * Every key is a 0..1 front-panel position unless noted:
 *   note (MIDI), gate/tail (seconds), saw pulse sub noise pw cutoff reso env
 *   lfo (VCF) lfo_rate lfo_pitch (MOD) kbd drive attack decay sustain release volume,
 *   note2/t2, note3/t3 (later keys), glide, glide_mode,
 *   sub_mode (0..2), lfo_wave (0 tri, 1 square, 2 random, 3 noise),
 *   pwm_source (0 LFO, 1 MAN, 2 ENV), vca (0 env, 1 gate)            */
#include "../app/jekyllhyde/mono101.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(FILE *f, uint32_t v) { for (int i = 0; i < 4; ++i) fputc((int)((v >> (8 * i)) & 255), f); }
static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: jh_note out.wav key=value ...\n"); return 1; }
    static mono101_t s;
    mono101_init(&s);
    mono101_params_t *p = &s.params;
    /* neutral starting point: one saw, no modulation, sustain 0 */
    p->saw = 1; p->pulse = 0; p->sub = 0; p->noise = 0; p->resonance = 0; p->drive = 0;
    p->env_amount = 0; p->key_track = 0; p->lfo_amount = 0; p->attack = 0; p->sustain = 0;
    p->decay = 0.5f; p->release = 0.3f; p->volume = 1;
    int note = 36, note2 = -1, note3 = -1; double gate = 1.5, tail = 1.0, scale = 0.3, t2 = 0, t3 = 0;
    for (int i = 2; i < argc; ++i) {
        char key[32]; double v;
        if (sscanf(argv[i], "%31[^=]=%lf", key, &v) != 2) { fprintf(stderr, "bad arg %s\n", argv[i]); return 1; }
        float u = (float)v;
        if (!strcmp(key, "note")) note = (int)v;
        else if (!strcmp(key, "gate")) gate = v;
        else if (!strcmp(key, "note2")) note2 = (int)v;     /* next key at t2 (old key released) */
        else if (!strcmp(key, "t2")) t2 = v;
        else if (!strcmp(key, "note3")) note3 = (int)v;
        else if (!strcmp(key, "t3")) t3 = v;
        else if (!strcmp(key, "glide")) p->glide = u;
        else if (!strcmp(key, "glide_mode")) p->glide_mode = (int)v;
        else if (!strcmp(key, "scale")) scale = v;     /* output gain (default 0.3) */
        else if (!strcmp(key, "tail")) tail = v;
        else if (!strcmp(key, "saw")) p->saw = u;
        else if (!strcmp(key, "pulse")) p->pulse = u;
        else if (!strcmp(key, "sub")) p->sub = u;
        else if (!strcmp(key, "noise")) p->noise = u;
        else if (!strcmp(key, "pw")) p->pulse_width = u;
        else if (!strcmp(key, "cutoff")) p->cutoff = u;
        else if (!strcmp(key, "reso")) p->resonance = u;
        else if (!strcmp(key, "env")) p->env_amount = u;
        else if (!strcmp(key, "lfo")) p->lfo_amount = u;
        else if (!strcmp(key, "lfo_rate")) p->lfo_rate = u;
        else if (!strcmp(key, "lfo_pitch")) p->lfo_to_pitch = u;   /* MOD slider */
        else if (!strcmp(key, "lfo_wave")) p->lfo_wave = (int)v;
        else if (!strcmp(key, "kbd")) p->key_track = u;
        else if (!strcmp(key, "drive")) p->drive = u;
        else if (!strcmp(key, "attack")) p->attack = u;
        else if (!strcmp(key, "decay")) p->decay = u;
        else if (!strcmp(key, "sustain")) p->sustain = u;
        else if (!strcmp(key, "release")) p->release = u;
        else if (!strcmp(key, "volume")) p->volume = u;
        else if (!strcmp(key, "sub_mode")) p->sub_mode = (int)v;
        else if (!strcmp(key, "mix_pulse")) { extern float jh_mix_pulse; jh_mix_pulse = u; }
        else if (!strcmp(key, "mix_sub")) { extern float jh_mix_sub; jh_mix_sub = u; }
        else if (!strcmp(key, "mix_in")) { extern float jh_mix_in; jh_mix_in = u; }
        else if (!strcmp(key, "noise_gain")) { extern float jh_noise_gain; jh_noise_gain = u; }
        else if (!strcmp(key, "noise_fc")) { extern float jh_noise_fc; jh_noise_fc = u; }
        else if (!strcmp(key, "noise_k")) { extern float jh_noise_k; jh_noise_k = u; }
        else if (!strcmp(key, "pwm_source")) p->pwm_source = (int)v;
        else if (!strcmp(key, "vca")) p->vca_mode = (int)v;
        else { fprintf(stderr, "unknown key %s\n", key); return 1; }
    }
    mono101_update(&s);
    s.cut_s = s.cutoff_oct;
    FILE *f = fopen(argv[1], "wb");
    if (!f) { perror(argv[1]); return 1; }
    unsigned frames = (unsigned)((gate + tail) * 44100), on = (unsigned)(gate * 44100);
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, 44100); put32(f, 44100 * 4); put16(f, 4); put16(f, 16);
    fwrite("data\0\0\0\0", 1, 8, f);
    mono101_note_on(&s, note, 100);
    double peak = 0;
    for (unsigned i = 0; i < frames; ++i) {
        if (note2 >= 0 && i == (unsigned)(t2 * 44100)) { mono101_note_off(&s, note); mono101_note_on(&s, note2, 100); note = note2; }
        if (note3 >= 0 && i == (unsigned)(t3 * 44100)) { mono101_note_off(&s, note); mono101_note_on(&s, note3, 100); note = note3; }
        if (i == on) mono101_note_off(&s, note);
        float x;
        mono101_process(&s, &x, 1);
        double y = scale * (double)x;           /* headroom: raw engine output can exceed 1 */
        if (fabs(y) > peak) peak = fabs(y);
        int q = (int)lrint((y > 1 ? 1 : y < -1 ? -1 : y) * 32767);
        put16(f, (unsigned)(int16_t)q); put16(f, (unsigned)(int16_t)q);
    }
    put32(f, 0);
    fseek(f, 4, SEEK_SET); put32(f, 36 + frames * 4);
    fseek(f, 40, SEEK_SET); put32(f, frames * 4);
    fclose(f);
    printf("%s: note %d, %.2f s, peak %.1f dBFS%s\n", argv[1], note, gate + tail, 20 * log10(peak > 0 ? peak : 1e-9), peak > 1 ? "  CLIPPED: lower scale=" : "");
    return 0;
}
