/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Factory scenes. A scene stores the routing mode, split point and morph,
 * plus sparse (CC, value) overrides for each engine on top of the defaults.
 * Storing parameters as CC values keeps one parameter map for MIDI, the
 * panel UI and presets. */
#ifndef JH_PRESETS_H
#define JH_PRESETS_H
#include <stdint.h>
#include "jh_bridge.h"

#define JH_PRESET_PAIRS 40      /* most (cc, value) pairs one engine's list may hold */

/* The (cc, value) lists all sit in one pool, each ended by cc 0; a scene
 * keeps where its two lists start. Offset 0 is an empty list. */
typedef struct {
    const char *name;           /* UI only, never read by the audio side */
    uint8_t mode;               /* enum jh_mode */
    uint8_t split;              /* MIDI note: first note that goes to Hyde */
    uint8_t morph;              /* 0 = Jekyll only, 64 = both full, 127 = Hyde only */
    uint16_t jekyll, hyde;      /* offsets into jh_preset_pool */
    uint8_t arp[15];            /* arpeggiators as in a user sound record from [110]:
                                 * Jekyll on, rate, direction, range, gate, swing, hold,
                                 * then Hyde; [14] 1 when they are there (panel only) */
} jh_preset_t;
extern const uint8_t jh_preset_pool[];

/* Complete default CC set for each engine (every mapped CC). */
#define JH_DEFAULT_PAIRS 40
extern const uint8_t jh_defaults[2][JH_DEFAULT_PAIRS * 2];
extern const jh_preset_t jh_presets[JH_SCENES];
#endif
