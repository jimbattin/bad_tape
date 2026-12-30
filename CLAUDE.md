# Bad Tape

A guitar pedal on the Daisy Seed in a HotHouse enclosure (or a BurningBungalow, a HotHouse fork with an expression pedal jack and MIDI IN, or a Terrarium, with four on/on switches and one output jack, or, experimental, a FunBox): EQ → delay → reverb (the EQ can also sit after the reverb), mono in, the output on OUT L and, by default, copied to OUT R (`out_r` can put the reverb wet, the delay wet or the dry input there instead). Every parameter is under USB MIDI control, and a browser editor edits, saves and recalls them.

`CLAUDE.local.md` beside this file (gitignored) holds what is specific to one workstation: its attached Seeds, the sibling checkouts and reference material the DSP was built from, and where each design came from.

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
make -C daisy BOARD=funbox -j      # FunBox firmware (experimental): daisy/build/funbox/bad_tape.bin
BT_USB_PORT=<path> daisy/tools/flash_when_ready.sh    # DFU flash (BOARD=… for another board); sends the running pedal the DFU SysEx first
uv run daisy/tools/usb_log.py 30 --port <path>        # the pedal's log for 30 s
uv run daisy/tools/usb_log.py 10 --port <path> --export-presets presets.syx   # back up the stored presets (read-only)
make -C daisy APP=bench -j         # benchmark image (APP=latency: latency image)
make -C editor test check          # editor tests, tsc, Biome
make release                       # every board in BOARDS; upload every file in build/release
```

The firmware is `APP_TYPE = BOOT_SRAM`: it runs from SRAM, is flashed to QSPI at 0x90040000 and needs the Daisy bootloader (`make -C daisy program-boot`, once per Seed). Pedal hosts are build targets (`BOARD=hothouse`, the default, `burningbungalow`, `terrarium` or `funbox`; a new one goes in `daisy/Makefile`, `daisy/src/board.h` and the root `Makefile`'s `BOARDS`), and every release ships every board's firmware.

Every Seed enumerates as `0483:5740` "Daisy Seed Built In", whatever its firmware and enclosure. Select one by USB path: `--port BUS-PORT` for `usb_log.py`, `BT_USB_PORT` for `flash_when_ready.sh` (both refuse to guess with more than one attached); tell Seeds apart by `/sys/bus/usb/devices/<path>/serial` or by `usb_log.py 3 --identity --port <path>`, which Bad Tape answers with `device 62 board 1` (HotHouse build), `2` (BurningBungalow), `3` (Terrarium) or `4` (FunBox): the firmware running, not the enclosure. Other firmware ignores Bad Tape's DFU SysEx (`daisy/README.md` covers restarting it). Confirm before every flash and flash the build for the enclosure. In the editor, use the port that reads `LINKED`.

## Hardware

- HotHouse: six knobs (two rows of three), three on/off/on toggles SW1–SW3, footswitches FS1/FS2, LED1/LED2, stereo I/O used MIMO: left in, OUT L the chain, OUT R per `out_r` (default a copy of OUT L). Pins are in `daisy/src/board.h`; the board layer is our own, and no third-party board code is vendored.
- BurningBungalow (`board.h` `kHasPedal`/`kHasMidiIn`): the same pins plus an expression pedal jack on D15 (ADC0) and a TRS MIDI IN on USART1 RX D14 (`daisy/src/midi_in.h`; MIDI OUT on D13 is unused). The pedal drives the parameter `pedal_assign` names (factory none) like a primary knob, with or without FS2 (heel/toe dead zones in `controls.h` `PedalTravel`); MIDI IN takes CC, NRPN and Program Change on `midi_in_channel` (0 omni, the default), never SysEx. The HotHouse and Terrarium ignore both parameters, and the editor shows them only on Identity boards 2 and 4.
- Terrarium (Identity board 3, `board.h` `kSwitchLayout`/`kMonoOutput`): the HotHouse's knobs, footswitches and LEDs on the same pins, four on/on switches SW1–SW4 (D10, D9, D8, D7; lever up = pin grounded = 2), mono in and one output jack: the engine always gets `out_r` = left, so both Seed outputs carry OUT L. Factory switches: SW1 up forward, down reverse; SW2 up digital, down tape; SW3 up the up algorithm, down the down algorithm; SW4 up the middle algorithm, down leaves the choice to SW3. `sw4_assign` and `sw1_positions`–`sw4_positions` (a 3-value enum's down/up pair: first/last, middle/last, first/middle) are its alone; switches on one parameter combine (the highest-numbered switch that is up gives its up value; with all down, the lowest gives its down value). The editor shows SW4, the positions and the mono Signal tab only on board 3.
- FunBox (Identity board 4, GuitarML's, **experimental: never run on the hardware**): one image for v1, v2 and v3, from the repo's KiCad boards. The HotHouse's knobs, footswitches and LEDs on the same pins; sideways toggles, right = up = 2, on D13/D14, D10/D7, D4/D2; MIDI IN on USART1 RX D30 (v2, v3; pulled up, because a v1 leaves it open); the expression jack on D15 (v3; floating on v1 and v2, so `pedal_assign` must stay none there); DIP switches not read. The per-version table and the first-hardware checklist are in `daisy/README.md` "FunBox (experimental)"; drop the experimental marks (README, `docs/FIRMWARE.md`, `ControlsNote.tsx`, `firmware.ts`) once it passes.

## Pedal controls (what you see is what you get)

The knobs, the switches and the FS2 tap are remappable (`knob_N_primary`/`knob_N_secondary`, `swN_assign`, `fs2_assign`; editor Controls tab); FS1 and FS2's hold are fixed. Factory: knob 1 delay mix, 2 reverb mix, 3 reverb Space (the running algorithm's macro), 4 delay time (FS2 held: `delay_sos_length`), 5 feedback, 6 delay color; SW1 delay direction, SW2 delay type, SW3 `reverb_algo`; FS1 bypass (with FS2 held: next preset, 1.5 s hold saves); FS2 tap `delay_sos`; LED1 effect on, LED2 input meter, SOS blink and preset cues. Full behaviour: `daisy/README.md` "Controls and LEDs".

A MIDI write holds a parameter on a knob slot until that knob moves more than 3 %; a switch that changes position always wins (`docs/MIDI.md` "Arbitration").

## Signal flow

The formulas are in `daisy/README.md` "Signal flow" and the code is `daisy/src/dsp/engine.h`. The reverb's input is `routing` (no factory control): delay wet, delay mix (default) or dry. OUT R is `out_r` (saveable): left (a copy of OUT L, default), the reverb's 100 % wet (no knob 2, no post EQ), the delay's 100 % wet (before the mixes) or the raw input, crossfaded over 20 ms. Knobs 1 and 2 are equal-power mixes (knob 2's equal point is at 75 %). The delay type's ducker (`delay_*_duck`, `dsp/duck.h`) turns the main head's wet down while the raw input plays (the delay mix, OUT R's delay wet, the reverb's input and the bypass tail take the ducked wet); the running reverb's gate (`*_gate`, `dsp/gate.h`) silences the reverb's wet (knob 2's wet, OUT R's reverb wet, the bypass tail) between phrases, never its input. Neither touches the loop or the SOS head. In bypass the dry input is never equalised or crushed.

## Delay

`daisy/src/dsp/delay.h`: a 2^20-float line in SDRAM (10.9 s at 96 kHz). Types `bbd.h`, `tape.h`, `crush.h`; each type's scope puts its color in the feedback loop (repeats, default) or on the chain's input (all, `Delay::ColorInput`). Tape heads (`delay_tape_heads`, `delay_tape_spacing`, tape type only), sound on sound (a second 120 s SDRAM line, `delay_sos_mode`; `docs/SOS.md`), ducking (`duck.h`) and glitches (`glitch.h`, digital only) are all in `delay.h`'s header comment and `daisy/README.md` "Controls and LEDs" / "Signal flow".

Invariants an edit must keep:
- Head 1 alone (wet and loop) is bit-identical to the one-head delay: `Delay::Process` calls the out-of-line `MixHeads`/`ReverseHeads` only while `headsLive_`; idle SOS is one store per sample, live SOS runs out of line (`ProcessSos`).
- From a `delay_time` of 60 ms up (80 ms at four heads) no two heads crossfade reverse grains at once: the worst bench rows depend on it.
- Ducking touches only the main head's wet: the loop and the SOS head are never ducked.
- Every delay-line read preloads the next cache line (`kFwdAhead`, `kRevAhead`).

## Reverb

Eight algorithms: `rmx.h`, `hall.h`, `massive.h`, `plate.h`, `flange.h` (the editor's FlangeVerb), `canyon.h`, `bloom.h`, `abyss.h`; each header documents its topology, laws and deviations. `reverb_algo`'s down, middle and up positions run the algorithm `reverb_down`, `reverb_mid` and `reverb_up` pick (`controls.h` `kDownVerbs`, `kMidVerbs`, `kUpVerbs`; defaults Plate, Hall, Canyon); `reverb_mid`'s 0–2 and `reverb_up`'s 0–1 keep their earlier meanings, so new algorithms append. Each has a gate on its wet (`gate.h`, `*_gate`), never on its input.

The reverbs run at 48 kHz (`kReverbRate`; their line lengths are 48 kHz sample counts) inside a 2:1 half-band decimator and interpolator (`halfband.h` `HalfRateReverb`), the rest of the chain at 96 kHz; Massive halves again inside its own. The eight share one pool: `reverb_pool.h` sizes it from the largest algorithm's footprint per region (fast in D2 SRAM, slow in SDRAM), `reverb.h` holds the interface. They also share one ITCM slot for their hot code (`memory.h` `BT_ITCM_REVERB`, the linker script's `OVERLAY`): each is loaded in SRAM, and only the running one's code is in ITCM. A change of the running algorithm (`reverb_algo` to a position running another, or the running position's `reverb_down`, `reverb_mid` or `reverb_up`) fades out, clears the pool (the old tail is lost), copies the new algorithm's code into the slot halfway through the clear (`memory.cpp` `LoadReverbCode`), and fades in.

## EQ

A five-band parametric. `docs/EQ.md` is the normative spec and `daisy/src/dsp/eq.h` implements it: five RBJ cookbook sections (bilinear, prewarped) realised as Simper SVFs, designed in double and filtering in float (it meets the spec at 96 kHz). Low shelf 40–600 Hz, bell 1 40–800 Hz, bell 2 200 Hz–5 kHz, bell 3 800 Hz–12 kHz (bells Q 0.4–8), high shelf 1.5–16 kHz (shelves fixed at Q 0.7071), every gain ±12 dB; frequencies and Qs glide in log. Ids 74–85 (reused from an earlier EQ) and 128–130. Off by default; `eq_position` puts it pre (before the delay) or post (after the mix). No factory knob or switch: MIDI, the editor, or a knob, switch or FS2 assignment. The editor's EQ tab draws the response from `editor/src/eqModel.ts`.

## MIDI and the USB link

- `daisy/src/params.h` is the single source of truth: ids, names, units, ranges, tapers, smoothing, factory controls, CCs, the knob, switch and FS2 assignments and the Space links. Ids are fixed: append new parameters, never renumber. Ids are a `uint8_t` up to 254 (255 is `kNoParam`, an assignment's none). Run `make midi-doc` after every change; `make test` fails while `docs/MIDI.md` is stale.
- The USB MIDI device takes CC (the factory knob parameters, the switches, FS1 and FS2; CC 20, 16 and 21 drive the Space of the down, middle and up positions' algorithms), 14-bit NRPN (MSB = id >> 7, LSB = id & 0x7F) and SysEx for every parameter, and Program Change 0–9 (presets 1–10), on every channel; a BurningBungalow's or FunBox's MIDI IN takes the same CC, NRPN and Program Change on `midi_in_channel`. SysEx frames are `F0 7D 62 02 <cmd> … F7` (manufacturer 0x7D non-commercial, device 0x62, link version 02: ids, counts and codes as two 7-bit bytes), specified in `daisy/src/link.h`. DFU is `F0 7D 62 02 06 F7`; `usb_log.py --dfu` also sends the version-01 frame `F0 7D 62 01 06 F7`, so it restarts older firmware. The Identity Reply carries the board (1 HotHouse, 2 BurningBungalow, 3 Terrarium, 4 FunBox) and the build id (short commit, `+dirty`). Frames for other devices and version-01 frames are ignored.
- MIDI clock (`F8`, with Start `FA`, Continue `FB` and Stop `FC`) from USB and MIDI IN feeds `midi_clock.h` `ClockTracker` (first port owns it until 0.5 s of silence): its tempo sets `reverb_gate_sync`'s hold, and its beats, counted from Start (or the first tick), start the digital glitches with `delay_crush_glitch_sync` beats (every `delay_crush_glitch_beats`), and `delay_crush_glitch_length` can make them last 1–8 of its beats.
- The pedal sends only SysEx: a CC or NRPN write is applied and logged, never echoed (a controller that treats incoming CCs on its channel as commands rebooted on the echo). The editor learns of MIDI changes through WATCH.
- Saved power-up values (editor SAVE) exist for every parameter but `bypass`, `delay_sos` and `preset` (the knob, switch and FS2 layout included; a knob's primary and a switch replace their parameter's saved value at power-up). They live in two QSPI slots (`saved_store.h`; a 256-id payload, the older 128-id payload still read) as float values, Clamp()ed on load: widening an enum keeps its saved values, but one saved past the old range (which that firmware clamped) lands on a new value.
- Presets (`preset_store.h`, editor Presets tab, `docs/MIDI.md` "Presets"): 10 named slots in QSPI at 0x903E0000 (two 4 KB copies each, a format version per copy: bump `kFormatVersion` and keep the old `Decode` case when the payload's layout or meaning changes, and the old format's case in `link.h` `DecodePresetBody`; appended parameters need no bump). A preset holds every saveable parameter but `preset_glide`, the layout included. `preset` (id 162, 0 none at power-up) selects one: a stored preset is recalled as MIDI writes (link sources first), an empty one only selected. Recall by SysEx/NRPN, Program Change 0–9, the FS2 tap on `preset`, or FS2 + FS1; save by the editor or FS2 + FS1 held 1.5 s. `preset_glide` (global, factory 50 ms) glides continuous parameters to a recall; LED cues show recall, save and failure. Export and import: PRESET GET answers PRESET DATA (the exact float values), PRESET WRITE stores them in any slot without recalling; the editor's preset files are `.syx` of PRESET WRITE frames, sendable by any SysEx librarian.
- The status log line reports the callback's CPU load (avg/max ‰) and the running reverb once a second. The bench image times every stage.

## Development rules

- C++17 (`gnu++17`), plain Make, `-O3`, no `-ffast-math`, FPSCR.FZ on. No heap anywhere in the firmware: check with `nm -u` on `daisy/build/hothouse/*.o`. ITCM: 55 104 of 65 536 B in the HotHouse image (the common code, then the reverb slot sized for the largest algorithm, the RMX's 14 560 B; a reverb switch copies one algorithm's code in, ≤ 75 ‰ of one block, in a block of the pool clear that runs no reverb).
- `daisy/src/dsp/`, `params.h`, `param_store.h`, `controls.h`, `midi.h`, `link.h`, `midi_clock.h`, `saved_store.h` and `preset_store.h` must stay host-portable (no libDaisy), so `tests/` and `host/render` build them.
- DSP output must not depend on block size. 96 kHz, 24-bit codec, 32-sample blocks (`btdsp::kSampleRate`, `btdsp::kBlockSize` in `dsp/blocks.h`); control ticks at 3 kHz (`kControlInterval` 32, the reverbs' `kReverbControlInterval` 16 at 48 kHz). Parameter changes must not click; `tests/dsp_invariants_test.cpp` checks every stage.
- Memory placement (`daisy/src/memory.h`): `BT_ITCM` on every per-sample and per-tick function and `AudioCallback`, and every caller of a `BT_ITCM` function is itself `BT_ITCM` or cold. GCC drops `BT_ITCM` from template instantiations: hot templates are `[[gnu::always_inline]]`, and so are the hot members GCC's unit growth limit would leave out of line (`Ramp::Process`, `Crush::Process`, `Delay::ColorInput`, …: compare `arm-none-eabi-nm -S` before and after a change). A reverb algorithm's hot code is `BT_ITCM_REVERB(plate|rmx|hall|canyon|flange|massive|bloom|abyss)`, in the ITCM reverb slot: only `Process`, `Snap` and `Init` (after `Engine::LoadCode`) may reach it, never `SetParam`. Hot state goes in DTCM (`BT_DTCM`), the delay and SOS lines and the reverb pool's slow region in SDRAM (`BT_SDRAM`; the delay line `BT_SDRAM_BANK`, in its own SDRAM bank), and the pool's fast region in D2 (`BT_D2`). NOLOAD regions are not zeroed at startup: their owner clears them.
- Per-sample code avoids float compares where an exact bit test does the job: on the Seed each compare is `vcmp` + `vmrs`, a pipeline stall. `dsp/blocks.h` has the tests and selects (`IsZero`, `IsPositive`, `Below`/`Above` against a positive constant, `SameBits`, `Min`/`Max`/`Clamp` as `vminnm`/`vmaxnm`; `Flush` tests the bits); `tests/blocks_test.cpp` checks them against the compares.
- Load budget: worst case (`kWorst` in `src/bench.cpp`, every EQ section live) under 850 ‰ of the block period on the pedal; the bench's EQ sweep rows (`engine eq sweep …`, every gain flipping every 20 ms) under 900 ‰.
- Keep these in step with the code: `daisy/README.md` (file map, controls, log lines, which are documented only there, and measured numbers), `docs/MIDI.md` (generated), `docs/EQ.md`, `editor/README.md`.
