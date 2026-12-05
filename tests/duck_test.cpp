// Delay ducking (dsp/duck.h) through btdsp::Engine: a ducker that is off, keyed below its threshold or set for another
// delay type leaves the output bit-identical; while the input plays the repeats sit delay_duck_depth down and come back
// bit-exact once it has recovered (the loop is never ducked), more slowly at a longer release; the SOS head is never
// ducked.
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

// in through a digital DelayRig at 100 ms and 50 % feedback, with the extra parameter settings.
std::vector<float> Through(const std::vector<float>& in, std::initializer_list<std::pair<uint8_t, float>> extra) {
    DelayRig r;
    r.Set(kDelayTime, 100.0f);
    r.Set(kDelayFeedback, 50.0f);
    for (const auto& [id, v] : extra) r.Set(id, v);
    return r.Render(in);
}

bool BitIdentical(const std::vector<float>& a, const std::vector<float>& b, size_t from = 0) {
    return a.size() == b.size() &&
           std::memcmp(a.data() + from, b.data() + from, (a.size() - from) * sizeof(float)) == 0;
}

}  // namespace

TEST(Duck, OffOrQuietIsBitIdentical) {
    const std::vector<float> in = Sine(Samples(1.0), 220.0f, kAmp);
    const std::vector<float> ref = Through(in, {});
    // The digital type: the BBD's and the tape's switches do not apply.
    EXPECT_TRUE(BitIdentical(Through(in, {{kDelayBbdDuck, 1.0f}, {kDelayTapeDuck, 1.0f}}), ref));
    // -40 dBFS, below the -30 dBFS threshold.
    const std::vector<float> quiet = Sine(Samples(1.0), 220.0f, 0.01f);
    EXPECT_TRUE(BitIdentical(Through(quiet, {{kDelayCrushDuck, 1.0f}}), Through(quiet, {})));
}

TEST(Duck, DucksRepeatsWhilePlayingAndRecovers) {
    std::vector<float> in = Sine(Samples(0.5), 220.0f, kAmp);
    in.resize(Samples(2.0), 0.0f);
    const std::vector<float> ref = Through(in, {});
    const std::vector<float> y = Through(in, {{kDelayCrushDuck, 1.0f}});
    const double db = 20.0 * std::log10(Rms(y, Samples(0.2), Samples(0.5)) / Rms(ref, Samples(0.2), Samples(0.5)));
    EXPECT_NEAR(db, -18.0, 0.5);
    // The repeats still sound after the note, and the recovered ducker (gain exactly 1, the loop never ducked) gives
    // them back bit-exact.
    EXPECT_GT(MaxAbs(ref, Samples(1.2), Samples(1.3)), 1e-4f);
    EXPECT_TRUE(BitIdentical(y, ref, Samples(1.2)));
    // A 2 s release is still on its way back up.
    const std::vector<float> slow = Through(in, {{kDelayCrushDuck, 1.0f}, {kDelayDuckRelease, 2000.0f}});
    EXPECT_LT(20.0 * std::log10(Rms(slow, Samples(1.2), Samples(1.3)) / Rms(ref, Samples(1.2), Samples(1.3))), -6.0);
}

TEST(Duck, SosHeadIsNotDucked) {
    // A 50 ms burst, then playing from 0.2 s while the 301 head (clamped to the test line, ~0.341 s) plays it back;
    // the main head (2 s) stays silent within the render.
    std::vector<float> in = Sine(Samples(0.05), 220.0f, kAmp);
    in.resize(Samples(0.45), 0.0f);
    const std::vector<float> tone = Sine(Samples(0.45) - Samples(0.2), 220.0f, kAmp);
    std::copy(tone.begin(), tone.end(), in.begin() + long(Samples(0.2)));
    const auto render = [&](float duck) {
        DelayRig r;
        r.Set(kDelayTime, 2000.0f);
        r.Set(kDelayFeedback, 0.0f);
        r.Set(kDelaySosMode, 1.0f);
        r.Set(kDelaySos, 1.0f);
        r.Set(kDelaySosLength, 10.0f);
        r.Set(kDelayCrushDuck, duck);
        return r.Render(in);
    };
    const std::vector<float> ref = render(0.0f);
    EXPECT_TRUE(BitIdentical(render(1.0f), ref));
    EXPECT_GT(MaxAbs(ref, Samples(0.341), Samples(0.391)), 0.2f);
}
