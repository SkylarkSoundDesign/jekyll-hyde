/* Envelope / VCA punch probe: plays single notes through both engines and
 * measures the envelope generator (EG) and the VCA gain actually applied.
 *   make -C host probe
 */
#include "../app/jekyllhyde/mono101.h"
#include "../app/jekyllhyde/mono10.h"
#include <math.h>
#include <stdio.h>

#define N 44100 * 3
static float env_trace[N], amp_trace[N];
static mono101_t j;
static mono10_t h;

static int first_at_or_above(const float *t, float v) { for (int i = 0; i < N; ++i) if (t[i] >= v) return i; return -1; }
static int first_below_after(const float *t, int from, float v) { for (int i = from; i < N; ++i) if (t[i] <= v) return i; return -1; }
static int argmax(const float *t) { int k = 0; for (int i = 1; i < N; ++i) if (t[i] > t[k]) k = i; return k; }
static double ms(int samples) { return samples < 0 ? -1.0 : samples * 1000.0 / 44100.0; }

static void setup(int hyde, float attack, float decay)
{
    if (!hyde) {
        mono101_init(&j); j.params.attack = attack; j.params.decay = decay; j.params.sustain = 0;
        j.params.release = decay; mono101_update(&j);
    } else {
        mono10_init(&h); h.params.attack = attack; h.params.decay = decay; h.params.sustain = 0;
        h.params.release = decay; mono10_update(&h);
    }
}
static void note(int hyde, int on)
{
    if (!hyde) { if (on) mono101_note_on(&j, 48, 127); else mono101_note_off(&j, 48); }
    else { if (on) mono10_note_on(&h, 48, 127); else mono10_note_off(&h, 48); }
}
static void step(int hyde, int i)
{
    float b[1];
    if (!hyde) { mono101_process(&j, b, 1); env_trace[i] = j.env.value; amp_trace[i] = j.amp; }
    else { mono10_process(&h, b, 1); env_trace[i] = h.env.value; amp_trace[i] = h.amp; }
}
static void run(int hyde, float attack, float decay)
{
    setup(hyde, attack, decay);
    note(hyde, 1);
    for (int i = 0; i < N; ++i) step(hyde, i);
}

int main(void)
{
    static const float knob[] = {0.0f, 0.1f, 0.25f, 0.4f, 0.5f, 0.75f, 1.0f};
    printf("POT LAW (both engines)\n  knob   attack     decay/release (to -40 dB)\n");
    for (unsigned i = 0; i < 7; ++i)
        printf("  %4.2f  %8.1f ms  %8.1f ms\n", (double)knob[i], 1000.0 * (double)tm_attack_time(knob[i]),
               1000.0 * (double)tm_decay_time(knob[i]));

    for (int e = 0; e < 2; ++e) {
        printf("\n%s  (EG = envelope generator, VCA = gain actually applied)\n", e ? "HYDE" : "JEKYLL");
        printf("  attack knob   EG->90%%    EG->100%%   VCA->90%%   VCA peak\n");
        for (unsigned i = 0; i < 4; ++i) {
            run(e, knob[i], 0.6f);
            int p = argmax(amp_trace);
            printf("  %4.2f        %6.2f ms  %6.2f ms  %6.2f ms   %.3f\n", (double)knob[i],
                   ms(first_at_or_above(env_trace, 0.9f)), ms(first_at_or_above(env_trace, 1.0f)),
                   ms(first_at_or_above(amp_trace, 0.9f * amp_trace[p])), (double)amp_trace[p]);
        }
        printf("  decay knob   -3 dB     -10 dB    -20 dB    -40 dB   (from the peak, sustain 0)\n");
        for (unsigned i = 0; i < 6; ++i) {
            run(e, 0.0f, knob[i]);
            int p = argmax(env_trace);
            printf("  %4.2f      %7.2f   %7.2f   %7.1f   %7.1f  ms\n", (double)knob[i],
                   ms(first_below_after(env_trace, p, 0.7079f) - p), ms(first_below_after(env_trace, p, 0.3162f) - p),
                   ms(first_below_after(env_trace, p, 0.1f) - p), ms(first_below_after(env_trace, p, 0.01f) - p));
        }
        /* Retrigger: 16th-note bassline at 125 BPM, decay knob 0.6, gate 50 %. */
        setup(e, 0.0f, 0.6f);
        int idx = 0;
        float lowest_after_retrigger = 1.0f, at_retrigger = 0.0f;
        for (int n = 0; n < 4; ++n) {
            if (n == 3) at_retrigger = (float)env_trace[idx - 1];
            note(e, 1);
            for (int k = 0; k < 2646; ++k, ++idx) {
                step(e, idx);
                if (n == 3 && k < 200 && env_trace[idx] < lowest_after_retrigger) lowest_after_retrigger = env_trace[idx];
            }
            note(e, 0);
            for (int k = 0; k < 2646; ++k, ++idx) step(e, idx);
        }
        printf("  retrigger (16ths @125 BPM, decay 0.6): EG %.3f just before note 4, lowest after its note-on %.3f -> %s\n",
               (double)at_retrigger, (double)lowest_after_retrigger,
               lowest_after_retrigger >= at_retrigger - 1e-6f ? "continues from current value (no reset)" : "RESET TO 0");
    }
    return 0;
}
