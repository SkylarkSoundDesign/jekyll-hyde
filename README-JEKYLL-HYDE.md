# JEKYLL/HYDE — twin synth firmware for the M-VAVE FM-1

Two analog-style synths, mono or with up to four voices shared between them, on the official FM1 Open firmware (V15 SDK), as a **dedicated Jekyll/Hyde instrument**: the panel is Jekyll/Hyde only. Each engine has its own step sequencer and arpeggiator, stored with the sound (the FM-1's own sequencer is not used; its arpeggiator runs the two arpeggios); its other screens (DX7/303/808 editors, mixer, projects browser, Bluetooth page) are not built.

Why: the release layout reserves 524 kB of Flash for projects, samples and voices and leaves the application about 444 kB. The stock firmware fills almost all of it, so Jekyll/Hyde (about 50 kB) only fits in place of the stock screens (`stock-ui/screen.c`, 40 kB) and the factory DX7 bank (`stock-ui/fm_factory.*`, 10 kB). To go back to the full FM-1, flash the official V15 from the workbench.

| | **JEKYLL** | **HYDE** |
|---|---|---|
| Character | Smooth, liquid, polite, solid low end | Gritty, unstable, screaming |
| Inspired by | A classic 1980s single-VCO mono synth | A classic 1970s semi-modular mono synth |
| VCO | PolyBLEP saw and pulse with PWM (LFO, MAN or ENV), phase-locked sub (-1 oct, -2 oct, -2 oct pulse), noise | PolyBLEP/BLAMP saw, triangle and pulse with PWM, white or pink noise, pitch drift. Waveforms measured on the original |
| Filter | 4-pole TPT OTA ladder with tanh in the resonance loop and bass compensation. **Audio-rate filter FM** from OSC or SUB, with coefficients updated **every sample** | 2-pole TPT Sallen-Key with an **asymmetric diode clipper** in the resonance path. Low cut rises with resonance |
| Drive | WARMTH: soft tanh into the ladder | GRIT: biased pre-filter overdrive. **TEETH**: an extra diode clipper, PRE or POST filter |
| Envelope | Analog-RC ADSR (overshoot target + comparator), retrigger from the current level. Trigger G+T, GATE or LFO. VCA: ENV or GATE | Same RC core plus PUNCH (steeper first 30 % of the decay) and HOLD (tight plateau), EG→PITCH ±24 st |
| Modulation | LFO: TRI, SQR, S&H, NOISE. SYNC FREE (0.094–38.5 Hz) or TEMPO (note values 4 … 1/16, locked to MIDI clock or the FM-1 tempo) | MG (0.1–17.8 Hz): morphs ramp ↓ to triangle to ramp ↑, MG→PITCH, MG→VCF, MG→PW |
| Keys | Last-note priority, glide OFF, ON or AUTO | Low-note priority (switchable), glide |

## Files

```
app/jekyllhyde/
  tm_dsp.h        shared DSP: fast exp2/tanh/tan, diode, PolyBLEP/BLAMP, AHDSR, key stack
  mono101.[ch]    JEKYLL engine   (mono101_t + mono101_params_t, mono101_process(buf, n))
  mono10.[ch]     HYDE engine     (mono10_t  + mono10_params_t,  mono10_process(buf, n))
  jh_fx.[ch]      master effects: tape echo + spring reverb (sends per engine)
  jh_bridge.[ch]  MIDI routing, modes, MORPH, CC map, scenes, stereo mix
  jh_presets.[ch] defaults; jh_scenes.inc the 20 factory scenes (CC-value lists, made by host/scene_import)
  jh_ui.[ch]      240x240 panel UI: boot, PLAY and EDIT screens, controls
app/midi_router.c   channels 3/4 go to Jekyll/Hyde; FM-1 tracks 3/4 send their
                    arpeggio notes to Jekyll/Hyde; all tracks are "MIDI only",
                    so the stock engine stays silent (notes on other MIDI
                    channels are ignored; clock, transport and thru still work)
app/audio_output.c  +2 lines: Jekyll/Hyde are mixed before master gain/USB/BT
app/screen.c        replaced: a 30-line shell that hands the panel to jh_ui
app/fm_factory.c    replaced: one factory DX7 voice instead of 128
stock-ui/           the original screen.c and factory bank (not built)
host/               macOS/Linux test harness (audio demos, fuzz, screen previews)
out/                rendered demo WAVs and screen PNGs
```

The engines are plain C. C++ was dropped because the SDK build script compiles only `.c`, is checksum-locked, and its linker script has no `.init_array`. Each engine is still one "class": a state struct, a parameter struct, `*_init`, `*_update` and `*_process(state, float *buffer, int numSamples)`.

## Safety

- **What is unchanged.** The boot area, the update loader, the Flash driver, the Flash layout (sample/project/voice partition) and the packaging are M-VAVE's, from the hash-checked SDK (`Build.ps1` refuses a changed SDK file). Only `app/` differs. The package installs through the workbench's normal path, like any FM1 Open build. Firmware updates are handled by the engine library before any Jekyll/Hyde code sees a message.
- **No Flash writes of our own.** Jekyll/Hyde never calls `fm1_flash_*`. The GLOBAL channels use the stock settings storage; user sounds and their sequences use the stock DX7 voice-bank storage (banks 4 and 3, the same journaled path the workbench uses).
- **SAFE MODE.** Hold **HOME** while switching on: Jekyll/Hyde (engines, effects, intro) never start and the screen says SAFE MODE. The FM-1's own USB-MIDI update path keeps working, so the workbench can reinstall firmware even if Jekyll/Hyde crashed at start. Nothing of Jekyll/Hyde's audio runs before this check (the first 400 ms after power-on).
- **Size check.** The packager refuses an image that does not fit the layout, so an oversize build never reaches the unit.
- **Hardware revisions.** Community recovery projects report two 1 MB Flash chips in FM-1 units: Puya P25Q80H (older) and UCUN UC25HQ80 (units sold from autumn 2026, logo on the front). Both run the same chip (AC791N family). Flash access is entirely in M-VAVE's library, unchanged here, so chip support is the same as for M-VAVE's own FM1 Open build. Not tested on either chip by us.
- **Force flash only for the first move from another firmware.** From the original V15 (or another firmware) M-VAVE's updater treats the install as a migration and only continues after *Enable force flash and reconnect* and *Force flash* – that is M-VAVE's own route (`sdk/WebUpdate.js`), and it can erase projects and samples, so back up first. From Jekyll/Hyde or FM1 Open it is a normal *Start update*: never force there. If the updater reports an error or cannot recognise the unit, stop.
- **Keep USB and power connected** while writing. An interrupted write is the classic way an FM-1 bricks. If it happens, retry with the same workbench page (it resumes in update mode). Community tools that use the chip's ROM USB mode exist as a last resort (FM-1 Transporter, fm1-mac-recovery).

## Building (Windows only — M-VAVE's toolchain)

M-VAVE's toolchain (JieLi PI32v2 clang) exists only for Windows. A Windows PC or a Windows VM (UTM or Parallels on the Mac) works.

1. Install the **JieLi Windows toolchain 2.5.3**, normally in `C:\JL\pi32`.
2. Copy this folder to the Windows machine.
3. In PowerShell, from the folder:
   ```powershell
   ./sdk/Build.ps1 -FirmwareOnly -Toolchain 'C:\JL\pi32'
   ```
   The script verifies the toolchain, and also that all audio callbacks sit in internal SRAM.
4. Flash with M-VAVE's workbench (https://open.m-vave.com/fm1-workbench). **Back up projects, voices and samples first.** Keep the unit powered while it writes. You can return to stock with the workbench's official V15 image.

To distribute builds, follow the GPL notes in `README.md`: `FM1_SOURCE_URL` and `build.bat --package`.

## Host tests (Mac)

```bash
make -C host run     # demos, fuzz, timing, screens
make -C host voices  # voice allocation and metronome checks, chord WAVs in out/
make -C host probe   # envelope/VCA punch measurements
make -C host levels  # per-engine loudness and low-end share for held notes
make -C host fx      # tape echo and spring WAVs in out/fx, FX memory and CPU share
make -C host jh_note10 && ./host/jh_note10 out.wav note=24 wave=1 cutoff=0.5   # one Hyde note, any settings
make -C host jh_note && ./host/jh_note out.wav note=36 cutoff=0.46 env=0.46 kbd=0.47 decay=0.52   # one Jekyll note, any settings
python3 host/spectrum.py out.wav 65.41 out.png    # analyser-style spectrum + harmonic levels
python3 -I host/fit_filter.py 0.52 0.47 0.46 0.46  # compare Jekyll with ref/101decay_v2.wav
```
This renders the demo WAVs (including low-register and fast/percussive examples 7–10) and screen PNGs into `out/`, runs 17,600 blocks of random CC, mode and scene changes, and prints render time.

Last run: no NaN, no clipping, peak -2.3 dBFS, fuzz peak -0.07 dBFS. Mean render time was 6 µs per 128-frame block on this Mac; the budget is 2,902 µs. The PI32 will be many times slower than the Mac, so check the actual load on the device (see *Not yet verified*).

## Playing it with a Novation Circuit Tracks

| Circuit Tracks | FM-1 |
|---|---|
| MIDI track 1 → channel 3 | **Perform channel**: JEKYLL by default, routed by the mode |
| MIDI track 2 → channel 4 | Always **HYDE** |

In **JEKYLL** and **HYDE** mode this gives a clean two-track setup: Jekyll on MIDI 1 and Hyde on MIDI 2. MIDI on Jekyll's channel always plays and edits Jekyll in these two modes, whichever synth is selected on the panel (before, selecting Hyde moved a recorded Jekyll track over to Hyde); a single keyboard plays Hyde on Hyde's channel. In SPLIT and LAYER, Jekyll's channel plays both as before. Set the Circuit Tracks MIDI-track macros to send the CCs below (Novation Components → MIDI templates). The FM-1's own tracks 3 and 4 no longer receive MIDI channels 3 and 4; they only run the two arpeggiators.

## Modes, TRANSFORM and MORPH

| Mode | Perform channel (ch 3) and FM-1 keys | Ch-3 CCs edit |
|---|---|---|
| **JEKYLL** | everything → Jekyll | Jekyll |
| **HYDE** | everything → Hyde | Hyde |
| **SPLIT** | below the split → Jekyll, from the split up → Hyde | the engine in focus |
| **LAYER** | both play every note | the engine in focus |

- **TRANSFORM** (EDIT button, or CC105 ≥ 64). In JEKYLL or HYDE mode it is the potion: the perform channel swaps personality ("MR. HYDE EMERGES"). In SPLIT or LAYER it flips which engine the panel and channel-3 CCs edit.
- **MORPH** (E2, or CC104). 0 = Jekyll only, 64 = both at full level, 127 = Hyde only.
- **Split point**: hold GLO and press a key, or send CC103 = note number.
- Notes remember where they were routed. Changing mode or split while holding notes never leaves a hanging note.

## Voices

The VOICES page (page 9 of both engines, or FX and then one click back on E1; also CC 118) shares up to four voices between Jekyll and Hyde:

| VOICES | JEKYLL | HYDE |
|---|---|---|
| 1:1 | mono | mono (the original twin mono synths, bit for bit) |
| 1:3 | mono | 3 voices |
| 2:2 | 2 voices | 2 voices |
| 3:1 | 3 voices | mono |

The setting is stored with the sound. Factory scenes and sounds saved before this version are 1:1. The play page shows it next to the mode when it is not 1:1. With more than one voice each key gets its own envelope and filter, the voices of an engine share one LFO, and a new key takes an idle voice, then the one released longest ago, then the oldest key. Each sequence still holds one note per step; ties slide on one voice. If the processor comes close to its limit the firmware fades out a voice, never below two.

## Sequencer, arpeggiator and MIDI channels

Jekyll and Hyde each have their own **step sequencer** (classic mono-synth style) and **arpeggiator**. Both belong to the sound: SAVE stores them with it, and picking a place brings them back. Factory scenes start with empty sequences and bring their own arpeggiator settings (on or off, as they were saved); INIT starts with empty sequences and both arpeggios off. The FM-1's own step sequencer is not used: its sequences on tracks 3 and 4 are emptied at power-on.

| Control | Function |
|---|---|
| SEQ | The sequencer of the engine in focus (JEKYLL mode: Jekyll, HYDE mode: Hyde, SPLIT/LAYER: the one EDIT has in focus), ready for step entry. SEQ again: back |
| PLAY | Start both sequences together from step 1 / stop. MIDI Start (e.g. from the Circuit Tracks) restarts running sequences on beat 1 |
| REC | Live recording on/off. While the sequences run, every key that reaches an engine goes into the nearest step of its sequence and plays at once (in SPLIT each half records into its own engine). Pressed while stopped it is armed and records once PLAY starts. Stopping ends it. A metronome clicks on every beat while recording runs, with an accent on beat one of 4/4 counted from the start (GLOBAL, E2 turns it off until the next power-on). The click also goes to the USB audio output |
| ARP | Tap: the arpeggiator of the engine in focus on/off. Hold: its page (E1 switches engine). E3 rate, E4 direction, E5 range, E6 gate, E2 swing, E7 hold. The keys reach an engine through its arpeggiator when that is on, so one engine can arpeggiate while the other plays normally (SPLIT, LAYER) |
| SAVE | SAVE, pick a place 01–32 with E7, SAVE again: stores the sound, both sequences and both arpeggiators there (from any page but GLOBAL). Any other button or a key cancels |
| GLO | Tap: GLOBAL page. E3 perform channel, E4 Hyde channel, E5 clock INT/MIDI, E6 tempo, E7 CC map, E2 metronome click. The top line shows the processor load: the last half second, and the highest since the page was opened; at 100 % a block of audio is dropped. GLO + key still sets the split |

### SEQ page

| Control | Function |
|---|---|
| Keys (stopped) | Step entry: the note goes into the step at the cursor (gold frame), the cursor moves on and the note plays. Holding the previous key while pressing the next ties them |
| ENV / LFO / FX (stopped) | REST at the cursor / TIE: the step before the cursor slides into the next (press again to undo) / BACK: cursor back one step, that step becomes a rest |
| E7 (stopped) | Move the cursor |
| Keys (running) | With REC: live recording. Else with KEY TR on: transpose (the first note of the sequence is "no transposition"), with KEY TR off: play over it. An empty sequence never takes the keys, so while one engine's sequence runs you can play the other normally |
| E1 | Jekyll's or Hyde's sequence (EDIT also switches it) |
| E3 LENGTH | 1–32 steps (16 when new); over 16 the page follows the cursor or the playhead |
| E4 RATE | 1/8, 1/8T, 1/16, 1/16T of the FM-1 tempo, or of the MIDI clock when GLOBAL is set to MIDI clock (as the arpeggiators) |
| E5 GATE | 25 / 50 / 75 / 100 % (100 %: each note lasts the whole step and the next one retriggers) |
| E6 KEY TR | Key transpose on/off |

During step entry (the page's sequence stopped) the keys play only that page's engine, without its arpeggiator. While it runs they play as on the play page (by mode, through the arpeggiators), so the other engine stays playable. The page follows EDIT: switching focus shows the other engine's sequence. Vibrato (mod wheel, Circuit macro 7) runs at 6 Hz by default (Jekyll LFO 6.1 Hz, Hyde MG 6.0 Hz; scenes with their own LFO rate keep it). Host tests: 125 ms steps at 120 BPM 1/16, legato ties without a gap, rests, transposition from the next step; live notes land in the nearest step and play once (no double trigger); a stored sequence loads back identical; the full panel flow (SEQ, keys, ARP, SAVE, PLAY, REC, picking places) with a fake library.

**Arpeggiators.** FM-1 track 3 runs Jekyll's arpeggio and track 4 Hyde's, in every mode. Their notes go only to their own engine. The gate starts at 100 % instead of the stock 50 % (a stored sound brings its own settings).

**In time with each other.** The sequences step on the same clock as the FM-1's arpeggiator: 24 ticks per beat counted exactly as the stock arpeggiator counts them (the integer FM-1 tempo per audio block), or the MIDI clock's F8 when GLOBAL is set to MIDI clock. The stock arpeggiator restarts its timing at the first key, so a key that starts an arpeggiator while a sequence runs (or while the other arpeggiator plays) is held back to the next boundary of the arpeggiator's rate (at most one step of it), and the bridge then moves its grid the last few milliseconds onto the arpeggiator's first note. MIDI Start (FA) restarts the stock arpeggiators, and the sequences restart with them on the same tick (the next F8 with MIDI clock, at once with the FM-1 tempo; host test: every step on the grid after Start). To follow a Circuit Tracks or a DAW, set GLOBAL E5 to MIDI clock: with INT the sequences and arpeggiators follow the FM-1's own tempo even if clock comes in. PLAY while an arpeggiator plays starts the sequences on its next boundary; a sequence started next to a running one joins on its next step. Host test with a model of the stock arpeggiator: after the first note, every arpeggio note lands in the same audio block as a sequence step (sequence first, arpeggio first, and after a tempo change). An arpeggiator latched with HOLD and edited while playing restarts on its own and is not pulled back into time.

**Saving while it plays.** Saving pauses the FM-1 for a moment (Flash). With MIDI clock coming in, the clock arrives late and then catches up, and the sequences used to follow a measured tempo that overshot for a couple of seconds. They now count the clock ticks themselves: a burst is caught up quietly in the same block, and a backlog that drains over a second or so only shortens those steps (host test: 0.5 s stall, backlog at 3x: the old code rushed for about 1.5 s, now one short catch-up). The tempo LFO and the echo still follow the measured MIDI tempo.

**User sounds.** 32 places, stored in the FM-1's fourth DX7 voice bank (not reachable from this edition's panel), one 128-byte voice each: mode, split, morph, the master effects, every CC of both engines and both arpeggiators. The two sequences of a place are the same voice position in the third DX7 bank. The sound saved last comes back about 3 s after power-on. A save rewrites the two banks through the stock journal (staging sector, then the bank), with the audio paused for a moment. **If you go back to the stock firmware**, DX7 banks 3 and 4 hold these places as odd-sounding voices; send DX7 banks to them with the workbench to replace them. Saving over a place replaces any DX7 voice you had stored at that position in banks 3 and 4.

**SEND ALL** (GLOBAL page, hold SAVE 1 s) sends every saved user sound over USB (`F0 7D 4A 48 02 place half <64 bytes> F7`, two per sound, then `F0 7D 4A 48 03 count F7`). The receiver page names them USER 01 … by place (the names can be edited in its text box) and `scene_import` accepts its `JHUSER1` lines like SEND SCENE lines, arpeggiator settings included. Sequences are not sent.

**SEND SCENE** (GLOBAL page, tap SAVE) sends the whole current sound over USB as four SysEx messages (`F0 7D 4A 48 01 part … F7`): mode, split, morph and both engines' CC values. Open `tools/scene-receiver.html` in Chrome or Edge on the computer, name the sound, press SEND SCENE, and copy the lines it collects. `make -C host scene_import && host/scene_import < scenes.txt > app/jekyllhyde/jh_scenes.inc` turns them, in order, into the factory scene tables (only what differs from the defaults, checked to give back the exact sound; set `JH_SCENES` in `jh_bridge.h` to the number of lines). A scene now also resets the echo and spring to their defaults before applying its own values, and holds up to 39 changes per engine.

**Circuit Tracks macros (CC MAP on GLOBAL, E7).** With CIRCUIT (the power-on default) the eight macros of the Circuit Tracks' default MIDI template (CC 1, 2, 5, 11, 12, 13, 71, 74) play these, on MIDI track 1 (channel 3, the engine in focus) and MIDI track 2 (channel 4, Hyde). Only MIDI in is translated: the FM-1 panel and its own sequencer are unaffected. STANDARD uses the CC table below as is (for a DAW or other controllers).

| Macro | CC | Jekyll | Hyde |
|---|---|---|---|
| 1 | 1 | OSC (smooth crossfades): 0 % saw → 25 % saw + sub → 50 % sub, saw and square at half → 75 % all three full → 100 % square only | Waveform TRI/SAW/PULSE/NOISE |
| 2 | 2 | Pulse width / PWM depth | Pulse width |
| 3 | 5 | Sustain | Sustain |
| 4 | 11 | Decay | Decay |
| 5 | 12 | Cutoff | Cutoff |
| 6 | 13 | Resonance | SCREAM |
| 7 | 71 | LFO → pitch | MG → pitch |
| 8 | 74 | Echo send | Echo send |

CC MAP is not stored; it starts on CIRCUIT. In CIRCUIT the mod wheel (CC 1) and glide time (CC 5) from MIDI in are replaced by the macros above.

The keys play the engines the mode gives them, each through its arpeggiator when that is on. The channels on GLOBAL are the input channels of FM-1 tracks 3 and 4, saved with the FM-1's settings; picking a channel another track uses swaps the two.

## Panel controls

| Control | Function |
|---|---|
| E1 (encoder 0) | Page: PLAY, then the 8 edit pages of the engine in focus |
| E2 (encoder 1) | MORPH |
| E3–E6 | The four parameters on screen (PLAY: macros) |
| E7 (encoder 6) | Sound place 01–32: 01–20 factory scenes, 21–32 INIT, until you save your own sound over one (then named USER and its number, e.g. USER 05) |
| EDIT | TRANSFORM |
| SCL | Mode JEKYLL → HYDE → SPLIT → LAYER |
| ENV / LFO | Jump to the envelope or modulation page (press again to return) |
| OCT− / OCT+ | Keyboard octave ±3 |
| GLO + key | Set the split point |
| HOME | Back to the play page |
| MASTER knob | Master volume, as before |

The encoders accelerate: slow turns move one step per click as before, fast turns up to 8 steps per click (0–127 in about 17 quick clicks). Fast turns no longer get lost: the panel scanner (`app/board/fm1_input.h`, M-VAVE's decoder, one change) used to throw away a whole click when a turn was too fast for its 909 Hz sampling to see every contact phase. It now counts a skipped phase as two steps in the direction already moving and rounds to the nearest click. Simulated with the real decoder and uneven contacts, 40 clicks: 120 clicks/s gives 39.7 (was 25.3), 200 clicks/s 37.7 (was 7.0); slow turns are exact as before. It applies to the parameter knobs, MORPH and tempo; option lists and note values always move one entry per click.
| LEDs | All buttons are lit while the FM-1 is on (PLAY in its own red: the free matrix place next to it, 0xa1, has no LED, tried on a unit). PLAY, REC and ARP blink on the beat while active (locked to the sequence while it plays, else from the tempo; REC also while armed). Keys light while held; the split key is lit in SPLIT mode |

FX jumps to the effect pages. PLAY, REC, SEQ, ARP, SAVE and GLO: see above. The PLAY, REC and ARP LEDs blink on the beat while active.

## Screens

**Power-on intro** (3.6 s, any button or key skips it and is swallowed): JEKYLL types itself in, the slash is drawn, HYDE glitches in and settles, a white flash, a gold heartbeat runs across, and a skylark flies through while "BY SKYLARK SOUND DESIGN" types in. Then the play page. `make -C host run` writes key frames (`out/screen_0*.png`) and every 40 ms frame to `out/intro_frames.rgb565`; `python3 tools/rgb565_gif.py out/intro_frames.rgb565 out/intro.gif` turns them into a GIF preview.

Previews rendered by the host harness, at 2x:

| | |
|---|---|
| ![boot](out/screen_1_boot.png) | ![play](out/screen_2_play_split.png) |
| ![layer](out/screen_3_play_layer_toast.png) | ![jekyll env](out/screen_6_edit_jekyll_env.png) |
| ![hyde chaos](out/screen_7_edit_hyde_chaos.png) | ![hyde teeth](out/screen_9_edit_hyde_teeth.png) |

Wireframes, 240×240:

```
PLAY                                       EDIT
+--------------------------------------+   +--------------------------------------+
|JEKYLL/HYDE(glitch)        [SPLIT C4] |   |HYDE(glitch)                     VCF  |
|--------------------------------------|   |             - - - # - - - -          |
|05 SPLIT PERSONALITY                  |   |E3 CUTOFF                        47   |
|+----------------+ +----------------+ |   |   ##########......................   |
||    JEKYLL      | |#### HYDE ######| |   |E4 SCREAM                        79   |
||    CH3 LOW     | |  CH3 HIGH+CH4  | |   |   ##########################......   |
||      C2        | |       A4       | |   |E5 ENV                           40   |
||  #.........    | |  ######....    | |   |   #############...................   |
|+----------------+ +----------------+ |   |E6 KYBD                          25   |
|J            MORPH                  H |   |   ########........................   |
|==================|===================|   |                                      |
|[keyboard C2-B5: cyan zone | red zone]|   | (ENV pages: envelope sketch here)    |
|CUTOFF  SCREAM  ENV     GRIT          |   |                                      |
|47      79      40      71            |   |E1:PAGE  ENV/LFO:JUMP  HOME:BACK      |
|EDIT:TRANSFORM SCL:MODE E1:PAGES      |   +--------------------------------------+
+--------------------------------------+
```
- A filled title bar marks the panel in focus.
- Panel borders are lit for the engines the perform channel reaches.
- Colors: cyan = Jekyll, red = Hyde, gold = both (SPLIT or LAYER).
- Hyde's lettering is deliberately glitched: a ghost copy plus rows shifted sideways.

## Edit pages

| Page | JEKYLL E3 / E4 / E5 / E6 | Page | HYDE E3 / E4 / E5 / E6 |
|---|---|---|---|
| VCO | RANGE · TUNE · PW · PWM SRC | VCO | RANGE · PITCH · FINE · WAVE |
| MIXER | SAW · PULSE · SUB · NOISE | CHAOS | GRIT · UNSTABLE · PW · MG>PW |
| VCF | CUTOFF · RESO · ENV · KYBD | VCF | CUTOFF · SCREAM · ENV · KYBD |
| LIQUID | SUB OCT · WARMTH · FILTER FM · FM SRC | EG | ATTACK · HOLD · DECAY · SUSTAIN |
| ENV | ATTACK · DECAY · SUSTAIN · RELEASE | MUTATE | RELEASE · EG>PITCH · MG>VCF · VELOCITY |
| LFO | SYNC · RATE · WAVE · VIBRATO | MG | RATE · SHAPE · MG>PITCH · PRIORITY |
| PLAY | GLIDE · GLIDE MODE · BEND · VCA | PLAY | GLIDE · GLIDE MODE · BEND · VOLUME |
| OUT | VOLUME · PAN · LFO>VCF · VELOCITY | TEETH | TEETH · POSITION · PAN · NOISE |
| VOICES | VOICES · TRIGGER (G+T / GATE / LFO) | VOICES | VOICES |
| FX | ECHO SEND · SPRNG SEND · ECHO VOL · SPRNG VOL | FX | ECHO SEND · SPRNG SEND · ECHO VOL · SPRNG VOL |
| ECHO | HEADS · RATE · INTENSITY · TONE | ECHO | HEADS · RATE · INTENSITY · TONE |
| TAPE | SYNC · PING PONG · WOW | TAPE | SYNC · PING PONG · WOW |
| SPRING | DECAY · TONE · DRIP | SPRING | DECAY · TONE · DRIP |

The sends belong to each engine (and to the scene); everything else on the ECHO, TAPE and SPRING pages, and the two return volumes, is one master setting shared by both engines and kept across scene changes. The **FX** button jumps to the FX page and back.

## MIDI CC map

Channel 3 CCs go to the engine in focus; channel 4 CCs always go to HYDE. Stepped controls split 0–127 into equal zones.

| CC | JEKYLL | HYDE |
|---|---|---|
| 1 | Mod wheel → vibrato | Mod wheel → vibrato |
| 5 | Glide time | Glide time |
| 7 | Volume | Volume |
| 10 | Pan | Pan |
| 14 | Range 16'/8'/4'/2' | Range 32'/16'/8'/4' |
| 15 | PWM source LFO/MAN/ENV | Wave TRI/SAW/PULSE/NOISE |
| 16 | Saw level | Noise WHITE/PINK |
| 17 | Pulse level | UNSTABLE (drift) |
| 18 | Sub level | — |
| 19 | Sub OCT -1/-2/-2 PLS | — |
| 20 | Noise level | — |
| 21 | Pulse width / PWM depth | Pulse width (silent from ~85 %, like the original) |
| 22 | **FILTER FM** depth | MG → PW |
| 23 | **FM SRC** OSC/SUB | **TEETH** position PRE/POST |
| 24 | Env → VCF | Env → VCF |
| 25 | LFO → VCF | MG → VCF |
| 26 | Keyboard tracking | Keyboard tracking |
| 27 | WARMTH (drive) | GRIT (pre-filter overdrive) |
| 28 | VCA ENV/GATE | **TEETH** amount |
| 29 | LFO wave TRI/SQR/S&H/NOISE | MG shape (ramp↓ … tri … ramp↑) |
| 30 | Glide OFF/ON/AUTO | Glide OFF/ON/AUTO |
| 31 | Env trigger G+T/GATE/LFO | Priority LOW/LAST |
| 65 | Portamento on/off | Portamento on/off |
| 71 | Resonance | SCREAM (resonance) |
| 72 / 73 / 75 / 79 | Release / Attack / Decay / Sustain | Release / Attack / Decay / Sustain |
| 74 | Cutoff | Cutoff |
| 76 | LFO rate (FREE: Hz, TEMPO: note value) | MG rate |
| 77 | LFO → pitch | MG → pitch |
| 78 | — | EG → pitch (64 = 0, ±24 st) |
| 80 | — | HOLD |
| 81 | — | FINE ±50 ct (64 = centre) |
| 82 | LFO SYNC FREE/TEMPO | — |
| 85 | Velocity sensitivity | Velocity sensitivity |
| 86 | Fine tune ±50 ct | PITCH ±13 semitones, shown −5.0 … +5.0 like the panel (64 = centre). Use FINE (CC 81) for small corrections: the FM-1 encoders step ~0.2 st on PITCH but under 1 ct on FINE |
| 87 | Bend range 0–12 | Bend range 0–12 |
| 91 | Spring send (this engine) | Spring send (this engine) |
| 94 | Echo send (this engine) | Echo send (this engine) |
| 102 | Mode JEKYLL/HYDE/SPLIT/LAYER (both) | |
| 103 | Split note (both) | |
| 104 | MORPH (both) | |
| 105 | TRANSFORM, ≥ 64 triggers (both) | |
| 106 | Echo heads 1 / 2 / 3 / 1+2 / 2+3 / 1+3 / 1+2+3 (master, both) | |
| 107 | Echo repeat rate: head 3 at 600 → 150 ms, or with SYNC a note value 1/32 … 1/2T (master) | |
| 108 | Echo intensity, runs away above ~85 % (master) | |
| 109 | Echo volume (master) | |
| 110 | Echo tone, dark → bright repeats (master) | |
| 111 | Tape wow and flutter (master) | |
| 112 | Spring decay 0.6 → 4.8 s (master) | |
| 113 | Spring tone (master) | |
| 114 | Spring volume (master) | |
| 115 | Spring drip, how much the springs chirp (master) | |
| 116 | Echo SYNC OFF/ON, ON at power-on and in every scene (RATE starts at 1/4, HEADS 3) (master) | |
| 117 | Echo PING PONG OFF/ON, ON at power-on and in every scene (master). Each repeat plays on one side 4.5 dB hotter so it sounds as loud as a mono repeat; heads 2/3 without head 1 play at head-1 level | |
| 118 | VOICES 1:1 / 1:3 / 2:2 / 3:1 (both) | |
| PC 0–19 | Load factory scene | Load factory scene |
| 120/123 | All notes off | All notes off |

## Factory scenes

Made on the FM-1 by Skylark Sound Design and captured with SEND ALL (`host/factory_scenes.txt`). Each brings its arpeggiator settings; ARP marks the ones that start with an arpeggio on. Sequences start empty.

| # | Name | Mode |
|---|---|---|
| 01 | FIRST CONTACT | SPLIT C4 |
| 02 | ELECTROBOY | SPLIT C4 |
| 03 | DUALITY | LAYER |
| 04 | ARPEGGI EATER | SPLIT C4, ARP Jekyll + Hyde |
| 05 | ACID HOUSER | SPLIT C4 |
| 06 | MINI POPPER | SPLIT C4, MORPH 80 |
| 07 | SYNTH HOPPER | SPLIT C4 |
| 08 | DAFT PLAYER | LAYER, ARP Jekyll |
| 09 | CLASSY MATES | SPLIT C4, ARP Jekyll + Hyde |
| 10 | DRUM AND BASS | SPLIT C4 |
| 11 | SYNC DEAL | SPLIT C4, ARP Jekyll + Hyde |
| 12 | JH ELECTRIC | SPLIT C4, MORPH 16 |
| 13 | HYDE THE PAIN | SPLIT C4 |
| 14 | YE OLE SCHOOL | SPLIT C4 |
| 15 | DYNASTIC DUO | SPLIT C4 |
| 16 | YOU THE PLAYA | SPLIT C4 |
| 17 | SIMPLETON | SPLIT C4 |
| 18 | SINGLES NIGHT | HYDE |
| 19 | 60S ORCHESTRA | LAYER |
| 20 | 2 FINGER MAESTR0 | SPLIT C4, ARP Jekyll + Hyde |

## Master effects: tape echo and spring

Both engines have an **ECHO SEND** and a **SPRING SEND**; the returns join the stereo bus before the limiter, so the effects play on Jekyll, Hyde or both. Neither touches the FM-1's own tracks. Both effects run at 22.05 kHz (every other frame), which halves their CPU cost and memory; they are dark by nature anyway.

- **Tape echo**: three playback heads on a loop of 16-bit "tape", seven head combinations. Calibrated against recordings of a multi-head tape echo (a 0.25 s saw burst at C3; head settings, and feedback 50/70/100 %): heads at 0.371 / 0.690 / 1 of the head-3 delay (0.180 / 0.335 / 0.485 s at the default RATE, within 2 ms), heads 2 and 3 play back ~7 dB under head 1, mono. Every pass through the tape gets a one-pole low-pass (1.6 kHz at TONE 50 %), a ~150 Hz low cut and a soft saturator: INTENSITY 50 % loses ~7 dB per repeat, 70 % fades slowly (~-0.7 dB per repeat), 100 % grows 2–3 dB per repeat until the tape saturates ~6 dB under the note; repeat levels within ~4 dB rms over all measured repeats (head 3 within 1–3 dB). REPEAT RATE is the tape speed (head 3 from 600 to 150 ms) and speed changes glide, so the repeats bend in pitch. WOW at 30 % gives ±15 cents of wow (0.55 Hz) and ±5 cents of flutter (6.8 Hz), like the recordings.
- **SYNC** turns RATE into note values of the tempo (1/32, 1/16T, 1/16, 1/8T, 1/16., 1/8, 1/4T, 1/8., 1/4, 1/2T; one per encoder click), following MIDI clock or the FM-1 tempo like Jekyll's LFO. A value longer than the tape is halved until it fits. Heads 1 and 2 keep their tape spacing, so use HEADS 3 for a plain tempo delay. **PING PONG** throws every other repeat of the longest active head to the other side (host test: 1/8 at 120 BPM, repeats alternate R, L, R, L exactly).
- **Spring**: two springs, one per side, each a cascade of 20 stretched allpass filters (the dispersion behind a spring's drip and chirp) in a damped delay loop (32 and 39 ms). Calibrated on the recordings' reverb-only setting: ~3 s decay (19–21 dB/s, highs faster), bass cut below ~350 Hz, the tank resonance (+12 dB around 680 Hz) and a dark top; harmonics of the tail within ~1–3 dB except around 650 Hz, where the original's peak is ~6 dB stronger. DECAY 0.6–4.8 s, TONE sets the loop damping, DRIP the amount of dispersion.
- **Cost**: 35.3 kB of RAM (26.8 kB of it is the tape; `JH_FX_ECHO_MAX_MS` in `jh_fx.h` sets it, 300 ms halves it). On the Mac host both effects add ~10–18 % to the time of both engines playing at once. Effects only run while something is sent or a tail is still ringing; a self-sustaining echo keeps running until INTENSITY comes down.
- Sends default to 0, so the factory scenes sound as before.

## How the non-linearities stay cheap

- **Envelopes**: one multiply-add per sample (`v += c·(target − v)`). Attack aims at 1.25 and a comparator ends it at 1.0, so the curve is still steep at the top. Coefficients are computed only when a knob moves. Retriggers continue from the current value, like the capacitor in an analog envelope.
- **tanh**: rational `x(27+x²)/(27+9x²)`, clamped to ±1 at |x| = 3, where the curve meets it exactly. One divide, no `exp`. Used for WARMTH, the ladder feedback, GRIT and the knee of the bus limiter.
- **Engine balance**: at the same settings (INIT, notes C2–C5, K-weighted like LUFS) Jekyll measured 5.7 LU louder than Hyde. Jekyll now sits 3 dB lower and Hyde 3 dB higher (within 0.3 LU at INIT); the factory scenes carry a matching VOL, so they sound as before (within 0.3 dB). Saved user sounds take the new balance.
- **Bus level and limiter**: engine output 1.0 lands at -11 dBFS, which leaves headroom for full-resonance peaks (about +7 dB over a plain note). The limiter is linear up to -3 dBFS and rounds off only what is above it. Held preset notes peak at -4 to -11 dBFS (rms -17 to -23 dBFS) and pass untouched; the worst case, a bright lead at C4 with RES at max, loses 0.9 dB of peak. Raise the FM-1 channel on the mixer to match the Circuit Tracks.
- **Diode pair** (Hyde): the same rational curve with two knee voltages, 0.55 positive and 0.95 negative. The asymmetry adds even harmonics. It sits on the *feedback part* of the Sallen-Key loop (`u = y1 + diode(u_lin − y1)`), so it is the resonance that growls and compresses, not the dry signal. The filter input is kept at 0.3 so the diodes are driven by the resonance itself.
- **ZDF without iteration**: both filters solve the linear zero-delay loop, then apply the non-linearity to that estimate. That is one evaluation per sample, with no Newton steps.
- **tan() prewarp**: Jekyll computes it **every sample** with a Padé (5,4) rational, `x(945−105x²+x⁴)/(945−420x²+15x⁴)`: 5 multiplies and 1 divide, error < 1e-3 near Nyquist. This keeps audio-rate filter FM smooth. Hyde updates every 4 samples with a polynomial sin/cos.
- **exp2**: integer exponent written straight into the float bits, plus a 6th-order polynomial. Error < 2e-6, no table.
- **PolyBLEP / PolyBLAMP**: 2-point residuals on every step and slope corner, including the sub oscillator (clocked by the main oscillator's wrap, so it is phase-locked) and Hyde's stepped triangle. At C7, measured non-harmonic energy is about −36 dB on Jekyll's saw and −42 dB on Hyde's triangle.
- Float only, no libm or libc on the audio path, and everything in `.volatile_ram_code`. In an ARM test compile the DSP is about 18 kB of SRAM code with about 5 kB of state.

## Control scaling

| Control | Law |
|---|---|
| Cutoff | Jekyll: 12 Hz × 2^(10.54u), 12 Hz – 18 kHz (FREQ 0.46 → 348 Hz, fitted to a recording of the original). Hyde: measured, see Hyde VCF below |
| Jekyll envelope | Calibrated on recordings of the original (saw, FREQ/ENV/KEYB ≈ 4.6, A/S/R 0): VCA threshold at 12.7 % of the envelope, so notes close cleanly. DECAY/RELEASE = time until the VCA closes, through the measured points D 10 % → 0.105 s, 25 % → 0.55 s, 52 % → 2.34 s, 75 % → 5.08 s (three power-law segments; 5 % → 30 ms, 100 % → 9.3 s). RELEASE has its own law through R 25 % → 0.40 s, R 50 % → 1.92 s and R 75 % → 4.95 s (from full sustain; two power-law segments, 100 % → 9.7 s). ENV 8.5 octaves at full. At those settings the fundamental follows the original within a few tenths of a dB until the VCA closes, and the filter sweep (C2, D 52 %) within 0.7 dB rms |
| Env → VCF | Jekyll 0 to +8.5 octaves. Hyde 0 to +9.6 octaves, applied only to the part of the EG above the sustain level (see Hyde EG2) |
| LFO/MG → VCF | ±4 octaves |
| Filter FM | 0 to ±4 octaves (u²) |
| Attack | RC charge towards 1.25, cut by a comparator at 1.0. Jekyll: two power-law segments through three measurements of the original (A 25 %: 10/50/90 % at 10/70/180 ms; A 50 %: 60/310/710 ms; A 75 %: 160/720/1640 ms), 4.0 s at full travel. Hyde: a LINEAR ramp (measured from EG2 sweeps of a closed filter, the cutoff rises a constant number of octaves per second): ATTACK 10/25/50/75/100 % → 0.21/0.48/1.11/2.31/~14.7 s to the peak, log-linear between; rendered within ~2 % |
| Hyde EG2 | Measured on the original (saw, CUTOFF 0, EG2 max, DECAY 50 %, SUSTAIN 0–100 %, C1 and C3). The MS-10 quirk: only the part of the EG **above the sustain level** moves the cutoff, so the filter always settles back on the CUTOFF knob. SUSTAIN 0/25/50/75/100 % opens a closed filter to about 4.9 k/1.4 k/370/110/27 Hz at the peak; the VCA follows the whole EG. Plain RC decay towards sustain (tau 0.42 s at 50 %, the same for every sustain), SUSTAIN 100 % = 97.5 % of the peak. Cutoff tracks within ~0.26 oct rms. Preset cutoff/EG values converted to keep their peak and sustain brightness |
| Hyde release | RELEASE 10/25/50/75/100 % → tau 0.054/0.129/0.364/0.515/3.47 s (tails after key-up, within ~1 dB), log-linear between. The VCA closes at 1.5 % of the peak, so tails end cleanly |
| Hyde decay | DECAY 10/25/50/75/100 % → tau 0.044/0.125/0.44/1.11/5.96 s (EG2 sweeps of a closed filter, sustain 0, C1 and C3, ±0.1 oct), log-linear between |
| Hyde hold | HOLD 10/25/50/75 % → 0.49/1.12/2.51/4.57 s, log-linear between, ~8 s at the top (extrapolated). The hold runs to the end even if the key is released earlier, like the original; rendered holds within 0.03 s |
| Hyde level sag | While a key is held the level sags slowly, ~2.2 dB/s (measured during HOLD and SUSTAIN on the original), reset by each new note |
| Jekyll PW slider | duty = 50 % × (1 − slider), down to 1 % at full travel. Fitted to scope traces of the original: 0/25/50/100 % → 49.5/38.5/24.3/~1 % |
| Jekyll mixer | Fitted to three recordings of the original with sliders at max and the filter open (saw+square+sub, square+sub, saw+sub): square 0.78 and sub 0.57 of the saw, mixer into the input saturation at 0.60; the pulse is high while the saw is high (comparator), so their fundamentals add. 1.0 dB rms over 69 harmonics up to 10 kHz |
| Jekyll VCO voicing | Separate AC coupling per output, fitted to scope traces of the original at C2 (MIDI 36): pulse and sub 2.12 Hz (square tops sag ~9 %, -1 oct sub ~18 %), saw and noise 2.86 Hz (ramp ~12 % steeper in its first half). 2-pole 11 kHz output stage, Q 0.68 (~7 % edge overshoot). Comparator skew 50 % → 49.4 % |
| VCA | Driven directly by the envelope (no smoothing lag). Only Jekyll's GATE mode gets a 0.25 ms de-click |
| Hold | Jekyll: 0 – 2 s (u²). Hyde: measured, see Hyde hold |
| MG rate (Hyde) | Measured on the original (pitch track at C3): FREQUENCY 0/25/50/75/100 % → 0.1/4.49/8.73/13.18/17.8 Hz, straight lines between (nearly linear); rendered rates within 0.1 %. Same rate for triangle and both ramps (the original's ramps run ~2 % apart), free-running across notes. Preset MG rates converted to keep their speed |
| Glide | Jekyll: see Jekyll portamento. Hyde: measured with two-octave jumps (C1 ↔ C3), an RC glide in linear frequency (one time constant fits both directions): 10/25/50/75 % → tau 20/38/125/288 ms, log-linear between, ~0.66 s at the top (extrapolated); rendered glides within ~10 % from 25 % up. Preset glide converted to keep its time |
| Jekyll resonance | Fitted to the original at C2 and C4: RES 25 % → k 1.05 (peak +1.6 dB over the saw slope), 50 % → k 2.52 (+9.5 dB), 75 % → k 3.88 (+25 dB), all within ~0.5 dB; 100 % → k 4.4 (rms and resonant peak over the fundamental within ~1 dB, no extra highs). Power curve to 50 %, then straight lines. Self-oscillates from about 79 % |
| Jekyll decay at full | DECAY 100 % = 8.0 s (was an extrapolated 9.3 s), from the RES 0 % recording: fundamental decay within 0.4 dB over 5 s, VCF sweep end within ~0.1 oct. Segments up to 75 % unchanged |
| Jekyll LFO rate | Measured on the original (triangle, free-running): 0 / 25 / 50 / 75 / 100 % → 0.094 / 1.06 / 7.14 / 16.7 / 38.5 Hz, straight lines in log-frequency between the points; rendered rates match exactly. Preset LFO rates converted to keep their speed |
| Jekyll MOD (LFO → VCO) | Measured at 7.14 Hz: 1 / 10 / 25 / 50 / 75 / 100 % → ±4 / 40 / 118 / 496 / 1605 / 2662 cents (full = ±2.2 octaves), power-law segments between the points; rendered depths within ~1 %. Same for C2 and C4 |
| Jekyll LFO SYNC | TEMPO turns RATE into note values, bottom to top: 4, 2, 1, 1/2., 1/2, 1/4., 1/2T, 1/4, 1/8., 1/4T, 1/8, 1/16., 1/8T, 1/16 ("1" = a whole note). With MIDI clock (e.g. from the Circuit Tracks) the LFO follows the ticks: tempo measured per beat, Start (FA) resets to beat 1, the triangle peaks on the beat (host test: within ~2 ms; tempo changes 100 → 140 BPM followed). Without clock it runs at the FM-1's own tempo. Clock messages are only watched, the stock firmware still gets them. On screen RATE shows Hz or the note value, and in TEMPO each encoder click is one note value |
| Jekyll portamento | Measured with two-octave jumps up and down: an RC glide, the same in both directions. 10 / 25 / 50 / 75 / 100 % → τ 3.0 / 10.8 / 40 / 109 / 280 ms (was 2 ms … 2 s), straight lines in log-time between the points. Rendered glides within 0.1 st rms from 25 % up, ~0.3–0.9 st at 10 % where the whole glide takes ~20 ms. POLITE ACID's glide converted to keep its time |
| Jekyll noise | Measured at 10/25/50/75/100 %: the slider is linear in level, the noise is white to ~1 kHz and rolls off above (two real poles at 3 kHz), and it is hot enough to saturate the filter input from ~25 % (crest factor 12 dB → 4 dB, reproduced). Octave bands 125 Hz–16 kHz within 1.7 dB rms, level within ~1 dB at every step. Was a square law, white, up to 36 dB too quiet |
| Hyde resonance | Measured as the resonant peak over the PEAK 0 sweep (saw C1, closed filter, EG2 max, DECAY 75 %): PEAK 10/25/50/75/100 % → +7/+9.8/+13.1/+22.7/+45.7 dB, self-oscillating at the top. Sallen-Key loop gain 0.85/1.20/1.48/1.87/2.25, linear between; rendered peaks within 0.3 dB at C1 (at C3 Hyde is 1–6 dB hotter at 75–100 %). A low cut rising to ~45 Hz at full PEAK takes ~2.5 dB of bass, like the original. Preset PEAK values converted to keep their loop gain |
| Hyde waveforms | Fitted to recordings of the original at C1 and C3 (filter open, PEAK 0, no EG): saw = ramp down with the step up; triangle peaks at 46.5 % of the period with a small step (0.138) at the bottom; square 50 %. Levels against the saw: triangle 1.37, pulse 0.78. Each fits the original within 0.1–1.5 % residual energy (time-domain) |
| Hyde PW | 0 / 25 / 50 / 75 % → high for 50 / 65 / 79 / 93 % of the period at C1, a little wider at higher notes (fixed comparator delay: +1.2–2.3 % at C3). From ~85 % the pulse is pure DC, so it goes silent like the original (gone at 90 %). Narrow pulses are up to 1 dB quieter. MG > PW (measured with the pulse at PW 50 % and a 4.5 Hz triangle MG) swings the width both ways around the PW setting: ±0.019/0.075/0.17/0.29 of the period at 25/50/75/100 % (square law), clipped to 50–100 %, so deep PWM drops out where the pulse goes DC, like the original; rendered swings within ~1 % |
| Hyde voicing | VCO outputs slewed by one pole at 3.4 kHz (noise is not). Two-pole low cut at 20.4 Hz (two AC couplings). White noise at 1.55× (level against the saw within 0.1 dB, octave bands within 0.8 dB). GRIT 0 is nearly clean, like the original; preset GRIT values converted to keep their drive |
| Hyde VCF | CUTOFF 0 / 25 / 50 / 75 / 100 % → 20 / 92 / 496 / 3457 / 10250 Hz (log-linear between), measured with the saw at C1 and C3, no keyboard tracking in the recording. With PEAK 0 the filter is over-damped, Q 0.40 / 0.40 / 0.44 / 0.50 / 0.52. Harmonics within 0.1–0.2 dB rms of the original; rendered notes within ±0.25 dB in level. Preset cutoffs converted to keep their frequency |
| Vibrato / MG → pitch | Jekyll: see Jekyll MOD. Hyde, measured (triangle MG 4.5 Hz, C3): MG>PITCH 25/50/75/100 % → ±0.65/4.5/15/~36 semitones (roughly cubic), log-log between; rendered depths match |
| Levels (saw, pulse, sub, noise, volume) | u² |

## Not yet verified

1. **Built and run on real FM-1 hardware.** Everything above is tested on the Mac, with a syntax check of the three stock files and an ARM ELF test compile. The real PI32 compile and link happens on Windows.
2. **CPU load on the AC791N.** The stock engine and Jekyll/Hyde share the 2.9 ms audio block. If the screen shows *AUDIO OVERLOAD*, use fewer stock voices. The DSP can also be lightened, for example with Jekyll's coefficients every 2 samples instead of every sample.
3. **SRAM.** About 18 kB of DSP code goes into SRAM, plus 35.3 kB for the master effects (tape and springs). `Build.ps1` stops if it does not fit; then lower `JH_FX_ECHO_MAX_MS` in `jh_fx.h` (300 ms saves 13 kB).
4. **Panel mapping.** Button and encoder numbers come from M-VAVE's `screen.c`. Check that E1–E7 sit where expected on the panel.
6. **Sequencer path.** Tested on the Mac with a fake library. On the unit, check that tracks 3/4 stay silent as stock engines, that each arpeggiator reaches only its engine, that sequences and arpeggios come back with a saved sound, and that live recording does not double notes.
7. **Flash size.** The removed stock screens and DX7 bank should free about 50 kB plus the size savings in the panel code. The build report shows the exact figure.
5. **Persistence.** Parameter tweaks are not saved; the unit starts on scene 01. User scenes in Flash (`fm1_flash_*`) are a natural next step.
