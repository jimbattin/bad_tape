// The digital color's glitches (delay_crush_glitch_*, dsp/glitch.h) through btdsp::Engine: random 200 ms bursts,
// bit-exact outside them, replacing knob 6's amount (a glitch amount of 0 over knob 6 at 100 % leaves exactly the clean
// delay); with delay_crush_scope all on the dry as they happen and on the wet one delay time later, while scope repeats
// leaves the dry exact; on the MIDI clock's beats from its start, again after a restart, none without a clock and the
// beats ignored in time mode; a length in beats, the same when the tempo arrives only after the first beat, and the ms
// range kept in time mode with no tempo.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;

// The digital type at knob 6 = color with the bitcrush pinned (as crush_test.cpp's CrushRig): the crush in the loop
// (scope repeats), 4 kHz hold rate, the anti-alias filter at 0.7 x the hold rate, wrap and bit inversion off.
struct GlitchRig : DelayRig {
    explicit GlitchRig(float color) {
        Set(btparam::kDelayColor, color);
        Set(btparam::kDelayCrushScope, 0.0f);
        Set(btparam::kDelayCrushRate, 4000.0f);
        Set(btparam::kDelayCrushAa, 0.7f);
        Set(btparam::kDelayCrushWrap, 0.0f);
        Set(btparam::kDelayCrushBits, 0.0f);
    }
};

// The glitch tests' input and window (10 ms).
std::vector<float> GlitchInput() { return Sine(Samples(20.0), 220.0f, kAmp); }
size_t GlitchWindow() { return Samples(0.01); }

bool SameWindow(const std::vector<float>& a, const std::vector<float>& b, size_t w) {
    const size_t win = GlitchWindow();
    return std::memcmp(a.data() + w * win, b.data() + w * win, win * sizeof(float)) == 0;
}

// Runs of consecutive windows where a and b differ: {first window, length}.
std::vector<std::pair<size_t, size_t>> DiffRuns(const std::vector<float>& a, const std::vector<float>& b) {
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t w = 0; w < a.size() / GlitchWindow(); ++w) {
        if (SameWindow(a, b, w)) continue;
        if (!out.empty() && out.back().first + out.back().second == w) ++out.back().second;
        else out.push_back({w, 1});
    }
    return out;
}

// GlitchRig at knob 6 = color and a 100 ms delay, with glitches of 200 ms at glitchColor %, rate a minute, no ramp; the
// crush scope and knob 1 (delay mix) as given.
std::vector<float> RenderGlitches(const std::vector<float>& in, float color, float rate, float glitchColor,
                                  float scope = 0.0f, float mix = 100.0f) {
    GlitchRig r(color);
    r.Set(btparam::kDelayTime, 100.0f);
    r.Set(btparam::kDelayCrushScope, scope);
    r.Set(btparam::kDelayMix, mix);
    r.Set(btparam::kDelayCrushGlitchRate, rate);
    r.Set(btparam::kDelayCrushGlitchMinTime, 200.0f);
    r.Set(btparam::kDelayCrushGlitchMaxTime, 200.0f);
    r.Set(btparam::kDelayCrushGlitchMinColor, glitchColor);
    r.Set(btparam::kDelayCrushGlitchMaxColor, glitchColor);
    r.Set(btparam::kDelayCrushGlitchRamp, 0.0f);
    return r.Render(in);
}

// GlitchRig at knob 6 = 0 with glitches of 200 ms at 100 %, no ramp, every 4 beats in beats mode, on the input (scope
// all) with knob 1 at 0, so the output is the dry and a glitch shows from its own window; delay_crush_glitch_sync, _rate
// and _length as given.
struct BeatGlitchRig : GlitchRig {
    BeatGlitchRig(float sync, float rate, float lengthBeats) : GlitchRig(0.0f) {
        Set(btparam::kDelayCrushScope, 1.0f);
        Set(btparam::kDelayMix, 0.0f);
        Set(btparam::kDelayCrushGlitchSync, sync);
        Set(btparam::kDelayCrushGlitchBeats, 4.0f);
        Set(btparam::kDelayCrushGlitchLength, lengthBeats);
        Set(btparam::kDelayCrushGlitchRate, rate);
        Set(btparam::kDelayCrushGlitchMinTime, 200.0f);
        Set(btparam::kDelayCrushGlitchMaxTime, 200.0f);
        Set(btparam::kDelayCrushGlitchMinColor, 100.0f);
        Set(btparam::kDelayCrushGlitchMaxColor, 100.0f);
        Set(btparam::kDelayCrushGlitchRamp, 0.0f);
    }
};

// Every run 200 ms long: 20 or 21 windows.
void ExpectGlitchLengths(const std::vector<std::pair<size_t, size_t>>& runs) {
    EXPECT_GE(runs.size(), 3u);
    EXPECT_LE(runs.size(), 25u);
    for (const auto& [first, length] : runs) {
        EXPECT_GE(length, 20u) << "at window " << first;
        EXPECT_LE(length, 21u) << "at window " << first;
    }
}

}  // namespace

// Glitches: 200 ms each, at 30 a minute on average, with no ramp. With knob 6 at 0 and the glitch amount at 100 %, the
// output differs from the clean delay only in bursts of 200 ms (20 or 21 10 ms windows): outside them the crush is
// inactive and passes its input bit-exactly. With knob 6 at 100 % and the glitch amount at 0, the same draws give
// glitches at the same times: the output first leaves knob 6's alone where the first burst starts, and inside every
// burst the crush is off, so the output is exactly the clean delay's. (After a burst the crush restarts cold, its
// hold phase reset, so it is not knob 6's alone bit for bit again.)
TEST(Glitch, ReplacesTheColorAtRandom) {
    const std::vector<float> in = GlitchInput();
    const std::vector<float> clean = RenderGlitches(in, 0.0f, 0.0f, 100.0f);
    const auto up = DiffRuns(RenderGlitches(in, 0.0f, 30.0f, 100.0f), clean);
    ExpectGlitchLengths(up);
    const std::vector<float> down = RenderGlitches(in, 100.0f, 30.0f, 0.0f);
    const auto replaced = DiffRuns(down, RenderGlitches(in, 100.0f, 0.0f, 0.0f));
    ASSERT_FALSE(replaced.empty());
    ASSERT_FALSE(up.empty());
    EXPECT_EQ(replaced.front().first, up.front().first);
    for (const auto& [first, length] : up)
        for (size_t w = first + 1; w + 1 < first + length; ++w)
            EXPECT_TRUE(SameWindow(down, clean, w)) << "window " << w;
}

// Scope all: the glitches land on the input crush. With knob 1 fully counter-clockwise the output is the dry alone, and
// it is crushed in 200 ms bursts as they happen; at 100 % the wet carries the same bursts one delay time (100 ms, 10
// windows; 11 where the read head's sample offset crosses a window edge) later, crushed once (feedback is 0). The
// crushed input passes the loop's 10 Hz DC blocker, whose state carries a residue of the burst (at most about 0.002)
// that takes some 200 ms more to fall below a float step: after its 200 ms each wet burst differs by under 0.005.
// Scope repeats leaves the dry exactly the input whatever the glitches.
TEST(Glitch, FollowsTheScopeAll) {
    const std::vector<float> in = GlitchInput();
    const auto dry = DiffRuns(RenderGlitches(in, 0.0f, 30.0f, 100.0f, 1.0f, 0.0f),
                              RenderGlitches(in, 0.0f, 0.0f, 100.0f, 1.0f, 0.0f));
    ExpectGlitchLengths(dry);
    const std::vector<float> wet = RenderGlitches(in, 0.0f, 30.0f, 100.0f, 1.0f, 100.0f);
    const std::vector<float> wetClean = RenderGlitches(in, 0.0f, 0.0f, 100.0f, 1.0f, 100.0f);
    const auto bursts = DiffRuns(wet, wetClean);
    ASSERT_EQ(bursts.size(), dry.size());
    const size_t win = GlitchWindow();
    for (size_t k = 0; k < dry.size(); ++k) {
        const auto [first, length] = bursts[k];
        EXPECT_GE(first, dry[k].first + 10) << "burst " << k;
        EXPECT_LE(first, dry[k].first + 11) << "burst " << k;
        EXPECT_GE(length, 20u) << "burst " << k;
        float tail = 0.0f;
        for (size_t i = (first + 21) * win; i < (first + length) * win; ++i)
            tail = std::max(tail, std::fabs(wet[i] - wetClean[i]));
        EXPECT_LT(tail, 0.005f) << "burst " << k;
    }
    const std::vector<float> repeats = RenderGlitches(in, 0.0f, 30.0f, 100.0f, 0.0f, 0.0f);
    const std::vector<float> repeatsClean = RenderGlitches(in, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f);
    EXPECT_EQ(std::memcmp(repeats.data(), repeatsClean.data(), in.size() * sizeof(float)), 0);
}

// Beats: the clock's beat k (from 1) every 0.5 s, the transport started again just before beat 7, glitches every 4
// beats, 200 ms at 100 % with no ramp, on the input (scope all) with knob 1 at 0, so the output is the dry and a glitch
// shows from its beat's own window. The song's beats 0 and 4 (k 1 and 5), then after the restart 0 and 4 again (k 7 and
// 11), glitch; nothing else does, though the time rate is at its maximum (ignored in beats mode). With no clock, beats
// mode never glitches; time mode at rate 0 ignores the beats.
TEST(Glitch, StartsOnTheClocksBeats) {
    const std::vector<float> in = Sine(Samples(7.0), 220.0f, kAmp);
    const size_t beat = Samples(0.5);
    const auto render = [&](float sync, float rate, bool clock) {
        BeatGlitchRig r(sync, rate, 0.0f);
        std::vector<float> out(in.size());
        uint32_t beats = 0, origin = 0;
        for (size_t i = 0; i < in.size(); i += kBlock) {
            if (clock && i > 0 && i % beat == 0) {
                if (i / beat == 7) origin = beats;  // Start
                r.e.SetClockBeats(++beats, origin);
            }
            r.Process(in.data() + i, out.data() + i, std::min(kBlock, in.size() - i));
        }
        return out;
    };
    const std::vector<float> clean = render(0.0f, 0.0f, false);
    const auto runs = DiffRuns(render(1.0f, 120.0f, true), clean);
    const size_t perBeat = beat / GlitchWindow();
    const size_t expected[] = {1, 5, 7, 11};
    ASSERT_EQ(runs.size(), std::size(expected));
    for (size_t k = 0; k < runs.size(); ++k) {
        EXPECT_EQ(runs[k].first, expected[k] * perBeat) << "glitch " << k;
        EXPECT_GE(runs[k].second, 20u) << "glitch " << k;
        EXPECT_LE(runs[k].second, 21u) << "glitch " << k;
    }
    const std::vector<float> noClock = render(1.0f, 120.0f, false);
    EXPECT_EQ(std::memcmp(noClock.data(), clean.data(), in.size() * sizeof(float)), 0);
    const std::vector<float> timeMode = render(0.0f, 0.0f, true);
    EXPECT_EQ(std::memcmp(timeMode.data(), clean.data(), in.size() * sizeof(float)), 0);
}

// Length in beats: glitches on every 4th beat of a 500 ms clock (beats k = 1, 5, 9, 13 from 0.5 s), each 3 beats long
// (1.5 s: 150 windows, 151 as the input crush takes its amount one sample after the tick), not the 200 ms of the ms
// range. A fresh clock measures its tempo over its first 25 ticks, after its first beat: a glitch started then is
// stretched to the 3 beats, the output the same as with the tempo known from the start. With no tempo, time mode keeps
// the ms range: the output the same as with Length at 0.
TEST(Glitch, LastsBeats) {
    const std::vector<float> in = Sine(Samples(8.5), 220.0f, kAmp);
    const size_t beat = Samples(0.5);
    constexpr size_t kNever = ~size_t(0);
    // tempoFrom: the first sample index the engine is told the 500 ms beat.
    const auto render = [&](float sync, float rate, float lengthBeats, bool clock, size_t tempoFrom) {
        BeatGlitchRig r(sync, rate, lengthBeats);
        std::vector<float> out(in.size());
        uint32_t beats = 0;
        for (size_t i = 0; i < in.size(); i += kBlock) {
            if (i == tempoFrom) r.e.SetClockBeatMs(500.0f);
            if (clock && i > 0 && i % beat == 0) r.e.SetClockBeats(++beats, 0);
            r.Process(in.data() + i, out.data() + i, std::min(kBlock, in.size() - i));
        }
        return out;
    };
    const std::vector<float> clean = render(0.0f, 0.0f, 0.0f, false, kNever);
    const std::vector<float> known = render(1.0f, 0.0f, 3.0f, true, 0);
    const auto runs = DiffRuns(known, clean);
    const size_t perBeat = beat / GlitchWindow();
    const size_t expected[] = {1, 5, 9, 13};
    ASSERT_EQ(runs.size(), std::size(expected));
    for (size_t k = 0; k < runs.size(); ++k) {
        EXPECT_EQ(runs[k].first, expected[k] * perBeat) << "glitch " << k;
        EXPECT_GE(runs[k].second, 3 * perBeat) << "glitch " << k;
        EXPECT_LE(runs[k].second, 3 * perBeat + 1) << "glitch " << k;
    }
    const std::vector<float> late = render(1.0f, 0.0f, 3.0f, true, beat + kBlock);
    EXPECT_EQ(std::memcmp(late.data(), known.data(), in.size() * sizeof(float)), 0);
    const std::vector<float> noTempo = render(0.0f, 30.0f, 3.0f, false, kNever);
    const std::vector<float> msRange = render(0.0f, 30.0f, 0.0f, false, kNever);
    EXPECT_NE(std::memcmp(msRange.data(), clean.data(), in.size() * sizeof(float)), 0);
    EXPECT_EQ(std::memcmp(noTempo.data(), msRange.data(), in.size() * sizeof(float)), 0);
}
