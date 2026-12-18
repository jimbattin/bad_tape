// Massive (dsp/massive.h): each unit alone reaches the output at the reference's onset and decays at its RT60, the
// decay macro follows the reference's law, the predelay offset moves every unit, the levels mute, the wet level
// matches the input at the defaults and the decay stays bounded at every corner of the macros. Expected numbers: the
// decompiled networks at the reference's rate (onsets in reference frames x 43/32 at 48 kHz, RT60s). Both outputs
// carry the fold (Massive's own half-band pair), so there is no stereo pair to decorrelate.
#include "dsp/massive.h"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using MassiveRig = ReverbRig<btdsp::Massive>;

constexpr uint8_t kLevels[4] = {btparam::kMassiveLevelA, btparam::kMassiveLevelB, btparam::kMassiveLevelC,
                                btparam::kMassiveLevelD};

// Unit u alone: the other three levels off.
void Solo(MassiveRig& r, int u) {
    for (int j = 0; j < 4; ++j)
        if (j != u) r.Set(kLevels[j], -40.0f);
}

// An onset at the reference's, later by up to the inner half-band pair's latency (60 samples at 48 kHz).
void ExpectOnset(const std::vector<float>& y, long expected) {
    const long at = long(Onset(y, 1e-6f));
    EXPECT_GE(at, expected);
    EXPECT_LE(at, expected + 60);
}

}  // namespace

TEST(Massive, UnitsArriveAtReferenceTimes) {
    constexpr long kOnset[4] = {6638, 5605, 1148, 3};  // 4940, 4172, 855 and 3 frames x 43/32
    for (int u = 0; u < 4; ++u) {
        SCOPED_TRACE(u);
        MassiveRig r;
        Solo(r, u);
        ExpectOnset(r.Render(Impulse(Samples(0.3, kReverbFs), 0.5f)), kOnset[u]);
    }
}

TEST(Massive, UnitsDecayLikeReference) {
    constexpr float kHz[3] = {500.0f, 1000.0f, 2000.0f};
    constexpr double kRt[4][3] = {{4.50, 4.43, 4.13}, {3.60, 3.60, 3.48}, {0.68, 0.63, 0.58}, {0.46, 0.44, 0.37}};
    for (int u = 0; u < 4; ++u) {
        MassiveRig r;
        Solo(r, u);
        const std::vector<float> y = r.Render(Impulse(Samples(1.2 * kRt[u][0] + 1.0, kReverbFs), 0.5f));
        for (int k = 0; k < 3; ++k) {
            SCOPED_TRACE(testing::Message() << "unit " << u << " at " << kHz[k] << " Hz");
            const double m = Rt60(y, kHz[k], kReverbFs);
            EXPECT_NEAR(m / kRt[u][k], 1.0, 0.15) << "measured " << m;
        }
    }
}

// A alone: +20 steps (idx 103) lengthens the 1 kHz RT60 to 7.8 s, -20 (idx 63) shortens it to 3.06 s.
TEST(Massive, DecayStepsFollowTheReferenceLaw) {
    for (const auto& c : {std::pair<float, double>{20.0f, 7.8}, {-20.0f, 3.06}}) {
        SCOPED_TRACE(c.first);
        MassiveRig r;
        Solo(r, 0);
        r.Set(btparam::kMassiveDecay, c.first);
        const std::vector<float> y = r.Render(Impulse(Samples(1.2 * c.second + 1.0, kReverbFs), 0.5f));
        const double m = Rt60(y, 1000.0f, kReverbFs);
        EXPECT_NEAR(m / c.second, 1.0, 0.15) << "measured " << m;
    }
}

// +100 ms: 3550 frames, 4770 samples later for every unit (A at its stored 139 ms, D at 0).
TEST(Massive, PredelayOffsetsEveryUnit) {
    for (const auto& c : {std::pair<int, long>{0, 6638}, {3, 3}}) {
        SCOPED_TRACE(c.first);
        MassiveRig r;
        Solo(r, c.first);
        r.Set(btparam::kMassivePredelay, 100.0f);
        ExpectOnset(r.Render(Impulse(Samples(0.4, kReverbFs), 0.5f)), c.second + 4770);
    }
}

TEST(Massive, LevelsOffAreSilent) {
    MassiveRig r;
    for (uint8_t id : kLevels) r.Set(id, -40.0f);
    std::vector<float> l, rr;
    r.Render(Noise(Samples(0.5, kReverbFs), 0.5f, 3), l, rr);
    for (size_t i = 0; i < l.size(); ++i) {
        ASSERT_EQ(l[i], 0.0f) << i;
        ASSERT_EQ(rr[i], 0.0f) << i;
    }
}

// The levels turned off while it runs: the smoothers stall just above -40 dB, which must still mute.
TEST(Massive, LevelsTurnedOffWhileRunningMute) {
    MassiveRig r;
    std::vector<float> l, rr;
    r.Render(Noise(Samples(0.5, kReverbFs), 0.5f, 3), l, rr);
    for (uint8_t id : kLevels) r.Set(id, -40.0f);
    r.Render(Noise(Samples(1.0, kReverbFs), 0.5f, 4), l, rr);
    for (size_t i = l.size() / 2; i < l.size(); ++i) {
        ASSERT_EQ(l[i], 0.0f) << i;
        ASSERT_EQ(rr[i], 0.0f) << i;
    }
}

// kMassiveOutGain: the fold's RMS equals the input's on noise at the defaults.
TEST(Massive, WetLevelMatchesInputAtDefaults) {
    MassiveRig r;
    const std::vector<float> in = Noise(Samples(3.0, kReverbFs), 0.1f, 5);
    const std::vector<float> y = r.Render(in);
    const size_t from = Samples(1.5, kReverbFs), to = Samples(3.0, kReverbFs);
    EXPECT_NEAR(20.0 * std::log10(Rms(y, from, to) / Rms(in, from, to)), 0.0, 0.5);
}

TEST(Massive, DecayStableAtEveryCorner) {
    constexpr uint8_t kIds[] = {btparam::kMassiveDecay, btparam::kMassiveHfDamping, btparam::kMassiveHfBandwidth,
                                btparam::kMassiveDetune};
    ExpectDecayStableAtCorners<btdsp::Massive>(kIds);
}
