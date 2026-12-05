// The reverb gate (dsp/gate.h) through btdsp::Engine: a gate that is off, set for another algorithm, or open leaves
// the output bit-identical; after the input stops the wet stays bit-exact for the hold, then closes to exact silence
// over the release; a quiet input never opens it; reverb_gate_sync replaces the ms hold with sixteenths of the MIDI
// clock's beat once a clock has been measured.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using namespace btparam;

float MaxAbs(const std::vector<float>& y, size_t from, size_t to) {
    float m = 0.0f;
    for (size_t i = from; i < to; ++i) m = std::max(m, std::fabs(y[i]));
    return m;
}

bool BitIdentical(const std::vector<float>& a, const std::vector<float>& b, size_t from = 0, size_t to = 0) {
    if (a.size() != b.size()) return false;
    if (to == 0) to = a.size();
    return std::memcmp(a.data() + from, b.data() + from, (to - from) * sizeof(float)) == 0;
}

// The reverb's wet alone (no delay, reverb mix 100 %), the Hall; OUT R the reverb's 100 % wet.
struct GateRig : EngineRig {
    GateRig() {
        Set(kDelayMix, 0.0f);
        Set(kReverbMix, 100.0f);
        Set(kOutR, 1.0f);
    }
};

// OUT L and OUT R of in through a GateRig with the extra settings and the clock's beat (ms, 0 none).
struct Out {
    std::vector<float> l, r;
};
Out Through(const std::vector<float>& in, std::initializer_list<std::pair<uint8_t, float>> extra, float beatMs = 0.0f) {
    GateRig g;
    for (const auto& [id, v] : extra) g.Set(id, v);
    g.e.SetClockBeatMs(beatMs);
    Out o;
    o.l = g.Render(in, o.r);
    return o;
}

// 0.2 s of a 220 Hz sine at kAmp, then silence to 0.8 s.
std::vector<float> Closing() {
    std::vector<float> in = Sine(Samples(0.2), 220.0f, kAmp);
    in.resize(Samples(0.8), 0.0f);
    return in;
}

}  // namespace

TEST(Gate, OtherAlgorithmsGatesAreBitIdentical) {
    const std::vector<float> in = Sine(Samples(1.0), 220.0f, kAmp);
    const Out ref = Through(in, {});
    const Out y = Through(in, {{kPlateGate, 1.0f}, {kCanyonGate, 1.0f}});
    EXPECT_TRUE(BitIdentical(y.l, ref.l));
    EXPECT_TRUE(BitIdentical(y.r, ref.r));
}

TEST(Gate, OpenIsBitIdentical) {
    const std::vector<float> in = Sine(Samples(1.0), 220.0f, kAmp);
    const Out ref = Through(in, {});
    const Out y = Through(in, {{kHallGate, 1.0f}});
    EXPECT_TRUE(BitIdentical(y.l, ref.l, Samples(0.01)));
    EXPECT_TRUE(BitIdentical(y.r, ref.r, Samples(0.01)));
}

TEST(Gate, ClosesAfterHoldAndRelease) {
    const std::vector<float> in = Closing();
    const Out ref = Through(in, {});
    const Out y = Through(in, {{kHallGate, 1.0f}, {kReverbGateHold, 100.0f}, {kReverbGateRelease, 5.0f}});
    EXPECT_TRUE(BitIdentical(y.l, ref.l, Samples(0.01), Samples(0.29)));
    EXPECT_GT(MaxAbs(ref.l, Samples(0.31), Samples(0.8)), 1e-3f);
    EXPECT_EQ(MaxAbs(y.l, Samples(0.31), Samples(0.8)), 0.0f);
    EXPECT_EQ(MaxAbs(y.r, Samples(0.31), Samples(0.8)), 0.0f);
}

TEST(Gate, HoldSetsTheLength) {
    const std::vector<float> in = Closing();
    const Out ref = Through(in, {});
    const Out y = Through(in, {{kHallGate, 1.0f}, {kReverbGateHold, 300.0f}, {kReverbGateRelease, 5.0f}});
    EXPECT_TRUE(BitIdentical(y.l, ref.l, Samples(0.01), Samples(0.49)));
    EXPECT_EQ(MaxAbs(y.l, Samples(0.51), Samples(0.8)), 0.0f);
    EXPECT_EQ(MaxAbs(y.r, Samples(0.51), Samples(0.8)), 0.0f);
}

TEST(Gate, QuietInputNeverOpens) {
    const std::vector<float> in = Sine(Samples(1.0), 220.0f, 0.005f);  // -46 dBFS, below -40
    const Out ref = Through(in, {});
    const Out y = Through(in, {{kHallGate, 1.0f}});
    EXPECT_GT(MaxAbs(ref.l, 0, in.size()), 1e-5f);
    EXPECT_EQ(MaxAbs(y.l, 0, in.size()), 0.0f);
    EXPECT_EQ(MaxAbs(y.r, 0, in.size()), 0.0f);
}

TEST(Gate, ClockSyncHoldsSixteenths) {
    const std::vector<float> in = Closing();
    // Eight sixteenths of a 50 ms beat (100 ms) override the 300 ms hold.
    const Out synced = Through(in, {{kHallGate, 1.0f}, {kReverbGateSync, 8.0f}, {kReverbGateHold, 300.0f}}, 50.0f);
    const Out ms100 = Through(in, {{kHallGate, 1.0f}, {kReverbGateHold, 100.0f}});
    EXPECT_TRUE(BitIdentical(synced.l, ms100.l));
    EXPECT_TRUE(BitIdentical(synced.r, ms100.r));
    // No clock measured: the ms hold.
    const Out noClock = Through(in, {{kHallGate, 1.0f}, {kReverbGateSync, 8.0f}, {kReverbGateHold, 300.0f}});
    const Out ms300 = Through(in, {{kHallGate, 1.0f}, {kReverbGateHold, 300.0f}});
    EXPECT_TRUE(BitIdentical(noClock.l, ms300.l));
    EXPECT_TRUE(BitIdentical(noClock.r, ms300.r));
    EXPECT_FALSE(BitIdentical(ms100.l, ms300.l));
}
