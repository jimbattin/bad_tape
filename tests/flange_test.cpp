// The Space Flange (the reference preset on the reference's swept-delay algorithm, at the defaults): the wet level
// equals the input's on noise at the defaults (kFlangeOutGain), the first echoes arrive at the ROM's line bases, the
// default decay is the reference's, FEEDBACK sets the decay, +-100 % is lossless and the line writes clip at full
// scale, the decay stays bounded at every corner of the loop and sweep parameters, the stereo pair is decorrelated (the
// fold gain), MIX 0 passes the trimmed input, a sweep walks its range at the ROM's speed, a base change glides at the
// ROM's speed and then the walks resume, a base change glides only the line it moves while the others walk,
// flange_space (knob 3) grows the tail and holds the wet level, and DELAY GLIDING turned on mid-cross-fade keeps the
// new base.
#include "dsp/flange.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using FlangeRig = ReverbRig<btdsp::Flange>;

// A line's read distance in samples, from a ramp input of slope c per sample (linear interpolation reads a ramp
// exactly) with FEEDBACK 0, mix 100: the line's output is 0.5 c (i - d) kFlangeOutGain. Line 2 (index 1) is L.
std::vector<float> ReadDistance(const std::vector<float>& l, float c, size_t from) {
    std::vector<float> d(l.size() - from);
    for (size_t i = from; i < l.size(); ++i) d[i - from] = float(i) - l[i] / (c * 0.5f * btdsp::kFlangeOutGain);
    return d;
}

// The median of |d[i] - d[i - w]| / w over windows of w samples in [from, to).
float MedianSlope(const std::vector<float>& d, size_t from, size_t to, size_t w, float* maxSlope = nullptr) {
    std::vector<float> s;
    for (size_t i = from + w; i < to; i += w) s.push_back(std::fabs(d[i] - d[i - w]) / float(w));
    if (maxSlope) *maxSlope = *std::max_element(s.begin(), s.end());
    std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
    return s[s.size() / 2];
}

// The broadband decay in dB/s as measured on the reference: the fold's energy in 200 ms windows from the onset
// (first |y| > 1e-4), a least-squares line over windows 1..10. (The decay is a train of flanged 200 ms echoes.)
double EchoSlope(const std::vector<float>& fold) {
    size_t onset = 0;
    while (onset < fold.size() && std::fabs(fold[onset]) <= 1e-4f) ++onset;
    const size_t w = Samples(0.2, kReverbFs);
    double st = 0.0, sd = 0.0, stt = 0.0, std_ = 0.0;
    const int n = 10;
    for (int k = 1; k <= n; ++k) {
        const size_t a = onset + size_t(k) * w;
        EXPECT_LE(a + w, fold.size());
        double e = 0.0;
        for (size_t i = a; i < a + w && i < fold.size(); ++i) e += double(fold[i]) * fold[i];
        const double t = 0.2 * k, d = 10.0 * std::log10(e + 1e-30);
        st += t;
        sd += d;
        stt += t * t;
        std_ += t * d;
    }
    return (n * std_ - st * sd) / (n * stt - st * st);
}

// 50 ms of noise at 0.25 peak (seed 23), then 2.5 s of silence: the emulator's stimulus.
std::vector<float> Burst() {
    std::vector<float> x = Noise(Samples(0.05, kReverbFs), 0.25f, 23);
    x.resize(Samples(2.55, kReverbFs), 0.0f);
    return x;
}

// Line 2's base (index 1) in samples at master delay pct and delay 2 = ms.
float Base2(float ms, float pct) {
    return (ms * pct / 100.0f * btdsp::kFlangeMsScale * 1e-3f + (13.0f + btdsp::kFlangePipeline) / btdsp::kFlangeRomRate) *
           kReverbFs;
}

}  // namespace

// kFlangeOutGain: the wet's RMS is the input's on noise at the defaults (0.1 keeps the lines clear of the +-1 clip).
TEST(Flange, WetLevelMatchesInputAtDefaults) {
    FlangeRig r;
    const std::vector<float> in = Noise(Samples(10.0, kReverbFs), 0.1f, 21);
    const std::vector<float> y = r.Render(in);
    const size_t a = Samples(8.0, kReverbFs), b = Samples(10.0, kReverbFs);
    EXPECT_NEAR(20.0 * std::log10(Rms(y, a, b) / Rms(in, a, b)), 0.0, 0.5);
}

// An impulse reaches L at line 2's base (17 ROM samples x 48 kHz / 44.1 kHz = 18.5: DELAY 2 is 0 ms) and R at line 1's
// (51 ROM samples = 55.5), the walks lengthening them by under a sample in that time.
TEST(Flange, FirstEchoesAtRomBases) {
    FlangeRig r;
    std::vector<float> l, rr;
    r.Render(Impulse(Samples(0.1, kReverbFs), 0.5f), l, rr);
    EXPECT_GE(Onset(l, 1e-6f), 17u);
    EXPECT_LE(Onset(l, 1e-6f), 20u);
    EXPECT_GE(Onset(rr, 1e-6f), 54u);
    EXPECT_LE(Onset(rr, 1e-6f), 58u);
}

// The reference preset on the reference unit, the same measure (EchoSlope of Burst()): -30.8 dB/s, and -30.7 dB/s on a
// later revision, each the mean over 8 bursts.
TEST(Flange, DecayMatchesReference) {
    FlangeRig r;
    const double s = EchoSlope(r.Render(Burst()));
    EXPECT_GE(s, -35.0);
    EXPECT_LE(s, -26.0);
}

// A more negative FEEDBACK rings longer: the decay slope rises toward 0.
TEST(Flange, FeedbackSetsDecay) {
    double last = -1e9;
    for (float fb : {-50.0f, -70.0f, -84.0f, -95.0f}) {
        SCOPED_TRACE(fb);
        FlangeRig r;
        r.Set(btparam::kFlangeFeedback, fb);
        const double s = EchoSlope(r.Render(Burst()));
        EXPECT_GT(s, last);
        last = s;
    }
}

// FEEDBACK +-100 % is lossless, as on the reference unit: a burst keeps its level for seconds (the sweeps stopped: the
// walks' pitch bends do not add or remove energy, but a fixed read makes the level easier to compare). The lines at
// 45-91 ms: the flange's 0.1-1.2 ms loops would add the linear interpolation's small loss a thousand times a second.
TEST(Flange, LosslessAtFullFeedbackHolds) {
    for (float fb : {100.0f, -100.0f}) {
        SCOPED_TRACE(fb);
        FlangeRig r;
        r.Set(btparam::kFlangeFeedback, fb);
        r.Set(btparam::kFlangeMasterRate, 0.0f);
        const float ms[] = {45.0f, 51.0f, 57.0f, 63.0f, 79.0f, 91.0f};
        for (int j = 0; j < btdsp::kFlangeLines; ++j) r.Set(uint8_t(btparam::kFlangeDelay1 + j), ms[j]);
        std::vector<float> in = Sine(Samples(3.1, kReverbFs), 100.0f, 0.05f, kReverbFs);  // no line reaches the clip
        std::fill(in.begin() + Samples(0.1, kReverbFs), in.end(), 0.0f);
        std::vector<float> l, rr;
        r.Render(in, l, rr);
        std::vector<float> fold(in.size());
        float peak = 0.0f;
        for (size_t i = 0; i < in.size(); ++i) {
            fold[i] = btdsp::kReverbFold * (l[i] + rr[i]);
            peak = std::max({peak, std::fabs(l[i]), std::fabs(rr[i])});
        }
        const double early = Rms(fold, Samples(0.8, kReverbFs), Samples(1.3, kReverbFs));
        const double late = Rms(fold, Samples(2.5, kReverbFs), Samples(3.0, kReverbFs));
        EXPECT_GT(early, 1e-4);
        EXPECT_NEAR(20.0 * std::log10(late / early), 0.0, 0.5);
        EXPECT_LE(peak, btdsp::kFlangeOutGain + 1e-6f);
    }
}

// The line writes saturate at full scale (the reference's saturating adds): full-scale noise into a lossless loop stays
// bounded by the output gain.
TEST(Flange, FullScaleInputClipsAtFullFeedback) {
    FlangeRig r;
    r.Set(btparam::kFlangeFeedback, 100.0f);
    std::vector<float> l, rr;
    r.Render(Noise(Samples(2.0, kReverbFs), 1.0f, 22), l, rr);
    for (size_t i = 0; i < l.size(); ++i) {
        ASSERT_TRUE(std::isfinite(l[i]) && std::isfinite(rr[i]));
        ASSERT_LE(std::fabs(l[i]), btdsp::kFlangeOutGain + 1e-6f);
        ASSERT_LE(std::fabs(rr[i]), btdsp::kFlangeOutGain + 1e-6f);
    }
}

// FEEDBACK stays at its -84 % default: its +-100 % corners do not decay by design (LosslessAtFullFeedbackHolds).
TEST(Flange, DecayStableAtEveryCorner) {
    using namespace btparam;
    const uint8_t ids[] = {kFlangeMasterDelay, kFlangeMasterRate, kFlangeMasterDepth, kFlangeGlideRate,
                           kFlangeDelay1,      kFlangeRate1,      kFlangeDepth1};
    ExpectDecayStableAtCorners<btdsp::Flange>(ids, 5.0f);
}

// Justifies kReverbFold = 1/sqrt(2): decorrelated L and R add in power.
TEST(Flange, StereoIsDecorrelated) { EXPECT_LT(StereoCorrelation<btdsp::Flange>(), 0.5); }

TEST(Flange, MixZeroPassesTrimmedInput) {
    FlangeRig r;
    r.Set(btparam::kFlangeMix, 0.0f);
    r.Set(btparam::kFlangeInTrim, -6.0f);
    const std::vector<float> in = Noise(Samples(0.5, kReverbFs), 0.5f, 11);
    const std::vector<float> y = r.Render(in);
    const float g = std::pow(10.0f, -6.0f / 20.0f);
    float err = 0.0f;
    for (size_t i = 0; i < in.size(); ++i) err = std::max(err, std::fabs(y[i] - g * in[i]));
    EXPECT_LE(err, 1e-5f);
}

// The sweep: line 2 alone (FEEDBACK 0) on a ramp reads its distance. It stays within base + [0, range], wanders over
// most of the range, and moves at kFlangeSlope x RATE x MASTER RATE between turns.
TEST(Flange, SweepWalksRangeAtRomSpeed) {
    using namespace btparam;
    FlangeRig r;
    r.Set(kFlangeFeedback, 0.0f);
    r.Set(kFlangeMasterDelay, 100.0f);
    r.Set(kFlangeDelay2, 100.0f);
    r.Set(kFlangeMasterDepth, 100.0f);
    r.Set(kFlangeDepth2, 40.0f);
    r.Set(kFlangeMasterRate, 50.0f);
    r.Set(kFlangeRate2, 50.0f);
    const float c = 1.0f / 262144.0f;  // the ramp stays under the +-1 clip: 0.5 c n < 1
    const float base = Base2(100.0f, 100.0f), range = 40.0f * btdsp::kFlangeMsScale * 1e-3f * kReverbFs;
    const float speed = btdsp::kFlangeSlope * 50.0f * 50.0f;
    const size_t n = Samples(5.0, kReverbFs);
    std::vector<float> in(n), l, rr;
    for (size_t i = 0; i < n; ++i) in[i] = float(i) * c;
    r.Render(in, l, rr);
    const std::vector<float> d = ReadDistance(l, c, size_t(base + range) + 16);
    float maxSlope = 0.0f;
    const float med = MedianSlope(d, 0, d.size(), 64, &maxSlope);
    const auto [lo, hi] = std::minmax_element(d.begin(), d.end());
    EXPECT_GE(*lo, base - 1.0f);
    EXPECT_LE(*hi, base + range + 1.0f);
    EXPECT_GT(*hi - *lo, 0.8f * range);
    EXPECT_NEAR(med, speed, 0.02f * speed);
    EXPECT_LE(maxSlope, 1.02f * speed);
}

// A base change with DELAY GLIDING on slews line 2 at kFlangeGlideSlope x GLIDE RATE while its walk waits, lands on
// the new base, and then the walk resumes.
TEST(Flange, GlideSlewsAtRomSpeedThenWalks) {
    using namespace btparam;
    FlangeRig r;
    r.Set(kFlangeFeedback, 0.0f);
    r.Set(kFlangeDelay2, 100.0f);
    r.Set(kFlangeMasterDepth, 0.0f);  // no walk: the glide starts at the base
    r.Set(kFlangeDepth2, 40.0f);
    r.Set(kFlangeMasterRate, 50.0f);
    r.Set(kFlangeRate2, 50.0f);
    r.Set(kFlangeGlideRate, 7.0f);
    const float c = 1.0f / 262144.0f;
    const float range = 40.0f * btdsp::kFlangeMsScale * 1e-3f * kReverbFs;
    const float oldBase = Base2(100.0f, 100.0f), newBase = Base2(100.0f, 90.0f);
    const float glide = btdsp::kFlangeGlideSlope * 7.0f;
    const size_t change = Samples(1.0, kReverbFs), n = Samples(6.5, kReverbFs);
    const size_t glideLen = size_t((oldBase - newBase) / glide);
    std::vector<float> in(n), l(n), rr(n);
    for (size_t i = 0; i < n; ++i) in[i] = float(i) * c;
    for (size_t i = 0; i < n; i += kBlock) {
        if (i == change) {
            r.Set(kFlangeMasterDelay, 90.0f);
            r.Set(kFlangeMasterDepth, 100.0f);
        }
        r.Process(in.data() + i, l.data() + i, rr.data() + i, std::min(kBlock, n - i));
    }
    const std::vector<float> d = ReadDistance(l, c, 0);
    EXPECT_NEAR(d[change - 64], oldBase, 1.0f);
    EXPECT_NEAR(MedianSlope(d, change + 64, change + glideLen - 64, 128), glide, 0.02f * glide);
    const float landed = d[change + glideLen + 20];
    EXPECT_GE(landed, newBase - 1.0f);
    EXPECT_LE(landed, newBase + 3.0f);
    const auto [lo, hi] = std::minmax_element(d.begin() + long(change + glideLen + 20), d.end());
    EXPECT_GT(*hi - *lo, 0.5f * range);
    EXPECT_GE(*lo, newBase - 1.0f);
}

// Knob 3: each flange_space target at its law's value; the decay slope rises with space (a longer tail).
TEST(Flange, SpaceGrowsTheTail) {
    double last = -1e9;
    for (float space : {0.0f, 25.0f, 50.0f, 75.0f, 100.0f}) {
        SCOPED_TRACE(space);
        FlangeRig r;
        SetSpace(r, btparam::kFlangeSpace, space);
        const double s = EchoSlope(r.Render(Burst()));
        EXPECT_GT(s, last);
        last = s;
    }
}

// Knob 3 holds the wet level (flange_out_trim's law): the fold's RMS on noise stays within 1.5 dB of noon's.
TEST(Flange, SpaceHoldsWetLevel) {
    const std::vector<float> in = Noise(Samples(10.0, kReverbFs), 0.1f, 21);
    const size_t a = Samples(8.0, kReverbFs), b = Samples(10.0, kReverbFs);
    const auto level = [&](float space) {
        FlangeRig r;
        SetSpace(r, btparam::kFlangeSpace, space);
        return 20.0 * std::log10(Rms(r.Render(in), a, b));
    };
    const double noon = level(50.0f);
    for (float space : {0.0f, 25.0f, 75.0f, 100.0f}) {
        SCOPED_TRACE(space);
        EXPECT_NEAR(level(space), noon, 1.5);
    }
}

// A base change glides only the line it moves: line 5 glides 120 ms while line 2 (L, FEEDBACK 0 on a ramp) keeps
// walking at kFlangeSlope x RATE x MASTER RATE within its range.
TEST(Flange, OneLineGlidesWhileTheOthersWalk) {
    using namespace btparam;
    FlangeRig r;
    r.Set(kFlangeFeedback, 0.0f);
    r.Set(kFlangeDelay2, 100.0f);
    r.Set(kFlangeMasterDelay, 100.0f);
    r.Set(kFlangeMasterDepth, 100.0f);
    r.Set(kFlangeDepth2, 40.0f);
    r.Set(kFlangeMasterRate, 50.0f);
    r.Set(kFlangeRate2, 50.0f);
    r.Set(kFlangeGlideRate, 100.0f);
    const float c = 1.0f / 262144.0f;
    const float base = Base2(100.0f, 100.0f), range = 40.0f * btdsp::kFlangeMsScale * 1e-3f * kReverbFs;
    const float speed = btdsp::kFlangeSlope * 50.0f * 50.0f;
    const size_t change = Samples(1.0, kReverbFs);
    const size_t len = size_t(120.0f * btdsp::kFlangeMsScale * 1e-3f * kReverbFs / (btdsp::kFlangeGlideSlope * 100.0f));
    const size_t n = change + len;
    std::vector<float> in(n), l(n), rr(n);
    for (size_t i = 0; i < n; ++i) in[i] = float(i) * c;
    for (size_t i = 0; i < n; i += kBlock) {
        if (i == change) r.Set(kFlangeDelay5, 120.0f);
        r.Process(in.data() + i, l.data() + i, rr.data() + i, std::min(kBlock, n - i));
    }
    const std::vector<float> d = ReadDistance(l, c, 0);
    EXPECT_NEAR(MedianSlope(d, change + 64, change + len - 64, 64), speed, 0.02f * speed);
    const auto [lo, hi] = std::minmax_element(d.begin() + long(change), d.end());
    EXPECT_GE(*lo, base - 1.0f);
    EXPECT_LE(*hi, base + range + 1.0f);
}

// DELAY GLIDING turned on during a base cross-fade continues from the new base once the fade ends: the output then
// matches turning it on after the fade.
TEST(Flange, GlidingOnDuringBaseFadeMatchesAfter) {
    const size_t change = Samples(1.0, kReverbFs), end = change + 2048 + Samples(0.5, kReverbFs);
    const std::vector<float> in = Sine(end, 220.0f, 0.25f, kReverbFs);
    const auto render = [&](size_t glideAt) {
        FlangeRig r;
        r.Set(btparam::kFlangeDelayGliding, 0.0f);
        std::vector<float> l(end), rr(end), y(end);
        for (size_t i = 0; i < end; i += kBlock) {
            if (i == change) r.Set(btparam::kFlangeMasterDelay, 25.0f);  // default 100: a base jump, so a fade
            if (i == glideAt) r.Set(btparam::kFlangeDelayGliding, 1.0f);
            r.Process(in.data() + i, l.data() + i, rr.data() + i, std::min(kBlock, end - i));
        }
        for (size_t i = 0; i < end; ++i) y[i] = btdsp::kReverbFold * (l[i] + rr[i]);
        return y;
    };
    const std::vector<float> mid = render(change + 256), after = render(change + 2048);
    const size_t from = change + 2048 + kBlock;
    EXPECT_EQ(std::memcmp(mid.data() + from, after.data() + from, (end - from) * sizeof(float)), 0);
}
