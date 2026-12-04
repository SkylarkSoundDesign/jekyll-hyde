/* Render notes through the complete HYDE engine (VCO, drive, Sallen-Key VCF,
 * AHDSR, VCA) to a WAV, for A/B against the original.
 *
 *   ./jh_note10 out.wav note=24 gate=1 note2=48 t2=1 tail=0.5 wave=1 cutoff=1 ...
 *
 * Keys (0..1 panel positions unless noted): note note2 t2 note3 t3 (MIDI, s),
 * gate tail (s), scale (output gain, default 0.3), raw (1 = oscillator only),
 * wave (0 tri 1 saw 2 pulse 3 noise), noise_color, range (0..3), pw, pwm, drift,
 * drive, teeth, cutoff, reso, env, mg, kbd, attack hold decay sustain release,
 * mg_rate mg_shape mg_pitch eg_pitch glide volume.  Defaults: filter open,
 * no modulation, sustain 1, drift 0. */
#include "../app/jekyllhyde/mono10.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(FILE *f, uint32_t v) { for (int i = 0; i < 4; ++i) fputc((int)((v >> (8 * i)) & 255), f); }
static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: jh_note10 out.wav key=value ...\n"); return 1; }
    static mono10_t s;
    mono10_init(&s);
    mono10_params_t *p = &s.params;
    p->drift = 0; p->cutoff = 1; p->resonance = 0; p->env_amount = 0; p->mg_amount = 0; p->key_track = 0;
    p->attack = 0; p->hold = 0; p->decay = 0.5f; p->sustain = 1; p->release = 0.1f; p->volume = 1;
    p->glide_mode = TM_GLIDE_OFF; p->wave = M10_WAVE_SAW;
    int note = 36, note2 = -1, note3 = -1, raw = 0; double gate = 1.5, tail = 0.5, scale = 0.3, t2 = 0, t3 = 0;
    for (int i = 2; i < argc; ++i) {
        char key[32]; double v;
        if (sscanf(argv[i], "%31[^=]=%lf", key, &v) != 2) { fprintf(stderr, "bad arg %s\n", argv[i]); return 1; }
        float u = (float)v;
        if (!strcmp(key, "note")) note = (int)v;
        else if (!strcmp(key, "note2")) note2 = (int)v;
        else if (!strcmp(key, "t2")) t2 = v;
        else if (!strcmp(key, "note3")) note3 = (int)v;
        else if (!strcmp(key, "t3")) t3 = v;
        else if (!strcmp(key, "gate")) gate = v;
        else if (!strcmp(key, "tail")) tail = v;
        else if (!strcmp(key, "scale")) scale = v;
        else if (!strcmp(key, "raw")) raw = (int)v;
        else if (!strcmp(key, "wave")) p->wave = (int)v;
        else if (!strcmp(key, "noise_color")) p->noise_color = (int)v;
        else if (!strcmp(key, "range")) p->range = (int)v;
        else if (!strcmp(key, "pw")) p->pulse_width = u;
        else if (!strcmp(key, "pwm")) p->pwm = u;
        else if (!strcmp(key, "drift")) p->drift = u;
        else if (!strcmp(key, "drive")) p->drive = u;
        else if (!strcmp(key, "teeth")) p->teeth = u;
        else if (!strcmp(key, "cutoff")) p->cutoff = u;
        else if (!strcmp(key, "reso")) p->resonance = u;
        else if (!strcmp(key, "env")) p->env_amount = u;
        else if (!strcmp(key, "mg")) p->mg_amount = u;
        else if (!strcmp(key, "kbd")) p->key_track = u;
        else if (!strcmp(key, "attack")) p->attack = u;
        else if (!strcmp(key, "hold")) p->hold = u;
        else if (!strcmp(key, "decay")) p->decay = u;
        else if (!strcmp(key, "sustain")) p->sustain = u;
        else if (!strcmp(key, "release")) p->release = u;
        else if (!strcmp(key, "mg_rate")) p->mg_rate = u;
        else if (!strcmp(key, "mg_shape")) p->mg_shape = u;
        else if (!strcmp(key, "mg_pitch")) p->mg_to_pitch = u;
        else if (!strcmp(key, "eg_pitch")) p->eg_to_pitch = u;
        else if (!strcmp(key, "glide")) { p->glide = u; p->glide_mode = TM_GLIDE_ON; }
        else if (!strcmp(key, "volume")) p->volume = u;
        else if (!strcmp(key, "tune")) p->tune = (float)(v / 127.0);      /* CC value */
        else if (!strcmp(key, "fine")) p->fine = (float)(v / 127.0);      /* CC value */
        else if (!strcmp(key, "k")) { extern float jh_hyde_k; jh_hyde_k = u; }
        else { fprintf(stderr, "unknown key %s\n", key); return 1; }
    }
    s.raw = raw;
    mono10_update(&s);
    s.cut_s = s.cutoff_oct;
    FILE *f = fopen(argv[1], "wb");
    if (!f) { perror(argv[1]); return 1; }
    unsigned frames = (unsigned)((gate + tail) * 44100), on = (unsigned)(gate * 44100);
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, 44100); put32(f, 44100 * 4); put16(f, 4); put16(f, 16);
    fwrite("data\0\0\0\0", 1, 8, f);
    mono10_note_on(&s, note, 100);
    double peak = 0;
    for (unsigned i = 0; i < frames; ++i) {
        if (note2 >= 0 && i == (unsigned)(t2 * 44100)) { mono10_note_off(&s, note); mono10_note_on(&s, note2, 100); note = note2; }
        if (note3 >= 0 && i == (unsigned)(t3 * 44100)) { mono10_note_off(&s, note); mono10_note_on(&s, note3, 100); note = note3; }
        if (i == on) mono10_note_off(&s, note);
        float x;
        mono10_process(&s, &x, 1);
        double y = scale * (double)x;
        if (fabs(y) > peak) peak = fabs(y);
        int q = (int)lrint((y > 1 ? 1 : y < -1 ? -1 : y) * 32767);
        put16(f, (unsigned)(int16_t)q); put16(f, (unsigned)(int16_t)q);
    }
    put32(f, 0);
    fseek(f, 4, SEEK_SET); put32(f, 36 + frames * 4);
    fseek(f, 40, SEEK_SET); put32(f, frames * 4);
    fclose(f);
    printf("%s: %.2f s, peak %.1f dBFS%s\n", argv[1], gate + tail, 20 * log10(peak > 0 ? peak : 1e-9), peak > 1 ? "  CLIPPED: lower scale=" : "");
    return 0;
}
