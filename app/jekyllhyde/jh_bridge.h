/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* JEKYLL/HYDE: two monophonic personalities layered on the stock FM1 (or up
 * to four voices between them, see VOICES in jh_bridge.c).
 *
 *   JEKYLL (mono101.c) - smooth, liquid, solid low end.  Direct: MIDI ch 3.
 *   HYDE   (mono10.c)  - gritty, unstable, screaming.    Direct: MIDI ch 4.
 *
 * Performance routing (MIDI ch 3 and the FM1's own keys) follows the mode:
 *   JEKYLL  everything to Jekyll         HYDE   everything to Hyde
 *   SPLIT   below the split to Jekyll,   LAYER  both play every note
 *           from the split up to Hyde
 * Channel 4 always plays Hyde directly, so a two-track sequencer (Novation
 * Circuit Tracks MIDI 1 = ch 3, MIDI 2 = ch 4) works in JEKYLL mode.
 * Channel 3 CCs edit the engine in focus (Jekyll in JEKYLL mode, Hyde in
 * HYDE mode, either in SPLIT/LAYER: TRANSFORM flips it). Channel 4 CCs
 * always edit Hyde. */
#ifndef JH_BRIDGE_H
#define JH_BRIDGE_H
#include <stddef.h>
#include <stdint.h>

/* MIDI channels (zero based), set from the GLOBAL page; default 3 and 4.
 * They follow the input channels of the FM-1's tracks 3 and 4. */
extern volatile uint8_t jh_ch[2];
#define JH_CHANNEL_PERFORM ((unsigned)jh_ch[0])
#define JH_CHANNEL_HYDE    ((unsigned)jh_ch[1])
/* CC MAP on GLOBAL: 1 = CIRCUIT (default) translates the eight macro CCs of
 * the Circuit Tracks' default MIDI template, 0 = STANDARD (the CC table). */
extern volatile uint8_t jh_ccmap;
#define JH_TRACK_PERFORM 2U   /* FM-1 track 3 sequences the perform channel */
#define JH_TRACK_HYDE    3U   /* FM-1 track 4 sequences Hyde */
void jh_channels_set(unsigned perform, unsigned hyde);

enum jh_engine { JH_JEKYLL, JH_HYDE };
enum jh_mode { JH_MODE_JEKYLL, JH_MODE_HYDE, JH_MODE_SPLIT, JH_MODE_LAYER, JH_MODES };

/* Global CCs, accepted on channel 3 or 4 */
enum { JH_CC_MODE = 102, JH_CC_SPLIT = 103, JH_CC_MORPH = 104, JH_CC_TRANSFORM = 105, JH_CC_VOICES = 118 };
/* VOICES, Jekyll:Hyde (CC 118 in four steps, stored with the sound). */
enum { JH_ALLOC_1_1, JH_ALLOC_1_3, JH_ALLOC_2_2, JH_ALLOC_3_1, JH_ALLOCS };
/* The metronome click during live recording (GLOBAL page), 1 = on. */
extern volatile uint8_t jh_click;

/* MIDI routing task: returns 1 when the message belongs to Jekyll/Hyde (do
 * not forward it to the stock instrument), 0 otherwise. Never blocks. */
int jh_midi_in(const uint8_t *message, size_t bytes);
/* Control task: the FM-1's current tempo in BPM (internal, or measured from
 * MIDI clock). TEMPO-synced LFOs use it when no clock ticks arrive. */
void jh_tempo_set(unsigned bpm);
void jh_clock_mode(unsigned midi);   /* 1: the FM-1 is set to MIDI clock (the sequences then step on F8) */
/* Control task (panel UI): queue a complete short message as if it arrived
 * on MIDI. Uses its own queue, so it never races jh_midi_in. */
int jh_local_in(const uint8_t *message, size_t bytes);

/* Audio side (any audio owner): notes from the FM-1 sequencer / arpeggiator
 * on tracks 3 (which = 0, perform) and 4 (which = 1, Hyde). Each track has
 * its own single-producer queue, drained at the next render. */
void jh_seq_note(unsigned which, unsigned note, unsigned velocity);
void jh_seq_reset(unsigned which);

/* Control task: let the engines start (they stay off in SAFE MODE). */
void jh_start(void);

/* Audio ISR only: add 128 interleaved stereo Q23 frames to output. */
void jh_render_add(int32_t *output, unsigned frames);

/* Snapshot for the UI. Fields are written by the audio side; reading a
 * slightly stale value is harmless. */
struct jh_status {
    uint8_t mode, focus, split, morph, scene, ready, midi_pc;   /* midi_pc: counts scenes picked over MIDI */
    int8_t note[2];             /* newest sounding note per engine, -1 = none */
    int8_t chord[2][3];         /* every sounding key, -1 = none */
    uint8_t gate[2];
    float level[2];             /* peak meter, 0..~1 */
    uint32_t dropped;
};
void jh_status_read(struct jh_status *status);
/* Note sequencer, one per engine (see jh_bridge.c). Control task: queue a
 * command; read a snapshot for the panel. */
#define JH_NSEQ_STEPS 32
#define JH_NSEQ_REST  127       /* step value of a rest; bit 7 = tie to the next step */
#define JH_NSEQ_RATES 4         /* 1/8, 1/8T, 1/16, 1/16T */
enum { JH_NS_RUN = 1,   /* 1 = start from step 1, 0 = stop (also ends live recording) */
       JH_NS_LIVE,      /* live recording on / off (records while it runs) */
       JH_NS_ENTRY,     /* step entry on / off (keys write at the cursor while stopped); cursor to step 1 */
       JH_NS_RATE, JH_NS_GATE, JH_NS_TRANSPOSE, JH_NS_KEY_ON, JH_NS_KEY_OFF,
       JH_NS_LENGTH,    /* 1..32 steps */
       JH_NS_CURSOR,    /* step entry: move the cursor */
       JH_NS_REST,      /* step entry: a rest at the cursor */
       JH_NS_TIE,       /* step entry: toggle, the step before the cursor slides into the next */
       JH_NS_BACK,      /* step entry: cursor back one step, that step becomes a rest */
       JH_NS_ARP };     /* its arpeggiator: rate 0..3 (1/4 .. 1/32) | started now << 3 */
int jh_nseq(unsigned engine, unsigned cmd, unsigned value);
struct jh_nseq_view {
    uint8_t len, run, live, entry, rate, gate, pos, cursor, xpose_on;
    int8_t xpose;
    uint8_t step[JH_NSEQ_STEPS];
};
void jh_nseq_read(unsigned engine, struct jh_nseq_view *out);
/* The shared grid (jh_bridge.c): its 24-per-beat ticks (a boundary of an
 * arpeggiator rate r is a multiple of 24 >> r), and whether it is in use for
 * that engine's arpeggiator (a sequence runs, or the other arpeggiator plays). */
uint32_t jh_grid_ticks(void);
unsigned jh_grid_busy(unsigned engine);
/* Both sequences as a record (128 7-bit bytes): [0] 0x53, per engine at
 * 1 + 39 * engine: length, rate | gate << 2 | KEY TR << 4, 32 notes (127 =
 * rest), 5 bytes of tie bits (7 per byte); [126] 0x51. The caller sets [127]
 * (sum of [0..126] & 127, like a sound record). */
void jh_seq_pack(uint8_t r[128]);
/* SEND SCENE: the whole current sound as four SysEx messages (part 0..3),
 * F0 7D 4A 48 01 part ... F7, at most 80 bytes each. Part 0 starts with
 * mode, split and morph; then 64 CC values per part: Jekyll 0..63, 64..127,
 * Hyde 0..63, 64..127. Returns the message length. */
unsigned jh_scene_dump(unsigned part, uint8_t out[80]);
/* Current value (0..127) of a CC for an engine, as the engine sees it. */
unsigned jh_cc_value(unsigned engine, unsigned cc);

/* Factory scenes ("potions") */
#define JH_SCENES 20
/* Sound places 1..32 on the panel: the factory scenes, then INIT. A saved
 * user sound replaces a place (see jh_ui.c); MIDI Program Change only picks
 * factory scenes. */
#define JH_SLOTS 32
/* User sound record (128 7-bit bytes): [0] 0x4A, [1] bit 0 = last saved,
 * [2] mode, [3] split, [4] morph, [5..16] CC 106..117, then the value of
 * every CC in jh_defaults order, Jekyll then Hyde (up to [109]); [110..123]
 * the arpeggiators (jh_ui.c), [124] 1 when they are there; [125] VOICES
 * (enum JH_ALLOC_*, 0 = 1:1 in older sounds); [126] 0x48, [127] sum of
 * [0..126] & 127. Control task: load returns -1 while one is still pending. */
#define JH_SOUND_FIRST 17U
int jh_sound_load(const uint8_t rec[128], const uint8_t *seq, unsigned slot);   /* seq: a sequence record or NULL (empty) */
int jh_sound_busy(void);
const char *jh_scene_name(unsigned scene);
#endif
