// The tape type (delay_type 1) through btdsp::Engine: age 0 is clean, wow and flutter stay within their depths, a time
// change glides at any age, maximum age with feedback stays bounded, the hiss level and gate, dropouts only at high
// age, and delay_tape_scope all coloring and wobbling the dry while the loop stays clean, the saturation symmetric and
// audible from noon; the playback heads (delay_tape_heads, delay_tape_spacing) at their fractions of the delay time
// (the farthest head at it, the factory head 3 alone), after a time change, a spacing change (the farthest head kept
// playing) and a type change (head 1 crossfaded, not glided), summed into the feedback, and silent with none; the
// four-head spacings' (Multivox, Binson) even heads on passive buses, the Multivox Repeat heads
// (delay_tape_repeat_heads) feeding the loop alone, unheard with no Echo head, and head 1 alone exactly a one-head
// delay; the Binson selector's echo, repeat and swell, its drum without wobble or dropouts, and a change between the
// four-head spacings keeping the heads playing.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;

// A DelayRig of the tape type with knob 6 at `color` (100 = tape age 1).
struct TapeRig : DelayRig {
    explicit TapeRig(float color) {
        Set(btparam::kDelayType, 1.0f);
        Set(btparam::kDelayColor, color);
    }
};

// The largest |y| in [c - w, c + w] and where.
std::pair<size_t, float> PeakNear(const std::vector<float>& y, size_t c, size_t w) {
    size_t p = c - w;
    for (size_t i = c - w; i <= c + w; ++i)
        if (std::fabs(y[i]) > std::fabs(y[p])) p = i;
    return {p, std::fabs(y[p])};
}

// A clean tape (age 0: no wobble, no filters) at 100 % wet with heads at spacing, time ms and feedback %, the Multivox
// Repeat heads repeats and the Binson selector binsonMode.
struct HeadsRig : TapeRig {
    HeadsRig(float heads, float spacing, float time, float feedback = 0.0f, float repeats = 1.0f,
             float binsonMode = 1.0f)
        : TapeRig(0.0f) {
        Set(btparam::kDelayTapeHeads, heads);
        Set(btparam::kDelayTapeSpacing, spacing);
        Set(btparam::kDelayTime, time);
        Set(btparam::kDelayFeedback, feedback);
        Set(btparam::kDelayTapeRepeatHeads, repeats);
        Set(btparam::kDelayTapeBinsonMode, binsonMode);
    }
};

// Head k's delay in samples at spacing s for delay_time ms.
double HeadSamples(int s, int k, double ms) { return double(btdsp::TapeHeadPlace(s, k)) * ms * 1e-3 * kFs; }

// A delay_time near 300 ms that puts every head of spacing s on a whole sample, where the Hermite and linear reads give
// the impulse itself: RE-201 26 400 samples (heads 9 600 / 18 240 / 26 400), RE-301 28 782 (5 400 / 10 800 / 28 782),
// Multivox and Binson 28 800 (7 200 / 14 400 / 21 600 / 28 800).
constexpr double kWholeMs[btdsp::kTapeSpacings] = {275.0, 299.8125, 300.0, 300.0};

}  // namespace

// Each active head plays the impulse once at unity, at its fraction of the delay time; an inactive head is silent.
TEST(Tape, HeadsPlayAtTheirSpacing) {
    const size_t imp = Samples(0.05), w = Samples(0.002);
    std::vector<float> x(imp + Samples(0.4), 0.0f);
    x[imp] = kAmp;
    for (int s : {0, 1}) {
        for (int heads : {7, 5, 6}) {
            SCOPED_TRACE(testing::Message() << "spacing " << s << " heads " << heads);
            const double ms = kWholeMs[s];
            HeadsRig r{float(heads), float(s), float(ms)};
            const std::vector<float> y = r.Render(x);
            for (int k = 0; k < btdsp::kTapeHeadCount[s]; ++k) {
                const auto [p, a] = PeakNear(y, imp + size_t(std::lround(HeadSamples(s, k, ms))), w);
                if ((heads >> k) & 1) {
                    EXPECT_NEAR(double(p), double(imp) + HeadSamples(s, k, ms), 1.0) << "head " << k + 1;
                    EXPECT_NEAR(a, kAmp, 0.05f * kAmp) << "head " << k + 1;
                } else {  // below the loop DC blocker's tail after an earlier head's impulse (5e-6 at RE-301 head 2)
                    EXPECT_LT(a, 1e-4f) << "head " << k + 1;
                }
            }
        }
    }
}

// After a time change every head glides to its fraction of the new time.
TEST(Tape, HeadsFollowATimeChange) {
    const double ms = kWholeMs[1];
    const size_t change = Samples(0.1), imp = change + 5 * size_t(kFs), w = Samples(0.01);
    std::vector<float> x(imp + Samples(0.35), 0.0f), y(x.size());
    x[imp] = kAmp;
    HeadsRig r(7.0f, 1.0f, 100.0f);
    r.Feed(x, y, 0, change);
    r.Set(btparam::kDelayTime, float(ms));
    r.Feed(x, y, change, x.size());
    for (int k = 0; k < btdsp::kTapeHeadCount[1]; ++k) {
        const auto [p, a] = PeakNear(y, imp + size_t(std::lround(HeadSamples(1, k, ms))), w);
        EXPECT_NEAR(double(p), double(imp) + HeadSamples(1, k, ms), 2.0) << "head " << k + 1;
        EXPECT_GT(a, 0.9f * kAmp) << "head " << k + 1;
    }
}

// A spacing change moves head 1 (crossfaded) and head 2 (faded out and in) to the new spacing's places, 50 ms later,
// where a glide would still be on its way; nothing plays at the old head 2's place.
TEST(Tape, SpacingChangeMovesHeads) {
    const double ms = kWholeMs[1];
    const size_t change = Samples(0.1), imp = Samples(0.15), w = Samples(0.01);
    std::vector<float> x(imp + Samples(0.35), 0.0f), y(x.size());
    x[imp] = kAmp;
    HeadsRig r(7.0f, 0.0f, float(ms));
    r.Feed(x, y, 0, change);
    r.Set(btparam::kDelayTapeSpacing, 1.0f);
    r.Feed(x, y, change, x.size());
    for (int k = 0; k < btdsp::kTapeHeadCount[1]; ++k) {
        const auto [p, a] = PeakNear(y, imp + size_t(std::lround(HeadSamples(1, k, ms))), w);
        EXPECT_NEAR(double(p), double(imp) + HeadSamples(1, k, ms), 1.0) << "head " << k + 1;
        EXPECT_NEAR(a, kAmp, 0.05f * kAmp) << "head " << k + 1;
    }
    EXPECT_LT(PeakNear(y, imp + size_t(std::lround(HeadSamples(0, 1, ms))), w).second, 1e-6f);
}

// Head 4 on at Multivox spacing, then RE-301: the RE spacings ignore bit 3 (head 4 falls silent), and heads 1 to 3
// leave the Multivox bus for unity at their RE-301 places. Head 4, at the delay time, would share head 3's place there:
// still sounding, it would raise head 3's peak, which the unity check on head 3 catches.
TEST(Tape, HeadFourSilentAtTheReSpacings) {
    const double ms = kWholeMs[1];
    const size_t change = Samples(0.1), imp = Samples(0.5), w = Samples(0.01);
    std::vector<float> x(imp + Samples(0.35), 0.0f), y(x.size());
    x[imp] = kAmp;
    HeadsRig r(15.0f, float(btdsp::kMultivoxSpacing), float(ms));
    r.Feed(x, y, 0, change);
    r.Set(btparam::kDelayTapeSpacing, 1.0f);
    r.Feed(x, y, change, x.size());
    for (int k = 0; k < btdsp::kTapeHeadCount[1]; ++k)
        EXPECT_NEAR(PeakNear(y, imp + size_t(std::lround(HeadSamples(1, k, ms))), w).second, kAmp, 0.05f * kAmp)
            << "head " << k + 1;
}

// The active heads sum into the feedback: heads 1 and 2 at RE-301 spacing (head 2 at exactly twice head 1) and 50 %
// feedback put head 2's first pass and head 1's second on the same sample, 1.5 x the impulse.
TEST(Tape, HeadsSumIntoTheFeedback) {
    const double ms = kWholeMs[1];
    const size_t imp = Samples(0.05), d = size_t(std::lround(HeadSamples(1, 0, ms))), w = Samples(0.002);
    std::vector<float> x(imp + 3 * d, 0.0f);
    x[imp] = kAmp;
    HeadsRig r(3.0f, 1.0f, float(ms), 50.0f);
    const std::vector<float> y = r.Render(x);
    EXPECT_NEAR(PeakNear(y, imp + d, w).second, kAmp, 0.02f * kAmp);
    EXPECT_NEAR(PeakNear(y, imp + 2 * d, w).second, 1.5f * kAmp, 0.03f * kAmp);
}

// The four-head spacings (Multivox, Binson; the Binson in repeat): four heads at a quarter, half, three quarters and
// all of the delay time, each bus a passive mixer, so with n heads on each plays at 1.5 / (n + 0.5): all four at a
// third, heads 1 and 3 at 0.6.
TEST(Tape, FourHeadSpacingsOnAPassiveBus) {
    const size_t imp = Samples(0.05), w = Samples(0.002);
    std::vector<float> x(imp + Samples(0.35), 0.0f);
    x[imp] = kAmp;
    for (int s : {btdsp::kMultivoxSpacing, btdsp::kBinsonSpacing}) {
        for (int heads : {15, 5}) {
            SCOPED_TRACE(testing::Message() << "spacing " << s << " heads " << heads);
            HeadsRig r(float(heads), float(s), 300.0f);
            const std::vector<float> y = r.Render(x);
            const float g = btdsp::MultivoxBus(heads == 15 ? 4 : 2);
            for (int k = 0; k < btdsp::kTapeHeads; ++k) {
                const size_t at = imp + size_t(std::lround(HeadSamples(s, k, 300.0)));
                const auto [p, a] = PeakNear(y, at, w);
                if ((heads >> k) & 1) {
                    EXPECT_NEAR(double(p), double(at), 1.0) << "head " << k + 1;
                    EXPECT_NEAR(a, g * kAmp, 0.05f * g * kAmp) << "head " << k + 1;
                } else {
                    EXPECT_LT(a, 1e-6f) << "head " << k + 1;
                }
            }
        }
    }
}

// The Binson selector at a delay time of 400 ms (head 1 at d = 100 ms), head 1 heard at 50 % feedback. Echo: one
// repeat, nothing fed back (2d silent). Repeat: head 1 feeds back (0.5 at 2d). Swell: all four heads feed the loop at a
// third each, so the line is l(n) = x + 0.5 / 3 x (l(n - d) + l(n - 2d) + l(n - 3d) + l(n - 4d)) and the repeats
// build: 1/6, 7/36, 49/216 x the impulse at 2d, 3d, 4d.
TEST(Tape, BinsonSelectorModes) {
    const size_t imp = Samples(0.05), d = Samples(0.1), w = Samples(0.002);
    std::vector<float> x(imp + 5 * d, 0.0f);
    x[imp] = kAmp;
    const auto render = [&](int mode) {
        HeadsRig r(1.0f, float(btdsp::kBinsonSpacing), 400.0f, 50.0f, 1.0f, float(mode));
        return r.Render(x);
    };
    const std::vector<float> echo = render(btdsp::kBinsonEcho);
    EXPECT_NEAR(PeakNear(echo, imp + d, w).second, kAmp, 0.02f * kAmp);
    EXPECT_LT(PeakNear(echo, imp + 2 * d, w).second, 1e-6f);
    EXPECT_NEAR(PeakNear(render(btdsp::kBinsonRepeat), imp + 2 * d, w).second, 0.5f * kAmp, 0.02f * kAmp);
    const std::vector<float> swell = render(btdsp::kBinsonSwell);
    const float p1 = PeakNear(swell, imp + d, w).second, p2 = PeakNear(swell, imp + 2 * d, w).second,
                p3 = PeakNear(swell, imp + 3 * d, w).second, p4 = PeakNear(swell, imp + 4 * d, w).second;
    EXPECT_NEAR(p1, kAmp, 0.01f * kAmp);
    EXPECT_NEAR(p2, kAmp / 6.0f, 0.01f * kAmp);
    EXPECT_NEAR(p3, 7.0f / 36.0f * kAmp, 0.01f * kAmp);
    EXPECT_NEAR(p4, 49.0f / 216.0f * kAmp, 0.01f * kAmp);
    EXPECT_GT(p3, p2);
}

// The Binson's drum: no wow, flutter or dropouts whatever they are set to, so at full age with the default wow and
// flutter and 30 dropouts a minute, head 1 alone in repeat is bit-identical to the Multivox one-head delay (the same
// places) with them at 0.
TEST(Tape, BinsonDrumHasNoWobbleOrDropouts) {
    const std::vector<float> x = Noise(Samples(1.0), kAmp, 25);
    HeadsRig ref(1.0f, float(btdsp::kMultivoxSpacing), 400.0f, 50.0f, 1.0f);
    ref.Set(btparam::kDelayColor, 100.0f);
    ref.Set(btparam::kDelayTapeWow, 0.0f);
    ref.Set(btparam::kDelayTapeFlutter, 0.0f);
    ref.Set(btparam::kDelayTapeDropouts, 0.0f);
    const std::vector<float> a = ref.Render(x);
    HeadsRig binson(1.0f, float(btdsp::kBinsonSpacing), 400.0f, 50.0f);
    binson.Set(btparam::kDelayColor, 100.0f);
    binson.Set(btparam::kDelayTapeDropouts, 30.0f);
    const std::vector<float> b = binson.Render(x);
    EXPECT_EQ(std::memcmp(a.data(), b.data(), x.size() * sizeof(float)), 0);
}

// Multivox to Binson 15 ms before head 2's pass (a delay time of 1200 ms: head 2 at 600 ms): the heads sit at the same
// places, so they keep playing at the bus's third (a jump would have faded them out and back in, head 2 at about a
// quarter of that).
TEST(Tape, EvenSpacingChangeKeepsHeadsPlaying) {
    const size_t imp = Samples(0.05), w = Samples(0.002);
    std::vector<float> x(imp + Samples(1.3), 0.0f), y(x.size());
    x[imp] = kAmp;
    HeadsRig r(15.0f, float(btdsp::kMultivoxSpacing), 1200.0f);
    const size_t sw = imp + Samples(0.6) - Samples(0.015);
    r.Feed(x, y, 0, sw);
    r.Set(btparam::kDelayTapeSpacing, float(btdsp::kBinsonSpacing));
    r.Feed(x, y, sw, x.size());
    const float g = btdsp::MultivoxBus(4);
    for (int k = 1; k < btdsp::kTapeHeads; ++k)
        EXPECT_NEAR(PeakNear(y, imp + size_t(std::lround(HeadSamples(btdsp::kBinsonSpacing, k, 1200.0))), w).second,
                    g * kAmp, 0.05f * g * kAmp)
            << "head " << k + 1;
}

// Multivox spacing at a delay time of 400 ms (head 1 at d = 100 ms): the Repeat heads feed the loop whatever plays.
// Head 1 heard, head 2 alone feeding back at 50 %: head 1's pass is not fed back (nothing at 2d), head 2's is, heard
// through head 1 at 3d. At RE-301 spacing (533 ms: head 1 at 100 ms) the Repeat heads are ignored and head 1 feeds
// back (its second pass at 2d).
TEST(Tape, MultivoxRepeatHeadsFeedTheLoopAlone) {
    const size_t imp = Samples(0.05), d = Samples(0.1), w = Samples(0.002);
    std::vector<float> x(imp + 4 * d, 0.0f);
    x[imp] = kAmp;
    HeadsRig r(1.0f, float(btdsp::kMultivoxSpacing), 400.0f, 50.0f, 2.0f);
    const std::vector<float> y = r.Render(x);
    EXPECT_NEAR(PeakNear(y, imp + d, w).second, kAmp, 0.02f * kAmp);
    EXPECT_LT(PeakNear(y, imp + 2 * d, w).second, 1e-6f);
    EXPECT_NEAR(PeakNear(y, imp + 3 * d, w).second, 0.5f * kAmp, 0.03f * kAmp);
    HeadsRig re(1.0f, 1.0f, 533.0f, 50.0f, 2.0f);
    EXPECT_NEAR(PeakNear(re.Render(x), imp + 2 * d, w).second, 0.5f * kAmp, 0.03f * kAmp);
}

// Multivox spacing at a delay time of 400 ms (heads at 100 to 400 ms), Repeat heads with no Echo head: the loop runs
// unheard (the output exactly 0), and switching head 1 on brings it in.
TEST(Tape, MultivoxRepeatsWithoutEchoRunUnheard) {
    std::vector<float> x = Sine(Samples(0.5), 220.0f, kAmp);
    x.resize(Samples(1.0), 0.0f);
    std::vector<float> y(x.size());
    const size_t sw = Samples(0.7);
    HeadsRig r(0.0f, float(btdsp::kMultivoxSpacing), 400.0f, 50.0f, 15.0f);
    r.Feed(x, y, 0, sw);
    float silent = 0.0f;
    for (size_t i = 0; i < sw; ++i) silent = std::max(silent, std::fabs(y[i]));
    EXPECT_EQ(silent, 0.0f);
    r.Set(btparam::kDelayTapeHeads, 1.0f);
    r.Feed(x, y, sw, x.size());
    float heard = 0.0f;
    for (size_t i = Samples(0.75); i < x.size(); ++i) heard = std::max(heard, std::fabs(y[i]));
    EXPECT_GT(heard, 0.05f * kAmp);
}

// Multivox spacing with head 1 alone heard and feeding back: both buses at exactly unity, so the output is
// bit-identical to the RE-201 one-head delay with head 1 at the same place (2 400 samples: 68.75 ms at RE-201, 100 ms
// at Multivox).
TEST(Tape, MultivoxOneHeadIsExact) {
    ASSERT_EQ(btdsp::TapeHeadPlace(0, 0) * 6600.0f, btdsp::TapeHeadPlace(btdsp::kMultivoxSpacing, 0) * 9600.0f);
    const std::vector<float> x = Noise(Samples(1.0), kAmp, 23);
    HeadsRig ref(1.0f, 0.0f, 68.75f, 50.0f);
    const std::vector<float> a = ref.Render(x);
    HeadsRig mvx(1.0f, float(btdsp::kMultivoxSpacing), 100.0f, 50.0f, 1.0f);
    const std::vector<float> b = mvx.Render(x);
    EXPECT_EQ(std::memcmp(a.data(), b.data(), x.size() * sizeof(float)), 0);
}

// With no head the delay is silent, whatever the feedback.
TEST(Tape, NoHeadsNoRepeats) {
    std::vector<float> x = Sine(Samples(0.5), 220.0f, kAmp);
    x.resize(Samples(2.0), 0.0f);
    HeadsRig r(0.0f, 0.0f, 100.0f, 90.0f);
    const std::vector<float> y = r.Render(x);
    float peak = 0.0f;
    for (float v : y) peak = std::max(peak, std::fabs(v));
    EXPECT_EQ(peak, 0.0f);
}

// Back to head 1 alone (feedback 0, so the line holds only the input): once heads 2 and 3 have faded out, the output is
// bit-identical to a delay that only ever played head 1.
TEST(Tape, HeadOneAloneAgainIsExact) {
    const std::vector<float> x = Noise(Samples(1.5), kAmp, 21);
    const size_t sw = Samples(0.5);
    HeadsRig ref(1.0f, 0.0f, 100.0f);
    const std::vector<float> a = ref.Render(x);
    HeadsRig r(7.0f, 0.0f, 100.0f);
    std::vector<float> b(x.size());
    r.Feed(x, b, 0, sw);
    r.Set(btparam::kDelayTapeHeads, 1.0f);
    r.Feed(x, b, sw, x.size());
    const size_t from = sw + Samples(0.03);  // the 20 ms fade and a control tick
    EXPECT_EQ(std::memcmp(a.data() + from, b.data() + from, (x.size() - from) * sizeof(float)), 0);
}

// Reverse with all three heads, head 2 switched off at offsets that catch its grains mid-crossfade: the other heads'
// grains keep launching, so an impulse after the switch comes back reversed within two windows (a stopped head's
// crossfade must not hold their launches; it used to, and their grains ran on through the whole line).
TEST(Tape, ReverseHeadsSurviveAHeadSwitchedOff) {
    const size_t hop = Samples(0.1), sw = Samples(0.5), imp = sw + Samples(0.5);
    std::vector<float> x(imp + Samples(0.3), 0.0f);
    x[imp] = kAmp;
    for (size_t o = 0; o < hop; o += Samples(0.004)) {
        SCOPED_TRACE(o);
        HeadsRig r(7.0f, 0.0f, 100.0f);
        r.Set(btparam::kDelayMode, 0.0f);
        std::vector<float> y(x.size());
        r.Feed(x, y, 0, sw + o);
        r.Set(btparam::kDelayTapeHeads, 5.0f);
        r.Feed(x, y, sw + o, x.size());
        float peak = 0.0f;
        for (size_t i = imp; i < imp + 2 * hop + Samples(0.06); ++i) peak = std::max(peak, std::fabs(y[i]));
        EXPECT_GT(peak, 0.5f * kAmp);
    }
}

// Reverse heads across a type change racing a time change, at color 0 (no wobble clamp): heads 2 and 3 never read
// ahead of head 1 or the slot being written. Digital to tape during a digital time crossfade (head 1 still at the
// old time when heads 2 and 3 switch on), and tape heads to digital with a longer time in the same block (the heads
// still fading out when the crossfade lands). The line is full first (its length and 1 s more of noise), so a read
// ahead of the write slot finds old samples, not zeros.
TEST(Tape, ReverseHeadsBoundedAcrossTypeAndTimeChanges) {
    const size_t at = btdsp::kDelaySamples + Samples(1.0);
    const std::vector<float> x = Noise(at + Samples(2.0), kAmp, 22);
    for (int toTape : {1, 0}) {
        SCOPED_TRACE(toTape);
        HeadsRig r(7.0f, 0.0f, 100.0f);
        r.Set(btparam::kDelayMode, 0.0f);
        if (toTape) r.Set(btparam::kDelayType, 2.0f);
        std::vector<float> y(x.size());
        r.Feed(x, y, 0, at);
        r.Set(btparam::kDelayTime, 1500.0f);
        if (toTape) {
            r.Feed(x, y, at, at + Samples(0.01));  // half way through the digital crossfade
            r.Set(btparam::kDelayType, 1.0f);
            r.Feed(x, y, at + Samples(0.01), x.size());
        } else {
            r.Set(btparam::kDelayType, 2.0f);
            r.Feed(x, y, at, x.size());
        }
        float peak = 0.0f;
        for (float v : y) peak = std::max(peak, std::fabs(v));
        EXPECT_LE(peak, 2.0f);
    }
}

// Factory tape (heads and spacing untouched: head 3 alone at RE-201) echoes at the delay time, 350 ms; heads 1 and 2
// are silent.
TEST(Tape, FactoryPlaysHeadThreeAtTheDelayTime) {
    const size_t imp = Samples(0.05), w = Samples(0.002);
    std::vector<float> x(imp + Samples(0.45), 0.0f);
    x[imp] = kAmp;
    TapeRig r(0.0f);
    const std::vector<float> y = r.Render(x);
    const auto [p, a] = PeakNear(y, imp + size_t(std::lround(HeadSamples(0, 2, 350.0))), w);
    EXPECT_NEAR(double(p), double(imp) + HeadSamples(0, 2, 350.0), 1.0);
    EXPECT_NEAR(a, kAmp, 0.05f * kAmp);
    for (int k : {0, 1})
        EXPECT_LT(PeakNear(y, imp + size_t(std::lround(HeadSamples(0, k, 350.0))), w).second, 1e-6f) << "head " << k + 1;
}

// At the longest delay time every spacing's farthest head plays alone at exactly 2 s (192 000 samples), at unity (a
// lone head on a four-head spacing's bus is at 1.0).
TEST(Tape, FarthestHeadAtMaxDelayTime) {
    const size_t imp = Samples(0.05), w = Samples(0.002), at = imp + Samples(2.0);
    std::vector<float> x(at + Samples(0.01), 0.0f);
    x[imp] = kAmp;
    for (int s = 0; s < btdsp::kTapeSpacings; ++s) {
        SCOPED_TRACE(testing::Message() << "spacing " << s);
        HeadsRig r(float(1 << (btdsp::kTapeHeadCount[s] - 1)), float(s), 2000.0f);
        const std::vector<float> y = r.Render(x);
        const auto [p, a] = PeakNear(y, at, w);
        EXPECT_NEAR(double(p), double(at), 1.0);
        EXPECT_NEAR(a, kAmp, 0.05f * kAmp);
    }
}

// RE-201 to RE-301 15 ms before head 3's pass: head 3 stays at the delay time, so it keeps playing at unity (a jump
// would have faded it out).
TEST(Tape, SpacingChangeKeepsTheFarthestHead) {
    const size_t imp = Samples(0.05), w = Samples(0.002);
    std::vector<float> x(imp + Samples(0.35), 0.0f), y(x.size());
    x[imp] = kAmp;
    HeadsRig r(4.0f, 0.0f, 300.0f);
    const size_t sw = imp + Samples(0.3) - Samples(0.015);
    r.Feed(x, y, 0, sw);
    r.Set(btparam::kDelayTapeSpacing, 1.0f);
    r.Feed(x, y, sw, x.size());
    EXPECT_NEAR(PeakNear(y, imp + Samples(0.3), w).second, kAmp, 0.05f * kAmp);
}

// Digital to tape: head 1 crossfades from the delay time to its RE-201 place (550 ms / 2.75 = 200 ms) instead of
// gliding there, so 0.1 s later an impulse comes back from exactly there at unity.
TEST(Tape, TypeChangeMovesHeadOneWithoutAGlide) {
    const size_t change = Samples(0.1), imp = Samples(0.2), w = Samples(0.01);
    std::vector<float> x(imp + Samples(0.25), 0.0f), y(x.size());
    x[imp] = kAmp;
    HeadsRig r(1.0f, 0.0f, 550.0f);
    r.Set(btparam::kDelayType, 2.0f);
    r.Feed(x, y, 0, change);
    r.Set(btparam::kDelayType, 1.0f);
    r.Feed(x, y, change, x.size());
    const auto [p, a] = PeakNear(y, imp + size_t(std::lround(HeadSamples(0, 0, 550.0))), w);
    EXPECT_NEAR(double(p), double(imp) + HeadSamples(0, 0, 550.0), 1.0);
    EXPECT_NEAR(a, kAmp, 0.05f * kAmp);
}

TEST(Tape, AgeZeroIsCleanFullAgeColors) {
    const std::vector<float> in = Sine(size_t(kFs), 220.0f, kAmp);
    const auto render = [&](float type, float color) {
        DelayRig r;
        r.e.SetParam(btparam::kDelayType, type);
        r.e.SetParam(btparam::kDelayColor, color);
        r.e.SetParam(btparam::kDelayTime, 100.0f);
        return r.Render(in);
    };
    const std::vector<float> digital = render(2.0f, 0.0f);
    const std::vector<float> fresh = render(1.0f, 0.0f);
    EXPECT_EQ(std::memcmp(digital.data(), fresh.data(), digital.size() * sizeof(float)), 0);
    const std::vector<float> worn = render(1.0f, 100.0f);
    EXPECT_NE(std::memcmp(digital.data(), worn.data(), digital.size() * sizeof(float)), 0);
}

TEST(Tape, ModulationWithinBounds) {
    const size_t period = Samples(0.1), n = 10 * size_t(kFs), d = Samples(0.05);  // 50 ms
    const size_t w = Samples(0.00833);  // the peak search's half window
    std::vector<float> in(n, 0.0f);
    for (size_t i = 0; i < n; i += period) in[i] = kAmp;
    const auto render = [&](bool wobble) {
        TapeRig r(100.0f);
        r.e.SetParam(btparam::kDelayTime, 50.0f);
        r.e.SetParam(btparam::kDelayTapeDropouts, 0.0f);
        if (!wobble) {
            r.e.SetParam(btparam::kDelayTapeWow, 0.0f);
            r.e.SetParam(btparam::kDelayTapeFlutter, 0.0f);
        }
        std::vector<float> out(n);
        r.Feed(in, out, 0, n);
        return out;
    };
    const std::vector<float> mod = render(true), ref = render(false);
    const auto peak = [w](const std::vector<float>& y, size_t c) {
        size_t p = c - w;
        for (size_t i = c - w; i <= c + w; ++i)
            if (std::fabs(y[i]) > std::fabs(y[p])) p = i;
        return double(p);
    };
    double maxDev = 0.0;
    for (size_t c = d; c + w < n; c += period) maxDev = std::max(maxDev, std::fabs(peak(mod, c) - peak(ref, c)));
    EXPECT_LE(maxDev, 0.002 * kFs + 0.0001 * kFs + 2.0);  // 2 ms wow + 0.1 ms flutter, +2
    EXPECT_GE(maxDev, 0.001 * kFs);
}

// Tape glides the pitch on a time change at any age (the transport, not the color); digital crossfades at pitch.
TEST(Tape, TimeChangeGlides) {
    const size_t sec = size_t(kFs), at = sec;
    const std::vector<float> in = Sine(3 * sec, 220.0f, kAmp);
    const auto render = [&](float type, float color) {
        DelayRig r;
        r.e.SetParam(btparam::kDelayType, type);
        r.e.SetParam(btparam::kDelayColor, color);
        r.e.SetParam(btparam::kDelayTapeWow, 0.0f);
        r.e.SetParam(btparam::kDelayTapeFlutter, 0.0f);
        r.e.SetParam(btparam::kDelayTapeDropouts, 0.0f);
        r.e.SetParam(btparam::kDelayTapeHiss, -90.0f);
        r.e.SetParam(btparam::kDelayTime, 100.0f);
        std::vector<float> out(in.size());
        r.Feed(in, out, 0, at);
        r.e.SetParam(btparam::kDelayTime, 300.0f);
        r.Feed(in, out, at, in.size());
        return out;
    };
    EXPECT_LT(Frequency(render(1.0f, 100.0f), at + Samples(0.05), at + Samples(0.15)), 165.0);
    EXPECT_LT(Frequency(render(1.0f, 0.0f), at + Samples(0.05), at + Samples(0.15)), 165.0);
    EXPECT_NEAR(Frequency(render(2.0f, 0.0f), at + Samples(0.05), at + Samples(0.15)), 220.0, 0.03 * 220.0);

    const size_t change = Samples(0.1), imp = change + Samples(1.5);  // 1.5 s after the change
    std::vector<float> x(imp + Samples(0.42), 0.0f), y(x.size());
    x[imp] = kAmp;
    TapeRig r(100.0f);
    r.e.SetParam(btparam::kDelayTapeWow, 0.0f);
    r.e.SetParam(btparam::kDelayTapeFlutter, 0.0f);
    r.e.SetParam(btparam::kDelayTapeDropouts, 0.0f);
    r.e.SetParam(btparam::kDelayTapeHiss, -90.0f);
    r.e.SetParam(btparam::kDelayTime, 100.0f);
    r.Feed(x, y, 0, change);
    r.e.SetParam(btparam::kDelayTime, 300.0f);
    r.Feed(x, y, change, x.size());
    size_t p = imp;
    for (size_t i = imp; i < y.size(); ++i)
        if (std::fabs(y[i]) > std::fabs(y[p])) p = i;
    // 0.125 ms: the lowpass adds about 0.08 ms of group delay.
    EXPECT_NEAR(double(p), double(imp + Samples(0.3)), 0.000125 * kFs);
}

// A long time change lands on the new time exactly: the head's glide does not stall short of a far target.
TEST(Tape, LongTimeChangeLandsOnTarget) {
    const size_t change = Samples(0.1), imp = change + 6 * size_t(kFs);  // the glide covers 1.9 s in about 3.8 s
    std::vector<float> x(imp + Samples(2.0) + Samples(0.042), 0.0f), y(x.size());
    x[imp] = kAmp;
    TapeRig r(100.0f);
    r.e.SetParam(btparam::kDelayTapeWow, 0.0f);
    r.e.SetParam(btparam::kDelayTapeFlutter, 0.0f);
    r.e.SetParam(btparam::kDelayTapeDropouts, 0.0f);
    r.e.SetParam(btparam::kDelayTapeHiss, -90.0f);
    r.e.SetParam(btparam::kDelayTime, 100.0f);
    r.Feed(x, y, 0, change);
    r.e.SetParam(btparam::kDelayTime, 2000.0f);
    r.Feed(x, y, change, x.size());
    size_t p = imp;
    for (size_t i = imp; i < y.size(); ++i)
        if (std::fabs(y[i]) > std::fabs(y[p])) p = i;
    EXPECT_NEAR(double(p), double(imp + Samples(2.0)), 0.000125 * kFs);
}

TEST(Tape, MaxAgeFeedbackStaysBounded) {
    const size_t sec = size_t(kFs);
    for (float fb : {100.0f, 110.0f}) {
        SCOPED_TRACE(fb);
        std::vector<float> in = Noise(sec, 1.0f, 3);
        in.resize(6 * sec, 0.0f);
        std::vector<float> out(in.size());
        TapeRig r(100.0f);
        r.e.SetParam(btparam::kDelayTime, 300.0f);
        r.e.SetParam(btparam::kDelayFeedback, fb);
        r.Feed(in, out, 0, in.size());
        float peak = 0.0f;
        size_t bad = 0;
        for (float v : out) {
            bad += !std::isfinite(v);
            peak = std::max(peak, std::fabs(v));
        }
        EXPECT_EQ(bad, 0u);
        EXPECT_LE(peak, 2.0f);  // limiter 1.0 x Hermite overshoot 1.25 x the 3 dB bump
        if (fb > 100.0f) EXPECT_GT(Rms(out, 5 * sec, 6 * sec), 0.01);
        else EXPECT_LE(Rms(out, 5 * sec, 6 * sec), Rms(out, 0, sec));
    }
}

TEST(Tape, HissLevelAndGate) {
    const size_t sec = size_t(kFs);
    std::vector<float> in = Sine(sec, 220.0f, kAmp);
    in.resize(4 * sec, 0.0f);
    const auto render = [&](float hissDb) {
        TapeRig r(100.0f);
        r.e.SetParam(btparam::kDelayTime, 100.0f);
        r.e.SetParam(btparam::kDelayTapeDropouts, 0.0f);
        r.e.SetParam(btparam::kDelayTapeHiss, hissDb);
        return r.Render(in);
    };
    const std::vector<float> loud = render(-40.0f), quiet = render(-90.0f);
    std::vector<float> diff(in.size());
    for (size_t i = 0; i < in.size(); ++i) diff[i] = loud[i] - quiet[i];
    const double hiss = Rms(diff, Samples(0.2), sec);
    EXPECT_GE(hiss, 0.0089);  // -40 dBFS +-1 dB, the gate fully open
    EXPECT_LE(hiss, 0.0112);
    size_t nonzero = 0;
    for (size_t i = 3 * sec; i < 4 * sec; ++i) nonzero += loud[i] != 0.0f;
    EXPECT_EQ(nonzero, 0u);
}

TEST(Tape, DropoutsOnlyAtHighAge) {
    const std::vector<float> in = Sine(20 * size_t(kFs), 220.0f, kAmp);
    const auto events = [&](float color) {
        TapeRig r(color);
        r.e.SetParam(btparam::kDelayTime, 100.0f);
        r.e.SetParam(btparam::kDelayTapeDropouts, 30.0f);
        r.e.SetParam(btparam::kDelayTapeWow, 0.0f);
        r.e.SetParam(btparam::kDelayTapeFlutter, 0.0f);
        r.e.SetParam(btparam::kDelayTapeHiss, -90.0f);
        std::vector<float> out(in.size());
        r.Feed(in, out, 0, in.size());
        std::vector<double> w;
        for (size_t i = size_t(0.2f * kFs); i + 480 <= out.size(); i += 480) w.push_back(Rms(out, i, i + 480));
        std::vector<double> sorted = w;
        std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
        const double thr = 0.7 * sorted[sorted.size() / 2];
        int n = 0;
        for (size_t k = 1; k < w.size(); ++k) n += w[k] < thr && w[k - 1] >= thr;
        return n;
    };
    const int worn = events(100.0f);
    EXPECT_GE(worn, 3);
    EXPECT_LE(worn, 25);
    EXPECT_EQ(events(44.0f), 0);
}

// delay_tape_scope all colors the dry (the input, before the delay mix): a 5 kHz note through the HF loss (2.5 kHz at
// age 1, 12 dB down an octave above) and the saturation. Repeats leave the dry bit-exact.
TEST(Tape, AllColorsTheDry) {
    const std::vector<float> in = Sine(Samples(1.0), 5000.0f, kAmp);
    const size_t from = Samples(0.5), to = Samples(1.0);
    const auto render = [&](float scope) {
        TapeRig r(100.0f);
        r.Set(btparam::kDelayTapeScope, scope);
        r.Set(btparam::kDelayMix, 0.0f);
        r.Set(btparam::kDelayTapeWow, 0.0f);
        r.Set(btparam::kDelayTapeFlutter, 0.0f);
        r.Set(btparam::kDelayTapeDropouts, 0.0f);
        return r.Render(in);
    };
    EXPECT_EQ(MaxAbsDiff(render(0.0f), in, 0, to), 0.0f);
    const double a = Amplitude(render(1.0f), from, to, 5000.0);
    EXPECT_GE(a, 0.1 * kAmp);
    EXPECT_LE(a, 0.5 * kAmp);
}

// The saturation is symmetric (no 2nd harmonic) and fully wet from 10 % of knob 6, its drive in dB proportional to
// age: a 1 kHz note at kAmp on the dry (scope all, tone at its 12 kHz maximum) carries its 3rd harmonic at about
// -35 dB at color 50 (6 dB drive) and -24 dB at color 100 (12 dB).
TEST(Tape, SaturationSymmetricFollowsAge) {
    const std::vector<float> in = Sine(Samples(1.0), 1000.0f, kAmp);
    const size_t from = Samples(0.5), to = Samples(1.0);
    const auto ratios = [&](float color) {
        TapeRig r(color);
        r.Set(btparam::kDelayTapeScope, 1.0f);
        r.Set(btparam::kDelayMix, 0.0f);
        r.Set(btparam::kDelayTapeWow, 0.0f);
        r.Set(btparam::kDelayTapeFlutter, 0.0f);
        r.Set(btparam::kDelayTapeDropouts, 0.0f);
        r.Set(btparam::kDelayTapeHiss, -90.0f);
        r.Set(btparam::kDelayTapeTone, 12000.0f);
        const std::vector<float> y = r.Render(in);
        const double h1 = Amplitude(y, from, to, 1000.0);
        return std::pair<double, double>{Amplitude(y, from, to, 2000.0) / h1, Amplitude(y, from, to, 3000.0) / h1};
    };
    const auto [h2Noon, h3Noon] = ratios(50.0f);
    const auto [h2Full, h3Full] = ratios(100.0f);
    EXPECT_LE(h2Noon, 1e-3);
    EXPECT_LE(h2Full, 1e-3);
    EXPECT_GE(h3Noon, 0.013);
    EXPECT_LE(h3Noon, 0.025);
    EXPECT_GE(h3Full, 0.045);
    EXPECT_LE(h3Full, 0.08);
}

// With all, wow wobbles the dry too.
TEST(Tape, AllWobblesTheDry) {
    const std::vector<float> in = Sine(Samples(1.0), 1000.0f, kAmp);
    const auto render = [&](float wow) {
        TapeRig r(100.0f);
        r.Set(btparam::kDelayTapeScope, 1.0f);
        r.Set(btparam::kDelayMix, 0.0f);
        r.Set(btparam::kDelayTapeWow, wow);
        r.Set(btparam::kDelayTapeFlutter, 0.0f);
        r.Set(btparam::kDelayTapeDropouts, 0.0f);
        r.Set(btparam::kDelayTapeHiss, -90.0f);
        return r.Render(in);
    };
    EXPECT_GE(MaxAbsDiff(render(5.0f), render(0.0f), Samples(0.5), Samples(1.0)), 0.05f);
}

// With all, the loop is clean: the second repeat is the first at the feedback gain. With repeats, each pass through
// the loop colors it again, so the second repeat is not the first scaled.
TEST(Tape, AllKeepsTheLoopClean) {
    const auto err = [](float scope) {
        TapeRig r(100.0f);
        r.Set(btparam::kDelayTapeScope, scope);
        r.Set(btparam::kDelayTapeWow, 0.0f);
        r.Set(btparam::kDelayTapeFlutter, 0.0f);
        r.Set(btparam::kDelayTapeDropouts, 0.0f);
        r.Set(btparam::kDelayTapeHiss, -90.0f);
        return SecondRepeatError(r, 1000.0f);
    };
    EXPECT_LE(err(1.0f), 0.01f);
    EXPECT_GE(err(0.0f), 0.01f);
}
