/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef FM1_HOST_TEST
#pragma const_seg(".volatile_ram.fm1")
#endif
#include "jh_presets.h"
#include "tm_dsp.h"

/* CC numbers (see README-JEKYLL-HYDE.md for the full map) */
enum {
    GLIDE = 5, VOL = 7, PAN = 10, RANGE = 14, SEL = 15, C16 = 16, C17 = 17, SUB = 18, SUBOCT = 19,
    NOISE = 20, PW = 21, PWM = 22, C23 = 23, TEETH = 28, ENVAMT = 24, LFOVCF = 25, KBD = 26, DRIVE = 27, VCA = 28,
    LFOWAVE = 29, GMODE = 30, TRIG = 31, RESO = 71, REL = 72, ATK = 73, CUT = 74, DEC = 75,
    LFORATE = 76, LFOPITCH = 77, EGPITCH = 78, SUS = 79, HOLD = 80, LFOSYNC = 82, FINE = 81, SENDSPR = 91, SENDECHO = 94, VELO = 85, TUNE = 86, BEND = 87
};
/* Jekyll: SEL = PWM source, C16 = saw, C17 = pulse, PWM(22) = filter FM, C23 = FM source.
 * Hyde:   C23 = TEETH position (pre/post), TEETH = extra clipper.
 * Hyde:   SEL = waveform,   C16 = noise colour, C17 = drift ("UNSTABLE"). */

/* Stepped CC values (centre of each step) */
#define S4(i) (uint8_t)((i) * 32 + 16)
#define S3(i) (uint8_t)((i) * 43 + 21)
#define S2(i) (uint8_t)((i) * 64 + 32)
#define BEND2 20                         /* 2 semitones of 0..12 */

TM_DATA const uint8_t jh_defaults[2][JH_DEFAULT_PAIRS * 2] = {
    [JH_JEKYLL] = {
        RANGE, S4(1), TUNE, 64, LFOPITCH, 0, PW, 0, SEL, S3(1),
        C16, 108, C17, 0, SUB, 0, SUBOCT, S3(0), NOISE, 0,
        CUT, 74, RESO, 33, ENVAMT, 60, LFOVCF, 0, KBD, 32, DRIVE, 19,
        ATK, 0, DEC, 15, SUS, 70, REL, 9, TRIG, S3(0), VCA, S2(0),
        LFORATE, 61, LFOWAVE, S4(0), GLIDE, 32,   /* LFO 6.1 Hz: vibrato speed */ GMODE, S3(0), BEND, BEND2,
        VELO, 0, VOL, 102, PAN, 64, PWM, 0, C23, S2(0), LFOSYNC, S2(0), SENDECHO, 0, SENDSPR, 0, 0 },
    [JH_HYDE] = {
        RANGE, S4(2), TUNE, 64, FINE, 64, SEL, S4(1), C16, S2(0), PW, 0, PWM, 0, C17, 38, DRIVE, 56, CUT, 88,
        RESO, 61, ENVAMT, 46, LFOVCF, 0, KBD, 32, ATK, 0, HOLD, 0, DEC, 10, SUS, 64, REL, 1,
        LFORATE, 43, LFOWAVE, 64,   /* MG 6.0 Hz: vibrato speed */ LFOPITCH, 0, EGPITCH, 64, GLIDE, 5, GMODE, S3(0), TRIG, S2(0),
        BEND, BEND2, VELO, 0, VOL, 102, PAN, 64, TEETH, 0, C23, S2(1), SENDECHO, 0, SENDSPR, 0, 0 } };

/* The factory scenes, captured with SEND SCENE and turned into tables by
 * host/scene_import (see README-JEKYLL-HYDE.md). */
#ifndef JH_NO_SCENES
#include "jh_scenes.inc"
#endif
