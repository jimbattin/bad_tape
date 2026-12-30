// The pedal's host session, on the main loop: incoming USB MIDI (SysEx host messages, link.h; CC, NRPN and Program
// Change, midi.h) and a BurningBungalow's or FunBox's MIDI IN (CC, NRPN and Program Change on midi_in_channel), the
// parameter writes they make (held against the knobs and the pedal, param_store.h); the saved power-up values in QSPI
// (saved_store.h: read at boot, written on SAVE/CLEAR); the presets in QSPI (preset_store.h: scanned at boot, recalled
// by the preset parameter, Program Change, the FS2 tap and FS2 + FS1, written by PRESET SAVE/NAME/CLEAR and FS2 + FS1
// held, with preset_glide's glide); and everything sent back over USB, all SysEx: the Identity Reply, VALUE for
// GET/SET, the dump, SAVED/STORE, PRESET and the WATCH stream. CC and NRPN writes get no reply: controllers such as
// the Morningstar MC6 Pro act on incoming CCs. Main loop only. libDaisy-dependent (QSPI).
#pragma once

#include <cstdint>

#include "controls.h"
#include "daisy_seed.h"
#include "param_store.h"

namespace bthost {

// store: the main loop's parameter values; qspi: the flash holding the saved values and the presets; readControls: the
// knob and pedal positions (btparam::kControls) a MIDI write is held against; onHello: logs the image's boot line;
// onCue: shows a preset LED cue (count: the recalled preset's number).
void Init(btparam::Store& store, daisy::QSPIHandle& qspi, void (*readControls)(float c[btparam::kControls]),
          void (*onHello)(), void (*onCue)(btctl::Cue cue, int count));
void LoadSaved();          // boot, before the first publish: the newest saved values into the store (logged)
void LoadPresets();        // boot: scans the 10 preset slots (logged)
void Feed(uint8_t byte);   // one incoming USB MIDI byte: SysEx host messages, CC, NRPN and Program Change
// One byte from MIDI IN (btboard::kHasMidiIn): CC, NRPN and Program Change on midi_in_channel; SysEx and other messages
// ignored.
void FeedMidiIn(uint8_t byte);
void NextPreset();          // the FS2 tap on preset, FS2 + FS1: recalls the next stored preset after the selected one
void SaveSelectedPreset();  // FS2 + FS1 held: saves to the selected preset (none selected: the first empty slot)
void StepGlide(uint32_t nowMs);  // every main-loop pass: preset_glide's glide
// Identity Reply, replies, dump, SAVED/STORE, PRESET, and WATCH every 20 ms, while send room lasts.
void Send(uint32_t nowMs);

}  // namespace bthost
