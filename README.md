# Bad Tape

A delay and reverb guitar pedal for the [Electrosmith Daisy Seed](https://electro-smith.com/products/daisy-seed) in a [Cleveland Music Co. HotHouse](https://github.com/clevelandmusicco/HothouseExamples) enclosure, a BurningBungalow (a HotHouse with an expression pedal jack and MIDI IN), or a PedalPCB Terrarium (four on/on switches, mono in and out). **Experimental:** a [GuitarML FunBox](https://github.com/GuitarML/FunBox) v1, v2 or v3, written from its design files and not yet tried on the hardware.

![pedal image](docs/pedal.jpeg)

## Features

- **Delay**, forward or reverse, 10–2000 ms, in three types with a color knob: BBD (after the Deluxe Memory Man, each repeat darker than the last; the knob degrades the samples), tape (tape age) or digital (bitcrush). Optional **ducking** per type: the repeats duck under your playing and swell back between phrases.
- **Tape heads** on the tape delay, after the Roland Space Echo, the Multivox MX-201/312 and the Binson Echorec: pick the model in the editor (Delay tab, Tape sub-tab). The delay time is the farthest head's, so knob 4 sets the longest echo and the nearer heads sit at the model's spacing inside it; out of the box the tape plays the farthest head alone, an echo at the delay time. RE-201 (1 : 1.90 : 2.75) and RE-301 (1 : 2 : 5.33): any of three playback heads, all feeding back like the original, so more heads build denser, quicker-to-oscillate repeats. Multivox (1 : 2 : 3 : 4): four evenly spaced heads, with separate Repeat heads choosing what feeds back, as on the MX-312. Binson (1 : 2 : 3 : 4): the Echorec's four drum heads with no wow, flutter or dropouts, and its drum mode: Echo (one repeat per head), Repeat (the heads you hear feed back) or Swell (all four heads feed back, for a dense, building wash).
- **Glitches** on the digital delay: short bursts of heavier bitcrush, at random a set number of times a minute or every few beats of the MIDI clock, lasting a set time or a number of beats.
- **Sound on sound** on every delay type: hear what you played 10–120 s ago (301), add a far echo head (501), or loop and layer (overdub). See [docs/SOS.md](docs/SOS.md).
- **Reverb**, eight native algorithms: Plate (a bright, dense figure-8 plate), RMX (a dense ambience), Hall (a randomly modulated hall), Massive (four reverbs, hall, plate, large and small room, in parallel), Canyon (six slowly swept delay lines: deep and breathing), FlangeVerb (a swirling flange with a flanged echo tail; knob 3 deepens the flange up to noon, then grows the tail), Bloom (a reverb that swells for almost half a second, then decays for seconds; knob 3 grows both) and Abyss (a very long, slowly swelling, drifting reverb with no feedback loop; knob 3 goes from a tight 0.7 s room to a vast space of about 12 s, and turning it bends the tail's pitch). Each SW3 position runs any of the eight, picked from a menu in the editor (`reverb_down`, `reverb_mid`, `reverb_up`; by default Plate down, Hall middle, Canyon up). Optional **gate** per algorithm, held for a set time or for sixteenths of the MIDI clock.
- **EQ**, a five-band parametric (±12 dB, 40 Hz–16 kHz), before the delay or after the reverb; off by default.
- **Two outputs**: OUT L carries the pedal; OUT R copies it, or carries only the reverb, only the delay or the dry input, for wet/dry rigs. A Terrarium has one output jack: mono in, mono out.
- **Presets**: 10 named presets with the whole setup (the control layout included), recalled from the editor, Program Change 0–9 or the footswitches, with an optional glide between them; export and import them as `.syx` files.
- **USB MIDI** (CC, NRPN, SysEx) for every parameter, a browser editor, saved power-up values, and firmware updates with no button presses. A BurningBungalow adds an expression pedal and MIDI IN, as does a FunBox v3 (a v2 has MIDI IN only).

## Controls

### Knobs

|Row|Left|Middle|Right|
|---|---|---|---|
|Top|Knob 1: delay mix|Knob 2: reverb mix|Knob 3: reverb space|
|Bottom|Knob 4: delay time (FS2 held: SOS length)|Knob 5: delay feedback|Knob 6: delay color|

### Switches

|Switch|Up|Middle|Down|
|---|---|---|---|
|SW1: delay direction|Forward|Off: no new input, repeats ring out|Reverse: every repeat plays backwards, and sound on sound too|
|SW2: delay type|Digital: clean, knob 6 adds bitcrush|Tape: wow, flutter, saturation; knob 6 ages the tape|BBD: repeats that darken with every pass; knob 6 lowers the clock (aliasing) and adds overload and noise|
|SW3: reverb|Canyon: deep, modulated (`reverb_up`: any algorithm)|Hall: large, smooth (`reverb_mid`: any algorithm)|Plate: bright, dense (`reverb_down`: any algorithm)|

A FunBox's toggles lie sideways: right is Up, left is Down. Its DIP switches do nothing.

A Terrarium's four switches are up or down, with no middle:

|Switch|Up|Down|
|---|---|---|
|SW1: delay direction|Forward|Reverse|
|SW2: delay type|Digital|Tape|
|SW3: reverb|Canyon (`reverb_up`: any algorithm)|Plate (`reverb_down`: any algorithm)|
|SW4: reverb|Hall (`reverb_mid`: any algorithm)|SW3 chooses|

### Footswitches and LEDs

|Footswitch|Tap|Hold|Light|
|---|---|---|---|
|FS1|Bypass on/off; delay and reverb tails ring out. With FS2 held: recall the next stored preset|With FS2 held, 1.5 s: save the current settings to the selected preset (none selected: the first empty one)|LED1 lit: effect on|
|FS2|Sound on sound on/off|Turn a knob to set its FS2 parameter (knob 4: the SOS length, 10–120 s)|LED2 blinks while sound on sound is on; otherwise it shows the input level|

Recalling preset N blinks LED2 N times; a save flashes both LEDs three times.

A release of FS2 after turning a knob or flipping a switch is not a tap. If you want a different layout, the editor's Controls tab can reassign the knobs, the switches and the FS2 tap.

## Editor

`editor.html` (Google Chrome) edits every parameter live over USB, saves values as the power-up defaults, recalls the factory ones, and stores, recalls, exports and imports presets.

### Delay
![Delay tab](docs/delay.png)

The Digital sub-tab's Glitch section:

![Glitch section](docs/glitch.png)

### Reverb
![Reverb tab](docs/reverb.png)

Down, Middle and Up pick the algorithm each SW3 position runs; here Massive down and FlangeVerb up, with Massive running. Every algorithm has a sub-tab; the ones no position runs are dimmed but still open, to see and edit their settings:

![Reverb tab running Massive](docs/massive.png)

The FlangeVerb sub-tab:

![FlangeVerb sub-tab](docs/flangeverb.png)

The Bloom sub-tab, Bloom on Middle and running:

![Bloom sub-tab](docs/bloom.png)

The Abyss sub-tab, Abyss on Middle and running:

![Abyss sub-tab](docs/abyss.png)

### EQ
![EQ tab](docs/eq.png)

### Controls
![Controls tab](docs/controls.png)

### Presets
![Presets tab](docs/presets.png)

Each slot has Recall, Save, Rename, Clear, Export (a `.syx` file) and Import… (a file's preset into that slot). Export all saves every stored preset to one file; Import all puts each preset of such a file back in its own slot. The files are plain SysEx, so a SysEx librarian can send them to the pedal too. Importing asks before it overwrites a stored preset.

[`factory-presets.syx`](factory-presets.syx) holds ten presets for slots 1–10; load them with Import all:

1. **Noodle Canyon**: a deep, breathing Canyon reverb.
2. **Chore Us**: a classic chorus sound whose depth the color knob controls.
3. **Hot Plate**: a nice plate reverb sound with some tape echo.
4. **Deluxe Forgetory Man**: the classic EHX BBD sound.
5. **Dino Drum Delay**: a vintage Binson drum delay with swell control.
6. **Ugly Ducking**: a tape-like ducking delay, similar to the TC 2290's preset 82 (Dyn Delay Trig).
7. **No Haire Tonight**: an '80s-style gated reverb.
8. **Glitch Witch**: randomized bit-crunch with reverb.
9. **Multivox Hall**: Multivox tape echo and the Hall reverb.
10. **If I Could Turn Baq Time**: a long reversed digital delay.

None of them uses the expression pedal. On a pedal with the jack (a BurningBungalow or FunBox v3), Chore Us and Dino Drum Delay suit it on Space: pick it in the editor's Controls tab and save the preset again.

## Firmware

Download from [Releases](https://github.com/jimbattin/bad_tape/releases): `bad_tape_hothouse.bin` for a HotHouse, `bad_tape_burningbungalow.bin` for a BurningBungalow, `bad_tape_terrarium.bin` for a Terrarium or `bad_tape_funbox.bin` for a FunBox v1–v3 (experimental), and that release's `editor.html`.

- **Pedal already running Bad Tape**: in the editor, click **Upload firmware…**, choose the file and click **Upload**. Saved values and presets stay.
- **New Seed, or one without the Daisy bootloader**: use Daisy's web programmer, https://flash.daisy.audio/ (the bootloader once, then the firmware).

[docs/FIRMWARE.md](docs/FIRMWARE.md) walks through both, with screenshots.

## Build

```sh
git submodule update --init --recursive && make -C daisy/libDaisy
make -C daisy -j                          # HotHouse; needs the Arm GNU Toolchain on PATH
make -C daisy BOARD=burningbungalow -j    # BurningBungalow
make -C daisy BOARD=terrarium -j          # Terrarium
make -C daisy BOARD=funbox -j             # FunBox v1-v3 (experimental)
daisy/tools/flash_when_ready.sh           # needs dfu-util and uv
make test                                 # host tests (needs GoogleTest via pkg-config)
make release                              # every board's firmware, editor.html and SHA256SUMS in build/release
make -C editor serve                      # editor at http://localhost:3000/ (needs Bun)
```

## Documentation

- [docs/SOS.md](docs/SOS.md): sound on sound, a player's guide.
- [docs/FIRMWARE.md](docs/FIRMWARE.md): updating the firmware.
- [docs/MIDI.md](docs/MIDI.md): the MIDI implementation (generated from `daisy/src/params.h`).
- [docs/EQ.md](docs/EQ.md): the EQ's specification.
- [daisy/README.md](daisy/README.md): the firmware: controls, signal flow, USB link, log, performance, memory map.
- [editor/README.md](editor/README.md): the browser editor.
