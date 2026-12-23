// The RMX reverb (dsp/rmx.h): rmx_decay tracks the measured RT60 at any size, the decay stays bounded at every corner
// of the loop parameters (with and without grit), the stereo pair is decorrelated (the fold gain), the impulse reaches
// each output on the reference's onsets, the predelay moves them, grit adds only quantisation noise, and a SIZE change
// glides without clearing the tail or clicking and, however it is re-aimed, keeps every read in its line.
#include "dsp/rmx.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using RmxRig = ReverbRig<btdsp::Rmx>;

// The decay's corners: grit off (its limit cycles make "late <= early" a coin toss at the short corners: GritStays...).
constexpr uint8_t kCornerIds[] = {btparam::kRmxDecay, btparam::kRmxHi, btparam::kRmxLo, btparam::kRmxSize};

}  // namespace

TEST(Rmx, DecayTracksMeasuredRt60) {
    for (float rt : {1.0f, 3.28f, 10.0f}) {
        SCOPED_TRACE(rt);
        RmxRig r;
        r.Set(btparam::kRmxDecay, rt);
        const std::vector<float> y = r.Render(Impulse(Samples(1.2 * rt + 1.0, kReverbFs), 0.5f));
        const double m = Rt60(y, 1000.0f, kReverbFs);
        EXPECT_NEAR(m / rt, 1.0, 0.15) << "measured " << m;
    }
}

TEST(Rmx, SizeKeepsTheDecay) {
    for (float size : {50.0f, 200.0f}) {
        SCOPED_TRACE(size);
        RmxRig r;
        r.Set(btparam::kRmxDecay, 3.28f);
        r.Set(btparam::kRmxSize, size);
        const std::vector<float> y = r.Render(Impulse(Samples(1.2 * 3.28 + 1.0, kReverbFs), 0.5f));
        const double m = Rt60(y, 1000.0f, kReverbFs);
        EXPECT_NEAR(m / 3.28, 1.0, 0.2) << "measured " << m;
    }
}

TEST(Rmx, DecayStableAtEveryCorner) { ExpectDecayStableAtCorners<btdsp::Rmx>(kCornerIds); }

// With grit the floor arithmetic holds a 63/64 loop's tail at about 64 LSB of the 16-bit word (2e-3 of full scale)
// instead of decaying to 0; it must never grow past that.
TEST(Rmx, GritStaysBoundedAtEveryCorner) {
    using btparam::kParams;
    std::vector<float> in = Noise(Samples(3.0, kReverbFs), 0.5f, 7);
    std::fill(in.begin() + Samples(0.05, kReverbFs), in.end(), 0.0f);
    constexpr size_t kN = std::size(kCornerIds);
    for (unsigned corner = 0; corner < (1u << kN); ++corner) {
        SCOPED_TRACE(corner);
        RmxRig r;
        r.Set(btparam::kRmxGrit, 1.0f);
        for (size_t b = 0; b < kN; ++b) {
            const uint8_t id = kCornerIds[b];
            r.Set(id, (corner >> b) & 1 ? kParams[id].max : kParams[id].min);
        }
        std::vector<float> l, rr, e(in.size());
        r.Render(in, l, rr);
        float peak = 0.0f;
        size_t bad = 0;
        for (size_t i = 0; i < in.size(); ++i) {
            bad += !std::isfinite(l[i]) || !std::isfinite(rr[i]);
            peak = std::max({peak, std::fabs(l[i]), std::fabs(rr[i])});
            e[i] = std::sqrt(0.5f * (l[i] * l[i] + rr[i] * rr[i]));
        }
        EXPECT_EQ(bad, 0u);
        EXPECT_LE(peak, 4.0f);
        EXPECT_LE(Rms(e, Samples(2.5, kReverbFs), Samples(3.0, kReverbFs)),
                  Rms(e, Samples(0.5, kReverbFs), Samples(1.0, kReverbFs)) + 2e-3);
    }
}

// Justifies kReverbFold = 1/sqrt(2): decorrelated L and R add in power.
TEST(Rmx, StereoIsDecorrelated) { EXPECT_LT(StereoCorrelation<btdsp::Rmx>(), 0.5); }

// The decompiled network at the factory settings (rmx_decay at row 36's knot: its coefficients exactly): an impulse
// reaches R through A1-A4o and the 80-sample output tap (48 + 48 + 4 one-sample hops + 96), L through the 841-sample
// tap, at the reference's 4.08 ms and 23.1 ms, at the first sample's level.
TEST(Rmx, ReferenceOnsets) {
    RmxRig r;
    r.Set(btparam::kRmxDecay, btdsp::kRmxKnots[11].rt);
    std::vector<float> l, rr;
    r.Render(Impulse(Samples(0.05, kReverbFs), 1.0f), l, rr);
    ASSERT_EQ(Onset(rr), 196u);
    ASSERT_EQ(Onset(l), 1109u);
    EXPECT_NEAR(rr[196] / btdsp::kRmxOutGain, 0.0243101f, 1e-4f);
    EXPECT_NEAR(l[1109] / btdsp::kRmxOutGain, 0.0243101f, 1e-4f);
}

TEST(Rmx, PredelayShiftsTheOnset) {
    RmxRig r;
    r.Set(btparam::kRmxPredelay, 100.0f);
    std::vector<float> l, rr;
    r.Render(Impulse(Samples(0.15, kReverbFs), 1.0f), l, rr);
    EXPECT_EQ(Onset(rr), 196u + 4800u);
}

TEST(Rmx, GritAddsOnlyQuantisationNoise) {
    std::vector<float> in = Noise(Samples(1.0, kReverbFs), 0.25f, 5);
    std::fill(in.begin() + Samples(0.5, kReverbFs), in.end(), 0.0f);
    const auto render = [&in](float grit) {
        RmxRig r;
        r.Set(btparam::kRmxGrit, grit);
        return r.Render(in);
    };
    const std::vector<float> clean = render(0.0f), grit = render(1.0f);
    std::vector<float> d(clean.size());
    for (size_t i = 0; i < d.size(); ++i) d[i] = grit[i] - clean[i];
    const size_t to = Samples(0.5, kReverbFs);
    const double ref = Rms(clean, 0, to), diff = Rms(d, 0, to);
    EXPECT_LT(diff, 1e-2 * ref);
    EXPECT_GT(diff, 1e-5 * ref);
}

// A SIZE glide that comes to rest settles every read on its whole sample: an impulse after gliding 140 -> 70 % (and
// the tail dying out) answers bit for bit as one at 70 % from the start.
TEST(Rmx, SizeGlideSettlesOnExactReads) {
    const auto rig = [](RmxRig& r, float size) {
        r.Set(btparam::kRmxDecay, 0.5f);
        r.Set(btparam::kRmxSize, size);
    };
    const std::vector<float> in = Impulse(Samples(1.0, kReverbFs), 0.5f);
    RmxRig fresh;
    rig(fresh, 70.0f);
    const std::vector<float> want = fresh.Render(in);
    RmxRig glided;
    rig(glided, 140.0f);
    glided.Render(Impulse(Samples(0.1, kReverbFs), 0.5f));
    glided.Set(btparam::kRmxSize, 70.0f);
    glided.Render(std::vector<float>(Samples(12.0, kReverbFs) / kBlock * kBlock, 0.0f));
    EXPECT_EQ(glided.Render(in), want);
}

TEST(Rmx, SizeGlidesKeepingTheTail) {
    RmxRig r;
    r.Set(btparam::kRmxSize, 50.0f);
    const std::vector<float> in = Impulse(Samples(1.0, kReverbFs), 0.5f);
    std::vector<float> y(in.size());
    const size_t half = Samples(0.5, kReverbFs);
    std::vector<float> l(in.size()), rr(in.size());
    for (size_t i = 0; i < in.size(); i += kBlock) {
        if (i == half) r.Set(btparam::kRmxSize, 200.0f);
        r.Process(in.data() + i, l.data() + i, rr.data() + i, std::min(kBlock, in.size() - i));
    }
    for (size_t i = 0; i < y.size(); ++i) y[i] = btdsp::kReverbFold * (l[i] + rr[i]);
    EXPECT_GE(Rms(y, half, Samples(0.55, kReverbFs)), 0.5 * Rms(y, Samples(0.45, kReverbFs), half));
}

// SIZE's glide for the checks of test_util.h.
const SizeLaw kSizeLaw = {btparam::kRmxSize, btparam::kRmxDecay, btparam::kRmxSpace, [](float v) { return v / 100.0f; },
                          [](float s) { return 100.0f * s; }, btdsp::RmxBase(btdsp::kRdLp)};

TEST(Rmx, SizeRetargetMidGlideStaysInRange) { ExpectSizeRetargetInRange<btdsp::Rmx>(kSizeLaw); }

TEST(Rmx, SpaceRockingStaysInRange) {
    ExpectSpaceRockingInRange<btdsp::Rmx>(kSizeLaw, 127, 4);
    ExpectSpaceRockingInRange<btdsp::Rmx>(kSizeLaw, 4095, 4);
}

TEST(Rmx, RandomSizesStayInRange) { ExpectRandomSizesInRange<btdsp::Rmx>(kSizeLaw, 43); }

TEST(Rmx, SizeMovesDoNotClick) { ExpectSizeMovesDoNotClick<btdsp::Rmx>(kSizeLaw); }
