// daisy/src/param_store.h: knob/MIDI arbitration (pickup), switch precedence, Space following reverb_algo, links, knob
// remapping, the FS2 secondaries, the FS2 tap (delay_sos), switch and FS2 assignments and the expression pedal slot.
#include "param_store.h"

#include <gtest/gtest.h>

using namespace btparam;

namespace {

constexpr uint8_t kMid = 1, kDown = 0;

// The factory middle algorithm's (reverb_algo 1, SW3 middle; reverb_mid's default, the Hall) Space, decay and size.
constexpr uint8_t kMidSpace = kHallSpace, kMidDecay = kHallRtMid, kMidSize = kHallSize;
// The link from the middle Space to target (a compile error when there is none).
constexpr const Link& MidLink(uint8_t target) {
    size_t i = 0;
    while (kLinks[i].source != kMidSpace || kLinks[i].target != target) ++i;
    return kLinks[i];
}

struct Rig {
    Store s;
    float knobs[kControls] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};  // knobs 1-6, then the pedal (kPedalControl)
    uint8_t toggles[kSwitches] = {2, kMid, kMid, kMid};  // forward, tape, the middle algorithm
    bool shift = false;
    Rig() {
        s.Init(true, btctl::SwitchLayout::kThreeWay);
        s.Update(knobs, toggles, shift);
    }
    uint16_t Update() { return s.Update(knobs, toggles, shift); }
};

}  // namespace

TEST(Store, KnobSetsItsParameter) {
    Rig r;
    EXPECT_NEAR(r.s.Value(kDelayTime), 308.94f, 0.01f);
    EXPECT_EQ(r.s.Value(kDelayMode), 2.0f);
    EXPECT_EQ(r.s.Value(kReverbAlgo), 1.0f);
}

TEST(Store, MidiHoldsUntilKnobMovesPastPickup) {
    Rig r;
    EXPECT_EQ(r.s.SetFromMidi(kDelayTime, 500.0f, r.knobs), 500.0f);
    r.knobs[3] = 0.529f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kDelayTime), 500.0f);
    r.knobs[3] = 0.531f;
    EXPECT_EQ(r.Update(), 1u << 3);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayTime), FromNorm(kParams[kDelayTime], 0.531f));
    r.knobs[3] = 0.5f;  // released: the knob tracks again
    EXPECT_EQ(r.Update(), 0);
    EXPECT_NEAR(r.s.Value(kDelayTime), 308.94f, 0.01f);
}

TEST(Store, MidiWriteIsClamped) {
    Rig r;
    EXPECT_EQ(r.s.SetFromMidi(kDelayTime, 5000.0f, r.knobs), 2000.0f);
    EXPECT_EQ(r.s.SetFromMidi(kRouting, 1.4f, r.knobs), 1.0f);
}

TEST(Store, SwitchChangeOverridesMidiUnchangedKeepsIt) {
    Rig r;
    r.s.SetFromMidi(kDelayType, 0.0f, r.knobs);
    r.s.SetFromMidi(kRouting, 0.0f, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayType), 0.0f);  // SW2 (on delay_type) unchanged: MIDI value stays
    r.toggles[1] = 2;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayType), 2.0f);  // SW2 (on delay_type) moved: it wins
    EXPECT_EQ(r.s.Value(kRouting), 0.0f);    // and leaves the routing alone (no switch drives it)
}

TEST(Store, ReverbAlgoRetargetsKnob3) {
    Rig r;
    const float mid = r.s.Value(kMidSpace), rt = r.s.Value(kMidDecay);
    r.toggles[2] = kDown;  // plate
    r.knobs[2] = 0.9f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kPlateSpace), 90.0f);
    EXPECT_EQ(r.s.Value(kPlateMidDecay), LinkValue({kPlateSpace, kPlateMidDecay, ""}, 90.0f));
    EXPECT_EQ(r.s.Value(kMidSpace), mid);
    EXPECT_EQ(r.s.Value(kMidDecay), rt);
}

TEST(Store, HeldKnob3ParameterSurvivesActivation) {
    Rig r;  // the middle algorithm active
    r.s.SetFromMidi(kPlateSpace, 70.0f, r.knobs);
    r.knobs[2] = 0.8f;  // moves knob 3 while the middle algorithm is active: it follows, plate stays held
    r.Update();
    EXPECT_EQ(r.s.Value(kPlateSpace), 70.0f);
    r.toggles[2] = kDown;  // activate plate: re-anchored at 0.8
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kPlateSpace), 70.0f);
    r.knobs[2] = 0.825f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kPlateSpace), 70.0f);
    r.knobs[2] = 0.835f;
    EXPECT_EQ(r.Update(), 1u << 2);
    EXPECT_FLOAT_EQ(r.s.Value(kPlateSpace), FromNorm(kParams[kPlateSpace], 0.835f));
}

TEST(Store, BypassToggles) {
    Rig r;
    EXPECT_EQ(r.s.Value(kBypass), 0.0f);
    r.s.ToggleBypass();
    EXPECT_EQ(r.s.Value(kBypass), 1.0f);
    r.s.ToggleBypass();
    EXPECT_EQ(r.s.Value(kBypass), 0.0f);
}

TEST(Store, Knob3DrivesMidSpaceTargets) {
    Rig r;  // the middle algorithm active
    r.knobs[2] = 0.8f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kMidSpace), 80.0f);
    for (const Link& l : kLinks) {
        if (l.source == kMidSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 80.0f)) << kParams[l.target].name;
        }
    }
}

// reverb_mid moves knob 3 from the Hall's Space to the RMX's; the Hall's keeps its value.
TEST(Store, Knob3FollowsReverbMid) {
    Rig r;
    r.knobs[2] = 0.8f;
    r.Update();
    r.s.SetFromMidi(kReverbMid, 0.0f, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.SlotParam(2), kRmxSpace);
    r.knobs[2] = 0.3f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kRmxSpace), 30.0f);
    EXPECT_FLOAT_EQ(r.s.Value(kHallSpace), 80.0f);
    for (const Link& l : kLinks) {
        if (l.source == kRmxSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 30.0f)) << kParams[l.target].name;
        }
    }
}

// reverb_mid 2: knob 3 drives Massive's Space, and through its link massive_decay.
TEST(Store, Knob3FollowsReverbMidToMassive) {
    Rig r;
    r.knobs[2] = 0.8f;
    r.Update();
    r.s.SetFromMidi(kReverbMid, 2.0f, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.SlotParam(2), kMassiveSpace);
    r.knobs[2] = 0.3f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kMassiveSpace), 30.0f);
    EXPECT_FLOAT_EQ(r.s.Value(kHallSpace), 80.0f);
    for (const Link& l : kLinks) {
        if (l.source == kMassiveSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 30.0f)) << kParams[l.target].name;
        }
    }
    EXPECT_FLOAT_EQ(r.s.Value(kMassiveDecay), -16.0f);
}

TEST(Store, Knob3FollowsReverbMidToBloom) {
    Rig r;
    r.knobs[2] = 0.8f;
    r.Update();
    r.s.SetFromMidi(kReverbMid, 6.0f, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.SlotParam(2), kBloomSpace);
    r.knobs[2] = 0.3f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kBloomSpace), 30.0f);
    EXPECT_FLOAT_EQ(r.s.Value(kHallSpace), 80.0f);
    for (const Link& l : kLinks) {
        if (l.source == kBloomSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 30.0f)) << kParams[l.target].name;
        }
    }
    EXPECT_FLOAT_EQ(r.s.Value(kBloomSize), 50.0f * std::pow(4.0f, 0.3f));
}

TEST(Store, Knob3FollowsReverbMidToAbyss) {
    Rig r;
    r.knobs[2] = 0.8f;
    r.Update();
    r.s.SetFromMidi(kReverbMid, 7.0f, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.SlotParam(2), kAbyssSpace);
    r.knobs[2] = 0.3f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kAbyssSpace), 30.0f);
    EXPECT_FLOAT_EQ(r.s.Value(kHallSpace), 80.0f);
    for (const Link& l : kLinks) {
        if (l.source == kAbyssSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 30.0f)) << kParams[l.target].name;
        }
    }
    EXPECT_FLOAT_EQ(r.s.Value(kAbyssSizeB), 25.0f * std::pow(16.0f, 0.3f));
}

TEST(Store, Knob3DrivesPlateAndCanyonSpaceTargets) {
    Rig r;
    r.toggles[2] = kDown;  // plate
    r.knobs[2] = 0.8f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kPlateSpace), 80.0f);
    for (const Link& l : kLinks) {
        if (l.source == kPlateSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 80.0f)) << kParams[l.target].name;
        }
    }
    r.toggles[2] = 2;  // canyon
    r.knobs[2] = 0.3f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kCanyonSpace), 30.0f);
    for (const Link& l : kLinks) {
        if (l.source == kCanyonSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 30.0f)) << kParams[l.target].name;
        } else if (l.source == kPlateSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 80.0f)) << kParams[l.target].name;
        }
    }
}

TEST(Store, Knob3DrivesFlangeSpaceWhenUpIsFlange) {
    Rig r;
    r.s.SetFromMidi(kReverbUp, 1.0f, r.knobs);
    r.toggles[2] = 2;  // up: the Space Flange
    r.knobs[2] = 0.3f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kFlangeSpace), 30.0f);
    for (const Link& l : kLinks) {
        if (l.source == kFlangeSpace) {
            EXPECT_EQ(r.s.Value(l.target), LinkValue(l, 30.0f)) << kParams[l.target].name;
        }
    }
    EXPECT_FLOAT_EQ(r.s.Value(kCanyonSpace), 50.0f);
}

TEST(Store, MidiTargetHeldUntilSourceMovesPastPickup) {
    Rig r;  // knob 3 at 0.5
    r.s.SetFromMidi(kMidDecay, 7.0f, r.knobs);
    r.knobs[2] = 0.529f;
    r.Update();
    EXPECT_EQ(r.s.Value(kMidDecay), 7.0f);  // held
    EXPECT_EQ(r.s.Value(kMidSize), LinkValue(MidLink(kMidSize), r.s.Value(kMidSpace)));  // the others follow
    r.knobs[2] = 0.531f;
    r.Update();
    EXPECT_EQ(r.s.Value(kMidDecay), LinkValue(MidLink(kMidDecay), r.s.Value(kMidSpace)));  // taken back
}

TEST(Store, MidiSourceWriteRelinksAndLaterTargetWriteWins) {
    Rig r;
    r.s.SetFromMidi(kHallSpace, 100.0f, r.knobs);
    EXPECT_EQ(r.s.Value(kHallRtMid), 10.0f);
    EXPECT_EQ(r.s.Value(kHallSize), 39.0f);
    r.s.SetFromMidi(kHallRtMid, 3.0f, r.knobs);
    EXPECT_EQ(r.s.Value(kHallRtMid), 3.0f);
    r.Update();  // knob 3 unmoved: neither the source nor the target changes
    EXPECT_EQ(r.s.Value(kHallSpace), 100.0f);
    EXPECT_EQ(r.s.Value(kHallRtMid), 3.0f);
}

TEST(Store, SavedLinkTargetHoldsUntilKnob3MovesPastPickup) {
    Store s;
    s.Init(true, btctl::SwitchLayout::kThreeWay);
    s.Load(kMidDecay, 7.0f);
    s.Load(kHallPredelay, 100.0f);
    float knobs[kControls] = {0.5f, 0.5f, 0.8f, 0.5f, 0.5f, 0.5f, 0.5f};
    const uint8_t toggles[kSwitches] = {2, kMid, kMid, kMid};  // the middle algorithm
    s.Update(knobs, toggles, false);  // anchors at the knob position this first Update reads
    EXPECT_EQ(s.Value(kMidDecay), 7.0f);
    EXPECT_EQ(s.Value(kMidSize), LinkValue(MidLink(kMidSize), s.Value(kMidSpace)));  // an unsaved target follows
    knobs[2] = 0.82f;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kMidDecay), 7.0f);
    knobs[2] = 0.84f;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kMidDecay), LinkValue(MidLink(kMidDecay), s.Value(kMidSpace)));
    EXPECT_EQ(s.Value(kHallPredelay), 100.0f);  // a parameter on no slot and no link keeps its saved value
}

TEST(Store, Fs2TurnLeavesPrimaryUntilKnobMovesAgain) {
    Rig r;
    r.s.SetFromMidi(kKnob1Secondary, kHallPredelay, r.knobs);
    r.Update();
    r.shift = true;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.knobs[0] = 0.3f;
    EXPECT_EQ(r.Update(), 1u << 6);
    EXPECT_FLOAT_EQ(r.s.Value(kHallPredelay), FromNorm(kParams[kHallPredelay], 0.3f));
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.knobs[0] = 0.32f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.knobs[0] = 0.34f;
    EXPECT_EQ(r.Update(), 1u << 0);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.34f));
    EXPECT_FLOAT_EQ(r.s.Value(kHallPredelay), FromNorm(kParams[kHallPredelay], 0.3f));
}

TEST(Store, Fs2WithoutMovementKeepsWysiwyg) {
    Rig r;
    r.shift = true;
    r.Update();
    r.knobs[0] = 0.52f;
    r.Update();
    r.shift = false;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.52f));
    r.knobs[0] = 0.51f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.51f));
}

TEST(Store, Fs2SecondaryJumpsOnlyPastPickup) {
    Rig r;
    r.s.SetFromMidi(kKnob1Secondary, kHallPredelay, r.knobs);
    r.Update();
    const float before = r.s.Value(kHallPredelay);
    r.shift = true;
    r.Update();
    r.knobs[0] = 0.52f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kHallPredelay), before);
    r.knobs[0] = 0.54f;
    EXPECT_EQ(r.Update(), 1u << 6);
    EXPECT_FLOAT_EQ(r.s.Value(kHallPredelay), FromNorm(kParams[kHallPredelay], 0.54f));
}

TEST(Store, Fs2KnobWithNoSecondaryStillFreezesPrimary) {
    Rig r;
    r.shift = true;
    r.Update();
    r.knobs[0] = 0.3f;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.knobs[0] = 0.32f;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.knobs[0] = 0.34f;
    EXPECT_EQ(r.Update(), 1u << 0);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.34f));
}

TEST(Store, RemapHoldsNewParameterUntilKnobMoves) {
    Rig r;
    r.s.SetFromMidi(kKnob1Primary, kHallDiffusion, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.SlotParam(0), kHallDiffusion);
    EXPECT_EQ(r.s.Value(kHallDiffusion), 70.0f);
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    r.knobs[0] = 0.54f;
    EXPECT_EQ(r.Update(), 1u << 0);
    EXPECT_FLOAT_EQ(r.s.Value(kHallDiffusion), FromNorm(kParams[kHallDiffusion], 0.54f));
    r.knobs[0] = 0.9f;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
}

TEST(Store, DuplicatePrimariesLastMovedWins) {
    Rig r;
    r.knobs[0] = 0.2f;
    r.knobs[3] = 0.8f;
    r.s.SetFromMidi(kKnob4Primary, kDelayMix, r.knobs);
    r.Update();
    const float v = r.s.Value(kDelayMix);
    EXPECT_FLOAT_EQ(v, FromNorm(kParams[kDelayMix], 0.2f));
    for (int i = 0; i < 5; ++i) {
        r.Update();
        EXPECT_EQ(r.s.Value(kDelayMix), v);
    }
    r.knobs[3] = 0.85f;
    EXPECT_EQ(r.Update(), 1u << 3);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.85f));
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.85f));
    r.knobs[0] = 0.25f;
    EXPECT_EQ(r.Update(), 1u << 0);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.25f));
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), FromNorm(kParams[kDelayMix], 0.25f));
}

TEST(Store, LinkTargetOnSlotIsNotWrittenByMacro) {
    Rig r;
    r.s.SetFromMidi(kKnob5Secondary, kMidDecay, r.knobs);
    r.Update();
    r.shift = true;
    r.Update();
    r.knobs[4] = 0.8f;
    r.Update();
    const float rt = r.s.Value(kMidDecay);
    EXPECT_FLOAT_EQ(rt, FromNorm(kParams[kMidDecay], 0.8f));
    r.shift = false;
    r.Update();
    r.knobs[2] = 0.8f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kMidSpace), 80.0f);
    EXPECT_EQ(r.s.Value(kMidDecay), rt);
    EXPECT_EQ(r.s.Value(kMidSize), LinkValue(MidLink(kMidSize), 80.0f));
}

TEST(Store, SpaceOnAnotherKnobFollowsSw3) {
    Rig r;
    r.s.SetFromMidi(kKnob1Primary, kHallSpace, r.knobs);  // any Space id: the active algorithm's
    r.s.SetFromMidi(kKnob3Primary, kNoParam, r.knobs);
    r.Update();
    r.knobs[0] = 0.8f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kMidSpace), 80.0f);
    r.knobs[2] = 0.1f;  // knob 3 drives nothing now
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kMidSpace), 80.0f);
    r.toggles[2] = kDown;  // plate
    r.Update();
    r.knobs[0] = 0.3f;
    r.Update();
    EXPECT_FLOAT_EQ(r.s.Value(kPlateSpace), 30.0f);
    EXPECT_FLOAT_EQ(r.s.Value(kMidSpace), 80.0f);
}

TEST(Store, NoneAssignmentDoesNothing) {
    Rig r;
    r.s.SetFromMidi(kKnob2Primary, kNoParam, r.knobs);
    r.Update();
    float before[kParamCount];
    for (uint8_t id = 0; id < kParamCount; ++id) before[id] = r.s.Value(id);
    r.knobs[1] = 0.9f;
    EXPECT_EQ(r.Update(), 0);
    for (uint8_t id = 0; id < kParamCount; ++id) EXPECT_EQ(r.s.Value(id), before[id]) << kParams[id].name;
}

namespace {

// FS2 tap: press, then release.
void Tap(Rig& r) {
    r.shift = true;
    r.Update();
    r.shift = false;
    r.Update();
}

}  // namespace

TEST(Store, Fs2TapTogglesSos) {
    Rig r;
    r.s.SetFromMidi(kDelaySosMode, 1.0f, r.knobs);
    Tap(r);
    EXPECT_EQ(r.s.Value(kDelaySos), 1.0f);
    Tap(r);
    EXPECT_EQ(r.s.Value(kDelaySos), 0.0f);
}

TEST(Store, Fs2TapIgnoredWhenSosOff) {
    Rig r;
    r.s.SetFromMidi(kDelaySosMode, 0.0f, r.knobs);
    Tap(r);
    EXPECT_EQ(r.s.Value(kDelaySos), 0.0f);
}

TEST(Store, Fs2KnobMoveCancelsSos) {
    Rig r;
    r.s.SetFromMidi(kDelaySosMode, 1.0f, r.knobs);
    r.shift = true;
    r.Update();
    r.knobs[3] += 0.05f;
    r.Update();
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelaySos), 0.0f);
}

TEST(Store, Fs2KnobJitterStillToggles) {
    Rig r;
    r.s.SetFromMidi(kDelaySosMode, 1.0f, r.knobs);
    r.shift = true;
    r.Update();
    r.knobs[3] += 0.02f;
    r.Update();
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelaySos), 1.0f);
}

TEST(Store, Fs2ToggleMoveCancelsSos) {
    Rig r;
    r.s.SetFromMidi(kDelaySosMode, 1.0f, r.knobs);
    r.shift = true;
    r.Update();
    r.toggles[1] = 2;
    r.Update();
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelaySos), 0.0f);
}

TEST(Store, SwitchRemapKeepsValueUntilMoved) {
    Rig r;  // SW1 up
    r.s.SetFromMidi(kSw1Assign, kEqEnable, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.SwitchParam(0), kEqEnable);
    EXPECT_EQ(r.s.Value(kEqEnable), 0.0f);  // SW1 up would give 1: the new assignment keeps its value
    EXPECT_EQ(r.s.Value(kDelayMode), 2.0f);
    r.toggles[0] = kMid;
    r.Update();
    EXPECT_EQ(r.s.Value(kEqEnable), 0.0f);
    r.toggles[0] = 2;
    r.Update();
    EXPECT_EQ(r.s.Value(kEqEnable), 1.0f);
    r.toggles[0] = kDown;
    r.Update();
    EXPECT_EQ(r.s.Value(kEqEnable), 0.0f);
    EXPECT_EQ(r.s.Value(kDelayMode), 2.0f);  // off its switch: untouched
}

TEST(Store, SavedSwitchAssignmentAppliesAtPowerUp) {
    float knobs[kControls] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    {
        Store s;
        s.Init(true, btctl::SwitchLayout::kThreeWay);
        s.Load(kSw2Assign, kEqPosition);
        s.Load(kDelayType, 2.0f);
        const uint8_t toggles[kSwitches] = {2, 2, kMid};
        s.Update(knobs, toggles, false);
        EXPECT_EQ(s.Value(kEqPosition), 1.0f);
        EXPECT_EQ(s.Value(kDelayType), 2.0f);  // off its switch: the saved value
    }
    {
        Store s;
        s.Init(true, btctl::SwitchLayout::kThreeWay);
        s.Load(kDelayType, 0.0f);
        const uint8_t toggles[kSwitches] = {2, kMid, kMid};
        s.Update(knobs, toggles, false);
        EXPECT_EQ(s.Value(kDelayType), 1.0f);  // on its factory SW2: the switch replaces the saved value
    }
}

TEST(Store, SwitchWriteHoldsKnobOnSameParameter) {
    Rig r;
    r.s.SetFromMidi(kKnob1Primary, kEqEnable, r.knobs);
    r.s.SetFromMidi(kSw1Assign, kEqEnable, r.knobs);
    r.Update();
    r.knobs[0] = 0.9f;
    EXPECT_EQ(r.Update(), 1u << 0);
    EXPECT_EQ(r.s.Value(kEqEnable), 1.0f);
    r.toggles[0] = kMid;
    r.Update();
    EXPECT_EQ(r.s.Value(kEqEnable), 0.0f);
    r.knobs[0] = 0.91f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kEqEnable), 0.0f);
    r.knobs[0] = 0.95f;
    EXPECT_EQ(r.Update(), 1u << 0);
    EXPECT_EQ(r.s.Value(kEqEnable), 1.0f);
}

TEST(Store, Fs2TapCyclesEnumAndWraps) {
    Rig r;
    r.s.SetFromMidi(kFs2Assign, kOutR, r.knobs);
    r.Update();
    for (float expected : {1.0f, 2.0f, 3.0f, 0.0f}) {
        Tap(r);
        EXPECT_EQ(r.s.Value(kOutR), expected);
        EXPECT_EQ(r.s.Tapped(), kOutR);
    }
    EXPECT_EQ(r.s.Value(kDelaySos), 0.0f);
}

TEST(Store, Fs2NoneTapDoesNothing) {
    Rig r;
    r.s.SetFromMidi(kDelaySosMode, 1.0f, r.knobs);
    r.s.SetFromMidi(kFs2Assign, kNoParam, r.knobs);
    Tap(r);
    EXPECT_EQ(r.s.Value(kDelaySos), 0.0f);
    EXPECT_EQ(r.s.Tapped(), kNoParam);
}

TEST(Store, Fs2RemapKeepsValueUntilTap) {
    Rig r;
    r.s.SetFromMidi(kEqEnable, 1.0f, r.knobs);
    r.s.SetFromMidi(kFs2Assign, kEqEnable, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.Value(kEqEnable), 1.0f);
    Tap(r);
    EXPECT_EQ(r.s.Value(kEqEnable), 0.0f);
}

TEST(Store, Fs2TapOnPresetLeavesValueToHost) {
    Rig r;
    r.s.SetFromMidi(kFs2Assign, kPreset, r.knobs);
    r.Update();
    Tap(r);
    EXPECT_EQ(r.s.Tapped(), kPreset);
    EXPECT_EQ(r.s.Value(kPreset), 0.0f);
}

TEST(Store, CancelTapDuringHoldDropsTap) {
    Rig r;
    r.s.SetFromMidi(kFs2Assign, kOutR, r.knobs);
    r.shift = true;
    r.Update();
    r.s.CancelTap();
    r.Update();
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Tapped(), kNoParam);
    EXPECT_EQ(r.s.Value(kOutR), 0.0f);
    Tap(r);  // the next hold taps again
    EXPECT_EQ(r.s.Tapped(), kOutR);
}

TEST(Store, CancelTapWithPressEdgeDropsTap) {
    Rig r;
    r.s.SetFromMidi(kFs2Assign, kOutR, r.knobs);
    r.shift = true;
    r.s.CancelTap();
    r.Update();
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Tapped(), kNoParam);
    EXPECT_EQ(r.s.Value(kOutR), 0.0f);
}

TEST(Store, SetGlideKeepsSlotHeld) {
    Rig r;
    r.s.SetFromMidi(kDelayTime, 400.0f, r.knobs);
    r.s.SetGlide(kDelayTime, 500.0f);
    r.knobs[3] = 0.52f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kDelayTime), 500.0f);
}

namespace {

// The pedal assigned to hall_predelay (on no knob slot) and taken at 0.6.
void PedalOnPredelay(Rig& r) {
    r.s.SetFromMidi(kPedalAssign, kHallPredelay, r.knobs);
    r.Update();
    r.knobs[kPedalControl] = 0.6f;
    r.Update();
}

}  // namespace

TEST(Store, PedalDrivesItsParameterLikeAKnob) {
    Rig r;
    r.s.SetFromMidi(kPedalAssign, kHallPredelay, r.knobs);
    r.Update();
    EXPECT_EQ(r.s.SlotParam(kPedalSlot), kHallPredelay);
    EXPECT_EQ(r.s.Value(kHallPredelay), 20.0f);  // a new assignment keeps the value
    r.knobs[kPedalControl] = 0.6f;
    EXPECT_EQ(r.Update(), 1u << kPedalSlot);
    EXPECT_EQ(r.s.Value(kHallPredelay), FromNorm(kParams[kHallPredelay], 0.6f));
}

TEST(Store, MidiHoldsPedalUntilPickup) {
    Rig r;
    PedalOnPredelay(r);
    r.s.SetFromMidi(kHallPredelay, 100.0f, r.knobs);
    r.knobs[kPedalControl] = 0.62f;
    EXPECT_EQ(r.Update(), 0u);
    EXPECT_EQ(r.s.Value(kHallPredelay), 100.0f);
    r.knobs[kPedalControl] = 0.7f;
    EXPECT_EQ(r.Update(), 1u << kPedalSlot);
    EXPECT_EQ(r.s.Value(kHallPredelay), FromNorm(kParams[kHallPredelay], 0.7f));
}

TEST(Store, PedalDrivesWhileFs2Held) {
    Rig r;
    PedalOnPredelay(r);
    r.shift = true;
    r.Update();
    r.knobs[kPedalControl] = 0.9f;
    r.Update();
    EXPECT_EQ(r.s.Value(kHallPredelay), FromNorm(kParams[kHallPredelay], 0.9f));
}

TEST(Store, PedalIgnoredWithoutJack) {
    Store s;
    s.Init(false, btctl::SwitchLayout::kThreeWay);
    s.Load(kPedalAssign, kHallPredelay);
    float controls[kControls] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    const uint8_t toggles[kSwitches] = {2, kMid, kMid, kMid};
    s.Update(controls, toggles, false);
    controls[kPedalControl] = 0.9f;
    s.Update(controls, toggles, false);
    EXPECT_EQ(s.SlotParam(kPedalSlot), kNoParam);
    EXPECT_EQ(s.Value(kHallPredelay), 20.0f);
}

TEST(Store, PedalMoveDoesNotCancelSosTap) {
    Rig r;
    PedalOnPredelay(r);
    r.shift = true;
    r.Update();
    r.knobs[kPedalControl] = 0.9f;
    r.Update();
    r.shift = false;
    r.Update();
    EXPECT_EQ(r.s.Value(kDelaySos), 1.0f);  // delay_sos_mode's default is 301
}

TEST(Store, TerrariumFactorySwitches) {
    Store s;
    s.Init(false, btctl::SwitchLayout::kTwoWay);
    const float knobs[kControls] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, kNoPedal};
    uint8_t toggles[kSwitches] = {2, 2, 2, 2};
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kDelayMode), 2.0f);   // forward
    EXPECT_EQ(s.Value(kDelayType), 2.0f);   // digital
    EXPECT_EQ(s.Value(kReverbAlgo), 1.0f);  // SW4 up: the middle algorithm
    EXPECT_EQ(s.SwitchParam(3), kReverbAlgo);
    toggles[3] = kDown;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kReverbAlgo), 2.0f);  // SW4 down, SW3 up: Canyon
    toggles[2] = kDown;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kReverbAlgo), 0.0f);  // both down: Plate
    toggles[3] = 2;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kReverbAlgo), 1.0f);  // SW4 up wins over SW3 down
    toggles[0] = kDown;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kDelayMode), 0.0f);  // reverse
    toggles[1] = kDown;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kDelayType), 1.0f);  // tape
}

TEST(Store, TerrariumPositionsAndTwoValueEnums) {
    Store s;
    s.Init(false, btctl::SwitchLayout::kTwoWay);
    const float knobs[kControls] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, kNoPedal};
    uint8_t toggles[kSwitches] = {2, 2, 2, 2};
    s.Update(knobs, toggles, false);
    s.SetFromMidi(kSw2Positions, 2.0f, knobs);  // first/middle
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kDelayType), 2.0f);  // takes effect at SW2's next move
    toggles[1] = kDown;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kDelayType), 0.0f);  // BBD
    toggles[1] = 2;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kDelayType), 1.0f);  // tape

    s.SetFromMidi(kSw1Assign, float(kEqEnable), knobs);
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kEqEnable), 0.0f);  // a new assignment keeps its value
    toggles[0] = kDown;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kEqEnable), 0.0f);
    toggles[0] = 2;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kEqEnable), 1.0f);
    toggles[0] = kDown;
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kEqEnable), 0.0f);
}

TEST(Store, ThreeWayLayoutIgnoresSw4) {
    Store s;
    s.Init(true, btctl::SwitchLayout::kThreeWay);
    s.Load(kSw4Assign, float(kEqEnable));
    const float knobs[kControls] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    const uint8_t toggles[kSwitches] = {2, kMid, kMid, 2};
    s.Update(knobs, toggles, false);
    EXPECT_EQ(s.Value(kEqEnable), 0.0f);
    EXPECT_EQ(s.SwitchParam(3), kNoParam);
}
