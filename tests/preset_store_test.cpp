// daisy/src/preset_store.h: the preset copy format (build, validate, decode, versions), names, the recall order and
// the glide.
#include "preset_store.h"

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

using namespace btparam;
using namespace btpreset;

namespace {

struct Rig {
    Store s;
    float knobs[kControls] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    uint8_t toggles[kSwitches] = {2, 1, 1, 1};
    Rig() {
        s.Init(true, btctl::SwitchLayout::kThreeWay);
        s.Update(knobs, toggles, false);
    }
    uint16_t Update() { return s.Update(knobs, toggles, false); }
};

bool NameOk(const std::string& n) { return ValidName(reinterpret_cast<const uint8_t*>(n.data()), n.size()); }

void SetName(Preset& p, const std::string& n) {
    p.nameLen = uint8_t(n.size());
    std::memcpy(p.name, n.data(), n.size());
}

std::vector<uint8_t> Built(const Preset& p, uint32_t seq) {
    std::vector<uint8_t> c(kSlotBytes, 0xFF);
    Build(c.data(), seq, p);
    return c;
}

}  // namespace

TEST(Preset, BuildDecodeRoundTrip) {
    Rig r;
    r.s.SetFromMidi(kDelayTime, 777.0f, r.knobs);
    r.s.SetFromMidi(kKnob2Primary, kHallPredelay, r.knobs);
    Preset p;
    SetName(p, "Ünïcode ☃ 1");
    Capture(r.s, p);
    for (uint8_t id : {kPreset, kPresetGlide, kBypass, kDelaySos}) {
        p.values.has[id] = true;
        p.values.value[id] = 1.0f;
    }
    const std::vector<uint8_t> c = Built(p, 7);
    uint32_t seq = 0, version = 0;
    ASSERT_TRUE(Valid(c.data(), seq, version));
    EXPECT_EQ(seq, 7u);
    EXPECT_EQ(version, kFormatVersion);
    Preset out;
    EXPECT_EQ(Decode(c.data(), out), Status::kStored);
    ASSERT_EQ(out.nameLen, p.nameLen);
    EXPECT_EQ(std::memcmp(out.name, p.name, p.nameLen), 0);
    for (uint8_t id = 0; id < kParamCount; ++id) {
        if (!IsPresetParam(id)) continue;
        EXPECT_TRUE(out.values.has[id]) << kParams[id].name;
        EXPECT_EQ(out.values.value[id], r.s.Value(id)) << kParams[id].name;
    }
    for (uint8_t id : {kPreset, kPresetGlide, kBypass, kDelaySos}) EXPECT_FALSE(out.values.has[id]) << kParams[id].name;
    EXPECT_EQ(out.values.value[kDelayTime], 777.0f);
}

TEST(Preset, FlippedPayloadByteIsInvalid) {
    Preset p;
    std::vector<uint8_t> c = Built(p, 1);
    c[kHeaderBytes + 200] ^= 0x01;
    uint32_t seq = 0, version = 0;
    EXPECT_FALSE(Valid(c.data(), seq, version));
}

TEST(Preset, NewestPicksHigherSeqOrOnlyValid) {
    Preset p;
    const std::vector<uint8_t> a = Built(p, 3), b = Built(p, 4), erased(kSlotBytes, 0xFF);
    uint32_t seq = 0, version = 0;
    EXPECT_EQ(Newest(a.data(), b.data(), seq, version), 1);
    EXPECT_EQ(seq, 4u);
    EXPECT_EQ(Newest(b.data(), a.data(), seq, version), 0);
    EXPECT_EQ(seq, 4u);
    EXPECT_EQ(Newest(erased.data(), a.data(), seq, version), 1);
    EXPECT_EQ(seq, 3u);
    EXPECT_EQ(Newest(a.data(), erased.data(), seq, version), 0);
    EXPECT_EQ(Newest(erased.data(), erased.data(), seq, version), -1);
}

TEST(Preset, UnknownVersionIsUnreadable) {
    Preset p;
    std::vector<uint8_t> c = Built(p, 1);
    btsave::PutLe32(c.data() + 4, 2);
    uint32_t seq = 0, version = 0;
    ASSERT_TRUE(Valid(c.data(), seq, version));
    EXPECT_EQ(version, 2u);
    Preset out;
    EXPECT_EQ(Decode(c.data(), out), Status::kUnreadable);
}

TEST(Preset, ValidName) {
    EXPECT_FALSE(NameOk(std::string(25, 'a')));
    EXPECT_TRUE(NameOk(std::string(24, 'a')));
    EXPECT_FALSE(NameOk("\x01"));
    EXPECT_FALSE(NameOk("\x7F"));
    EXPECT_FALSE(NameOk("\xC0\x80"));
    EXPECT_FALSE(NameOk("\xE2\x98"));
    std::string snowmen, smileys;
    for (int i = 0; i < 24; ++i) {
        snowmen += "☃";
        smileys += "😀";
    }
    EXPECT_EQ(snowmen.size(), 72u);
    EXPECT_EQ(smileys.size(), 96u);
    EXPECT_TRUE(NameOk(snowmen));
    EXPECT_TRUE(NameOk(smileys));
    EXPECT_FALSE(NameOk(snowmen + "☃"));
    EXPECT_TRUE(NameOk(""));
}

TEST(Preset, ApplyWritesLinkSourceBeforeTarget) {
    Rig r;
    Preset p;
    Capture(r.s, p);
    p.values.value[kHallSpace] = 80.0f;
    p.values.value[kHallRtMid] = 1.0f;
    Apply(r.s, p.values, r.knobs);
    EXPECT_EQ(r.s.Value(kHallSpace), 80.0f);
    EXPECT_EQ(r.s.Value(kHallRtMid), 1.0f);
}

TEST(Preset, ApplyMissingParamRecallsDefaultHeld) {
    Rig r;
    EXPECT_NE(r.s.Value(kDelayTime), 350.0f);  // knob 4 at noon: 309 ms
    Preset p;
    Capture(r.s, p);
    p.values.has[kDelayTime] = false;
    Apply(r.s, p.values, r.knobs);
    EXPECT_EQ(r.s.Value(kDelayTime), 350.0f);
    r.knobs[3] = 0.52f;
    EXPECT_EQ(r.Update(), 0);
    EXPECT_EQ(r.s.Value(kDelayTime), 350.0f);
}

TEST(Preset, GlideMovesContinuousAndSwitchesEnums) {
    Rig r;
    ASSERT_EQ(r.s.Value(kDelayMix), 50.0f);
    Preset p;
    Capture(r.s, p);
    p.values.value[kDelayMix] = 100.0f;
    p.values.value[kDelayType] = 2.0f;
    Glide g;
    g.Recall(r.s, p.values, r.knobs, 1000, 1000.0f);
    EXPECT_TRUE(g.Active());
    EXPECT_EQ(r.s.Value(kDelayType), 2.0f);
    EXPECT_EQ(r.s.Value(kDelayMix), 50.0f);
    g.Step(r.s, 1500);
    EXPECT_FLOAT_EQ(r.s.Value(kDelayMix), 75.0f);
    g.Step(r.s, 2000);
    EXPECT_EQ(r.s.Value(kDelayMix), 100.0f);
    EXPECT_FALSE(g.Active());
}

TEST(Preset, GlideDropsParamWrittenElsewhere) {
    Rig r;
    Preset p;
    Capture(r.s, p);
    p.values.value[kDelayMix] = 100.0f;
    Glide g;
    g.Recall(r.s, p.values, r.knobs, 0, 1000.0f);
    r.s.SetFromMidi(kDelayMix, 10.0f, r.knobs);
    g.Step(r.s, 1000);
    EXPECT_EQ(r.s.Value(kDelayMix), 10.0f);
}

TEST(Preset, NoGlideAppliesAtOnce) {
    Rig r;
    Preset p;
    Capture(r.s, p);
    p.values.value[kDelayMix] = 100.0f;
    Glide g;
    g.Recall(r.s, p.values, r.knobs, 0, 0.0f);
    EXPECT_FALSE(g.Active());
    EXPECT_EQ(r.s.Value(kDelayMix), 100.0f);
}
