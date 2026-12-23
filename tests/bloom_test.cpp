// Bloom (dsp/bloom.h) against the reference's own measurements of its bloom program: the swell peaks near the loop
// time and scales with SIZE, the defaults decay like the reference per band, bloom_decay sets the RT, the predelay
// moves the onset by its 64 ms (the second bloom program), the pair is decorrelated, the wet level matches the input,
// every corner decays, and Space grows both the swell and the decay. A SIZE glide settles on whole samples, never
// clicks and, however it is re-aimed, keeps every read in its line.
#include "dsp/bloom.h"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using BloomRig = ReverbRig<btdsp::Bloom>;

double PeakS(BloomRig& r, double seconds = 1.5) {
    return double(EnvelopePeak(r.Render(Impulse(Samples(seconds, kReverbFs), 0.5f)), kReverbFs)) / kReverbFs;
}

}  // namespace

TEST(Bloom, SwellPeaksAtLoopDelay) {
    BloomRig r;
    const double t = PeakS(r);
    EXPECT_GE(t, 0.38);
    EXPECT_LE(t, 0.47);
}

TEST(Bloom, SizeScalesSwell) {
    BloomRig r0;
    const double t0 = PeakS(r0);
    for (float size : {50.0f, 200.0f}) {
        SCOPED_TRACE(size);
        BloomRig r;
        r.Set(btparam::kBloomSize, size);
        EXPECT_NEAR(PeakS(r, 2.5) / t0, size / 100.0f, 0.12 * size / 100.0f);
    }
}

TEST(Bloom, DefaultsDecayLikeReference) {
    BloomRig r;
    const std::vector<float> y = r.Render(Impulse(Samples(10.0, kReverbFs), 0.5f));
    const struct {
        float hz;
        double rt;
    } bands[] = {{500.0f, 11.4}, {1000.0f, 10.8}, {2000.0f, 8.5}, {4000.0f, 5.5}};
    for (const auto& b : bands) {
        SCOPED_TRACE(b.hz);
        const double m = Rt60(y, b.hz, kReverbFs);
        EXPECT_NEAR(m / b.rt, 1.0, 0.2) << "measured " << m;
    }
}

TEST(Bloom, DecaySetsRt60) {
    double last = 0.0;
    for (float rt : {2.0f, 5.0f, 10.4f}) {
        SCOPED_TRACE(rt);
        BloomRig r;
        r.Set(btparam::kBloomDecay, rt);
        const double m = Rt60(r.Render(Impulse(Samples(1.5 * rt + 1.5, kReverbFs), 0.5f)), 250.0f, kReverbFs);
        EXPECT_GT(m, last);
        EXPECT_GE(m / rt, 0.9) << "measured " << m;
        EXPECT_LE(m / rt, 1.45) << "measured " << m;
        last = m;
    }
}

TEST(Bloom, PredelayDelaysOnset) {
    const std::vector<float> in = Impulse(Samples(0.2, kReverbFs), 0.5f);
    BloomRig r0, r64;
    r64.Set(btparam::kBloomPredelay, 64.0f);
    const long d = long(Onset(r64.Render(in), 1e-6f)) - long(Onset(r0.Render(in), 1e-6f));
    EXPECT_NEAR(d, 3072, 2);
}

TEST(Bloom, StereoIsDecorrelated) { EXPECT_LT(StereoCorrelation<btdsp::Bloom>(), 0.5); }

TEST(Bloom, WetLevelMatchesInputAtDefaults) {
    BloomRig r;
    const std::vector<float> in = Noise(Samples(6.0, kReverbFs), 0.1f, 3);
    const std::vector<float> y = r.Render(in);
    const size_t a = Samples(4.0, kReverbFs), b = Samples(6.0, kReverbFs);
    EXPECT_NEAR(20.0 * std::log10(Rms(y, a, b) / Rms(in, a, b)), 0.0, 0.5);
}

TEST(Bloom, DecayStableAtEveryCorner) {
    constexpr uint8_t kIds[] = {btparam::kBloomDecay, btparam::kBloomSize, btparam::kBloomDamping,
                                btparam::kBloomBandwidth};
    ExpectDecayStableAtCorners<btdsp::Bloom>(kIds);
}

TEST(Bloom, SpaceGrowsSwellAndDecay) {
    double lastPeak = 0.0, lastRt = 0.0;
    for (float n : {0.0f, 50.0f, 100.0f}) {
        SCOPED_TRACE(n);
        BloomRig r;
        SetSpace(r, btparam::kBloomSpace, n);
        const std::vector<float> y = r.Render(Impulse(Samples(n < 75.0f ? 12.0 : 30.0, kReverbFs), 0.5f));
        const double peak = double(EnvelopePeak(y, kReverbFs)) / kReverbFs, rt = Rt60(y, 250.0f, kReverbFs);
        EXPECT_GT(peak, lastPeak);
        EXPECT_GT(rt, lastRt);
        lastPeak = peak;
        lastRt = rt;
    }
}

// A SIZE glide ends with every read on its whole sample: once the tail has died, an impulse after gliding from 100 % to
// 70 % is the one at 70 % from the start, within the last bits of the loop gain, whose ramp stops a rounding short of
// its target.
TEST(Bloom, SizeGlideSettlesOnExactReads) {
    const auto rig = [](BloomRig& r, float size) {
        r.Set(btparam::kBloomDecay, 0.5f);
        r.Set(btparam::kBloomSize, size);
    };
    const std::vector<float> in = Impulse(Samples(1.0, kReverbFs), 0.5f);
    BloomRig fresh;
    rig(fresh, 70.0f);
    const std::vector<float> want = fresh.Render(in);
    BloomRig glided;
    rig(glided, 100.0f);
    glided.Render(Impulse(Samples(0.1, kReverbFs), 0.5f));
    glided.Set(btparam::kBloomSize, 70.0f);
    glided.Render(std::vector<float>(Samples(14.0, kReverbFs) / kBlock * kBlock, 0.0f));
    EXPECT_LE(MaxAbsDiff(glided.Render(in), want, 0, want.size()), 1e-8f);
}

// SIZE's glide for the checks of test_util.h.
const SizeLaw kSizeLaw = {btparam::kBloomSize, btparam::kBloomDecay, btparam::kBloomSpace,
                          [](float v) { return v / 100.0f; }, [](float s) { return 100.0f * s; },
                          float(btdsp::kBloomLen[btdsp::kBloomLoop0 + btdsp::kBloomLoopLines - 1])};

TEST(Bloom, SizeRetargetMidGlideStaysInRange) { ExpectSizeRetargetInRange<btdsp::Bloom>(kSizeLaw); }

TEST(Bloom, SpaceRockingStaysInRange) {
    ExpectSpaceRockingInRange<btdsp::Bloom>(kSizeLaw, 127, 40);
    ExpectSpaceRockingInRange<btdsp::Bloom>(kSizeLaw, 4095, 48);
}

TEST(Bloom, RandomSizesStayInRange) { ExpectRandomSizesInRange<btdsp::Bloom>(kSizeLaw, 8); }

TEST(Bloom, SizeMovesDoNotClick) { ExpectSizeMovesDoNotClick<btdsp::Bloom>(kSizeLaw); }
