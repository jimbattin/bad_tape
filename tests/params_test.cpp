// daisy/src/params.h: the table's invariants (ids, names, ranges, controls, CCs), the delay_time taper, and the
// code/CC round trips the MIDI and SysEx protocols rely on.
#include "params.h"

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <set>
#include <string>

using namespace btparam;

TEST(Table, IdsNamesRanges) {
    std::set<std::string> names;
    for (size_t i = 0; i < kParamCount; ++i) {
        const ParamDef& d = kParams[i];
        SCOPED_TRACE(d.name);
        EXPECT_EQ(d.id, i);
        EXPECT_TRUE(names.insert(d.name).second) << "duplicate name";
        EXPECT_FALSE(std::string(d.name).empty());
        for (const char* c = d.name; *c; ++c) {
            EXPECT_TRUE((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_');
        }
        EXPECT_LT(d.min, d.max);
        EXPECT_GE(d.def, d.min);
        EXPECT_LE(d.def, d.max);
        if (d.taper == Taper::kLog) {
            EXPECT_GT(d.min, 0.0f);
        }
        if (d.taper == Taper::kEnum) {
            EXPECT_EQ(d.min, std::round(d.min));
            EXPECT_EQ(d.max, std::round(d.max));
            EXPECT_EQ(d.def, std::round(d.def));
        }
    }
}

TEST(Table, ControlsAndCcs) {
    std::set<int> ccs;
    std::map<Control, int> uses;
    for (const ParamDef& d : kParams) {
        SCOPED_TRACE(d.name);
        if (d.cc != 0) {
            EXPECT_TRUE(ccs.insert(d.cc).second) << "duplicate CC " << int(d.cc);
            EXPECT_GE(d.cc, 14);
            EXPECT_LE(d.cc, 31);
        }
        if (d.control != Control::kNone) {
            EXPECT_NE(d.cc, 0) << "controlled parameter without a CC";
            ++uses[d.control];
        }
    }
    for (Control c : {Control::kSw1, Control::kSw2, Control::kSw3, Control::kFs1, Control::kFs2})
        EXPECT_EQ(uses[c], 1) << "control " << int(c);
}

TEST(DelayTime, EndsAndMidpoint) {
    const ParamDef& d = kParams[kDelayTime];
    EXPECT_EQ(FromNorm(d, 0.0f), 10.0f);
    EXPECT_EQ(FromNorm(d, 1.0f), 2000.0f);
    EXPECT_NEAR(FromNorm(d, 0.5f), 308.94f, 0.01f);  // audio taper: 15 % of the range at mid-travel
}

TEST(DelayTime, ClampsOutOfRangeKnob) {
    const ParamDef& d = kParams[kDelayTime];
    EXPECT_EQ(FromNorm(d, -0.1f), 10.0f);
    EXPECT_EQ(FromNorm(d, 1.2f), 2000.0f);
}

TEST(DelayTime, StrictlyIncreasing) {
    const ParamDef& d = kParams[kDelayTime];
    float prev = FromNorm(d, 0.0f);
    for (int i = 1; i <= 100; ++i) {
        const float t = FromNorm(d, i / 100.0f);
        EXPECT_GT(t, prev) << "at n = " << i / 100.0f;
        prev = t;
    }
}

// What NRPN and SysEx SET/GET rely on: a code decodes to a value that encodes back to the same code (continuous), and
// every enum value survives the trip.
TEST(Code, RoundTrip) {
    for (const ParamDef& d : kParams) {
        SCOPED_TRACE(d.name);
        if (d.taper == Taper::kEnum) {
            for (int v = int(d.min); v <= int(d.max); ++v) EXPECT_EQ(FromCode(d, ToCode(d, float(v))), float(v));
            continue;
        }
        int bad = 0;
        for (int c = 0; c <= kCodeMax; ++c)
            if (ToCode(d, FromCode(d, uint16_t(c))) != c && ++bad <= 3) ADD_FAILURE() << "code " << c;
        EXPECT_EQ(bad, 0);
    }
}

TEST(Code, EndsAndClamp) {
    for (const ParamDef& d : kParams) {
        SCOPED_TRACE(d.name);
        EXPECT_EQ(FromCode(d, 0), d.min);
        EXPECT_EQ(FromCode(d, kCodeMax), d.max);
        EXPECT_EQ(FromCode(d, 0xFFFF), d.max);
        EXPECT_EQ(ToCode(d, d.max + 1000.0f), kCodeMax);
        EXPECT_EQ(ToCode(d, d.min - 1000.0f), 0);
    }
}

TEST(Cc, Ends) {
    for (const ParamDef& d : kParams) {
        SCOPED_TRACE(d.name);
        EXPECT_EQ(FromCc(d, 0), d.min);
        EXPECT_EQ(FromCc(d, 127), d.max);
    }
}

TEST(Cc, TwoValueEnumSplitsAt64) {
    const ParamDef& d = kParams[kBypass];
    EXPECT_EQ(FromCc(d, 63), 0.0f);
    EXPECT_EQ(FromCc(d, 64), 1.0f);
}

// reverb_down's, reverb_mid's and reverb_up's units name the algorithm each value runs (the editor reads them).
TEST(Lookup, PositionUnitsNameTheirAlgorithms) {
    for (btctl::Algo a : {btctl::Algo::kDown, btctl::Algo::kMid, btctl::Algo::kUp}) {
        const ParamDef& d = kParams[PositionParam(a)];
        std::string unit;
        for (int v = 0; v < btctl::kVerbs; ++v)
            unit += (v ? ", " : "") + std::to_string(v) + " " + btctl::Name(btctl::PositionVerb(a, uint8_t(v)));
        EXPECT_EQ(unit, d.unit) << d.name;
        EXPECT_EQ(d.min, 0.0f);
        EXPECT_EQ(d.max, float(btctl::kVerbs - 1));
    }
}

// The factory positions run the Plate (down), the Hall (middle) and the Canyon (up).
TEST(Lookup, FactoryPositionsRunPlateHallCanyon) {
    float values[kParamCount];
    for (const ParamDef& d : kParams) values[d.id] = d.def;
    const btctl::Verb want[] = {btctl::Verb::kPlate, btctl::Verb::kHall, btctl::Verb::kCanyon};
    for (int a = 0; a < 3; ++a) {
        values[kReverbAlgo] = float(a);
        EXPECT_EQ(RunningVerb(values), want[a]) << a;
    }
}

TEST(Lookup, NameCcSlotAssignment) {
    EXPECT_EQ(FindByName("delay_time"), kDelayTime);
    EXPECT_EQ(FindByName("nope"), -1);
    EXPECT_EQ(FindByCc(17), kDelayTime);
    EXPECT_EQ(FindByCc(0), -1);
    EXPECT_EQ(FindByCc(99), -1);
    EXPECT_EQ(FindByCc(20), kPlateSpace);
    using btctl::Verb;
    // CC 20, 16 and 21: the Space of the algorithm the down, middle and up positions run.
    EXPECT_EQ(FindByCc(20, Verb::kPlate, Verb::kRmx, Verb::kCanyon), kPlateSpace);
    EXPECT_EQ(FindByCc(20, Verb::kMassive, Verb::kRmx, Verb::kCanyon), kMassiveSpace);
    EXPECT_EQ(FindByCc(16, Verb::kPlate, Verb::kRmx, Verb::kCanyon), kRmxSpace);
    EXPECT_EQ(FindByCc(16, Verb::kPlate, Verb::kHall, Verb::kFlange), kHallSpace);
    EXPECT_EQ(FindByCc(16, Verb::kPlate, Verb::kFlange, Verb::kCanyon), kFlangeSpace);
    EXPECT_EQ(FindByCc(16, Verb::kPlate, Verb::kBloom, Verb::kCanyon), kBloomSpace);
    EXPECT_EQ(FindByCc(16, Verb::kPlate, Verb::kAbyss, Verb::kCanyon), kAbyssSpace);
    EXPECT_EQ(FindByCc(21, Verb::kPlate, Verb::kRmx, Verb::kCanyon), kCanyonSpace);
    EXPECT_EQ(FindByCc(21, Verb::kPlate, Verb::kRmx, Verb::kPlate), kPlateSpace);
    EXPECT_EQ(FindByCc(17, Verb::kHall, Verb::kHall, Verb::kHall), kDelayTime);
    EXPECT_EQ(FindByCc(99, Verb::kPlate, Verb::kHall, Verb::kCanyon), -1);
    EXPECT_EQ(FindByCc(0, Verb::kPlate, Verb::kHall, Verb::kCanyon), -1);
    EXPECT_EQ(ResolveSlot(kHallSpace, btctl::Verb::kPlate), kPlateSpace);
    EXPECT_EQ(ResolveSlot(kCanyonSpace, btctl::Verb::kRmx), kRmxSpace);
    EXPECT_EQ(ResolveSlot(kCanyonSpace, btctl::Verb::kFlange), kFlangeSpace);
    EXPECT_EQ(ResolveSlot(kFlangeSpace, btctl::Verb::kPlate), kPlateSpace);
    EXPECT_EQ(ResolveSlot(kPlateSpace, btctl::Verb::kHall), kHallSpace);
    EXPECT_EQ(ResolveSlot(kRmxSpace, btctl::Verb::kCanyon), kCanyonSpace);
    EXPECT_EQ(ResolveSlot(kMassiveSpace, btctl::Verb::kPlate), kPlateSpace);
    EXPECT_EQ(ResolveSlot(kRmxSpace, btctl::Verb::kMassive), kMassiveSpace);
    EXPECT_EQ(ResolveSlot(kHallSpace, btctl::Verb::kBloom), kBloomSpace);
    EXPECT_EQ(ResolveSlot(kHallSpace, btctl::Verb::kAbyss), kAbyssSpace);
    EXPECT_EQ(ResolveSlot(kDelayTime, btctl::Verb::kHall), kDelayTime);
    EXPECT_EQ(ResolveSlot(kBypass, btctl::Verb::kHall), kNoParam);
    EXPECT_EQ(ResolveSlot(kKnob2Primary, btctl::Verb::kHall), kNoParam);
    EXPECT_EQ(ResolveSlot(kNoParam, btctl::Verb::kHall), kNoParam);
    EXPECT_EQ(ResolveSlot(kMidiInChannel, btctl::Verb::kHall), kNoParam);
    EXPECT_EQ(SlotAssignId(kPedalSlot), kPedalAssign);
    EXPECT_EQ(SlotControl(kPedalSlot), kPedalControl);
    EXPECT_EQ(SlotControl(kKnobs + 3), 3);
    EXPECT_FALSE(IsAssignable(kPedalAssign));
    EXPECT_FALSE(IsAssignable(kMidiInChannel));
    EXPECT_TRUE(IsSaveable(kMidiInChannel));
    EXPECT_TRUE(IsSaveable(kPedalAssign));
    EXPECT_EQ(ResolveEnum(kParams[SwitchAssignId(0)].def, kSwitchMaxValues), kDelayMode);
    EXPECT_EQ(ResolveEnum(kParams[SwitchAssignId(1)].def, kSwitchMaxValues), kDelayType);
    EXPECT_EQ(ResolveEnum(kParams[SwitchAssignId(2)].def, kSwitchMaxValues), kReverbAlgo);
    EXPECT_EQ(ResolveEnum(kParams[kFs2Assign].def, kFs2MaxValues), kDelaySos);
    EXPECT_TRUE(IsEnumAssignable(kEqEnable, kSwitchMaxValues));
    EXPECT_TRUE(IsEnumAssignable(kDelayMode, kSwitchMaxValues));
    EXPECT_FALSE(IsEnumAssignable(kOutR, kSwitchMaxValues));
    EXPECT_FALSE(IsEnumAssignable(kMidiInChannel, kSwitchMaxValues));
    EXPECT_FALSE(IsEnumAssignable(kKnob1Primary, kSwitchMaxValues));
    EXPECT_FALSE(IsEnumAssignable(kDelayTime, kSwitchMaxValues));
    EXPECT_TRUE(IsEnumAssignable(kOutR, kFs2MaxValues));
    EXPECT_TRUE(IsEnumAssignable(kDelaySosMode, kFs2MaxValues));
    EXPECT_FALSE(IsEnumAssignable(kReverbGateSync, kFs2MaxValues));
    EXPECT_FALSE(IsEnumAssignable(kSw1Assign, kFs2MaxValues));
    EXPECT_FALSE(IsEnumAssignable(kSw1Positions, kSwitchMaxValues));  // a 3-value enum, but a switch setting
    EXPECT_FALSE(IsEnumAssignable(kSw4Positions, kFs2MaxValues));
    EXPECT_EQ(ResolveEnum(kNoParam, kSwitchMaxValues), kNoParam);
    EXPECT_TRUE(IsSaveable(kDelayType));
    EXPECT_FALSE(IsSaveable(kBypass));
    EXPECT_FALSE(IsSaveable(kDelaySos));
    EXPECT_FALSE(IsAssignable(kDelayType));
    EXPECT_FALSE(IsSaveable(kPreset));
    EXPECT_TRUE(IsSaveable(kPresetGlide));
    EXPECT_FALSE(IsPresetParam(kPresetGlide));
    EXPECT_TRUE(IsPresetParam(kKnob1Primary));
    EXPECT_TRUE(IsPresetParam(kMidiInChannel));
    EXPECT_FALSE(IsAssignable(kPreset));
    EXPECT_TRUE(IsEnumAssignable(kPreset, kFs2MaxValues));
    EXPECT_FALSE(IsEnumAssignable(kPreset, kSwitchMaxValues));
    EXPECT_EQ(ResolveEnum(float(kPreset), kFs2MaxValues), kPreset);
    EXPECT_EQ(SwitchValue(kParams[kEqEnable], 0), 0.0f);
    EXPECT_EQ(SwitchValue(kParams[kEqEnable], 1), 0.0f);
    EXPECT_EQ(SwitchValue(kParams[kEqEnable], 2), 1.0f);
    EXPECT_EQ(SwitchValue(kParams[kDelayType], 0), 0.0f);
    EXPECT_EQ(SwitchValue(kParams[kDelayType], 1), 1.0f);
    EXPECT_EQ(SwitchValue(kParams[kDelayType], 2), 2.0f);
    EXPECT_EQ(CycleValue(kParams[kOutR], 3), 0.0f);
    EXPECT_EQ(CycleValue(kParams[kOutR], 1), 2.0f);
}

TEST(Lookup, FactoryLayout) {
    const uint8_t expected[kSlots] = {kDelayMix, kReverbMix, kRmxSpace, kDelayTime,       kDelayFeedback, kDelayColor,
                                      kNoParam,  kNoParam,   kNoParam,   kDelaySosLength, kNoParam,       kNoParam,
                                      kNoParam};  // the pedal: none
    for (int s = 0; s < kSlots; ++s)
        EXPECT_EQ(ResolveSlot(kParams[SlotAssignId(s)].def, btctl::Verb::kRmx), expected[s]) << "slot " << s;
}

// The pedal boots with every parameter at its default and the knob then moves the source: the source's default must
// give each target its default, or a render and the pedal at default settings disagree.
TEST(Links, SourceDefaultGivesTargetDefaults) {
    for (const Link& l : kLinks) {
        SCOPED_TRACE(kParams[l.target].name);
        EXPECT_NEAR(LinkValue(l, kParams[l.source].def), kParams[l.target].def, 1e-4f * kParams[l.target].max);
    }
}

// Every macro runs small/short -> large/long: no target shrinks in magnitude as its source rises (a negative feedback
// rings longer as it grows more negative), except flange_out_trim, the wet level compensation, which falls, and
// massive_decay, an offset in steps from the units' stored decays, which rises through 0.
TEST(Links, LawsRunSmallToLarge) {
    for (const Link& l : kLinks) {
        SCOPED_TRACE(kParams[l.target].name);
        const auto m = [&](float v) {
            const float x = LinkValue(l, v);
            return l.target == kFlangeOutTrim ? -x : l.target == kMassiveDecay ? x : std::fabs(x);
        };
        for (int v = 1; v <= 100; ++v) EXPECT_GE(m(float(v)), m(float(v - 1))) << v;
        EXPECT_GT(m(100.0f), m(0.0f));
    }
}
