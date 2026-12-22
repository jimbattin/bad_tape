// The Plate reverb: MID DECAY tracks the measured RT60, LF DECAY moves the bass within the reference's one shelf, the
// highs keep the MID DECAY time at any SIZE (exact loop reads at rest), the decay stays bounded at every corner of the
// loop parameters, the stereo pair is decorrelated (the fold gain), a SIZE change glides without clearing the tail,
// DECAY OPT starts only on an 8 dB drop, DEFINITION leaves the loop alone up to two thirds, STOP DECAY cuts the free
// tail, and plate_space (knob 3) lengthens it. However SIZE is re-aimed, its glide never clicks and keeps every read in
// its line.
#include "dsp/plate.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using PlateRig = ReverbRig<btdsp::Plate>;

}  // namespace

TEST(Plate, MidDecayTracksMeasuredRt60) {
    for (float rt : {0.5f, 2.0f, 6.0f}) {
        SCOPED_TRACE(rt);
        PlateRig r;
        r.Set(btparam::kPlateMidDecay, rt);
        r.Set(btparam::kPlateLfDecay, rt);
        const std::vector<float> y = r.Render(Impulse(Samples(1.2 * rt + 1.0, kReverbFs), 0.5f));
        const double m = Rt60(y, 1000.0f, kReverbFs);
        EXPECT_NEAR(m / rt, 1.0, 0.15) << "measured " << m;
    }
}

// One shelf in segment A1, its LF gain at most 31/32 (the reference's): at MID DECAY 1 s and the factory SIZE the bass
// lengthens to about 1.24 s and no further, so LF DECAY 4 s and 20 s give the same output; the highs keep MID DECAY's.
TEST(Plate, LfDecayWithinOneShelf) {
    const auto render = [](float lf) {
        PlateRig r;
        r.Set(btparam::kPlateDecayOpt, 0.0f);
        r.Set(btparam::kPlateMidDecay, 1.0f);
        r.Set(btparam::kPlateLfDecay, lf);
        r.Set(btparam::kPlateCrossover, 500.0f);
        return r.Render(Impulse(Samples(4.0, kReverbFs), 0.5f));
    };
    const std::vector<float> y = render(20.0f);
    const double bass = Rt60(y, 125.0f, kReverbFs), treble = Rt60(y, 4000.0f, kReverbFs);
    EXPECT_GE(bass, 1.1);
    EXPECT_LE(bass, 1.45);
    EXPECT_NEAR(treble, 1.0, 0.2);
    EXPECT_EQ(render(4.0f), y);
}

// A fractional loop read interpolates and low-passes every pass: off the factory SIZE the 8 kHz decay fell to about
// 0.6 of the mid's. Each loop read rests on a whole sample, so it stays within 10 %.
TEST(Plate, HighsKeepTheDecayAtAnySize) {
    for (float size : {0.0f, 35.0f, 100.0f}) {
        SCOPED_TRACE(size);
        PlateRig r;
        r.Set(btparam::kPlateDecayOpt, 0.0f);
        r.Set(btparam::kPlateSize, size);
        const std::vector<float> y = r.Render(Impulse(Samples(4.0, kReverbFs), 0.5f));
        EXPECT_GE(Rt60(y, 8000.0f, kReverbFs) / Rt60(y, 1000.0f, kReverbFs), 0.9);
    }
}

// The input diffusers scale with SIZE, as the reference's: at 0 % their factory lengths (18 ms on L) left the first 10 ms
// of the impulse response about 8 dB under the next 10 ms; scaled, the two are within a few dB.
TEST(Plate, DiffusersFollowSize) {
    PlateRig r;
    r.Set(btparam::kPlateDecayOpt, 0.0f);
    r.Set(btparam::kPlateSize, 0.0f);
    r.Set(btparam::kPlateMidDecay, 0.6f);
    r.Set(btparam::kPlateLfDecay, 0.6f);
    std::vector<float> l, rr;
    r.Render(Impulse(Samples(0.5, kReverbFs), 0.5f), l, rr);
    const double early = Rms(l, Samples(0.002, kReverbFs), Samples(0.01, kReverbFs)),
                 next = Rms(l, Samples(0.01, kReverbFs), Samples(0.02, kReverbFs));
    EXPECT_GE(20.0 * std::log10(early / next), -4.0);
}

// A SIZE glide ends with every read on its whole sample: once the tail has died, an impulse after gliding from 70 % to
// 35 % is bit-identical to one at 35 % from the start (a read left fractional would differ in the last bits).
TEST(Plate, SizeGlideSettlesOnExactReads) {
    const auto rig = [](PlateRig& r, float size) {
        r.Set(btparam::kPlateDecayOpt, 0.0f);
        r.Set(btparam::kPlateMidDecay, 0.2f);
        r.Set(btparam::kPlateLfDecay, 0.2f);
        r.Set(btparam::kPlateSize, size);
    };
    const std::vector<float> in = Impulse(Samples(1.0, kReverbFs), 0.5f);
    PlateRig fresh;
    rig(fresh, 35.0f);
    const std::vector<float> want = fresh.Render(in);
    PlateRig glided;
    rig(glided, 70.0f);
    glided.Render(Impulse(Samples(0.1, kReverbFs), 0.5f));
    glided.Set(btparam::kPlateSize, 35.0f);
    glided.Render(std::vector<float>(Samples(12.0, kReverbFs) / kBlock * kBlock, 0.0f));
    EXPECT_EQ(glided.Render(in), want);
}

TEST(Plate, DecayStableAtEveryCorner) {
    using namespace btparam;
    const uint8_t ids[] = {kPlateMidDecay, kPlateLfDecay,   kPlateCrossover, kPlateTrebleDecay,
                           kPlateSize,     kPlateDefinition, kPlateChorus,   kPlateDiffusion};
    ExpectDecayStableAtCorners<btdsp::Plate>(ids);
}

// Justifies kReverbFold = 1/sqrt(2): decorrelated L and R add in power.
TEST(Plate, StereoIsDecorrelated) { EXPECT_LT(StereoCorrelation<btdsp::Plate>(), 0.5); }

TEST(Plate, SizeGlidesKeepingTheTail) {
    PlateRig r;
    r.Set(btparam::kPlateSize, 0.0f);
    const std::vector<float> in = Impulse(Samples(1.0, kReverbFs), 0.5f);
    std::vector<float> y(in.size()), l(in.size()), rr(in.size());
    const size_t half = Samples(0.5, kReverbFs);
    for (size_t i = 0; i < in.size(); i += kBlock) {
        if (i == half) r.Set(btparam::kPlateSize, 100.0f);
        r.Process(in.data() + i, l.data() + i, rr.data() + i, std::min(kBlock, in.size() - i));
    }
    for (size_t i = 0; i < y.size(); ++i) y[i] = btdsp::kReverbFold * (l[i] + rr[i]);
    EXPECT_GE(Rms(y, half, Samples(0.55, kReverbFs)), 0.5 * Rms(y, Samples(0.45, kReverbFs), half));
}

// DECAY OPT acts on a drop of the input of 8.25 dB or more within a level tick (the reference's 22 code units), whatever
// the level: a 6 dB step down leaves the output bit-identical to DECAY OPT off, a 12 dB one does not.
TEST(Plate, DecayOptStartsOnARelativeDrop) {
    for (const auto [dropDb, acts] : {std::pair{-6.0f, false}, std::pair{-12.0f, true}}) {
        SCOPED_TRACE(dropDb);
        std::vector<float> in = Noise(Samples(2.0, kReverbFs), 0.1f, 11);
        for (size_t i = Samples(1.0, kReverbFs); i < in.size(); ++i) in[i] *= std::pow(10.0f, dropDb / 20.0f);
        const auto render = [&](float opt) {
            PlateRig r;
            r.Set(btparam::kPlateDecayOpt, opt);
            return r.Render(in);
        };
        EXPECT_EQ(render(1.0f) != render(0.0f), acts);
    }
}

// DEFINITION caps the loop allpass gain at 1.74 (1 - DEFINITION) under the 0.5 MID DECAY gives: nothing changes up to
// about 71 %, and the top thins the tail.
TEST(Plate, DefinitionActsOnlyAboveTwoThirds) {
    const auto render = [](float def) {
        PlateRig r;
        r.Set(btparam::kPlateDefinition, def);
        return r.Render(Impulse(Samples(1.0, kReverbFs), 0.5f));
    };
    const std::vector<float> none = render(0.0f);
    EXPECT_EQ(render(65.0f), none);
    EXPECT_NE(render(100.0f), none);
}

TEST(Plate, StopDecayCutsTheTail) {
    const auto render = [](float stop) {
        PlateRig r;
        r.Set(btparam::kPlateMidDecay, 6.0f);
        r.Set(btparam::kPlateLfDecay, 6.0f);
        r.Set(btparam::kPlateMidStopDecay, 0.5f);
        r.Set(btparam::kPlateLfStopDecay, 0.5f);
        r.Set(btparam::kPlateStopDelay, 100.0f);
        r.Set(btparam::kPlateStopDecay, stop);
        std::vector<float> in = Noise(Samples(2.0, kReverbFs), 0.5f, 10);
        std::fill(in.begin() + Samples(0.5, kReverbFs), in.end(), 0.0f);
        const std::vector<float> y = r.Render(in);
        return Rms(y, Samples(1.5, kReverbFs), Samples(2.0, kReverbFs));
    };
    const double on = render(1.0f), off = render(0.0f);
    EXPECT_LE(20.0 * std::log10(on / off), -30.0) << on << " " << off;
}

// Knob 3: each plate_space target at its law's value; RT60 rises with space and follows the law's MID DECAY.
TEST(Plate, SpaceLengthensDecay) {
    using namespace btparam;
    double last = 0.0;
    for (float space : {0.0f, 50.0f, 100.0f}) {
        SCOPED_TRACE(space);
        PlateRig r;
        float mid = 0.0f;
        for (const Link& l : kLinks) {
            if (l.source != kPlateSpace) continue;
            r.Set(l.target, LinkValue(l, space));
            if (l.target == kPlateMidDecay) mid = LinkValue(l, space);
        }
        const std::vector<float> y = r.Render(Impulse(Samples(1.2 * mid + 1.0, kReverbFs), 0.5f));
        const double m = Rt60(y, 1000.0f, kReverbFs);
        EXPECT_GT(m, last);
        EXPECT_NEAR(m / mid, 1.0, 0.2) << "measured " << m;
        last = m;
    }
}

// SIZE's glide for the checks of test_util.h.
const SizeLaw kSizeLaw = {
    btparam::kPlateSize, btparam::kPlateMidDecay, btparam::kPlateSpace,
    [](float v) {
        return btdsp::kPlateSizeMin + (1.0f - btdsp::kPlateSizeMin) * v / btdsp::kPlateSizeFactory;
    },
    [](float s) { return (s - btdsp::kPlateSizeMin) * btdsp::kPlateSizeFactory / (1.0f - btdsp::kPlateSizeMin); },
    float(btdsp::kPlateLen[btdsp::kPlateD1B])};

TEST(Plate, SizeRetargetMidGlideStaysInRange) { ExpectSizeRetargetInRange<btdsp::Plate>(kSizeLaw); }

TEST(Plate, SpaceRockingStaysInRange) {
    ExpectSpaceRockingInRange<btdsp::Plate>(kSizeLaw, 127, 16);
    ExpectSpaceRockingInRange<btdsp::Plate>(kSizeLaw, 4095, 16);
}

TEST(Plate, RandomSizesStayInRange) { ExpectRandomSizesInRange<btdsp::Plate>(kSizeLaw, 17); }

TEST(Plate, SizeMovesDoNotClick) { ExpectSizeMovesDoNotClick<btdsp::Plate>(kSizeLaw); }
