/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* JEKYLL/HYDE panel UI for the FM1 (240x240 RGB565, 7 encoders,
 * 14 buttons, 27 keys). Runs on the control task only.
 *
 * JEKYLL/HYDE edition: this UI is the whole panel (the FM-1's own screens
 * are not built). Controls:
 *   E1 (encoder 0)  page:  PLAY, then the focused engine's edit pages
 *   E2 (encoder 1)  MORPH  (Jekyll <-> both <-> Hyde)
 *   E3..E6          the four parameters shown at the bottom / on the page
 *   E7 (encoder 6)  scene (factory "potion")
 *   EDIT            TRANSFORM: swap personality / flip focus
 *   SCL             mode: JEKYLL > HYDE > SPLIT > LAYER
 *   ENV / LFO / FX  jump to the envelope / modulation / effect pages
 *   OCT- / OCT+     keyboard octave
 *   HOME            back to the play page
 *   PLAY            start / stop the FM-1 sequencer (HOME + PLAY: from the top)
 *   REC             record the keys into the sequencer
 *   SEQ             tap: FM-1 step page (white keys toggle steps, E1 picks
 *                   track 3/4); hold: NOTE SEQ, a 100-note sequencer per engine
 *   ARP             tap: arpeggiator on/off; hold: its settings
 *   SAVE            save the sequences in the current project slot
 *   GLO             tap: GLOBAL page (MIDI channels, clock, tempo);
 *                   GLO + key sets the split point
 * FM-1 track 3 sequences the perform channel (plays by mode), track 4 Hyde.
 * At power-on a 3.6 s intro shows first (any button or key skips it). */
#ifndef JH_UI_H
#define JH_UI_H
#include <stdint.h>
#include "fm1.h"

/* Returns 1 when JEKYLL/HYDE handled this control poll (the stock screen
 * must skip its own input and drawing), 0 when the stock UI is in charge. */
int jh_ui_control(const struct fm1_controls *controls, uint32_t now);
/* Ask the stock screen to repaint everything after we hand the panel back. */
int jh_ui_take_released(void);   /* always 0 in this edition */
/* MASTER knob moved: show the level. */
void jh_ui_master(uint32_t now);
/* MIDI Machine Control: 1/9 stop, 2/3 play, 6 record, 7 pause. */
void jh_ui_mmc(unsigned command);

/* Rendering core, also used by the host preview: draw rows [y, y+rows) of
 * the current view into pixels (240 * rows, native RGB565). */
void jh_ui_draw_band(uint16_t *pixels, unsigned y, unsigned rows);

#ifdef FM1_HOST_TEST
enum { JH_VIEW_BOOT, JH_VIEW_PLAY, JH_VIEW_EDIT, JH_VIEW_INTRO, JH_VIEW_SEQ, JH_VIEW_ARP, JH_VIEW_GLOBAL };
/* JH_VIEW_INTRO: the power-on intro at boot_ms into it */
/* Host preview: choose what to draw and with which (fake) live state. */
void jh_ui_host_view(unsigned view, unsigned page, unsigned boot_ms);
#endif
#endif
