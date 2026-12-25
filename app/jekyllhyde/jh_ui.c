/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* JEKYLL/HYDE panel UI. Control task only; talks to the audio side through
 * jh_local_in() (MIDI messages) and jh_status_read() (snapshot). */
#include "jh_ui.h"
#include "jh_bridge.h"
#include "mono101.h"
#include "jh_fx.h"
#include "instrument.h"
#include "fm1_engine_control.h"
#include "audio_output.h"
#include "fm_patch.h"
#include "jh_presets.h"
#include <stdlib.h>
#include <string.h>
/* Panel code runs a few times per frame: build it for size, not speed. */
#if defined(__clang__) && !defined(FM1_HOST_TEST)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
#endif

enum { W = 240, H = 240, BAND = 8, BANDS = H / BAND };
enum { OCT_DOWN, OCT_UP, FX, SCL, ENV, LFO, EDIT, GLO, HOME, SAVE, ARP, SEQ, PLAY, REC };
#define BTN(b) (1U << (b))

#define RGB(r, g, b) (uint16_t)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3))
#define C_BG     RGB(0, 0, 0)
#define C_PANEL  RGB(26, 26, 32)
#define C_LINE   RGB(64, 64, 76)
#define C_TEXT   RGB(236, 236, 228)
#define C_DIM    RGB(118, 118, 132)
#define C_JEK    RGB(130, 214, 255)      /* Jekyll: cool, clean ivory-cyan */
#define C_JEK_DK RGB(18, 52, 72)
#define C_HYD    RGB(255, 44, 58)        /* Hyde: arterial red */
#define C_HYD_DK RGB(86, 8, 16)
#define C_GOLD   RGB(255, 182, 40)       /* both personalities at once */

/* ------------------------------------------------------------------ font */
/* 5x7, column-major, bit 0 = top row. Digits, then A-Z. */
static const uint8_t font[36][5] = {
    {0x3e, 0x51, 0x49, 0x45, 0x3e}, {0, 0x42, 0x7f, 0x40, 0},       {0x42, 0x61, 0x51, 0x49, 0x46},
    {0x21, 0x41, 0x45, 0x4b, 0x31}, {0x18, 0x14, 0x12, 0x7f, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3c, 0x4a, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03}, {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x06, 0x49, 0x49, 0x29, 0x1e}, {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x7f, 0x49, 0x49, 0x49, 0x36},
    {0x3e, 0x41, 0x41, 0x41, 0x22}, {0x7f, 0x41, 0x41, 0x22, 0x1c}, {0x7f, 0x49, 0x49, 0x49, 0x41},
    {0x7f, 0x09, 0x09, 0x09, 0x01}, {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x7f, 0x08, 0x08, 0x08, 0x7f},
    {0, 0x41, 0x7f, 0x41, 0},       {0x20, 0x40, 0x41, 0x3f, 0x01}, {0x7f, 0x08, 0x14, 0x22, 0x41},
    {0x7f, 0x40, 0x40, 0x40, 0x40}, {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f},
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, {0x7f, 0x09, 0x09, 0x09, 0x06}, {0x3e, 0x41, 0x51, 0x21, 0x5e},
    {0x7f, 0x09, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7f, 0x01, 0x01},
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, {0x1f, 0x20, 0x40, 0x20, 0x1f}, {0x3f, 0x40, 0x38, 0x40, 0x3f},
    {0x63, 0x14, 0x08, 0x14, 0x63}, {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}};
static const uint8_t punct[][6] = {
    {'/', 0x20, 0x10, 0x08, 0x04, 0x02}, {'-', 0x08, 0x08, 0x08, 0x08, 0x08},
    {'.', 0x00, 0x60, 0x60, 0x00, 0x00}, {'&', 0x36, 0x49, 0x55, 0x22, 0x50},
    {'\'', 0x00, 0x05, 0x03, 0x00, 0x00}, {'#', 0x14, 0x7f, 0x14, 0x7f, 0x14},
    {'>', 0x00, 0x41, 0x22, 0x14, 0x08}, {'<', 0x08, 0x14, 0x22, 0x41, 0x00},
    {'%', 0x23, 0x13, 0x08, 0x64, 0x62}, {':', 0x00, 0x36, 0x36, 0x00, 0x00},
    {'+', 0x08, 0x08, 0x3e, 0x08, 0x08}, {'=', 0x14, 0x14, 0x14, 0x14, 0x14},
    {'!', 0x00, 0x00, 0x5f, 0x00, 0x00}, {'?', 0x02, 0x01, 0x51, 0x09, 0x06}};
static const uint8_t *glyph(char ch)
{
    static const uint8_t blank[5] = {0};
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch >= '0' && ch <= '9') return font[ch - '0'];
    if (ch >= 'A' && ch <= 'Z') return font[10 + ch - 'A'];
    for (unsigned i = 0; i < sizeof punct / sizeof punct[0]; ++i)
        if (punct[i][0] == (uint8_t)ch) return punct[i] + 1;
    return blank;
}

/* ------------------------------------------------------------- band canvas */
static uint16_t *bp;
static int by0, by1;

static void fill(int x, int y, int w, int h, uint16_t c)
{
    int x0 = x < 0 ? 0 : x, x1 = x + w > W ? W : x + w;
    int y0 = y < by0 ? by0 : y, y1 = y + h > by1 ? by1 : y + h;
    for (int yy = y0; yy < y1; ++yy) {
        uint16_t *p = bp + (yy - by0) * W;
        for (int xx = x0; xx < x1; ++xx) p[xx] = c;
    }
}
static void frame(int x, int y, int w, int h, int t, uint16_t c)
{
    fill(x, y, w, t, c); fill(x, y + h - t, w, t, c);
    fill(x, y, t, h, c); fill(x + w - t, y, t, h, c);
}
static int text_w(const char *s, int scale) { int n = (int)strlen(s); return n ? n * 6 * scale - scale : 0; }
static void text(int x, int y, const char *s, int scale, uint16_t c)
{
    if (y >= by1 || y + 7 * scale <= by0) return;
    for (; *s; ++s, x += 6 * scale) {
        const uint8_t *g = glyph(*s);
        for (int col = 0; col < 5; ++col)
            for (int row = 0; row < 7; ++row)
                if (g[col] & (1U << row)) fill(x + col * scale, y + row * scale, scale, scale, c);
    }
}
static void text_center(int cx, int y, const char *s, int scale, uint16_t c) { text(cx - text_w(s, scale) / 2, y, s, scale, c); }
static void text_right(int x, int y, const char *s, int scale, uint16_t c) { text(x - text_w(s, scale), y, s, scale, c); }
static uint32_t hash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
/* Hyde lettering: a dark ghost copy offset to the right, then the glyph
 * rows themselves sliced sideways by a few pixels. Deterministic per seed,
 * so it does not flicker unless the seed changes. */
static void text_glitch(int x, int y, const char *s, int scale, uint16_t c, uint32_t seed)
{
    if (y >= by1 || y + 7 * scale <= by0) return;
    text(x + scale, y + (scale > 1 ? 1 : 0), s, scale, C_HYD_DK);
    int i = 0;
    for (; *s; ++s, x += 6 * scale, ++i) {
        const uint8_t *g = glyph(*s);
        for (int row = 0; row < 7; ++row) {
            uint32_t h = hash(seed * 131U + (uint32_t)(i * 7 + row));
            int dx = (h % 5U) == 0 ? (int)(h >> 8) % (2 * scale + 1) - scale : 0;
            for (int col = 0; col < 5; ++col)
                if (g[col] & (1U << row)) fill(x + col * scale + dx, y + row * scale, scale, scale, c);
        }
    }
}
static void line(int x0, int y0, int x1, int y1, int t, uint16_t c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy;
    for (;;) {
        fill(x0 - t / 2, y0 - t / 2, t, t, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
    }
}

/* ------------------------------------------------------------- parameters */
enum { K_PCT, K_TUNE, K_BIP24, K_BEND, K_OPT, K_RATE, K_PITCH5, K_FINE, K_ERATE };
typedef struct { const char *label; uint8_t cc, kind, count; const char *const *options; } ctl_t;
typedef struct { const char *title; ctl_t c[4]; } page_t;

static const char *const o_range_j[] = {"16'", "8'", "4'", "2'"};
static const char *const o_range_h[] = {"32'", "16'", "8'", "4'"};
static const char *const o_pwmsrc[] = {"LFO", "MAN", "ENV"};
static const char *const o_subtype[] = {"-1 OCT", "-2 OCT", "-2 PLS"};
static const char *const o_vca[] = {"ENV", "GATE"};
static const char *const o_lfo_j[] = {"TRI", "SQR", "S&H", "NOISE"};
static const char *const o_trig[] = {"G+T", "GATE", "LFO"};
static const char *const o_sync[] = {"FREE", "TEMPO"};
static const char *const o_glide[] = {"OFF", "ON", "AUTO"};
static const char *const o_wave_h[] = {"TRI", "SAW", "PULSE", "NOISE"};
static const char *const o_noise[] = {"WHITE", "PINK"};
static const char *const o_prio[] = {"LOW", "LAST"};
static const char *const o_fmsrc[] = {"OSC", "SUB"};
static const char *const o_prepost[] = {"PRE", "POST"};
static const char *const o_heads[] = {"1", "2", "3", "1+2", "2+3", "1+3", "1+2+3"};
static const char *const o_voices[] = {"1:1", "1:3", "2:2", "3:1"};       /* Jekyll:Hyde */
static const char *const o_onoff[] = {"OFF", "ON"};
#define OPT(l, cc, o) {l, cc, K_OPT, sizeof o / sizeof o[0], o}
#define PCT(l, cc) {l, cc, K_PCT, 0, 0}
#define NONE {0, 0, 0, 0, 0}

enum { PAGES = 13, PAGE_VOICES = 9 };                               /* the most any engine has */
static unsigned page_count(unsigned e) { (void)e; return 13U; }
/* the four master-effect pages close each list; FX jumps to the first */
static unsigned page_fx(unsigned e) { return page_count(e) - 3U; }
static const page_t pages[2][PAGES] = {
    [JH_JEKYLL] = {
        {"VCO",    {OPT("RANGE", 14, o_range_j), {"TUNE", 86, K_TUNE, 0, 0}, PCT("PW", 21), OPT("PWM SRC", 15, o_pwmsrc)}},
        {"MIXER",  {PCT("SAW", 16), PCT("PULSE", 17), PCT("SUB", 18), PCT("NOISE", 20)}},
        {"VCF",    {PCT("CUTOFF", 74), PCT("RESO", 71), PCT("ENV", 24), PCT("KYBD", 26)}},
        {"LIQUID", {OPT("SUB OCT", 19, o_subtype), PCT("WARMTH", 27), PCT("FILTER FM", 22), OPT("FM SRC", 23, o_fmsrc)}},
        {"ENV",    {PCT("ATTACK", 73), PCT("DECAY", 75), PCT("SUSTAIN", 79), PCT("RELEASE", 72)}},
        {"LFO",    {OPT("SYNC", 82, o_sync), {"RATE", 76, K_RATE, 0, 0}, OPT("WAVE", 29, o_lfo_j), PCT("VIBRATO", 77)}},
        {"PLAY",   {PCT("GLIDE", 5), OPT("GLIDE", 30, o_glide), {"BEND", 87, K_BEND, 0, 0}, OPT("VCA", 28, o_vca)}},
        {"OUT",    {PCT("VOLUME", 7), {"PAN", 10, K_TUNE, 0, 0}, PCT("LFO>VCF", 25), PCT("VELOCITY", 85)}},
        {"VOICES", {OPT("VOICES", JH_CC_VOICES, o_voices), OPT("TRIGGER", 31, o_trig), NONE, NONE}},
        {"FX",     {PCT("ECHO SEND", 94), PCT("SPRNG SEND", 91), PCT("ECHO VOL", 109), PCT("SPRNG VOL", 114)}},
        {"ECHO",   {OPT("HEADS", 106, o_heads), {"RATE", 107, K_ERATE, 0, 0}, PCT("INTENSITY", 108), PCT("TONE", 110)}},
        {"TAPE",   {OPT("SYNC", 116, o_onoff), OPT("PING PONG", 117, o_onoff), PCT("WOW", 111), NONE}},
        {"SPRING", {PCT("DECAY", 112), PCT("TONE", 113), PCT("DRIP", 115), NONE}}},
    [JH_HYDE] = {
        {"VCO",    {OPT("RANGE", 14, o_range_h), {"PITCH", 86, K_PITCH5, 0, 0}, {"FINE", 81, K_FINE, 0, 0}, OPT("WAVE", 15, o_wave_h)}},
        {"CHAOS",  {PCT("GRIT", 27), PCT("UNSTABLE", 17), PCT("PW", 21), PCT("MG>PW", 22)}},
        {"VCF",    {PCT("CUTOFF", 74), PCT("SCREAM", 71), PCT("ENV", 24), PCT("KYBD", 26)}},
        {"EG",     {PCT("ATTACK", 73), PCT("HOLD", 80), PCT("DECAY", 75), PCT("SUSTAIN", 79)}},
        {"MUTATE", {PCT("RELEASE", 72), {"EG>PITCH", 78, K_BIP24, 0, 0}, PCT("MG>VCF", 25), PCT("VELOCITY", 85)}},
        {"MG",     {PCT("RATE", 76), PCT("SHAPE", 29), PCT("MG>PITCH", 77), OPT("PRIORITY", 31, o_prio)}},
        {"PLAY",   {PCT("GLIDE", 5), OPT("GLIDE", 30, o_glide), {"BEND", 87, K_BEND, 0, 0}, PCT("VOLUME", 7)}},
        {"TEETH",  {PCT("TEETH", 28), OPT("POSITION", 23, o_prepost), {"PAN", 10, K_TUNE, 0, 0}, OPT("NOISE", 16, o_noise)}},
        {"VOICES", {OPT("VOICES", JH_CC_VOICES, o_voices), NONE, NONE, NONE}},
        {"FX",     {PCT("ECHO SEND", 94), PCT("SPRNG SEND", 91), PCT("ECHO VOL", 109), PCT("SPRNG VOL", 114)}},
        {"ECHO",   {OPT("HEADS", 106, o_heads), {"RATE", 107, K_ERATE, 0, 0}, PCT("INTENSITY", 108), PCT("TONE", 110)}},
        {"TAPE",   {OPT("SYNC", 116, o_onoff), OPT("PING PONG", 117, o_onoff), PCT("WOW", 111), NONE}},
        {"SPRING", {PCT("DECAY", 112), PCT("TONE", 113), PCT("DRIP", 115), NONE}}}};
/* PLAY-page macros on E3..E6 */
static const ctl_t macros[2][4] = {
    [JH_JEKYLL] = {PCT("CUTOFF", 74), PCT("RESO", 71), PCT("ENV", 24), PCT("WARMTH", 27)},
    [JH_HYDE] = {PCT("CUTOFF", 74), PCT("SCREAM", 71), PCT("ENV", 24), PCT("GRIT", 27)}};
/* 1-based UI page numbers (0 = PLAY) of the envelope and modulation pages */
static unsigned page_env(unsigned e) { return e == JH_HYDE ? 4U : 5U; }
static unsigned is_env_page(unsigned e, unsigned p) { return p == page_env(e) || (e == JH_HYDE && p == 5U); }
enum { PAGE_LFO = 6 };

static const char *const mode_names[JH_MODES] = {"JEKYLL", "HYDE", "SPLIT", "LAYER"};
static uint16_t engine_color(unsigned e) { return e == JH_HYDE ? C_HYD : C_JEK; }
static uint16_t engine_dark(unsigned e) { return e == JH_HYDE ? C_HYD_DK : C_JEK_DK; }
static uint16_t mode_color(unsigned m) { return m == JH_MODE_JEKYLL ? C_JEK : m == JH_MODE_HYDE ? C_HYD : C_GOLD; }

static void note_name(int note, char out[6])
{
    static const char *const n[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (note < 0) { strcpy(out, "--"); return; }
    int oct = note / 12 - 1;                  /* C4 = 60, the FM1's F3 = 53 */
    strcpy(out, n[note % 12]);
    size_t l = strlen(out);
    if (oct < 0) { out[l++] = '-'; oct = -oct; }
    out[l++] = (char)('0' + oct % 10);
    out[l] = 0;
}
static void format_value(const ctl_t *c, unsigned v, char out[12])
{
    int x;
    switch (c->kind) {
    case K_OPT:  strcpy(out, c->options[(v * c->count) >> 7]); return;
    case K_ERATE: jh_fx_rate_text(v, jh_cc_value(JH_JEKYLL, 116) >= 64U, out); return;
    case K_RATE: mono101_rate_text((float)v * (1.0f / 127.0f), jh_cc_value(JH_JEKYLL, 82) >= 64U, out); return;
    case K_TUNE: x = (int)v - 64; break;                         /* cents / pan */
    case K_FINE: x = (int)v - 64; x = (x * 50 + (x >= 0 ? 31 : -32)) / (x >= 0 ? 63 : 64); break;  /* cents */
    case K_PITCH5: {                                              /* -5.0 .. +5.0, as on the panel */
        int d = (int)v - 64, t = (d * 50 + (d >= 0 ? 31 : -32)) / (d >= 0 ? 63 : 64), a = t < 0 ? -t : t;
        out[0] = t < 0 ? '-' : '+'; out[1] = (char)('0' + a / 10); out[2] = '.'; out[3] = (char)('0' + a % 10); out[4] = 0;
        return;
    }
    case K_BIP24: {                                               /* matches mono10_update */
        float d = (float)v / 127.0f - 0.5f, m = (d < 0 ? -d : d) - 0.02f;
        m = m > 0 ? m / 0.48f : 0;
        x = (int)((d < 0 ? -m : m) * m * 24.0f + (d < 0 ? -0.5f : 0.5f));
        break;
    }
    case K_BEND: x = (int)((v * 13U) >> 7); break;
    default:     x = (int)((v * 100U + 63U) / 127U); break;
    }
    char tmp[12]; int i = 0, neg = x < 0;
    if (neg) x = -x;
    do { tmp[i++] = (char)('0' + x % 10); x /= 10; } while (x);
    int o = 0;
    if (neg) out[o++] = '-'; else if (c->kind == K_TUNE || c->kind == K_BIP24 || c->kind == K_FINE) out[o++] = '+';
    while (i) out[o++] = tmp[--i];
    if (c->kind == K_BEND || c->kind == K_BIP24) { out[o++] = ' '; out[o++] = 'S'; out[o++] = 'T'; }
    if (c->kind == K_FINE) { out[o++] = ' '; out[o++] = 'C'; out[o++] = 'T'; }
    out[o] = 0;
}

/* ------------------------------------------------------------- UI state */
enum { VIEW_BOOT, VIEW_PLAY, VIEW_EDIT, VIEW_INTRO, VIEW_SEQ, VIEW_ARP, VIEW_GLOBAL, VIEW_SAFE };
enum { OV_NONE, OV_SEQ, OV_ARP, OV_GLOBAL };
#define INTRO_MS 3600U                     /* power-on intro, skippable */
#define INTRO_STEP_MS 40U
typedef struct {
    uint8_t view, page, mode, focus, split, morph, scene, user, boot_step, intro_step;
    int8_t note[2], chord[2][3], octave;
    uint8_t voices, load, load_max, click;
    uint8_t level[2];
    uint8_t value[4];               /* the four controls on screen */
    uint8_t envelope[5];            /* A H D S R for the envelope sketch */
    uint8_t toast_id;
    char toast[24];
    /* sequencer / arpeggiator / global pages */
    uint8_t trk, playing, rec, beat_off, arp_on, clock, ccmap;     /* trk: engine of the SEQ / ARP page */
    uint8_t ch[2], arp[6];
    uint16_t tempo;
    /* sequencer page */
    uint8_t ns_len, ns_run, ns_entry, ns_rate, ns_gate, ns_pos, ns_cursor, ns_xon, ns_first;
    int8_t ns_xpose;
    uint8_t ns_steps[16];
} view_t;

static struct {
    uint8_t active, started, released, page, intro, intro_done, booted, safe;
    uint32_t intro_at;
    int8_t octave;
    uint32_t prev_buttons, prev_keys, boot_at, toast_until, toast_serial;
    uint8_t key_note[27];
    uint8_t cache[2][128];
    uint32_t cache_at[2][128];
    char toast[24];
    uint8_t leds[8];
    uint16_t btn_led;                  /* button LEDs as last written */
    uint32_t user_mask;                /* sound places holding a saved user sound */
    uint8_t save_pick, save_slot;      /* SAVE pressed once: choosing the place */
    /* trk: engine of the SEQ / ARP page; entry_e: engine in step entry (0xff none) */
    uint8_t overlay, trk, entry_e, glo_down, glo_used, arp_down, arp_long, save_ov, midi_pc, step_keys, last_focus;
    uint8_t load, load_max;            /* processor load: last half second, highest since GLOBAL was opened */
    uint32_t arp_ms, health_at, health_under, health_over;
    uint8_t dump_part;                 /* SEND SCENE: next part to send, 0 = idle */
    uint8_t gsave_down, send_all, sent; /* GLOBAL SAVE held: SEND ALL user sounds */
    uint32_t gsave_at;
    uint8_t ns_loaded;                 /* the 3 s boot load is done */
    uint32_t enc_at[7];                /* knob acceleration: time of the last detent */
    int8_t enc_dir[7];
    uint8_t key_how[27];               /* how: bits 0/1 Jekyll direct / arpeggiator, bits 2/3 Hyde, 4/5 arp note held back */
    uint8_t arp_wait;                  /* arpeggiator start held for the grid (jh_bridge.c) */
    uint32_t key_led;                  /* key LEDs as lit */
    uint32_t arp_mark[2];
    uint8_t painting, paint_band, force;
    uint32_t band_sig[BANDS];
} ui = { .active = 1, .entry_e = 0xff };
static view_t view, drawn;
static struct jh_status st;

static unsigned value_of(unsigned e, unsigned cc, uint32_t now)
{
    if (cc < 128 && now - ui.cache_at[e][cc] < 200U) return ui.cache[e][cc];
    return jh_cc_value(e, cc);
}
static void send(uint8_t status, uint8_t a, uint8_t b, size_t n)
{
    uint8_t m[3] = {status, a, b};
    (void)jh_local_in(m, n);
}
static void set_cc(unsigned e, unsigned cc, unsigned v, uint32_t now)
{
    ui.cache[e][cc] = (uint8_t)v;
    ui.cache_at[e][cc] = now;
    /* Channel 4 always edits Hyde; channel 3 edits the focus (= Jekyll here). */
    send((uint8_t)(0xb0 | (e == JH_HYDE ? JH_CHANNEL_HYDE : JH_CHANNEL_PERFORM)), (uint8_t)cc, (uint8_t)v, 3);
}
static void toast(const char *s, uint32_t now)
{
    strncpy(ui.toast, s, sizeof ui.toast - 1);
    ui.toast_until = now + 900U;
    ++ui.toast_serial;
}
/* ---- arpeggiators: FM-1 track 3 is Jekyll's, track 4 Hyde's (the engine
 * library runs them; their notes come back through the sequencer path) */
static unsigned arp_track(unsigned e) { return e == JH_HYDE ? JH_TRACK_HYDE : JH_TRACK_PERFORM; }
static unsigned arp_channel(unsigned e) { return e == JH_HYDE ? JH_CHANNEL_HYDE : JH_CHANNEL_PERFORM; }
static void post(uint8_t a, uint8_t b, uint8_t c, size_t n)   /* into the FM-1 instrument */
{
    uint8_t m[3] = {a, b, c};
    (void)groove_midi_local(m, n);
}
/* Arpeggiator keys. One that starts an arpeggiator while the grid is in use
 * (a sequence runs, or the other arpeggiator plays) waits for the next
 * boundary of its rate, so it starts in time; the bridge then trims the
 * last milliseconds (jh_bridge.c, the shared grid). */
static unsigned arp_rate(unsigned e) { return groove_arp_setting(arp_track(e), 0) & 3U; }
static unsigned arp_on_post(unsigned e, unsigned note) { post((uint8_t)(0x90 | arp_channel(e)), (uint8_t)note, 100, 3); return 0; }
/* key_how bit 4 / 5: that key's Jekyll / Hyde arpeggiator note is held back */
static unsigned arp_key_on(unsigned e, unsigned note)
{
    unsigned held = 0;
    for (unsigned k = 0; k < 27; ++k) held |= ui.key_how[k] & (2U << (2U * e));
    if (!(ui.arp_wait >> e & 1U) && !held) {
        if (!jh_grid_busy(e)) {
            (void)jh_nseq(e, JH_NS_ARP, arp_rate(e) | 8U);   /* first: the bridge must know before the note */
            return arp_on_post(e, note);
        }
        ui.arp_wait |= (uint8_t)(1U << e); ui.arp_mark[e] = jh_grid_ticks() / (24U >> arp_rate(e));
    }
    if (ui.arp_wait >> e & 1U) return 16U << e;
    return arp_on_post(e, note);
}
static void arp_poll(void)
{
    for (unsigned e = 0; e < 2; ++e) {
        unsigned v = arp_rate(e), any = 0;
        if (!(ui.arp_wait >> e & 1U) || jh_grid_ticks() / (24U >> v) == ui.arp_mark[e]) continue;
        ui.arp_wait &= (uint8_t)~(1U << e);
        for (unsigned k = 0; k < 27; ++k) any |= ui.key_how[k] & (16U << e);
        if (any) (void)jh_nseq(e, JH_NS_ARP, v | 8U);
        for (unsigned k = 0; k < 27; ++k)
            if (ui.key_how[k] & (16U << e)) { ui.key_how[k] &= (uint8_t)~(16U << e); (void)arp_on_post(e, ui.key_note[k]); }
    }
}
static void key_off(unsigned k)
{
    if (!ui.key_note[k]) return;
    uint8_t n = ui.key_note[k], how = ui.key_how[k];
    for (unsigned e = 0; e < 2; ++e) {
        if (how & (1U << (2U * e))) (void)jh_nseq(e, JH_NS_KEY_OFF, n);
        if ((how & (2U << (2U * e))) && !(how & (16U << e))) post((uint8_t)(0x80 | arp_channel(e)), n, 0, 3);   /* a held-back one never started */
    }
    ui.key_note[k] = ui.key_how[k] = 0;
}
static void keys_off(void) { for (unsigned k = 0; k < 27; ++k) key_off(k); }
/* A key plays the engines the mode gives it (SPLIT: by half, LAYER: both),
 * each through its own arpeggiator when that is on. During step entry (SEQ
 * page, that sequence stopped) it goes only to that page's engine. */
static void key_on(unsigned k, unsigned note)
{
    unsigned mask = st.mode == JH_MODE_JEKYLL ? 1U : st.mode == JH_MODE_HYDE ? 2U
                  : st.mode == JH_MODE_SPLIT ? (note >= st.split ? 2U : 1U) : 3U, how = 0;
    if (ui.step_keys) mask = 1U << ui.trk;
    for (unsigned e = 0; e < 2; ++e) {
        if (!((mask >> e) & 1U)) continue;
        if (!ui.step_keys && groove_arp_enabled(arp_track(e))) {
            how |= (2U << (2U * e)) | arp_key_on(e, note);
        } else {
            (void)jh_nseq(e, JH_NS_KEY_ON, note);
            how |= 1U << (2U * e);
        }
    }
    ui.key_note[k] = (uint8_t)note; ui.key_how[k] = (uint8_t)how;
}
/* ---- user sounds: 32 places in the FM-1's fourth DX7 voice bank (unused in
 * this edition), written through the stock journaled library path. */
enum { SOUND_BANK = 3, SEQ_BANK = 2, ARP_AT = 110 };
static unsigned sound_sum(const uint8_t *r) { unsigned n = 0; for (unsigned i = 0; i < 127; ++i) n += r[i]; return n & 127U; }
static int user_sound(unsigned slot, uint8_t r[128])
{
    return groove_fm_library_voice(SOUND_BANK, slot, r) == 0 && r[0] == 0x4a && r[126] == 0x48 && r[127] == sound_sum(r);
}
/* Its two sequences: the same place in the third bank (jh_seq_pack format). */
static int user_seq(unsigned slot, uint8_t r[128])
{
    return groove_fm_library_voice(SEQ_BANK, slot, r) == 0 && r[0] == 0x53 && r[126] == 0x51 && r[127] == sound_sum(r);
}
/* Its arpeggiators, from [110] of the record: [7 * engine] on, then rate,
 * direction, range, gate, swing, hold. NULL turns both off (INIT, older
 * sounds) and leaves their settings as they are. */
static void arps_set(const uint8_t *a)
{
    keys_off();
    for (unsigned e = 0; e < 2; ++e) {
        unsigned t = arp_track(e);
        if (a) for (unsigned i = 0; i < 6; ++i) {
            int d = (int)a[1U + 7U * e + i] - (int)groove_arp_setting(t, i);
            if (d) groove_arp_edit(t, i, d);
        }
        groove_arp_set(t, a ? a[7U * e] & 1U : 0U);
    }
}
/* A factory scene's arpeggiators (jh_presets.h), or NULL */
static const uint8_t *scene_arps(unsigned scene)
{
    return scene < JH_SCENES && jh_presets[scene].arp[14] == 1U ? jh_presets[scene].arp : NULL;
}
static void sound_apply(unsigned slot, const uint8_t r[128])
{
    uint8_t q[128];
    (void)jh_sound_load(r, user_seq(slot, q) ? q : NULL, slot);
    arps_set(r[124] == 1U ? r + ARP_AT : NULL);
}
static void two_digits(char *d, unsigned n) { d[0] = (char)('0' + n / 10U); d[1] = (char)('0' + n % 10U); }
/* A saved place is called USER and its number, e.g. USER 05 */
static const char *slot_name(unsigned slot, unsigned user)
{
    static char n[8] = "USER 00";
    if (!user) return jh_scene_name(slot);
    two_digits(n + 5, slot + 1U);
    return n;
}
static void pick_sound(unsigned slot, uint32_t now)
{
    uint8_t r[128];
    if (jh_sound_busy()) return;
    if (user_sound(slot, r)) sound_apply(slot, r);
    else { send((uint8_t)(0xc0 | JH_CHANNEL_PERFORM), (uint8_t)slot, 0, 2); arps_set(scene_arps(slot)); }
    toast(slot_name(slot, (ui.user_mask >> slot) & 1U), now);
}
static void sounds_boot(void)
{
    uint8_t r[128];
    for (unsigned i = 0; i < JH_SLOTS; ++i)
        if (user_sound(i, r)) {
            ui.user_mask |= 1U << i;
            if (r[1] & 1U) sound_apply(i, r);           /* the last one saved comes back */
        }
}
/* One place of a bank, through the stock journaled write. Saving a sound
 * clears the "last saved" mark of the others. */
static int bank_put(unsigned bank, unsigned slot, const uint8_t rec[128])
{
    uint8_t *b = malloc(4096);
    if (!b) return -1;
    int r = groove_fm_library_read(bank, b);
    if (!r) {
        if (bank == SOUND_BANK)
            for (unsigned i = 0; i < JH_SLOTS; ++i) {
                uint8_t *v = b + i * 128U;
                if (v[0] == 0x4a && v[126] == 0x48 && v[127] == sound_sum(v) && (v[1] & 1U)) { v[1] = 0; v[127] = (uint8_t)sound_sum(v); }
            }
        memcpy(b + slot * 128U, rec, 128);
        r = groove_fm_library_write(bank, b);
    }
    free(b);
    return r;
}
static int sound_save(unsigned slot)
{
    uint8_t v[128], q[128], back[128], qback[128];
    memset(v, 0, sizeof v);
    v[0] = 0x4a; v[1] = 1; v[2] = st.mode & 3U; v[3] = st.split & 127U; v[4] = st.morph & 127U;
    for (unsigned i = 0; i < 12U; ++i) v[5 + i] = (uint8_t)jh_cc_value(0, JH_FX_ECHO_MODE + i);
    unsigned at = JH_SOUND_FIRST;
    for (unsigned e = 0; e < 2; ++e)
        for (unsigned i = 0; i < JH_DEFAULT_PAIRS && jh_defaults[e][2 * i] && at < 110U; ++i)
            v[at++] = (uint8_t)jh_cc_value(e, jh_defaults[e][2 * i]);
    for (unsigned e = 0; e < 2; ++e) {
        unsigned t = arp_track(e);
        v[ARP_AT + 7U * e] = groove_arp_enabled(t) != 0U;
        for (unsigned i = 0; i < 6; ++i) v[ARP_AT + 1U + 7U * e + i] = (uint8_t)(groove_arp_setting(t, i) & 127U);
    }
    v[124] = 1; v[125] = (uint8_t)(jh_cc_value(0, JH_CC_VOICES) >> 5); v[126] = 0x48; v[127] = (uint8_t)sound_sum(v);
    jh_seq_pack(q); q[127] = (uint8_t)sound_sum(q);
    int r = bank_put(SOUND_BANK, slot, v);
    if (!r) r = bank_put(SEQ_BANK, slot, q);
    if (!r && !(user_sound(slot, back) && user_seq(slot, qback))) r = -1;   /* read both back from Flash */
    if (!r) {
        ui.user_mask |= 1U << slot;
        if (slot != st.scene) (void)jh_sound_load(back, qback, slot);   /* the saved place becomes the current one */
    }
    return r;
}
static void run_all(unsigned on) { (void)jh_nseq(JH_JEKYLL, JH_NS_RUN, on); (void)jh_nseq(JH_HYDE, JH_NS_RUN, on); }
static void live_all(unsigned on) { (void)jh_nseq(JH_JEKYLL, JH_NS_LIVE, on); (void)jh_nseq(JH_HYDE, JH_NS_LIVE, on); }
/* Jekyll/Hyde follow the input channels of tracks 3 and 4. Setting a channel
 * another track uses swaps the two, so nothing ends up sharing it. */
static void set_channel(unsigned track, int delta)
{
    unsigned old = groove_midi_input_channel(track);
    int want = (int)old + delta;
    if (want < 0 || want > 15 || !delta) return;
    keys_off();
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t)
        if (t != track && groove_midi_input_channel(t) == (unsigned)want)
            (void)groove_settings_track(t, 1, (int)old - want);
    (void)groove_settings_track(track, 1, delta);
}
/* MIDI Machine Control (USB side): handled on the next panel poll. */
static volatile uint8_t mmc_pending;
void jh_ui_mmc(unsigned command) { if (command < 16U) mmc_pending = (uint8_t)(command | 16U); }
void jh_ui_master(uint32_t now)
{
    unsigned level = fm1_engine_output_level();
    char s[16] = "MASTER ";
    if (!level) strcpy(s, "MASTER MUTED");
    else { unsigned p = (level * 100U + 63U) / 127U; s[7] = p >= 100 ? '1' : ' '; s[8] = (char)('0' + p / 10 % 10); s[9] = (char)('0' + p % 10); s[10] = 0; }
    toast(s, now);
}

/* Knob acceleration: slow turns move one step per detent as before, fast
 * turns move up to 8 steps per detent, so 0..127 is about 16 quick clicks.
 * The speed is the time per detent since the last one on that knob; a
 * pause or a change of direction starts again at one step. */
static int accel(unsigned i, int d, uint32_t now)
{
    if (!d) return 0;
    unsigned n = (unsigned)(d < 0 ? -d : d);
    uint32_t per = (now - ui.enc_at[i]) / n;
    int dir = d < 0 ? -1 : 1, m = 1;
    if (dir == ui.enc_dir[i]) m = per < 12U ? 8 : per < 25U ? 5 : per < 45U ? 3 : per < 80U ? 2 : 1;
    ui.enc_at[i] = now; ui.enc_dir[i] = (int8_t)dir;
    return d * m;
}

static void edit_control(unsigned e, const ctl_t *c, int delta, uint32_t now)
{
    if (!c->label || !delta) return;
    unsigned v = value_of(e, c->cc, now);
    if (c->kind == K_OPT) {
        int i = (int)((v * c->count) >> 7) + (delta > 0 ? 1 : -1);
        if (i < 0 || i >= c->count) return;
        v = (unsigned)(i * 128 / c->count + 64 / c->count);
    } else if (c->kind == K_RATE && jh_cc_value(JH_JEKYLL, 82) >= 64U) {   /* TEMPO: one note value per click */
        int i = (int)((v * (M101_DIVISIONS - 1) + 63U) / 127U) + (delta > 0 ? 1 : -1);
        if (i < 0 || i >= M101_DIVISIONS) return;
        v = (unsigned)((i * 127 + 6) / (M101_DIVISIONS - 1));
    } else if (c->kind == K_ERATE && jh_cc_value(JH_JEKYLL, 116) >= 64U) {  /* SYNC: one note value per click */
        int i = (int)((v * 10U) / 128U) + (delta > 0 ? 1 : -1);
        if (i < 0 || i >= 10) return;
        v = (unsigned)((i * 128 + 64) / 10);
    } else if (c->kind == K_BEND) {
        int i = (int)((v * 13U) >> 7) + (delta > 0 ? 1 : -1);
        if (i < 0 || i > 12) return;
        v = (unsigned)(i * 128 / 13 + 5);
    } else {
        int n = (int)v + delta;          /* delta already accelerated */
        v = (unsigned)(n < 0 ? 0 : n > 127 ? 127 : n);
    }
    set_cc(e, c->cc, v, now);
}


static void build_view(uint32_t now)
{
    memset(&view, 0, sizeof view);
    view.view = ui.overlay ? (uint8_t)(VIEW_SEQ + ui.overlay - 1U) : ui.page ? VIEW_EDIT : VIEW_PLAY;
    if (ui.intro) {
        view.view = VIEW_INTRO;
        uint32_t s = (now - ui.intro_at) / INTRO_STEP_MS;
        view.intro_step = (uint8_t)(s > INTRO_MS / INTRO_STEP_MS ? INTRO_MS / INTRO_STEP_MS : s);
        return;
    }
    view.page = ui.page; view.mode = st.mode; view.focus = st.focus;
    view.split = st.split; view.morph = st.morph; view.scene = st.scene; view.user = (uint8_t)((ui.user_mask >> st.scene) & 1U);
    view.note[0] = st.note[0]; view.note[1] = st.note[1]; memcpy(view.chord, st.chord, sizeof view.chord);
    view.voices = (uint8_t)(jh_cc_value(0, JH_CC_VOICES) >> 5);
    if (ui.overlay == OV_GLOBAL) { view.load = ui.load; view.load_max = ui.load_max; view.click = jh_click; }
    view.octave = ui.octave;
    for (unsigned e = 0; e < 2; ++e) {
        float l = st.level[e] > 1.0f ? 1.0f : st.level[e];
        view.level[e] = (uint8_t)(l * 10.0f + 0.5f);
    }
    unsigned e = st.focus;
    if (ui.page > page_count(e)) ui.page = (uint8_t)page_count(e);
    const ctl_t *c = ui.page ? pages[e][ui.page - 1].c : macros[e];
    for (unsigned i = 0; i < 4; ++i) view.value[i] = c[i].label ? (uint8_t)value_of(e, c[i].cc, now) : 0;
    if (is_env_page(e, ui.page)) {
        view.envelope[0] = (uint8_t)value_of(e, 73, now);
        view.envelope[1] = e == JH_HYDE ? (uint8_t)value_of(e, 80, now) : 0;
        view.envelope[2] = (uint8_t)value_of(e, 75, now);
        view.envelope[3] = (uint8_t)value_of(e, 79, now);
        view.envelope[4] = (uint8_t)value_of(e, 72, now);
    }
    {   /* sequencer state for the pages, the LEDs and the play page */
        static const uint8_t per_beat[JH_NSEQ_RATES] = {2, 3, 4, 6};
        struct jh_nseq_view nv, other;
        jh_nseq_read(ui.trk, &nv);
        jh_nseq_read(ui.trk ^ 1U, &other);
        view.trk = ui.trk; view.playing = (uint8_t)(nv.run || other.run); view.rec = (uint8_t)(nv.live || other.live);
        const struct jh_nseq_view *b = nv.run ? &nv : &other;           /* the beat of a running sequence */
        view.beat_off = (uint8_t)(b->pos % per_beat[b->rate & 3U] >= (per_beat[b->rate & 3U] + 1U) / 2U);
        view.tempo = (uint16_t)groove_tempo_current(); view.clock = (uint8_t)groove_clock_mode(); view.ccmap = jh_ccmap;
        view.arp_on = (uint8_t)(ui.overlay == OV_ARP ? groove_arp_enabled(arp_track(ui.trk)) != 0U   /* the page: its engine */
                              : groove_arp_enabled(JH_TRACK_PERFORM) || groove_arp_enabled(JH_TRACK_HYDE));
        for (unsigned i = 0; i < 6; ++i) view.arp[i] = (uint8_t)groove_arp_setting(arp_track(ui.trk), i);
        view.ch[0] = (uint8_t)JH_CHANNEL_PERFORM; view.ch[1] = (uint8_t)JH_CHANNEL_HYDE;
        if (ui.overlay == OV_SEQ) {
            view.ns_len = nv.len; view.ns_run = nv.run; view.ns_entry = nv.entry; view.ns_cursor = nv.cursor;
            view.ns_rate = nv.rate; view.ns_gate = nv.gate; view.ns_pos = nv.pos; view.ns_xon = nv.xpose_on; view.ns_xpose = nv.xpose;
            unsigned focus = nv.run ? nv.pos : nv.cursor;
            view.ns_first = (uint8_t)(focus / 16U * 16U);
            for (unsigned i = 0; i < 16; ++i) view.ns_steps[i] = view.ns_first + i < nv.len ? nv.step[view.ns_first + i] : 0xffU;
        }
    }
    if ((int32_t)(ui.toast_until - now) > 0) {
        memcpy(view.toast, ui.toast, sizeof view.toast);
        view.toast_id = (uint8_t)ui.toast_serial;
    }
}

/* ------------------------------------------------------------- drawing */
static void draw_logo_small(int x, int y)
{
    text(x, y, "JEKYLL", 2, C_JEK);
    text(x + 6 * 12, y, "/", 2, C_TEXT);
    text_glitch(x + 7 * 12, y, "HYDE", 2, C_HYD, 7);
}

/* ------------------------------------------------------------- power-on intro
 * 0.0 s  JEKYLL types itself in (cool cyan, a block cursor)
 * 0.56   the slash is drawn
 * 0.8    HYDE glitches in: jitter, flicker and a red ghost that settle down
 * 1.5    a white flash: the transformation
 * 1.2    a gold heartbeat runs across the screen
 * 1.9    a skylark flies through; BY SKYLARK SOUND DESIGN types in under it
 * 3.6    back to the FM-1 (any button or key skips) */
static int ecg_y(int x)            /* heartbeat trace, one beat every 96 px */
{
    static const int8_t beat[24] = { 0, 0, 0, -2, -3, -2, 0, 0, 2, -14, -22, 6, 10, 0, 0, 0, -3, -5, -6, -5, -3, 0, 0, 0 };
    int p = x % 96, i = p / 4, f = p % 4;
    int a = beat[i], b = beat[i + 1 < 24 ? i + 1 : 0];
    return a + (b - a) * f / 4;
}
static void draw_intro(const view_t *v)
{
    int t = (int)v->intro_step * (int)INTRO_STEP_MS;
    unsigned st8 = v->intro_step;
    if (t >= 1500 && t < 1580) {                            /* the transformation flash */
        fill(0, by0, W, by1 - by0, C_TEXT);
        text_center(W / 2, 60, "JEKYLL/HYDE", 3, C_BG);
        return;
    }
    fill(0, by0, W, by1 - by0, C_BG);
    /* drifting dust */
    for (unsigned i = 0; i < 24; ++i) {
        uint32_t h = hash(i * 7919U);
        int x = (int)((h % 240U + st8 * (1U + (h >> 20) % 3U)) % 240U), y = (int)((h >> 8) % 240U);
        fill(x, y, 1, 1, (h >> 4) & 1U ? C_LINE : C_PANEL);
    }
    const int x0 = 22, y0 = 60, cw = 18;                    /* "JEKYLL/HYDE" at scale 3 */
    /* JEKYLL */
    int n = t / 90; if (n > 6) n = 6;
    char jek[7] = "JEKYLL"; jek[n] = 0;
    text(x0, y0, jek, 3, C_JEK);
    if (n < 6 && (st8 & 2U)) fill(x0 + n * cw, y0, 15, 21, C_JEK);
    /* the slash */
    int xs = x0 + 6 * cw;
    if (t >= 560) {
        int p = t >= 800 ? 240 : t - 560;
        int len = 21 * p / 240;
        line(xs + 2, y0 + 20, xs + 2 + 12 * len / 21, y0 + 20 - len, 3, C_TEXT);
    }
    /* HYDE: glitches in, settles, then twitches now and then */
    if (t >= 800) {
        int xh = x0 + 7 * cw;
        int g = t >= 1500 ? 100 : (t - 800) * 100 / 700;        /* 0 .. 100 % settled */
        uint32_t h = hash(st8 * 2654435761U);
        int twitch = t >= 1500 && (st8 % 17U) == 0;
        int jit = (100 - g) / 12 + (twitch ? 3 : 0);
        int dx = jit ? (int)(h % (unsigned)(2 * jit + 1)) - jit : 0;
        int dy = jit ? (int)((h >> 8) % 3U) - 1 : 0;
        if ((int)(h >> 16) % 100 < 35 + g) {
            if (g < 100 || twitch) text(xh + dx - 3 - (100 - g) / 20, y0 + dy, "HYDE", 3, C_JEK_DK);
            text_glitch(xh + dx, y0 + dy, "HYDE", 3, C_HYD, g < 100 || twitch ? st8 : 7U);
        }
        /* torn scanlines while it materialises */
        if (g < 100)
            for (int yy = y0 - 6; yy < y0 + 28; yy += 2)
                if (hash((uint32_t)yy * 31U + st8) % 5U == 0) fill(xh - 20 + (int)(hash((uint32_t)yy + st8) % 40U), yy, 50, 1, C_HYD_DK);
    }
    if (t >= 1600) text_center(W / 2, 90, "TWIN MONO SYNTHS FOR THE FM-1", 1, C_DIM);
    /* heartbeat */
    if (t >= 1200) {
        int head = (t - 1200) * 250 / 1500; if (head > W) head = W;
        const int ey = 126;                                   /* spikes reach up to y 104 */
        for (int x = 0; x + 2 <= head; x += 2) {
            uint16_t c = head - x < 36 ? C_GOLD : RGB(110, 78, 18);
            line(x, ey + ecg_y(x), x + 2, ey + ecg_y(x + 2), 2, c);
        }
        if (head < W) fill(head - 1, ey + ecg_y(head) - 1, 4, 4, C_TEXT);
    }
    /* the skylark: a small bird flying left to right on an arc */
    if (t >= 1900 && t < 3400) {
        int u = (t - 1900) * 1000 / 1500;                        /* 0 .. 1000 */
        int xb = -12 + u * 264 / 1000, yb = 146 - 34 * 4 * u * (1000 - u) / 1000000;
        int up = (st8 / 2U) & 1U;
        int wy = up ? -7 : 4;
        line(xb - 9, yb + wy, xb, yb, 2, C_TEXT);
        line(xb, yb, xb + 7, yb + wy, 2, C_TEXT);
        fill(xb - 1, yb - 1, 4, 3, C_TEXT);
        fill(xb + 3, yb - 2, 2, 2, C_TEXT);                      /* head */
        for (int k = 1; k <= 3; ++k) fill(xb - 6 - 7 * k, yb + 1 + (k & 1), 2, 1, k == 1 ? C_DIM : C_LINE);
    }
    /* credits */
    if (t >= 2000) text_center(W / 2, 152, "BY", 1, C_DIM);
    if (t >= 2100) {
        int k = (t - 2100) / 60; if (k > 7) k = 7;
        char s[8] = "SKYLARK"; s[k] = 0;
        text(W / 2 - text_w("SKYLARK", 3) / 2, 164, s, 3, C_TEXT);
    }
    if (t >= 2600) {
        int k = (t - 2600) / 40; if (k > 12) k = 12;
        char s[13] = "SOUND DESIGN"; s[k] = 0;
        text(W / 2 - text_w("SOUND DESIGN", 2) / 2, 196, s, 2, C_GOLD);
    }
}

static void draw_mode_chip(const view_t *v)
{
    char s[16];
    strcpy(s, mode_names[v->mode]);
    if (v->mode == JH_MODE_SPLIT) { char n[6]; note_name(v->split, n); strcat(s, " "); strcat(s, n); }
    if (v->voices) { strcat(s, " "); strcat(s, o_voices[v->voices & 3U]); }
    int w = text_w(s, 1) + 10;
    fill(W - 4 - w, 5, w, 15, mode_color(v->mode));
    text(W - 4 - w + 5, 9, s, 1, C_BG);
}

static void draw_panel(const view_t *v, unsigned e)
{
    int x = e == JH_JEKYLL ? 4 : 122, y = 48, w = 114, h = 96;
    unsigned listening = v->mode == JH_MODE_LAYER || v->mode == JH_MODE_SPLIT ||
                         (e == JH_JEKYLL ? v->mode == JH_MODE_JEKYLL : 1);
    uint16_t c = engine_color(e), dark = engine_dark(e);
    fill(x, y, w, h, C_PANEL);
    frame(x, y, w, h, 2, listening ? c : C_LINE);
    const char *name = e == JH_JEKYLL ? "JEKYLL" : "HYDE";
    if (v->focus == e) {
        fill(x + 2, y + 2, w - 4, 18, c);
        if (e == JH_HYDE) text_glitch(x + (w - text_w(name, 2)) / 2, y + 5, name, 2, C_BG, 11);
        else text_center(x + w / 2, y + 5, name, 2, C_BG);
    } else {
        fill(x + 2, y + 2, w - 4, 18, dark);
        text_center(x + w / 2, y + 5, name, 2, listening ? c : C_DIM);
    }
    /* who feeds this engine */
    const char *src = "IDLE";
    if (e == JH_JEKYLL) {
        if (v->mode == JH_MODE_SPLIT) src = "CH3 LOW";
        else if (v->mode != JH_MODE_HYDE) src = "CH3";
    } else src = v->mode == JH_MODE_JEKYLL ? "CH4" : v->mode == JH_MODE_SPLIT ? "CH3 HIGH+CH4" : "CH3+CH4";
    text_center(x + w / 2, y + 26, src, 1, listening ? C_TEXT : C_DIM);
    char n[6];
    note_name(v->note[e], n);
    if (e == JH_HYDE && v->note[e] >= 0) text_glitch(x + (w - text_w(n, 3)) / 2, y + 42, n, 3, c, (uint32_t)v->note[e]);
    else text_center(x + w / 2, y + 42, n, 3, v->note[e] >= 0 ? c : C_LINE);
    /* meter: 10 segments */
    for (int i = 0; i < 10; ++i)
        fill(x + 8 + i * 10, y + 78, 8, 8, i < v->level[e] ? (i >= 8 ? C_GOLD : c) : dark);
}

static void draw_morph(const view_t *v)
{
    text(8, 150, "J", 1, C_JEK);
    text_center(W / 2, 150, "MORPH", 1, C_DIM);
    text_right(232, 150, "H", 1, C_HYD);
    int gj = v->morph <= 64 ? 112 : (127 - v->morph) * 112 / 63;
    int gh = v->morph >= 64 ? 112 : v->morph * 112 / 64;
    fill(8, 161, 224, 6, C_PANEL);
    fill(8, 161, gj, 6, C_JEK);
    fill(232 - gh, 161, gh, 6, C_HYD);
    int mx = 8 + v->morph * 224 / 127;
    fill(mx - 1, 158, 3, 12, C_TEXT);
}

static unsigned zone(const view_t *v, int note)
{
    switch (v->mode) {
    case JH_MODE_JEKYLL: return 1;
    case JH_MODE_HYDE:   return 2;
    case JH_MODE_SPLIT:  return note < v->split ? 1U : 2U;
    default:             return 3;
    }
}
static unsigned key_lit(const view_t *v, int note)      /* bit 0 Jekyll plays it, bit 1 Hyde */
{
    unsigned lit = 0;
    for (unsigned i = 0; i < 6; ++i) if (v->chord[i / 3U][i % 3U] == note) lit |= 1U << (i / 3U);
    return lit;
}
static void draw_keyboard(const view_t *v)
{
    static const int8_t white[7] = {0, 2, 4, 5, 7, 9, 11};
    int base = 36;                                         /* C2 .. B5 */
    for (int i = 0; i < 28; ++i) {
        int note = base + (i / 7) * 12 + white[i % 7];
        unsigned z = zone(v, note);
        uint16_t c = z == 1 ? C_JEK_DK : z == 2 ? C_HYD_DK : C_PANEL;
        unsigned lit = key_lit(v, note);
        if (lit) c = (lit & 2U) && z != 1 ? C_HYD : C_JEK;
        fill(8 + i * 8, 176, 7, 16, c);
        if (z == 3) fill(8 + i * 8, 176, 7, 2, C_GOLD);
    }
    for (int i = 0; i < 28; ++i) {
        int k = i % 7;
        if (k == 2 || k == 6) continue;
        int note = base + (i / 7) * 12 + white[k] + 1;
        unsigned z = zone(v, note);
        uint16_t c = key_lit(v, note) ? C_TEXT : z == 2 ? RGB(40, 4, 8) : RGB(8, 24, 34);
        fill(8 + i * 8 + 5, 176, 5, 9, c);
    }
    if (v->mode == JH_MODE_SPLIT && v->split > base && v->split < base + 48) {
        int s = v->split - base, oct = s / 12, rem = s % 12, wi = 0;
        while (wi < 7 && white[wi] < rem) ++wi;
        int x = 8 + (oct * 7 + wi) * 8 - 1;
        fill(x, 172, 2, 22, C_GOLD);
    }
}

static void draw_knobs(const view_t *v, const ctl_t *c, unsigned e)
{
    for (unsigned i = 0; i < 4; ++i) {
        int x = 6 + 58 * (int)i;
        if (!c[i].label) continue;
        char val[12];
        format_value(&c[i], v->value[i], val);
        fill(x, 196, 54, 2, engine_color(e));
        text(x, 201, c[i].label, 1, C_DIM);
        text(x, 212, val, text_w(val, 2) <= 54 ? 2 : 1, C_TEXT);
    }
}

static void draw_play(const view_t *v)
{
    fill(0, by0, W, by1 - by0, C_BG);
    draw_logo_small(6, 5);
    draw_mode_chip(v);
    fill(0, 24, W, 1, C_LINE);
    char num[4] = {(char)('0' + (v->scene + 1) / 10), (char)('0' + (v->scene + 1) % 10), 0, 0};
    text(6, 29, num, 2, C_GOLD);
    const char *name = slot_name(v->scene, v->user);
    if (text_w(name, 2) <= W - 40) text(36, 29, name, 2, C_TEXT);
    else text(36, 33, name, 1, C_TEXT);
    draw_panel(v, JH_JEKYLL);
    draw_panel(v, JH_HYDE);
    draw_morph(v);
    draw_keyboard(v);
    draw_knobs(v, macros[v->focus], v->focus);
    text(6, 231, v->rec ? (v->playing ? "LIVE REC - PLAY KEYS TO RECORD" : "REC ARMED - PRESS PLAY") : "SEQ ARP GLO:GLOBAL E1:PAGES", 1, v->rec ? C_HYD : C_DIM);
}

static void draw_envelope(const view_t *v, unsigned e)
{
    /* Sketch of the envelope in the footer: segment widths follow the
     * (exponential) knob positions, sustain is the plateau height. */
    int x = 8, y0 = 224, h = 26;
    int a = 4 + v->envelope[0] * 36 / 127, ho = v->envelope[1] * 20 / 127;
    int d = 4 + v->envelope[2] * 40 / 127, s = v->envelope[3] * h / 127, r = 4 + v->envelope[4] * 40 / 127;
    uint16_t c = engine_color(e);
    fill(8, 197, 224, 1, C_LINE);
    line(x, y0, x + a, y0 - h, 2, c); x += a;
    if (ho) { line(x, y0 - h, x + ho, y0 - h, 2, c); x += ho; }
    line(x, y0 - h, x + d, y0 - s, 2, c); x += d;
    line(x, y0 - s, x + 40, y0 - s, 2, c); x += 40;
    line(x, y0 - s, x + r, y0, 2, c);
}

static void draw_edit(const view_t *v)
{
    unsigned e = v->focus;
    const page_t *p = &pages[e][v->page - 1];
    uint16_t c = engine_color(e);
    fill(0, by0, W, by1 - by0, C_BG);
    if (e == JH_HYDE) text_glitch(6, 5, "HYDE", 2, C_HYD, 5);
    else text(6, 5, "JEKYLL", 2, C_JEK);
    text_right(234, 5, p->title, 2, C_TEXT);
    int np = (int)page_count(e);
    for (int i = 0; i < np; ++i)
        fill(W / 2 - np * 5 + i * 10, 26, 7, 3, i == v->page - 1 ? c : C_LINE);
    for (unsigned i = 0; i < 4; ++i) {
        const ctl_t *k = &p->c[i];
        int y = 36 + (int)i * 40;
        if (!k->label) continue;
        char lab[4] = {'E', (char)('3' + i), 0, 0}, val[12];
        text(8, y + 3, lab, 1, C_DIM);
        text(26, y, k->label, 2, c);
        format_value(k, v->value[i], val);
        text_right(232, y, val, 2, C_TEXT);
        if (k->kind == K_OPT) {
            int seg = 224 / k->count, sel = (int)((v->value[i] * k->count) >> 7);
            for (int s = 0; s < k->count; ++s)
                fill(8 + s * seg, y + 20, seg - 3, 8, s == sel ? c : C_PANEL);
        } else {
            fill(8, y + 20, 224, 8, C_PANEL);
            if (k->kind == K_TUNE || k->kind == K_BIP24 || k->kind == K_PITCH5 || k->kind == K_FINE) {
                int mid = 120, pos = 8 + v->value[i] * 224 / 127;
                fill(pos < mid ? pos : mid, y + 20, pos < mid ? mid - pos : pos - mid + 1, 8, c);
                fill(mid, y + 18, 1, 12, C_DIM);
            } else fill(8, y + 20, v->value[i] * 224 / 127, 8, c);
        }
    }
    if (is_env_page(e, v->page)) draw_envelope(v, e);
    else text(6, 220, "E1:PAGE ENV/LFO/FX:JUMP HOME:BACK", 1, C_DIM);
}

/* ---- sequencer / arpeggiator / global pages */
static uint16_t trk_color(const view_t *v) { return engine_color(v->trk); }
static void draw_title(const view_t *v, const char *title)
{
    fill(0, by0, W, by1 - by0, C_BG);
    uint16_t c = trk_color(v);
    text(6, 5, title, 2, C_GOLD);
    if (v->trk == JH_HYDE) text_glitch(234 - text_w("HYDE", 2), 5, "HYDE", 2, C_HYD, 9);
    else text_right(234, 5, "JEKYLL", 2, c);
    fill(0, 24, W, 1, C_LINE);
    /* transport strip */
    char t[24] = "STOP";
    if (v->playing) strcpy(t, "PLAY");
    if (v->rec) strcat(t, " REC");
    text(6, 30, t, 1, v->rec ? C_HYD : v->playing ? C_GOLD : C_DIM);
    char bpm[12] = "EXT";
    if (v->tempo) { unsigned b = v->tempo; bpm[0] = (char)(b >= 100 ? '0' + b / 100 : ' '); bpm[1] = (char)('0' + b / 10 % 10); bpm[2] = (char)('0' + b % 10); bpm[3] = 0; }
    strcat(bpm, " BPM");
    text_right(234, 30, bpm, 1, C_TEXT);
}
static void draw_row(int y, const char *enc, const char *label, const char *value, uint16_t c)
{
    text(8, y + 3, enc, 1, C_DIM);
    text(26, y, label, 2, c);
    text_right(232, y, value, 2, C_TEXT);
}
static void draw_arp(const view_t *v)
{
    static const char *const rates[] = {"1/4", "1/8", "1/16", "1/32"};
    static const char *const dirs[] = {"UP", "DOWN", "UP-DN", "RANDOM"};
    draw_title(v, "ARPEGGIO");
    uint16_t c = trk_color(v);
    text(6, 44, v->arp_on ? (v->arp[5] ? "ON - HOLD LATCHES CHORD" : "ON - HOLD KEYS TO PLAY") : "OFF - TAP ARP TO START", 1, v->arp_on ? C_GOLD : C_DIM);
    char range[8] = "1 OCT", gate[8] = "100%", swing[8] = "0%";
    range[0] = (char)('1' + (v->arp[2] & 3U));
    unsigned g = (v->arp[3] + 1U) * 25U;
    if (g < 100) { gate[0] = (char)('0' + g / 10); gate[1] = (char)('0' + g % 10); gate[2] = '%'; gate[3] = 0; }
    if (v->arp[4] >= 10) { swing[0] = (char)('0' + v->arp[4] / 10); swing[1] = (char)('0' + v->arp[4] % 10); swing[2] = '%'; swing[3] = 0; }
    else { swing[0] = (char)('0' + v->arp[4]); }
    draw_row(62, "E3", "RATE", rates[v->arp[0] & 3U], c);
    draw_row(88, "E4", "DIRECTION", dirs[v->arp[1] & 3U], c);
    draw_row(114, "E5", "RANGE", range, c);
    draw_row(140, "E6", "GATE", gate, c);
    draw_row(166, "E2", "SWING", swing, c);
    draw_row(192, "E7", "HOLD", v->arp[5] ? "ON" : "OFF", c);
    text(6, 228, "E1:JEKYLL/HYDE TAP ARP:ON/OFF", 1, C_DIM);
}
static void draw_seq(const view_t *v)
{
    static const char *const rates[JH_NSEQ_RATES] = {"1/8", "1/8T", "1/16", "1/16T"};
    draw_title(v, "SEQUENCER");
    uint16_t c = trk_color(v);
    char pg[12] = "PAGE 1/2";
    pg[5] = (char)('1' + v->ns_first / 16);
    if (v->ns_len > 16) text_center(W / 2, 30, pg, 1, C_DIM);
    for (unsigned i = 0; i < 16; ++i) {
        int x = 6 + (int)(i % 8) * 29, y = 44 + (int)(i / 8) * 46;
        unsigned st = v->ns_steps[i], at = v->ns_first + i;
        if (st == 0xffU) { fill(x, y, 26, 40, C_BG); frame(x, y, 26, 40, 1, C_LINE); continue; }
        unsigned rest = (st & 127U) == JH_NSEQ_REST;
        fill(x, y, 26, 40, rest ? C_PANEL : c);
        if (v->ns_run ? at == v->ns_pos : (v->ns_entry && at == v->ns_cursor))
            frame(x - 2, y - 2, 30, 44, 2, v->ns_run ? C_TEXT : C_GOLD);
        char n[6] = "-";
        if (!rest) note_name((int)(st & 127U) + (v->ns_run ? v->ns_xpose : 0), n);
        text_center(x + 13, y + 14, n, 1, rest ? C_DIM : C_BG);
        if (st & 128U) fill(x + 20, y + 30, 10, 3, C_GOLD);       /* tie into the next step */
    }
    char xp[8] = "OFF";
    if (v->ns_xon) { int t = v->ns_xpose; xp[0] = t < 0 ? '-' : '+'; t = t < 0 ? -t : t; xp[1] = (char)('0' + t / 10 % 10); xp[2] = (char)('0' + t % 10); xp[3] = 0; if (t < 10) { xp[1] = xp[2]; xp[2] = 0; } }
    char gate[6] = "100%", steps[4];
    if (v->ns_gate < 3U) { gate[0] = (char)('0' + (v->ns_gate + 1U) * 25U / 10U); gate[1] = (char)('0' + (v->ns_gate + 1U) * 25U % 10U); gate[2] = '%'; gate[3] = 0; }
    two_digits(steps, v->ns_len); steps[2] = 0;
    const char *lab[4] = {"LENGTH", "RATE", "GATE", "KEY TR"};
    const char *val[4] = {steps, rates[v->ns_rate & 3U], gate, xp};
    for (unsigned i = 0; i < 4; ++i) {
        int x = 6 + 58 * (int)i;
        fill(x, 142, 54, 2, c);
        text(x, 147, lab[i], 1, C_DIM);
        text(x, 158, val[i], 2, C_TEXT);
    }
    if (v->ns_run) {
        text(6, 182, v->rec ? "LIVE REC: KEYS ARE RECORDED" : "REC: RECORD LIVE", 1, v->rec ? C_HYD : C_TEXT);
        text(6, 194, v->ns_xon && !v->rec ? "KEYS TRANSPOSE" : "PLAY: STOP", 1, C_TEXT);
    } else {
        text(6, 182, "KEYS: NOTE AT CURSOR, E7 MOVES", 1, C_TEXT);
        text(6, 194, "ENV:REST  LFO:TIE  FX:BACK", 1, C_TEXT);
    }
    text(6, 210, "PLAY:RUN  E1:JEKYLL/HYDE", 1, C_DIM);
    text(6, 222, "SAVE:STORE SOUND  SEQ:BACK", 1, C_DIM);
}
static void put_percent(char *s, unsigned n)
{
    s += strlen(s);
    if (n > 999U) n = 999U;
    if (n >= 100U) *s++ = (char)('0' + n / 100U);
    if (n >= 10U) *s++ = (char)('0' + n / 10U % 10U);
    *s++ = (char)('0' + n % 10U); *s++ = '%'; *s = 0;
}
static void draw_global(const view_t *v)
{
    fill(0, by0, W, by1 - by0, C_BG);
    text(6, 5, "GLOBAL", 2, C_GOLD);
    fill(0, 24, W, 1, C_LINE);
    char a[8] = "CH  ", b[8] = "CH  ", bpm[8] = "EXT";
    unsigned p = v->ch[0] + 1U, h = v->ch[1] + 1U;
    a[3] = (char)('0' + p % 10); if (p >= 10) { a[3] = '1'; a[4] = (char)('0' + p % 10); a[5] = 0; }
    b[3] = (char)('0' + h % 10); if (h >= 10) { b[3] = '1'; b[4] = (char)('0' + h % 10); b[5] = 0; }
    if (v->tempo) { bpm[0] = (char)(v->tempo >= 100 ? '0' + v->tempo / 100 : ' '); bpm[1] = (char)('0' + v->tempo / 10 % 10); bpm[2] = (char)('0' + v->tempo % 10); bpm[3] = 0; }
    char cpu[24] = "CPU ";
    put_percent(cpu, v->load); strcat(cpu, "  MAX "); put_percent(cpu, v->load_max);
    text_right(234, 9, cpu, 1, v->load_max >= 90U ? C_HYD : C_TEXT);
    text(6, 30, "MIDI IN - FM-1 TRACK 3 / 4 FOLLOW", 1, C_DIM);
    draw_row(42, "E3", "PERFORM", a, C_JEK);
    draw_row(65, "E4", "HYDE", b, C_HYD);
    draw_row(88, "E5", "CLOCK", v->clock ? "MIDI" : "INT", C_GOLD);
    draw_row(111, "E6", "TEMPO", bpm, C_GOLD);
    draw_row(134, "E7", "CC MAP", v->ccmap ? "CIRCUIT" : "STANDARD", C_GOLD);
    draw_row(157, "E2", "REC CLICK", o_onoff[v->click & 1U], C_GOLD);
    text(6, 182, "PERFORM FOLLOWS MODE  HYDE = HYDE", 1, C_TEXT);
    text(6, 196, "SAVE: SEND SCENE TO USB", 1, C_GOLD);
    text(6, 210, "GLO + KEY: SPLIT POINT", 1, C_DIM);
    text(6, 228, "GLO / HOME: BACK  SAVED AUTOMATICALLY", 1, C_DIM);
}

static void draw_toast(const view_t *v)
{
    if (!v->toast[0]) return;
    int w = text_w(v->toast, 2) + 20;
    if (w > W - 8) w = W - 8;
    int x = (W - w) / 2, y = 102;
    uint16_t c = strstr(v->toast, "HYDE") ? C_HYD : strstr(v->toast, "JEKYLL") ? C_JEK : C_GOLD;
    fill(x, y, w, 30, C_BG);
    frame(x, y, w, 30, 2, c);
    if (c == C_HYD) text_glitch(x + 10, y + 8, v->toast, 2, c, v->toast_id);
    else text(x + 10, y + 8, v->toast, 2, c);
}

static void draw_safe(void)
{
    fill(0, by0, W, by1 - by0, C_BG);
    text_center(W / 2, 60, "SAFE MODE", 3, C_GOLD);
    text_center(W / 2, 110, "JEKYLL/HYDE IS OFF", 1, C_TEXT);
    text_center(W / 2, 130, "CONNECT USB AND USE", 1, C_TEXT);
    text_center(W / 2, 146, "THE M-VAVE WORKBENCH", 1, C_TEXT);
    text_center(W / 2, 162, "TO INSTALL FIRMWARE", 1, C_TEXT);
    text_center(W / 2, 200, "POWER OFF/ON TO LEAVE", 1, C_DIM);
}
static void draw_view(const view_t *v)
{
    if (v->view == VIEW_SAFE) { draw_safe(); return; }
    if (v->view == VIEW_INTRO) { draw_intro(v); return; }
    if (v->view == VIEW_SEQ) draw_seq(v);
    else if (v->view == VIEW_ARP) draw_arp(v);
    else if (v->view == VIEW_GLOBAL) draw_global(v);
    else if (v->view == VIEW_EDIT) draw_edit(v); else draw_play(v);
    draw_toast(v);
}

void jh_ui_draw_band(uint16_t *pixels, unsigned y, unsigned rows)
{
    bp = pixels; by0 = (int)y; by1 = (int)(y + rows);
    draw_view(&drawn);
}

/* ------------------------------------------------------------- painting */
static uint16_t band_pixels[W * BAND] __attribute__((aligned(32)));
static void paint(uint32_t now)
{
    if (!ui.painting && (ui.force || memcmp(&view, &drawn, sizeof view))) {
        drawn = view;
        ui.painting = 1;
        ui.paint_band = 0;
    }
    while (ui.painting && fm1_millis() - now < 4U) {
        if (fm1_screen_pending() > 0) break;
        unsigned b = ui.paint_band;
        jh_ui_draw_band(band_pixels, b * BAND, BAND);
        uint32_t sig = 2166136261U;
        for (unsigned i = 0; i < W * BAND; ++i) sig = (sig ^ band_pixels[i]) * 16777619U;
        if (ui.force || sig != ui.band_sig[b]) {
            if (fm1_screen_blit(0, b * BAND, W, BAND, band_pixels, W * BAND) == 0) ui.band_sig[b] = sig;
            else ui.band_sig[b] = ~sig;
        }
        if (++ui.paint_band == BANDS) { ui.painting = 0; ui.force = 0; }
    }
}

/* Every button is lit while the FM-1 is on. PLAY, REC and ARP blink on the
 * beat while active: locked to the sequencer while it plays, else from the
 * tempo (a fixed 2 Hz while the external clock is stopped). */
static void leds(uint32_t now)
{
    unsigned bpm = view.tempo, beat_off;
    if (view.playing) beat_off = view.beat_off;
    else if (bpm) beat_off = (now % (60000U / bpm)) >= 30000U / bpm;
    else beat_off = (now / 250U) & 1U;
    unsigned off = !beat_off ? 0U :
        (view.playing ? BTN(PLAY) : 0U) | (view.rec ? BTN(REC) : 0U) | (view.arp_on ? BTN(ARP) : 0U);
    unsigned want = 0x3fffU & ~off, diff = want ^ ui.btn_led;
    for (unsigned b = 0; b < 14; ++b)
        if (diff & (1U << b)) fm1_led_set(b, (int)((want >> b) & 1U));
    ui.btn_led = (uint16_t)want;
    /* keys: lit while held, and the split key in SPLIT mode */
    uint32_t kw = ui.prev_keys & 0x7ffffffU, kd;
    int sk = (int)st.split - 53 - 12 * ui.octave;
    if (st.mode == JH_MODE_SPLIT && sk >= 0 && sk < 27) kw |= 1U << sk;
    kd = kw ^ ui.key_led;
    for (unsigned k = 0; k < 27; ++k) if (kd >> k & 1U) fm1_led_set(14U + k, (int)(kw >> k & 1U));
    ui.key_led = kw;
}
static void health(uint32_t now)
{
    if (now - ui.health_at < 500U) return;
    struct fm1_engine_stats e;
    struct fm1_audio_stats a;
    unsigned load = fm1_audio_load_read();
    fm1_engine_stats_read(&e);
    fm1_audio_stats_read(&a);
    if (ui.health_at && (e.underruns != ui.health_under || a.overruns != ui.health_over)) toast("AUDIO OVERLOAD", now);
    ui.load = (uint8_t)(load > 255U ? 255U : load);
    if (ui.load > ui.load_max) ui.load_max = ui.load;
    ui.health_under = e.underruns; ui.health_over = a.overruns; ui.health_at = now | 1U;
}

/* ------------------------------------------------------------- control */
int jh_ui_take_released(void) { return 0; }

int jh_ui_control(const struct fm1_controls *c, uint32_t now)
{
    uint32_t pressed = c->buttons & ~ui.prev_buttons, released = ui.prev_buttons & ~c->buttons;
    uint32_t key_down = c->keys & ~ui.prev_keys, key_up = ui.prev_keys & ~c->keys;
    ui.prev_buttons = c->buttons;
    ui.prev_keys = c->keys;
    /* SAFE MODE: HOME held at power-on. Jekyll/Hyde (engines, effects,
     * intro) never start; the FM-1's own USB-MIDI update path is untouched,
     * so the workbench can always reinstall firmware. The first 400 ms
     * draw nothing while the panel scan settles. */
    if (!ui.booted) {
        if (!ui.boot_at) ui.boot_at = now | 1U;
        if (c->buttons & BTN(HOME)) ui.safe = 1;
        if (!ui.safe && now - ui.boot_at < 400U) return 1;
        ui.booted = 1;
        if (!ui.safe) jh_start();
        ui.force = 1; ui.painting = 0;
    }
    if (ui.safe) {
        memset(&view, 0, sizeof view);
        view.view = VIEW_SAFE;
        paint(now);
        return 1;
    }
    jh_channels_set(groove_midi_input_channel(JH_TRACK_PERFORM), groove_midi_input_channel(JH_TRACK_HYDE));
    if (!ui.intro_done) {                                    /* power-on: the intro owns the panel */
        if (!ui.intro) { ui.intro = 1; ui.intro_at = now; ui.force = 1; ui.painting = 0; }
        if (now - ui.intro_at >= INTRO_MS || (now - ui.intro_at > 150U && (pressed || key_down))) {
            ui.intro = 0; ui.intro_done = 1; ui.force = 1; ui.painting = 0;
            memset(ui.leds, 0xff, sizeof ui.leds); ui.key_led = 0x7ffffffU;   /* rewrite every key LED */
            return 1;                                         /* a skipping press is swallowed */
        }
        build_view(now);
        paint(now);
        return 1;
    }
    jh_status_read(&st);
    health(now);
    unsigned e = st.focus;
    /* HOME: back to the play page */
    if (pressed & BTN(HOME)) { ui.overlay = OV_NONE; ui.page = 0; }
    /* 3 s after power-on (the project is restored): the FM-1's own sequences
     * on tracks 3 / 4 are emptied (this edition has its own sequencers), the
     * arpeggiators start off at full gate, and the last saved sound comes back */
    if (!ui.ns_loaded && now - ui.boot_at > 3000U) {
        ui.ns_loaded = 1;
        for (unsigned t = JH_TRACK_PERFORM; t <= JH_TRACK_HYDE; ++t) {
            struct groove_step cells[64];
            groove_sequence_read(t, 0, cells, 64);
            for (unsigned i = 0; i < 64; ++i) if (cells[i].velocity) groove_sequence_edit(t, i, cells[i].note, 0);
            if (groove_arp_setting(t, 3) == 1U) groove_arp_edit(t, 3, 2);
        }
        arps_set(NULL);
        sounds_boot();
    }
    /* A scene picked over MIDI (Program Change) brings its arpeggiators */
    if (st.midi_pc != ui.midi_pc) { ui.midi_pc = st.midi_pc; arps_set(scene_arps(st.scene)); }
    struct jh_nseq_view nj, nh, np;
    jh_nseq_read(JH_JEKYLL, &nj); jh_nseq_read(JH_HYDE, &nh); jh_nseq_read(ui.trk, &np);
    unsigned running = nj.run || nh.run, live = nj.live || nh.live;
    /* The SEQ / ARP page follows EDIT (focus); keys are step entry only while
     * the page's sequence is stopped, otherwise they play as on the play page. */
    if (st.focus != ui.last_focus) {
        ui.last_focus = st.focus;
        if (ui.overlay == OV_SEQ || ui.overlay == OV_ARP) { keys_off(); ui.trk = st.focus; jh_nseq_read(ui.trk, &np); }
    }
    {
        unsigned step = ui.overlay == OV_SEQ && !np.run;
        if (step != ui.step_keys) { keys_off(); ui.step_keys = (uint8_t)step; }
    }
    if (mmc_pending) {                                       /* 1/9 stop, 2/3 play, 6 record, 7 pause */
        unsigned m = mmc_pending & 15U; mmc_pending = 0;
        if (m == 1 || m == 9 || m == 7) run_all(0);
        else if ((m == 2 || m == 3 || m == 6) && !running) run_all(1);
        if (m == 6) live_all(1);
    }
    /* PLAY: both sequences start from step 1 together / stop */
    if (pressed & BTN(PLAY)) { keys_off(); run_all(!running); }
    /* REC: live recording into the running sequences (armed while stopped) */
    if (pressed & BTN(REC)) {
        keys_off(); live_all(!live);
        toast(live ? "REC OFF" : running ? "LIVE REC" : "REC ARMED: PLAY", now);
    }
    if (ui.overlay == OV_SEQ && (pressed & (BTN(ENV) | BTN(LFO) | BTN(FX)))) {   /* step entry: REST / TIE / BACK */
        if (!np.run) {
            if (pressed & BTN(ENV)) { (void)jh_nseq(ui.trk, JH_NS_REST, 0); toast("REST", now); }
            if (pressed & BTN(LFO)) { (void)jh_nseq(ui.trk, JH_NS_TIE, 0); toast("TIE", now); }
            if (pressed & BTN(FX))  { (void)jh_nseq(ui.trk, JH_NS_BACK, 0); toast("STEP BACK", now); }
        }
        pressed &= ~(BTN(ENV) | BTN(LFO) | BTN(FX));
    }
    /* SEQ: the sequencer of the engine in focus (step entry), again: back */
    if (pressed & BTN(SEQ)) {
        keys_off();
        if (ui.overlay == OV_SEQ) ui.overlay = OV_NONE;
        else { ui.overlay = OV_SEQ; ui.trk = (uint8_t)e; ui.entry_e = 0xff; }
    }
    /* GLOBAL page: SAVE tap = SEND SCENE, SAVE held 1 s = SEND ALL user sounds */
    if ((pressed & BTN(SAVE)) && ui.overlay == OV_GLOBAL) { ui.gsave_down = 1; ui.gsave_at = now; pressed &= ~BTN(SAVE); }
    if (ui.gsave_down && !(c->buttons & BTN(SAVE))) { ui.gsave_down = 0; ui.dump_part = 1; }
    if (ui.gsave_down && now - ui.gsave_at >= 1000U) { ui.gsave_down = 0; ui.send_all = 1; ui.sent = 0; }
    if (ui.send_all) {                                        /* F0 7D 4A 48 02 place half <64 bytes> F7 */
        unsigned i = ui.send_all - 1U, slot = i >> 1;
        while (slot < JH_SLOTS && !((ui.user_mask >> slot) & 1U)) { ++slot; i = slot << 1; }
        uint8_t m[72] = {0xf0, 0x7d, 0x4a, 0x48, 0x02, (uint8_t)slot, (uint8_t)(i & 1U)}, r[128];
        unsigned len = 7;
        if (slot >= JH_SLOTS) { m[4] = 0x03; m[5] = ui.sent; m[6] = 0xf7; }
        else if (user_sound(slot, r)) { memcpy(m + 7, r + (i & 1U) * 64U, 64); m[71] = 0xf7; len = 72; }
        else { ui.send_all = (uint8_t)((slot + 1U) * 2U + 1U); len = 0; }
        int res = len ? fm1_midi_send_port(FM1_MIDI_USB, m, len) : 1;
        if (res == -1) { ui.send_all = 0; toast("CONNECT USB", now); }
        else if (res == 0 && slot >= JH_SLOTS) {
            char t[16] = "SENT 00 SOUNDS"; two_digits(t + 5, ui.sent); ui.send_all = 0;
            toast(ui.sent ? t : "NO USER SOUNDS", now);
        } else if (res == 0) { ui.sent = (uint8_t)(ui.sent + (i & 1U)); ui.send_all = (uint8_t)(i + 2U); }
    }
    if (ui.dump_part) {                                       /* one part per poll, retry while busy */
        uint8_t m[80];
        unsigned len = jh_scene_dump(ui.dump_part - 1U, m);
        int r = fm1_midi_send_port(FM1_MIDI_USB, m, len);
        if (r == 0 && ++ui.dump_part > 4) { ui.dump_part = 0; toast("SCENE SENT", now); }
        else if (r == -1) { ui.dump_part = 0; toast("CONNECT USB", now); }
    }
    /* SAVE on the play / edit pages: pick a place with E7, SAVE again stores the
     * sound there and the sequences in the project; any other button cancels.
     * On the SEQ, ARP and NOTE SEQ pages SAVE stores the sequences only. */
    if (ui.save_pick && (ui.overlay != ui.save_ov || (pressed & ~BTN(SAVE)) || key_down)) {
        ui.save_pick = 0; toast("SAVE CANCELLED", now); pressed &= ~BTN(SAVE);
    }
    if (pressed & BTN(SAVE)) {
        if (!ui.save_pick) { ui.save_pick = 1; ui.save_ov = ui.overlay; ui.save_slot = st.scene; ui.toast_until = 0; }
        else {
            char s[16] = "SAVED SOUND   ";
            keys_off();
            two_digits(s + 12, ui.save_slot + 1U);
            int bad = sound_save(ui.save_slot) != 0;
            ui.save_pick = 0;
            toast(bad ? "SAVE FAILED" : s, now);
        }
    }
    if (ui.save_pick && (int32_t)(ui.toast_until - now) < 300) {
        char s[24] = "SAVE TO 00: SAVE = OK";
        two_digits(s + 8, ui.save_slot + 1U);
        toast(s, now);
    }
    /* ARP: tap toggles the arpeggiator of the engine in focus, hold opens its page */
    if (pressed & BTN(ARP)) { ui.arp_down = 1; ui.arp_long = 0; ui.arp_ms = now; ui.trk = (uint8_t)e; }
    if (ui.arp_down && !ui.arp_long && (c->buttons & BTN(ARP)) && now - ui.arp_ms >= 450U) { ui.arp_long = 1; ui.overlay = OV_ARP; }
    if ((released & BTN(ARP)) && ui.arp_down) {
        ui.arp_down = 0;
        if (!ui.arp_long) {
            unsigned t = arp_track(ui.trk), on = !groove_arp_enabled(t);
            keys_off();
            groove_arp_set(t, on);
            toast(ui.trk == JH_HYDE ? (on ? "ARP ON: HYDE" : "ARP OFF: HYDE") : (on ? "ARP ON: JEKYLL" : "ARP OFF: JEKYLL"), now);
        }
    }
    /* GLO: tap opens GLOBAL; held with a key sets the split point */
    if (pressed & BTN(GLO)) { ui.glo_down = 1; ui.glo_used = 0; }
    if ((released & BTN(GLO)) && ui.glo_down) {
        ui.glo_down = 0;
        if (!ui.glo_used) { ui.overlay = ui.overlay == OV_GLOBAL ? OV_NONE : OV_GLOBAL; ui.load = ui.load_max = 0; (void)fm1_audio_load_read(); }
    }
    if (pressed & BTN(EDIT)) {
        send((uint8_t)(0xb0 | JH_CHANNEL_PERFORM), JH_CC_TRANSFORM, 127, 3);
        toast(st.mode == JH_MODE_JEKYLL ? "MR. HYDE EMERGES" : st.mode == JH_MODE_HYDE ? "DR. JEKYLL RETURNS"
              : e == JH_JEKYLL ? "FOCUS: HYDE" : "FOCUS: JEKYLL", now);
    }
    if (pressed & BTN(SCL)) {
        unsigned m = (st.mode + 1U) % JH_MODES;
        send((uint8_t)(0xb0 | JH_CHANNEL_PERFORM), JH_CC_MODE, (uint8_t)(m * 32U + 16U), 3);
        toast(mode_names[m], now);
    }
    if (pressed & (BTN(FX) | BTN(ENV) | BTN(LFO))) ui.overlay = OV_NONE;
    if (pressed & BTN(FX)) ui.page = (uint8_t)(ui.page == page_fx(e) ? 0 : page_fx(e));
    if (pressed & BTN(ENV)) ui.page = (uint8_t)(ui.page == page_env(e) ? 0 : page_env(e));
    if (pressed & BTN(LFO)) ui.page = ui.page == PAGE_LFO ? 0 : PAGE_LFO;
    if (pressed & (BTN(OCT_DOWN) | BTN(OCT_UP))) {
        int o = ui.octave + ((pressed & BTN(OCT_UP)) ? 1 : -1);
        if (o >= -3 && o <= 3) {
            keys_off();
            ui.octave = (int8_t)o;
            char s[12] = "OCTAVE ";
            s[7] = o < 0 ? '-' : '+'; s[8] = (char)('0' + (o < 0 ? -o : o)); s[9] = 0;
            toast(s, now);
        }
    }
    /* Encoders */
    const int16_t *enc = c->encoders;
    int fast[7];
    for (unsigned i = 0; i < 7; ++i) fast[i] = accel(i, enc[i], now);
    if (ui.save_pick && enc[6]) {                            /* choosing the place to save to */
        int sl = (int)ui.save_slot + (enc[6] > 0 ? 1 : -1);
        if (sl >= 0 && sl < JH_SLOTS) { ui.save_slot = (uint8_t)sl; ui.toast_until = 0; }
    }
    if ((ui.overlay == OV_SEQ || ui.overlay == OV_ARP) && enc[0]) { keys_off(); ui.trk = enc[0] > 0 ? JH_HYDE : JH_JEKYLL; }
    if (ui.overlay == OV_SEQ) {
        unsigned q = ui.trk;
        if (enc[2]) { int n = (int)np.len + (enc[2] > 0 ? 1 : -1); if (n >= 1 && n <= JH_NSEQ_STEPS) (void)jh_nseq(q, JH_NS_LENGTH, (unsigned)n); }
        if (enc[3]) { int r = (int)np.rate + (enc[3] > 0 ? 1 : -1); if (r >= 0 && r < JH_NSEQ_RATES) (void)jh_nseq(q, JH_NS_RATE, (unsigned)r); }
        if (enc[4]) { int g = (int)np.gate + (enc[4] > 0 ? 1 : -1); if (g >= 0 && g < 4) (void)jh_nseq(q, JH_NS_GATE, (unsigned)g); }
        if (enc[5]) (void)jh_nseq(q, JH_NS_TRANSPOSE, enc[5] > 0);
        if (enc[6] && !ui.save_pick) (void)jh_nseq(q, JH_NS_CURSOR, (np.cursor + np.len + (enc[6] > 0 ? 1U : np.len - 1U)) % np.len);
    } else if (ui.overlay == OV_ARP) {
        unsigned t = arp_track(ui.trk);
        for (unsigned i = 0; i < 4; ++i) if (enc[2 + i]) groove_arp_edit(t, i, enc[2 + i]);
        if (enc[1]) groove_arp_edit(t, 4, enc[1]);
        if (enc[6] && !ui.save_pick) groove_arp_edit(t, 5, enc[6]);
    } else if (ui.overlay == OV_GLOBAL) {
        if (enc[1]) { jh_click = enc[1] > 0; toast(jh_click ? "REC CLICK ON" : "REC CLICK OFF", now); }
        if (enc[2]) set_channel(JH_TRACK_PERFORM, enc[2] > 0 ? 1 : -1);
        if (enc[3]) set_channel(JH_TRACK_HYDE, enc[3] > 0 ? 1 : -1);
        if (enc[4]) groove_settings_clock(enc[4] > 0 ? GROOVE_CLOCK_MIDI : GROOVE_CLOCK_INTERNAL);
        if (enc[5]) groove_tempo_edit(fast[5]);
        if (enc[6]) { jh_ccmap = enc[6] > 0 ? 1U : 0U; toast(jh_ccmap ? "CC MAP: CIRCUIT" : "CC MAP: STANDARD", now); }
    } else {
        if (enc[0]) {
            int p = (int)ui.page + enc[0];
            int np = (int)page_count(e);
            ui.page = (uint8_t)(p < 0 ? 0 : p > np ? np : p);
        }
        if (enc[1]) {
            int m = (int)st.morph + fast[1] * 2;
            send((uint8_t)(0xb0 | JH_CHANNEL_PERFORM), JH_CC_MORPH, (uint8_t)(m < 0 ? 0 : m > 127 ? 127 : m), 3);
        }
        if (ui.page > page_count(e)) ui.page = (uint8_t)page_count(e);
        const ctl_t *ctl = ui.page ? pages[e][ui.page - 1].c : macros[e];
        for (unsigned i = 0; i < 4; ++i) edit_control(e, &ctl[i], fast[2 + i], now);
        if (enc[6] && !ui.save_pick) {
            int s = (int)st.scene + (enc[6] > 0 ? 1 : -1);
            if (s >= 0 && s < JH_SLOTS) pick_sound((unsigned)s, now);
        }
    }
    /* Keys: steps on the SEQ page, the split while GLO is held, else play */
    for (unsigned k = 0; k < 27; ++k) {
        if ((key_up & (1U << k)) && ui.key_note[k]) key_off(k);
        if (!(key_down & (1U << k))) continue;
        int note = 53 + (int)k + 12 * ui.octave;
        if (note < 0 || note > 127) continue;
        if (c->buttons & BTN(GLO)) {
            char s[16] = "SPLIT AT ", n[6];
            note_name(note, n); strcat(s, n);
            send((uint8_t)(0xb0 | JH_CHANNEL_PERFORM), JH_CC_SPLIT, (uint8_t)note, 3);
            toast(s, now);
            ui.glo_used = 1;
        } else key_on(k, (unsigned)note);
    }
    {   /* step entry runs while the SEQ page is open */
        unsigned want = ui.overlay == OV_SEQ ? ui.trk : 0xffU;
        if (want != ui.entry_e) {
            if (ui.entry_e < 2U) (void)jh_nseq(ui.entry_e, JH_NS_ENTRY, 0);
            if (want < 2U) (void)jh_nseq(want, JH_NS_ENTRY, 1);
            ui.entry_e = (uint8_t)want;
        }
    }
    arp_poll();
    build_view(now);
    leds(now);
    paint(now);
    return 1;
}

#ifdef FM1_HOST_TEST
void jh_ui_host_view(unsigned v, unsigned page, unsigned boot_ms)
{
    jh_status_read(&st);
    ui.intro = v == JH_VIEW_INTRO;
    ui.intro_at = 100000U - boot_ms;
    ui.page = (uint8_t)page;
    ui.boot_at = 0;
    ui.toast_until = 0;
    if (v == JH_VIEW_SEQ || v == JH_VIEW_ARP) { ui.trk = (uint8_t)(page & 1U); ui.page = 0; }
    ui.overlay = v == JH_VIEW_SEQ ? OV_SEQ : v == JH_VIEW_ARP ? OV_ARP : v == JH_VIEW_GLOBAL ? OV_GLOBAL : OV_NONE;
    build_view(100000U);
    drawn = view;
}
void jh_ui_host_toast(const char *s) { toast(s, 100000U - 10U); build_view(100000U); drawn = view; }
#endif
#if defined(__clang__) && !defined(FM1_HOST_TEST)
#pragma clang attribute pop
#endif
