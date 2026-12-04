/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* JEKYLL/HYDE edition: the 128-voice factory DX7 bank (about 10 kB of
 * Flash, 16 kB of RAM expanded) does not fit beside Jekyll/Hyde, and the
 * DX7 is not reachable from this panel. Every factory program is the
 * bank's first voice (PIANO 1). Voices the user stored in the four DX7
 * banks are unaffected. The original is in stock-ui/fm_factory.c. */
#include "fm_patch.h"

/* Initialised data lives in SRAM: audio may read it during Flash writes. */
static uint8_t factory_voice[128] = {
    95,29,20,50,99,95,0,0,41,0,19,0,115,24,79,2,
    0,95,20,20,50,99,95,0,0,0,0,0,0,3,0,99,
    2,0,95,29,20,50,99,95,0,0,0,0,0,0,59,24,
    89,2,0,95,20,20,50,99,95,0,0,0,0,0,0,59,
    8,99,2,0,95,50,35,78,99,75,0,0,0,0,0,0,
    59,28,58,28,0,96,25,25,67,99,75,0,0,0,0,0,
    0,83,8,99,2,0,94,67,95,60,50,50,50,50,4,6,
    15,33,0,0,40,24,80,73,65,78,79,32,49,32,32,32
};
FM1_DSP_CODE const uint8_t *groove_fm_factory_raw(unsigned program)
{
    (void)program;
    return factory_voice;
}
FM1_DSP_CODE void groove_fm_factory(uint8_t p[156], unsigned program)
{
    groove_fm_unpack(p, groove_fm_factory_raw(program));
}
