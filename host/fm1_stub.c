/* Host stand-ins for the FM-1 engine library calls the panel UI makes:
 * a fake sequencer/arpeggiator with a little pattern, for the screenshots. */
#include "instrument.h"
#include "fm1_engine_control.h"
#include <string.h>
#include "audio_output.h"
volatile uint8_t fm1_audio_hot;
unsigned fm1_audio_load_read(void) { return 43; }

static struct groove_step seq[8][64];
static unsigned len[8] = {16, 16, 32, 16, 16, 16, 16, 16}, arp_on[8], arp[8][6] = {{0}};
static unsigned chan[8] = {0, 1, 2, 3, 4, 5, 6, 9}, clock_mode, tempo = 120, recording;
static int seeded;
static void seed(void)
{
    if (seeded) return;
    seeded = 1;
    static const uint8_t riff[16] = {36, 0, 48, 36, 0, 39, 0, 43, 36, 0, 46, 0, 48, 0, 43, 41};
    for (unsigned i = 0; i < 16; ++i)
        if (riff[i]) { seq[2][i].note = riff[i]; seq[2][i].velocity = 100; }
    for (unsigned i = 0; i < 16; i += 3) { seq[3][i].note = (uint8_t)(60 + i); seq[3][i].velocity = 100; }
    arp[2][1] = 2; arp[2][2] = 1; arp[2][3] = 1; arp[2][4] = 12;
}
void fm1_audio_stats_read(struct fm1_audio_stats *s) { memset(s, 0, sizeof *s); }
void fm1_engine_stats_read(struct fm1_engine_stats *s) { memset(s, 0, sizeof *s); }
unsigned fm1_engine_output_level(void) { return 100; }
unsigned groove_arp_enabled(unsigned t) { seed(); return arp_on[t & 7]; }
void groove_arp_set(unsigned t, unsigned on) { arp_on[t & 7] = on; }
unsigned groove_arp_setting(unsigned t, unsigned p) { seed(); return p < 6 ? arp[t & 7][p] : 0; }
void groove_arp_edit(unsigned t, unsigned p, int d) { if (p < 6) arp[t & 7][p] = (unsigned)((int)arp[t & 7][p] + d) & 3U; }
unsigned groove_clock_mode(void) { return clock_mode; }
void groove_settings_clock(unsigned m) { clock_mode = m; }
unsigned groove_edit_cursor(void) { return 0; }
void groove_edit_record(unsigned on, unsigned t, unsigned s) { (void)t; (void)s; recording = on; }
unsigned groove_edit_recording(void) { return recording; }
void groove_get_view(unsigned t, unsigned s, struct groove_view *v)
{
    (void)s; seed();
    memset(v, 0, sizeof *v);
    v->playing = 1; v->play_step = 5; v->sequence_length = (uint8_t)len[t & 7]; v->tempo = (uint16_t)tempo;
}
unsigned groove_midi_input_channel(unsigned t) { return chan[t & 7]; }
int groove_settings_track(unsigned t, unsigned p, int d) { if (p == 1) chan[t & 7] = (unsigned)((int)chan[t & 7] + d) & 15U; return 0; }
uint8_t stub_posts[64][3]; unsigned stub_nposts;     /* what the panel sent the instrument */
int groove_midi_local(const uint8_t *m, size_t n) { if (n == 3 && stub_nposts < 64) memcpy(stub_posts[stub_nposts++], m, 3); return 0; }
unsigned groove_project_slot(void) { return 0; }
int groove_project_save_slot(unsigned slot) { (void)slot; return 0; }
static uint8_t lib[4][4096]; static int lib_stored[4];
int groove_fm_library_voice(unsigned b, unsigned v, uint8_t raw[128]) { if (b >= 4 || v >= 32 || !lib_stored[b]) return 1; memcpy(raw, lib[b] + v * 128, 128); return 0; }
int groove_fm_library_read(unsigned b, uint8_t raw[4096]) { if (b >= 4) return -7; memcpy(raw, lib[b], 4096); return 0; }
int groove_fm_library_write(unsigned b, const uint8_t raw[4096]) { if (b >= 4) return -7; for (unsigned i = 0; i < 4096; ++i) if (raw[i] > 127) return -7; memcpy(lib[b], raw, 4096); lib_stored[b] = 1; return 0; }
void groove_sequence_edit(unsigned t, unsigned s, unsigned note, unsigned vel) { seq[t & 7][s & 63].note = (uint8_t)note; seq[t & 7][s & 63].velocity = (uint8_t)vel; }
void groove_sequence_replace(unsigned t, unsigned first, const struct groove_step *c, unsigned n) { for (unsigned i = 0; i < n && first + i < 64; ++i) seq[t & 7][first + i] = c[i]; }
unsigned groove_sequence_length(unsigned t) { return len[t & 7]; }
void groove_sequence_length_set(unsigned t, unsigned n) { len[t & 7] = n; }
void groove_sequence_read(unsigned t, unsigned first, struct groove_step *c, unsigned n)
{
    seed();
    for (unsigned i = 0; i < n; ++i) c[i] = seq[t & 7][(first + i) & 63];
}
unsigned groove_tempo_current(void) { return tempo; }
void groove_tempo_edit(int d) { tempo = (unsigned)((int)tempo + d); }

/* USB MIDI out: keep what SEND SCENE sends, for the host test. */
uint8_t stub_usb[512];
unsigned stub_usb_len;
int fm1_midi_send_port(unsigned port, const uint8_t *m, size_t n)
{
    if (port != FM1_MIDI_USB || !m || !n || n > 128) return -1;
    if (stub_usb_len + n <= sizeof stub_usb) { memcpy(stub_usb + stub_usb_len, m, n); stub_usb_len += (unsigned)n; }
    return 0;
}
unsigned groove_pad_count(unsigned t) { (void)t; return 0; }
int groove_source_set(unsigned t, unsigned type) { (void)t; (void)type; return 0; }
