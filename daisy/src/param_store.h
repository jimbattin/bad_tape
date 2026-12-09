// The parameter values and the knob/MIDI arbitration (docs/MIDI.md "Arbitration").
//
// Knob slots (params.h): slot s < 6 is knob s+1's primary, slot s >= 6 the FS2 secondary of knob s-5; each drives the
// parameter its assignment parameter (knob_N_primary/secondary) resolves to (ResolveSlot: a Space id follows
// reverb_algo).
// - Primaries are what you see is what you get. A MIDI/SysEx write to a parameter on a slot holds it until that
//   slot's knob moves more than kPickup from where it was at the write; then the knob takes it back.
// - FS2 (shift, btctl::ShiftFilter): while it is held a knob drives only its secondary, once the knob has moved more
//   than kPickup from where it was at the press. A knob moved more than kPickup while FS2 was held keeps its primary
//   until it moves more than kPickup from where it was at the release. Releasing FS2 is a tap when no knob moved more
//   than kPickup while it was held (with or without a secondary), no switch changed position and FS1 was not pressed
//   (CancelTap: FS1 under FS2 recalls or saves presets; MIDI writes during the hold don't cancel it): fs2_assign's
//   parameter (an enum with 2-5 values) steps to its next value, wrapping from the last to the first; a tap on
//   delay_sos does nothing while delay_sos_mode is off; a tap on preset leaves its value alone and the host steps to
//   the next stored preset.
// - A parameter on more than one slot follows the knob that moved last: a slot writing it holds the others.
// - A newly assigned parameter keeps its value until its knob moves more than kPickup. At the first Update the
//   primaries take their knobs' positions (a saved value of a parameter on a primary is replaced).
// - Switches (Init(layout)): SW1-SW3 (three-way, HotHouse/BurningBungalow) or SW1-SW4 (two-way, Terrarium) set the
//   parameter their sw1_assign-sw4_assign names (an enum with 2 or 3 values) when they change position; an unchanged
//   switch leaves a MIDI value alone. A three-way switch gives SwitchValue; a two-way switch TwoWayValue, a 3-value
//   enum taking the down/up pair its swN_positions names. Two-way switches on the same parameter combine: the
//   highest-numbered one that is up gives its up value; with all of them down, the lowest gives its down value. A
//   newly assigned switch or FS2 parameter, and a new positions value, keeps its value until the switch moves or
//   FS2 taps. At the first Update every switch sets its parameter. A switch or FS2 write holds the knob slots on the
//   same parameter, like a MIDI write.
// - The expression pedal (slot kPedalSlot, pedal_assign; a BurningBungalow only, Init(hasPedal)) is a primary knob
//   read from controls[kPedalControl]: what you see is what you get, held by a MIDI write until it moves more than
//   kPickup, takes its parameter at the first Update, drives with or without FS2, and never cancels the FS2 tap.
//   Without a jack the slot is always none.
// Links (params.h): a change of a source (knob or MIDI) writes its targets, except targets on a slot (a knob owns
// them); a target written over MIDI is held until its source moves more than kPickup of its travel from where it was
// at the write. A saved power-up value (saved_store.h, Load) is applied before the first Update; a saved link target
// is held like a MIDI write, anchored where its source is at its first change.
#pragma once

#include <cmath>
#include <cstdint>

#include "controls.h"
#include "params.h"

namespace btparam {

constexpr float kPickup = 0.03f;  // knob travel (0..1) that takes a parameter back from MIDI

class Store {
public:
    // Values = defaults, nothing held, switches and slots not yet seen (the first Update sets every switch's and
    // primary's parameter). hasPedal: an expression pedal jack (board.h kHasPedal); without one the pedal slot is none.
    // layout: the host's switches (board.h kSwitchLayout).
    void Init(bool hasPedal, btctl::SwitchLayout layout) {
        hasPedal_ = hasPedal;
        switches_ = btctl::SwitchCount(layout);
        twoWay_ = layout == btctl::SwitchLayout::kTwoWay;
        for (const ParamDef& d : kParams) {
            value_[d.id] = d.def;
            linkHeld_[d.id] = false;
            linkAnchor_[d.id] = 0.0f;
            anchorPending_[d.id] = false;
            pendingHold_[d.id] = false;
        }
        for (int s = 0; s < kSlots; ++s) {
            slot_[s] = kNoParam;
            assign_[s] = 0xFF;
            slotHeld_[s] = false;
            slotAnchor_[s] = 0.0f;
        }
        for (int k = 0; k < kKnobs; ++k) {
            shiftAnchor_[k] = 0.0f;
            shiftMoved_[k] = false;
        }
        shift_ = false;
        shiftToggled_ = false;
        started_ = false;
        for (uint8_t& t : lastToggle_) t = 0xFF;
        for (uint8_t& p : switchParam_) p = kNoParam;
        tapped_ = kNoParam;
        cancelTap_ = false;
        active_ = btctl::ToAlgo(uint8_t(value_[kReverbAlgo]));
    }

    float Value(uint8_t id) const { return id < kParamCount ? value_[id] : 0.0f; }
    // The parameter slot s drives as of the last Update, or kNoParam.
    uint8_t SlotParam(int s) const { return s >= 0 && s < kSlots ? slot_[s] : kNoParam; }
    // The parameter switch t drives as of the last Update, or kNoParam.
    uint8_t SwitchParam(int t) const { return t >= 0 && t < switches_ ? switchParam_[t] : kNoParam; }
    // The parameter the FS2 tap in the last Update stepped, or kNoParam.
    uint8_t Tapped() const { return tapped_; }

    // A saved power-up value (saved_store.h), before the first Update: Clamp()ed. A link target is held against its
    // source, anchored where the source is at its first change (the knob position the first Update reads).
    void Load(uint8_t id, float v) {
        if (id >= kParamCount) return;
        value_[id] = Clamp(kParams[id], v);
        if (LinkSource(id) >= 0) {
            linkHeld_[id] = true;
            anchorPending_[id] = true;
        }
    }

    // MIDI/SysEx write: Clamp()ed and held against every slot it is on until that slot's control moves more than
    // kPickup from controls[] as of now (on no slot: held when a reverb_algo change or the first Update puts it on
    // one). Returns the stored value.
    float SetFromMidi(uint8_t id, float v, const float controls[kControls]) {
        if (id >= kParamCount) return 0.0f;
        value_[id] = Clamp(kParams[id], v);
        HoldSlots(id, controls);
        const int src = LinkSource(id);
        if (src >= 0) {
            linkHeld_[id] = true;
            linkAnchor_[id] = ToNorm(kParams[src], value_[src]);
            anchorPending_[id] = false;
        }
        if (IsLinkSource(id)) Relink(id);
        return value_[id];
    }

    // Every main-loop pass once the controls have settled; controls: knobs 1-6 and the pedal's travel (kControls);
    // toggles: SW1-SW4 (0 down, 1 middle, 2 up; past the host's switch count never read); shift = FS2 held
    // (debounced). Returns a bitmask: bit s set = slot s took its parameter back from a hold.
    uint16_t Update(const float controls[kControls], const uint8_t toggles[kSwitches], bool shift) {
        tapped_ = kNoParam;
        bool changed[kSwitches] = {};
        for (int t = 0; t < switches_; ++t) {
            const uint8_t id = ResolveEnum(value_[SwitchAssignId(t)], kSwitchMaxValues);
            if (started_ && id != switchParam_[t]) lastToggle_[t] = toggles[t];  // a new assignment keeps its value
            switchParam_[t] = id;
            if (lastToggle_[t] == toggles[t]) continue;
            lastToggle_[t] = toggles[t];
            if (started_ && (shift || shift_)) shiftToggled_ = true;
            changed[t] = id != kNoParam;
        }
        for (int t = 0; t < switches_; ++t) {
            if (!changed[t]) continue;
            const uint8_t id = switchParam_[t];
            value_[id] = twoWay_ ? TwoWaySwitchValue(id, toggles) : SwitchValue(kParams[id], toggles[t]);
            HoldSlots(id, controls);  // a knob on the same parameter waits until it moves more than kPickup
        }
        active_ = btctl::ToAlgo(uint8_t(value_[kReverbAlgo]));

        // Resolve the slots: a slot that changes parameter is held when its assignment changed (a new assignment
        // keeps the value) or the parameter was written over MIDI while on no slot; a held parameter leaving its slot
        // (a Space slot when reverb_algo changes) stays held for when it returns.
        uint8_t landed[kSlots];
        int nLanded = 0;
        for (int s = 0; s < kSlots; ++s) {
            const float av = value_[SlotAssignId(s)];
            const uint8_t a = uint8_t(std::lround(av));
            const uint8_t id = s == kPedalSlot && !hasPedal_ ? kNoParam : ResolveSlot(av, active_);
            const bool assignChanged = started_ && a != assign_[s];
            assign_[s] = a;
            if (id == slot_[s]) continue;
            if (slot_[s] != kNoParam && slotHeld_[s]) pendingHold_[slot_[s]] = true;
            slot_[s] = id;
            if (id == kNoParam) {
                slotHeld_[s] = false;
                continue;
            }
            slotHeld_[s] = assignChanged || pendingHold_[id];
            slotAnchor_[s] = controls[SlotControl(s)];
            landed[nLanded++] = id;
        }
        for (int i = 0; i < nLanded; ++i) pendingHold_[landed[i]] = false;
        started_ = true;

        const bool cancel = cancelTap_;
        cancelTap_ = false;
        if (shift && !shift_) {
            shiftToggled_ = cancel;
            for (int k = 0; k < kKnobs; ++k) {
                shiftAnchor_[k] = controls[k];
                shiftMoved_[k] = false;
                if (slot_[kKnobs + k] == kNoParam) continue;
                HoldSlot(kKnobs + k, controls);
            }
        } else if (!shift && shift_) {
            bool moved = shiftToggled_ || cancel;
            for (int k = 0; k < kKnobs; ++k) moved = moved || shiftMoved_[k];
            for (int k = 0; k < kKnobs; ++k) {
                if (!shiftMoved_[k] || slot_[k] == kNoParam) continue;
                HoldSlot(k, controls);
            }
            if (!moved) Tap(controls);
        } else if (shift && cancel) {
            shiftToggled_ = true;
        }
        shift_ = shift;

        uint16_t taken = 0;
        for (int k = 0; k < kKnobs; ++k) {
            if (shift) {
                if (!shiftMoved_[k] && std::fabs(controls[k] - shiftAnchor_[k]) > kPickup) shiftMoved_[k] = true;
                DriveSlot(kKnobs + k, k, controls, taken);
            } else {
                DriveSlot(k, k, controls, taken);
            }
        }
        DriveSlot(kPedalSlot, kPedalControl, controls, taken);  // with or without FS2
        return taken;
    }

    // FS1 press.
    void ToggleBypass() { value_[kBypass] = value_[kBypass] > 0.5f ? 0.0f : 1.0f; }

    // An FS1 press while FS2 is held (bad_tape.cpp presets): the FS2 release ending this hold is not a tap; the next
    // Update takes it.
    void CancelTap() { cancelTap_ = true; }

    // A preset glide's step (preset_store.h Glide): the value only, Clamp()ed; holds and links stay as the recall left
    // them.
    void SetGlide(uint8_t id, float v) {
        if (id < kParamCount) value_[id] = Clamp(kParams[id], v);
    }

private:
    // The value the two-way switches on id give it: the highest-numbered one that is up gives its up value; with all
    // of them down, the lowest gives its down value.
    float TwoWaySwitchValue(uint8_t id, const uint8_t toggles[kSwitches]) const {
        int lowest = -1;
        for (int t = switches_ - 1; t >= 0; --t) {
            if (switchParam_[t] != id) continue;
            if (toggles[t] == 2) return TwoWayValue(kParams[id], uint8_t(value_[SwitchPositionsId(t)]), true);
            lowest = t;
        }
        return TwoWayValue(kParams[id], uint8_t(value_[SwitchPositionsId(lowest)]), false);
    }

    // Slot s (control c) writes its parameter from the control unless held; a write holds every other slot on the
    // same parameter that is not held already (re-anchoring a held one would let the writing control's jitter keep it
    // held).
    void DriveSlot(int s, int c, const float controls[kControls], uint16_t& taken) {
        const uint8_t id = slot_[s];
        if (id == kNoParam) return;
        if (slotHeld_[s]) {
            if (std::fabs(controls[c] - slotAnchor_[s]) <= kPickup) return;
            slotHeld_[s] = false;
            taken |= uint16_t(1u << s);
        }
        const float v = FromNorm(kParams[id], controls[c]);
        if (v == value_[id]) return;
        value_[id] = v;
        for (int t = 0; t < kSlots; ++t) {
            if (t == s || slot_[t] != id || slotHeld_[t]) continue;
            HoldSlot(t, controls);
        }
        if (IsLinkSource(id)) Relink(id);
    }

    // Slot s held, anchored at its control's position.
    void HoldSlot(int s, const float controls[kControls]) {
        slotHeld_[s] = true;
        slotAnchor_[s] = controls[SlotControl(s)];
    }

    // id was written by MIDI, a switch or FS2: every slot it is on is held at its control's position; on no slot, it
    // lands held when one picks it up.
    void HoldSlots(uint8_t id, const float controls[kControls]) {
        bool onSlot = false;
        for (int s = 0; s < kSlots; ++s) {
            if (slot_[s] != id) continue;
            HoldSlot(s, controls);
            onSlot = true;
        }
        if (!onSlot && IsAssignable(id)) pendingHold_[id] = true;
    }

    // FS2 tap: fs2_assign's parameter steps to its next value (CycleValue); delay_sos only while delay_sos_mode is not
    // off.
    void Tap(const float controls[kControls]) {
        const uint8_t id = ResolveEnum(value_[kFs2Assign], kFs2MaxValues);
        if (id == kNoParam) return;
        if (id == kPreset) {  // the host steps to the next stored preset (bthost::NextPreset)
            tapped_ = id;
            return;
        }
        if (id == kDelaySos && btctl::ToSosMode(uint8_t(value_[kDelaySosMode])) == btctl::SosMode::kOff) return;
        value_[id] = CycleValue(kParams[id], value_[id]);
        HoldSlots(id, controls);
        tapped_ = id;
    }

    bool OnSlot(uint8_t id) const {
        for (uint8_t p : slot_)
            if (p == id) return true;
        return false;
    }

    // Writes source's link targets from its value, except those on a slot (a knob owns them) and those still held
    // against the source.
    void Relink(uint8_t source) {
        const float n = ToNorm(kParams[source], value_[source]);
        for (const Link& l : kLinks) {
            if (l.source != source || OnSlot(l.target)) continue;
            if (linkHeld_[l.target]) {
                if (anchorPending_[l.target]) {
                    linkAnchor_[l.target] = n;
                    anchorPending_[l.target] = false;
                    continue;
                }
                if (std::fabs(n - linkAnchor_[l.target]) <= kPickup) continue;
                linkHeld_[l.target] = false;
            }
            value_[l.target] = LinkValue(l, value_[source]);
        }
    }

    float value_[kParamCount];
    // Link holds (targets only, in source-norm terms); a pending anchor is set at the source's first change.
    bool linkHeld_[kParamCount];
    float linkAnchor_[kParamCount];
    bool anchorPending_[kParamCount];
    // A MIDI write to a parameter on no slot: it lands held when a reverb_algo change or the first Update puts it on a
    // slot.
    bool pendingHold_[kParamCount];
    uint8_t slot_[kSlots];    // resolved parameter per slot as of the last Update (kNoParam = none)
    uint8_t assign_[kSlots];  // lround(assignment value) as of the last Update
    bool slotHeld_[kSlots];   // control hold, anchored in control terms
    float slotAnchor_[kSlots];
    bool shift_;                // FS2 as of the last Update
    float shiftAnchor_[kKnobs]; // knob positions at the FS2 press
    bool shiftMoved_[kKnobs];   // the knob moved more than kPickup while FS2 was held
    bool shiftToggled_;         // a switch changed position while FS2 was held
    bool started_;
    bool hasPedal_;
    int switches_;  // the host's switch count (btctl::SwitchCount)
    bool twoWay_;   // two-way switches (Terrarium): TwoWaySwitchValue
    uint8_t lastToggle_[kSwitches];
    uint8_t switchParam_[kSwitches];  // each switch's resolved parameter as of the last Update (kNoParam = none)
    uint8_t tapped_;                  // the parameter the last Update's FS2 tap stepped, or kNoParam
    bool cancelTap_;                  // CancelTap since the last Update
    btctl::Algo active_;
};

}  // namespace btparam
