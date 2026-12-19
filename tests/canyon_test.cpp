// The Canyon reverb: FEEDBACK sets the decay, the decay stays bounded at every corner of the
// loop and sweep parameters, the stereo pair is decorrelated (the fold gain), MIX 0 passes the trimmed input,
// the sweep walks its range at the speed RATE x MASTER RATE sets, canyon_space (knob 3) lengthens the decay, and
// DELAY GLIDING turned on mid-cross-fade keeps the new base.
#include "dsp/canyon.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using CanyonRig = ReverbRig<btdsp::Canyon>;

}  // namespace

TEST(Canyon, FeedbackSetsDecay) {
    double last = 0.0;
    for (float fb : {50.0f, 75.0f, 90.0f, 100.0f}) {
        SCOPED_TRACE(fb);
        CanyonRig r;
        r.Set(btparam::kCanyonFeedback, fb);
        const double m = Rt60(r.Render(Impulse(Samples(10.0, kReverbFs), 0.5f)), 1000.0f, kReverbFs);
        EXPECT_GT(m, last);
        last = m;
    }
}

TEST(Canyon, DecayStableAtEveryCorner) {
    using namespace btparam;
    const uint8_t ids[] = {kCanyonFeedback,    kCanyonFeedbackInvert, kCanyonMasterDelay, kCanyonMasterRate,
                           kCanyonMasterDepth, kCanyonDelay1,         kCanyonRate1,       kCanyonDepth1};
    // MASTER DELAY 0 puts every line at one sample: with no damping in the loop (as on the reference), those corners at
    // FEEDBACK 100 % inverted ring with the burst and peak at 4.12.
    ExpectDecayStableAtCorners<btdsp::Canyon>(ids, 5.0f);
}

// Justifies kReverbFold = 1/sqrt(2): decorrelated L and R add in power.
TEST(Canyon, StereoIsDecorrelated) { EXPECT_LT(StereoCorrelation<btdsp::Canyon>(), 0.5); }

TEST(Canyon, MixZeroPassesTrimmedInput) {
    CanyonRig r;
    r.Set(btparam::kCanyonMix, 0.0f);
    r.Set(btparam::kCanyonInTrim, -6.0f);
    const std::vector<float> in = Noise(Samples(0.5, kReverbFs), 0.5f, 11);
    const std::vector<float> y = r.Render(in);
    const float g = std::pow(10.0f, -6.0f / 20.0f);
    float err = 0.0f;
    for (size_t i = 0; i < in.size(); ++i) err = std::max(err, std::fabs(y[i] - g * in[i]));
    EXPECT_LE(err, 1e-5f);
}

// The sweep: with FEEDBACK 0, L is line 2 alone, so on a ramp input (which linear interpolation reads exactly) L gives
// the line's read distance. It stays within base + [0, range], wanders over most of the range, and moves at
// kCanyonSlope x RATE x MASTER RATE between turns.
TEST(Canyon, SweepWalksRangeAtRateSpeed) {
    using namespace btparam;
    CanyonRig r;
    r.Set(kCanyonFeedback, 0.0f);
    r.Set(kCanyonMasterDelay, 100.0f);
    r.Set(kCanyonDelay2, 100.0f);
    r.Set(kCanyonMasterDepth, 100.0f);
    r.Set(kCanyonDepth2, 40.0f);
    r.Set(kCanyonMasterRate, 50.0f);
    r.Set(kCanyonRate2, 50.0f);
    const float c = 1.0f / 1024.0f, base = 0.1f * kReverbFs, range = 0.04f * kReverbFs;
    const float speed = btdsp::kCanyonSlope * 50.0f * 50.0f;
    const size_t n = Samples(5.0, kReverbFs);
    std::vector<float> in(n), l, rr;
    for (size_t i = 0; i < n; ++i) in[i] = float(i) * c;
    r.Render(in, l, rr);
    const size_t from = size_t(base + range) + 16;
    std::vector<float> d(n - from), slopes;
    for (size_t i = from; i < n; ++i) d[i - from] = float(i) - l[i] / (c * btdsp::kCanyonOutGain);
    for (size_t i = 64; i < d.size(); i += 64) slopes.push_back(std::fabs(d[i] - d[i - 64]) / 64.0f);
    const auto [lo, hi] = std::minmax_element(d.begin(), d.end());
    EXPECT_GE(*lo, base - 1.0f);
    EXPECT_LE(*hi, base + range + 1.0f);
    EXPECT_GT(*hi - *lo, 0.8f * range);
    std::nth_element(slopes.begin(), slopes.begin() + slopes.size() / 2, slopes.end());
    EXPECT_NEAR(slopes[slopes.size() / 2], speed, 0.02f * speed);
    EXPECT_LE(*std::max_element(slopes.begin(), slopes.end()), 1.02f * speed);
}

// Knob 3: each canyon_space target at its law's value; RT60 rises with space.
TEST(Canyon, SpaceLengthensDecay) {
    using namespace btparam;
    double last = 0.0;
    for (float space : {0.0f, 50.0f, 100.0f}) {
        SCOPED_TRACE(space);
        CanyonRig r;
        SetSpace(r, kCanyonSpace, space);
        const double m = Rt60(r.Render(Impulse(Samples(8.0, kReverbFs), 0.5f)), 1000.0f, kReverbFs);
        EXPECT_GT(m, last);
        last = m;
    }
}

// DELAY GLIDING turned on during a base cross-fade continues from the new base once the fade ends: the output then
// matches turning it on after the fade.
TEST(Canyon, GlidingOnDuringBaseFadeMatchesAfter) {
    const size_t change = Samples(1.0, kReverbFs), end = change + 2048 + Samples(0.5, kReverbFs);
    const std::vector<float> in = Sine(end, 220.0f, 0.25f, kReverbFs);
    const auto render = [&](size_t glideAt) {
        CanyonRig r;
        r.Set(btparam::kCanyonDelayGliding, 0.0f);
        std::vector<float> l(end), rr(end), y(end);
        for (size_t i = 0; i < end; i += kBlock) {
            if (i == change) r.Set(btparam::kCanyonMasterDelay, 25.0f);  // default 75: a base jump, so a fade
            if (i == glideAt) r.Set(btparam::kCanyonDelayGliding, 1.0f);
            r.Process(in.data() + i, l.data() + i, rr.data() + i, std::min(kBlock, end - i));
        }
        for (size_t i = 0; i < end; ++i) y[i] = btdsp::kReverbFold * (l[i] + rr[i]);
        return y;
    };
    const std::vector<float> mid = render(change + 256), after = render(change + 2048);
    const size_t from = change + 2048 + kBlock;
    EXPECT_EQ(std::memcmp(mid.data() + from, after.data() + from, (end - from) * sizeof(float)), 0);
}
