# Bad Tape

A guitar pedal on the Electrosmith Daisy Seed in a Cleveland Music Co. HotHouse enclosure (or a BurningBungalow, a HotHouse fork with an expression pedal jack and MIDI IN, or a PedalPCB Terrarium, four on/on switches and one output jack): EQ → delay → reverb (the EQ can also sit after the reverb), mono in, the output on OUT L and, by default, copied to OUT R (`out_r` can put the reverb wet, the delay wet or the dry input there instead). Every parameter is under USB MIDI control, and a browser editor edits, saves and recalls them.

## Repository layout

|Path|Contents|
|---|---|
|`daisy/`|Firmware. `src/bad_tape.cpp` (pedal: audio callback and main loop), `src/host_session.cpp` (the pedal's host protocol and saved values), `src/bench.cpp` (DSP benchmark image), `src/latency.cpp` (audio round-trip image), `src/firmware.h` (the startup they share: FZ, MPU), `src/dsp/` (the DSP, host-portable), `src/params.h` (the parameter table), `Makefile`, linker script, `tools/` (`flash_when_ready.sh`, `usb_log.py`), `libDaisy/` (submodule, v9.0.0). `daisy/README.md` is the firmware reference: file map, signal flow, controls, USB link, log lines, performance, memory map.|
|`editor/`|Browser editor (Bun, TypeScript, Preact, Web MIDI SysEx). See `editor/README.md`.|
|`tests/`|Host tests (GoogleTest) of everything in `daisy/src` that has no libDaisy dependency.|
|`host/`|Host programs: `render.cpp` (the DSP chain offline on a WAV), `gen_midi_doc.cpp` (writes `docs/MIDI.md`).|
|`tools/`|Python reverb measurements: `stimuli.py`, `features.py` (run with `uv`).|
|`docs/`|`MIDI.md` (generated: never edit by hand), `EQ.md` (the EQ's specification), `SOS.md` (sound on sound, a player's guide), `FIRMWARE.md` (updating the firmware: the editor's upload or the Daisy web programmer, with screenshots).|

## Build, test, flash

```sh
make test                          # host: build/host/tests + check docs/MIDI.md is current (needs pkg-config gtest_main)
make midi-doc                      # regenerate docs/MIDI.md after any change to daisy/src/params.h
git submodule update --init --recursive && make -C daisy/libDaisy   # once
make -C daisy -j                   # firmware (Arm GNU Toolchain 13.3.rel1 on PATH): daisy/build/hothouse/bad_tape.bin
make -C daisy BOARD=burningbungalow -j   # BurningBungalow firmware: daisy/build/burningbungalow/bad_tape.bin
make -C daisy BOARD=terrarium -j   # Terrarium firmware: daisy/build/terrarium/bad_tape.bin
BT_USB_PORT=<path> daisy/tools/flash_when_ready.sh    # DFU flash; sends the running pedal the DFU SysEx first
uv run daisy/tools/usb_log.py 30 --port <path>        # the pedal's log for 30 s
uv run daisy/tools/usb_log.py 10 --port <path> --export-presets presets.syx   # back up the stored presets (read-only)
make -C daisy APP=bench -j         # benchmark image (APP=latency: latency image)
make -C editor test check          # editor tests, tsc, Biome
make release                       # a release: every board in BOARDS (HotHouse, BurningBungalow, Terrarium); upload every file in build/release
```

The firmware is `APP_TYPE = BOOT_SRAM`: it runs from SRAM, is flashed to QSPI at 0x90040000 and needs the Daisy bootloader (`make -C daisy program-boot`, once per Seed). Pedal hosts are build targets (`BOARD=hothouse`, the default, `BOARD=burningbungalow` or `BOARD=terrarium`; others are added in `daisy/Makefile`, `daisy/src/board.h` and the root `Makefile`'s `BOARDS`). `BOARD=burningbungalow BT_USB_PORT=<path> daisy/tools/flash_when_ready.sh` flashes the BurningBungalow build (`BOARD=terrarium` the Terrarium's). Every release ships every board's firmware (`make release`).

More than one Seed can be attached, all `0483:5740` "Daisy Seed Built In" whatever their firmware. USB does not report a Seed's hardware revision or its enclosure; tell them apart by `--identity`, or by `/sys/bus/usb/devices/<path>/serial`. Select by USB path: `--port BUS-PORT` for `usb_log.py`, `BT_USB_PORT` for `flash_when_ready.sh` (both refuse to guess with more than one attached). Bad Tape answers `uv run daisy/tools/usb_log.py 3 --identity --port <path>` with `device 62 board 1` (HotHouse build), `device 62 board 2` (BurningBungalow build) or `device 62 board 3` (Terrarium build): the board byte names the firmware running, not the enclosure. Other firmware ignores Bad Tape's DFU SysEx (`daisy/README.md` covers restarting it). Confirm before every flash and flash the build for the enclosure. In the editor, use the port that reads `LINKED`. A workstation's own Seeds (serials, USB paths, which to never flash) go in `CLAUDE.local.md` beside this file, gitignored.

## Hardware: HotHouse, BurningBungalow and Terrarium

A HotHouse: six knobs (two rows of three), three on/off/on toggles SW1–SW3, footswitches FS1/FS2, LED1/LED2, stereo I/O used MIMO: left in, OUT L the chain, OUT R per `out_r` (default a copy of OUT L). Pins are in `daisy/src/board.h`. The board layer is our own; Cleveland's GPLv3 `hothouse.cpp` is not vendored.

A BurningBungalow (`BOARD=burningbungalow`, `board.h` `kHasPedal`/`kHasMidiIn`) has the same pins plus an expression pedal jack on D15 (ADC0) and a TRS MIDI IN on USART1 RX D14 (`daisy/src/midi_in.h`; MIDI OUT on D13 is unused). The pedal drives the parameter `pedal_assign` names (factory none) like a primary knob, with or without FS2 (heel/toe dead zones in `controls.h` `PedalTravel`); MIDI IN takes CC, NRPN and Program Change on `midi_in_channel` (0 omni, the default), never SysEx. A HotHouse or Terrarium ignores both parameters, and the editor shows them only on a pedal whose Identity board is 2.

A PedalPCB Terrarium (`BOARD=terrarium`, Identity board 3, `board.h` `kSwitchLayout`/`kMonoOutput`) has the HotHouse's knobs, footswitches and LEDs on the same pins, four on/on switches SW1–SW4 (D10, D9, D8, D7; lever up = pin grounded = 2, checked on a Terrarium with build 5b83f90), mono in and one output jack: the engine always gets `out_r` = left, so both Seed outputs carry OUT L. Its pins come from libDaisy's MIT `daisy_petal.cpp` indexed by PedalPCB's published Terrarium header order; that header grants no license and is not vendored. Factory switches: SW1 up forward, down reverse; SW2 up digital, down tape; SW3 up Canyon, down Plate; SW4 up Hall, down leaves the choice to SW3. `sw4_assign` and `sw1_positions`–`sw4_positions` (a 3-value enum's down/up pair: first/last, middle/last, first/middle) are its alone; switches on one parameter combine (the highest-numbered switch that is up gives its up value; with all down, the lowest gives its down value). The editor shows SW4, the positions and the mono Signal tab only on board 3.

## Pedal controls (what you see is what you get)

The knobs, SW1–SW3 (SW1–SW4 on a Terrarium) and the FS2 tap are remappable (factory layout below; editor Controls tab: `knob_N_primary`/`knob_N_secondary`, `sw1_assign`–`sw3_assign` (any enum with 2 or 3 values: 3 down/middle/up = first/second/third, 2 up on, middle and down off; a Terrarium adds `sw4_assign` and `sw1_positions`–`sw4_positions`) and `fs2_assign` (any enum with 2–5 values, a tap steps to the next and wraps; or `preset`, a tap recalls the next stored preset)); FS1 and FS2's hold are fixed. A newly assigned switch or FS2 parameter keeps its value until the switch moves or FS2 taps.

|Control|Function|
|---|---|
|Knob 1|Delay mix|
|Knob 2|Reverb mix|
|Knob 3|Reverb Space, a macro per algorithm (small and short → large and long). Hall: size, decay, spread, shape. Plate: size, mid and LF decay, depth. Canyon: master delay, feedback, master depth.|
|Knob 4|Delay time, 10–2000 ms, audio taper (`32^n`, 15 % of the range at mid-travel: 309 ms at noon). FS2 held: `delay_sos_length` (10–120 s, log)|
|Knob 5|Delay feedback, 0–110 %|
|Knob 6|Delay color for the delay type (factory SW2), none fully CCW → full fully CW. BBD: sample degradation (still a BBD at 0). Tape: tape age. Digital: bitcrush, with four on/off options (`delay_crush_open`, `_clock`, `_wrap`, `_bits` + `delay_crush_mask`). Each type's scope (`delay_bbd_scope`, `delay_tape_scope`, `delay_crush_scope`; repeats, the default: the feedback loop only; all: the whole signal).|
|SW1|Delay: up forward, middle off (no new input; repeats ring out), down reverse; the SOS head plays backwards too|
|SW2|Delay type: up digital, middle tape, down BBD|
|SW3|Reverb: up Canyon, middle Hall, down Plate|
|FS1|Bypass (LED1 lit = effect on). Dry at unity; delay and reverb tails spill over. With FS2 held (presets, never bypass): a tap recalls the next stored preset, a 1.5 s hold saves to the selected preset (none: the first empty slot).|
|FS2|Tap (released with no knob moved more than 3 %, no switch changed and FS1 not pressed): steps `fs2_assign`'s parameter (factory: sound on sound on/off, `delay_sos`, ignored while `delay_sos_mode` is off; log `fs2 NAME = V`). Held: knob N drives its FS2 secondary `knob_N_secondary` (factory: knob 4 drives `delay_sos_length`, the others none). Debounced 5 ms press / 30 ms release. No tap tempo; MIDI clock sets only the reverb gate's hold (`reverb_gate_sync`) and, with `delay_crush_glitch_sync` beats, when the digital glitches start.|
|LED2|Input meter on the raw left input: off ≤ −30 dBFS, full ≥ −10 dBFS, linear in dB, instant attack, 150 ms release. Blinks at 2 Hz while sound on sound is on. Preset cues: a recall of preset N blinks LED2 N times; a save flashes both LEDs 3 times; a failed save, or FS2 + FS1 with nothing stored, lights LED2 for 1 s.|

A MIDI write holds a parameter on a knob slot until that knob moves more than 3 %. A knob turned under FS2 keeps its primary until it moves more than 3 % again with FS2 up. A switch that changes position always wins. Details: `docs/MIDI.md` "Arbitration".

## Signal flow

The formulas are in `daisy/README.md` "Signal flow" and the code is `daisy/src/dsp/engine.h`. The reverb's input is the `routing` parameter (no factory control): delay wet, delay mix (default) or dry. OUT R is the `out_r` parameter (saveable): left (a copy of OUT L, default), the reverb's 100 % wet (no knob 2, no post EQ), the delay's 100 % wet (before the mixes) or the raw input, crossfaded over 20 ms. Knobs 1 and 2 are equal-power mixes (knob 2's equal point is at 75 %). The delay type's ducker (`delay_*_duck`, `dsp/duck.h`) turns the main head's wet down while the raw input plays (the delay mix, OUT R's delay wet, the reverb's input and the bypass tail take the ducked wet); `reverb_algo`'s gate (`*_gate`, `dsp/gate.h`) silences the reverb's wet (knob 2's wet, OUT R's reverb wet, the bypass tail) between phrases, never its input. Neither touches the loop or the SOS head. In bypass the dry input is never equalised or crushed.

## Delay

`daisy/src/dsp/delay.h`, a 2^19-float line in SDRAM (5.46 s at 96 kHz). The types are `bbd.h` (after the Deluxe Memory Man: compander with pre- and de-emphasis, clocked sample-and-hold with transfer loss and an 8 kHz clock floor at color 0, filters, a feedback path that darkens every repeat, clock LFO), `tape.h` (wow/flutter, saturation, HF loss, LF bump, gated hiss, dropouts) and `crush.h` (bitcrush with open filters, a hold rate following the delay time, wrap, and bit inversion of an 8-bit word). Each type's scope (`delay_bbd_scope`, `delay_tape_scope`, `delay_crush_scope`) puts its color in one of two places. Repeats (the default): inside the feedback loop, except the bit inversion, the tape's bump and hiss and the BBD's de-emphasis, which are on the wet output. All: on the chain's input after a pre EQ (`Delay::ColorInput`, with its own tape, crush and BBD), so the dry, the repeats (once; the loop stays clean) and every reverb input are colored while bypass stays raw. Tape wow and flutter stay on the repeats' read head either way and also wobble the input in all (a short wow line); the BBD's clock LFO stays on the read head only. On a time change, tape and BBD glide the pitch and digital crossfades two heads. Reverse plays every repeat backwards (two crossfading grains), and the repeats stay reversed. The SOS head reverses too (below).

Sound on sound (`delay_sos_mode`: off, 301 (the default), 501, overdub; `delay_sos` on FS2 and CC 26) is a second line in SDRAM (`kSosSamples`, 44 MiB, 120 s) that records what the loop writes, every sample, and one more head into the wet: 301 `delay_sos_length` back, once; 501 at `delay_sos_ratio` × the delay time, fed back into the loop; overdub `delay_sos_length` back, the line keeping `delay_sos_feedback` of it. Idle, `Delay::Process` is the delay's own plus one store; live, `ProcessSos` runs out of line with its ramps, gains and 501 glide on the control tick (`SosTick`). SW1 down reverses the SOS head on its own grains (`sosGrains_`), turning around where it plays, then in windows of `delay_sos_length` (301, capped at 60.05 s: `SosRevMaxHop`), the head's delay (501) or half the loop (overdub); the line records forward, and the 501 feedback and the overdub keep stay forward. `docs/SOS.md` is the player's guide.

Ducking (`duck.h`, off by default): one switch per type (`delay_bbd_duck`, `delay_tape_duck`, `delay_crush_duck`; the one `delay_type` selects applies) turns the main head's wet down by `delay_duck_depth` (−18 dB) while the raw input is above `delay_duck_threshold` (−30 dBFS), recovering over `delay_duck_release` (100 ms). The loop and the SOS head are never ducked.

Glitches (`glitch.h`, off by default; digital type only): bursts in which the crush amount crossfades from knob 6's to one drawn between `delay_crush_glitch_min_color` and `_max_color` (60–100 %) and back, each crossfade linear over `delay_crush_glitch_ramp` (5 ms). `delay_crush_glitch_sync` picks what starts them: time, at random `delay_crush_glitch_rate` a minute on average (0 off, the default); beats, every `delay_crush_glitch_beats` (4) beats of the MIDI clock from its Start, none without a clock. `delay_crush_glitch_length`: 0 a time drawn between `delay_crush_glitch_min_time` and `_max_time` (50–1000 ms), 1–8 beats of the clock's tempo. They act on the amount before `delay_crush_scope` splits it, so they follow the crush to the repeats or to the whole signal; a glitch still running when the next starts is replaced.

## Reverb

There are three native C++ algorithms. Each aims at the character of its source, and none emulates it: no ROM code, microcode, or ROM-derived tables or data. Every algorithm parameter is a firmware parameter, even though only Space is on a knob.
- Hall (`hall.h`): after the Lexicon 480L Random Hall.
- Plate (`plate.h`): after the Lexicon 224XL Rich Plate.
- Canyon (`canyon.h`): after the Eventide H3000 Breathing Canyon (our own six-line modulated FDN).

Each algorithm has a gate (`gate.h`, off by default: `plate_gate`, `hall_gate`, `canyon_gate`; `reverb_algo`'s applies), keyed by the raw input. It opens in 1 ms above `reverb_gate_threshold` (−40 dBFS), holds `reverb_gate_hold` (300 ms) or `reverb_gate_sync` sixteenths of the MIDI clock's beat, then closes to silence over `reverb_gate_release` (20 ms). It gates the wet, not the input, so the tank rings on underneath.

The reverbs run at 48 kHz (`kReverbRate`; their line lengths are 48 kHz sample counts) inside a 2:1 half-band decimator and interpolator (`halfband.h` `HalfRateReverb`), the rest of the chain at 96 kHz. The three share one pool: `reverb_pool.h` sizes it from the largest algorithm's footprint per region, `reverb.h` holds the interface. The fast region is in D2 SRAM and the slow region in SDRAM. A `reverb_algo` change fades out, clears the pool (the old tail is lost) and fades in. Each header documents its topology, laws and deviations.

## EQ

A five-band parametric. `docs/EQ.md` is the normative spec and `daisy/src/dsp/eq.h` implements it: five RBJ cookbook sections (bilinear, prewarped) realised as Simper SVFs, designed in double and filtering in float (it meets the spec at 96 kHz). Low shelf 40–600 Hz, bell 1 40–800 Hz, bell 2 200 Hz–5 kHz, bell 3 800 Hz–12 kHz (bells Q 0.4–8), high shelf 1.5–16 kHz (shelves fixed at Q 0.7071), every gain ±12 dB; frequencies and Qs glide in log. Ids 74–85 (reused from the earlier Neve EQ) and 128–130. It is off by default. `eq_position` puts it pre (before the delay) or post (after the mix). It has no factory knob or switch: MIDI, the editor, or a knob, switch or FS2 assignment. The editor's EQ tab draws the response from `editor/src/eqModel.ts`.

## MIDI and the USB link

- `daisy/src/params.h` is the single source of truth: ids, names, units, ranges, tapers, smoothing, factory controls, CCs, the knob, switch and FS2 assignments and the Space links. Ids are fixed: append new parameters, never renumber. Ids are a `uint8_t` up to 254 (255 is `kNoParam`, an assignment's none). Run `make midi-doc` after every change; `make test` fails while `docs/MIDI.md` is stale.
- The USB MIDI device takes CC (the factory knob parameters, the switches, FS1 and FS2), 14-bit NRPN (MSB = id >> 7, LSB = id & 0x7F) and SysEx for every parameter, and Program Change 0–9 (presets 1–10), on every channel; a BurningBungalow's MIDI IN takes the same CC, NRPN and Program Change on `midi_in_channel`. SysEx frames are `F0 7D 62 02 <cmd> … F7` (manufacturer 0x7D non-commercial, device 0x62, link version 02: ids, counts and codes as two 7-bit bytes), specified in `daisy/src/link.h`. DFU is `F0 7D 62 02 06 F7`; `usb_log.py --dfu` also sends the version-01 frame `F0 7D 62 01 06 F7`, so it restarts older firmware. The Identity Reply carries the board (1 HotHouse, 2 BurningBungalow, 3 Terrarium) and the build id (short commit, `+dirty`). Frames for other devices and version-01 frames are ignored.
- MIDI clock (`F8`, with Start `FA`, Continue `FB` and Stop `FC`) from USB and MIDI IN feeds `midi_clock.h` `ClockTracker` (first port owns it until 0.5 s of silence): its tempo sets `reverb_gate_sync`'s hold, and its beats, counted from Start (or the first tick), start the digital glitches with `delay_crush_glitch_sync` beats (every `delay_crush_glitch_beats`), and `delay_crush_glitch_length` can make them last 1–8 of its beats.
- The pedal sends only SysEx: a CC or NRPN write is applied and logged, never echoed (the Morningstar MC6 Pro takes incoming CCs on its channel as commands and rebooted on the echo). The editor learns of MIDI changes through WATCH.
- Saved power-up values (editor SAVE) exist for every parameter but `bypass`, `delay_sos` and `preset` (the knob, switch and FS2 layout included; a knob's primary and a switch replace their parameter's saved value at power-up). They live in two QSPI slots (`saved_store.h`; a 256-id payload, the older 128-id payload still read).
- Presets (`preset_store.h`, editor Presets tab, `docs/MIDI.md` "Presets"): 10 named slots in QSPI at 0x903E0000 (two 4 KB copies each, a format version per copy: bump `kFormatVersion` and keep the old `Decode` case when the payload's layout or meaning changes, and the old format's case in `link.h` `DecodePresetBody`; appended parameters need no bump). A preset holds every saveable parameter but `preset_glide`, the layout included. `preset` (id 162, 0 none at power-up) selects one: a stored preset is recalled as MIDI writes (link sources first), an empty one only selected. Recall by SysEx/NRPN, Program Change 0–9, the FS2 tap on `preset`, or FS2 + FS1; save by the editor or FS2 + FS1 held 1.5 s. `preset_glide` (global, factory 50 ms) glides continuous parameters to a recall; LED cues show recall, save and failure. Export and import: PRESET GET answers PRESET DATA (the exact float values), PRESET WRITE stores them in any slot without recalling; the editor's preset files are `.syx` of PRESET WRITE frames, sendable by any SysEx librarian.
- The status log line reports the callback's CPU load (avg/max ‰) once a second. The bench image times every stage.

## Development rules

- C++17 (`gnu++17`), plain Make, `-O3`, no `-ffast-math`, FPSCR.FZ on. No heap anywhere in the firmware: check with `nm -u` on `daisy/build/hothouse/*.o`.
- `daisy/src/dsp/`, `params.h`, `param_store.h`, `controls.h`, `midi.h`, `link.h`, `midi_clock.h`, `saved_store.h` and `preset_store.h` must stay host-portable (no libDaisy), so `tests/` and `host/render` build them.
- DSP output must not depend on block size. 96 kHz, 24-bit codec, 32-sample blocks (`btdsp::kSampleRate`, `btdsp::kBlockSize` in `dsp/blocks.h`); control ticks at 3 kHz (`kControlInterval` 32, the reverbs' `kReverbControlInterval` 16 at 48 kHz). Parameter changes must not click; `tests/dsp_invariants_test.cpp` checks every stage.
- Memory placement (`daisy/src/memory.h`): `BT_ITCM` on every per-sample and per-tick function and `AudioCallback`, and every caller of a `BT_ITCM` function is itself `BT_ITCM` or cold. GCC drops `BT_ITCM` from template instantiations: hot templates are `[[gnu::always_inline]]`. Hot state goes in DTCM (`BT_DTCM`), the delay and SOS lines and the reverb pool's slow region in SDRAM (`BT_SDRAM`; the delay line `BT_SDRAM_BANK`, in its own SDRAM bank), and the pool's fast region in D2 (`BT_D2`). NOLOAD regions are not zeroed at startup: their owner clears them.
- Per-sample code avoids float compares where an exact bit test does the job: on the Seed each compare is `vcmp` + `vmrs`, a pipeline stall. `dsp/blocks.h` has the tests and selects (`IsZero`, `IsPositive`, `Below`/`Above` against a positive constant, `SameBits`, `Min`/`Max`/`Clamp` as `vminnm`/`vmaxnm`; `Flush` tests the bits); `tests/blocks_test.cpp` checks them against the compares.
- Load budget: worst case (`kWorst` in `src/bench.cpp`, every EQ section live) under 850 ‰ of the block period on the pedal.
- Keep these in step with the code: `daisy/README.md` (file map, controls, log lines, which are documented only there, and measured numbers), `docs/MIDI.md` (generated), `docs/EQ.md`, `editor/README.md`.
