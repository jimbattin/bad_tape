// The digital type's knob 6 color (delay_type 2, dsp/crush.h) through btdsp::Engine and on its own: the bitcrush
// staircase with the open option off and on, open letting the hold alias, clock following the delay time, bit inversion
// without DC falling silent with the repeats, wrap folding an overload to the other rail, the bit depth's hysteresis,
// and delay_crush_scope all crushing the dry and the reverb's input while the loop stays clean; the glitches
// (delay_crush_glitch_*) replacing knob 6's amount at random, following the scope, on the MIDI clock's beats, and
// lasting a number of its beats.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;

// The digital type at knob 6 = color with the bitcrush pinned, not at its factory defaults: the crush in the loop
// (scope repeats), 4 kHz hold rate, the anti-alias filter at 0.7 x the hold rate (2.8 kHz), wrap and bit inversion
// off; open and clock at their defaults.
struct CrushRig : DelayRig {
    explicit CrushRig(float color) {
        Set(btparam::kDelayColor, color);
        Set(btparam::kDelayCrushScope, 0.0f);
        Set(btparam::kDelayCrushRate, 4000.0f);
        Set(btparam::kDelayCrushAa, 0.7f);
        Set(btparam::kDelayCrushWrap, 0.0f);
        Set(btparam::kDelayCrushBits, 0.0f);
    }
};

}  // namespace

// Knob 6 fully clockwise on the digital type holds at 4 kHz with 4 bits (CrushRig). With the open option off, the
// anti-imaging filter smooths the hold's staircase; open leaves it bare. Without the filter the steps put the RMS
// second difference at about 0.02; the smoothed signal stays far below.
TEST(Crush, ColorCrushes) {
    const std::vector<float> in = Sine(size_t(kFs), 220.0f, kAmp);
    const auto render = [&](float color, float open) {
        CrushRig r(color);
        r.Set(btparam::kDelayTime, 100.0f);
        r.Set(btparam::kDelayCrushOpen, open);
        return r.Render(in);
    };
    const auto fizz = [](const std::vector<float>& y) {
        double acc = 0.0;
        const size_t from = Samples(0.2);
        for (size_t i = from; i < y.size(); ++i) {
            const double d2 = double(y[i]) - 2.0 * y[i - 1] + y[i - 2];
            acc += d2 * d2;
        }
        return std::sqrt(acc / double(y.size() - from));
    };
    const std::vector<float> clean = render(0.0f, 1.0f);
    const std::vector<float> smoothed = render(100.0f, 0.0f);
    EXPECT_NE(std::memcmp(clean.data(), smoothed.data(), clean.size() * sizeof(float)), 0);
    EXPECT_LT(fizz(smoothed), 0.005);
    EXPECT_GT(fizz(render(100.0f, 1.0f)), 0.01);
}

// Open: a 9 kHz note held at 4 kHz folds down to 1 kHz. The anti-alias filter (2-pole at 2.8 kHz) takes about 16 dB
// off it; opened, it folds down at almost the note's level.
TEST(Crush, OpenLetsTheHoldAlias) {
    const size_t from = Samples(0.5), to = Samples(1.0);
    const auto alias = [&](float open) {
        CrushRig r(100.0f);
        r.Set(btparam::kDelayTime, 100.0f);
        r.Set(btparam::kDelayCrushOpen, open);
        std::vector<float> out(to);
        r.Feed(Sine(to, 9000.0f, kAmp), out, 0, to);
        return Amplitude(out, from, to, 1000.0);
    };
    const double closed = alias(0.0f), opened = alias(1.0f);
    EXPECT_GE(opened, 0.5 * kAmp);
    EXPECT_GE(opened, 4.0 * closed);
}

// Clock: the hold rate is delay_crush_rate (4 kHz here) at a 1 s delay and halves at 2 s, where a 2.5 kHz note folds
// down to 500 Hz instead of 1.5 kHz. Open is off, so the anti-imaging filter keeps the hold's images out of the way.
TEST(Crush, ClockFollowsTheDelayTime) {
    const size_t from = Samples(2.5), to = Samples(3.0);
    const auto render = [&](float clock) {
        CrushRig r(100.0f);
        r.Set(btparam::kDelayTime, 2000.0f);
        r.Set(btparam::kDelayCrushClock, clock);
        r.Set(btparam::kDelayCrushOpen, 0.0f);
        std::vector<float> out(to);
        r.Feed(Sine(to, 2500.0f, kAmp), out, 0, to);
        return out;
    };
    const std::vector<float> fixed = render(0.0f), clocked = render(1.0f);
    EXPECT_GE(Amplitude(fixed, from, to, 1500.0), 5.0 * Amplitude(fixed, from, to, 500.0));
    EXPECT_GE(Amplitude(clocked, from, to, 500.0), 5.0 * Amplitude(clocked, from, to, 1500.0));
}

// Bit inversion (bits) changes the repeats without shifting their DC and falls silent with them: once the repeats are
// gone the output is exactly 0.
TEST(Crush, BitInversionFallsSilentWithTheRepeats) {
    std::vector<float> in = Sine(Samples(0.5), 220.0f, 2.0f * kAmp);
    in.resize(Samples(4.0), 0.0f);
    const auto render = [&](float bits) {
        CrushRig r(100.0f);
        r.Set(btparam::kDelayTime, 100.0f);
        r.Set(btparam::kDelayFeedback, 50.0f);
        r.Set(btparam::kDelayCrushBits, bits);
        return r.Render(in);
    };
    const std::vector<float> plain = render(0.0f), inverted = render(1.0f);
    EXPECT_GE(MaxAbsDiff(plain, inverted, 0, in.size()), 0.03f);
    const size_t active = Samples(1.5);  // the note and its repeats
    double dc = 0.0;
    for (size_t i = 0; i < active; ++i) dc += double(inverted[i]) - plain[i];
    EXPECT_LE(std::fabs(dc / double(active)), 1e-3);
    for (size_t i = Samples(3.5); i < in.size(); ++i) ASSERT_EQ(inverted[i], 0.0f) << i;
}

// Scope all: the crush sits on the chain's input, so the dry and every reverb input are crushed. A 9 kHz note held at
// 4 kHz with open on (the factory value) folds down to 1 kHz; scope repeats leaves the dry exactly the input. With
// knob 1 fully counter-clockwise the reverb's default (mix) input is the crushed dry, and knob 6 sets how hard: at
// color 0 the input crush is off and a linear reverb adds no 1 kHz. On the dry tap the reverb gets crushed sound too.
TEST(Crush, AllCrushesTheDryAndTheReverbInput) {
    const size_t from = Samples(0.5), to = Samples(1.0);
    const std::vector<float> in = Sine(to, 9000.0f, kAmp);
    const auto render = [&](float scope, float color, float delayMix, float reverbMix, float routing) {
        CrushRig r(color);
        r.Set(btparam::kDelayCrushScope, scope);
        r.Set(btparam::kDelayMix, delayMix);
        r.Set(btparam::kReverbMix, reverbMix);
        r.Set(btparam::kRouting, routing);
        r.Set(btparam::kDelayTime, 100.0f);
        std::vector<float> out(to);
        r.Feed(in, out, 0, to);
        return out;
    };
    const auto alias = [&](const std::vector<float>& y) { return Amplitude(y, from, to, 1000.0); };
    EXPECT_EQ(MaxAbsDiff(render(0.0f, 100.0f, 0.0f, 0.0f, 1.0f), in, 0, to), 0.0f);
    EXPECT_GE(alias(render(1.0f, 100.0f, 0.0f, 0.0f, 1.0f)), 0.5 * kAmp);
    EXPECT_GE(alias(render(1.0f, 100.0f, 0.0f, 100.0f, 1.0f)), 10.0 * alias(render(1.0f, 0.0f, 0.0f, 100.0f, 1.0f)));
    EXPECT_GE(alias(render(1.0f, 100.0f, 0.0f, 100.0f, 2.0f)), 10.0 * alias(render(0.0f, 100.0f, 0.0f, 100.0f, 2.0f)));
}

// Scope all keeps the feedback loop clean: each repeat is crushed once, on the way in, so the second repeat is half
// the first (50 % feedback) up to the loop's DC blocker (about 0.008 here). Scope repeats re-quantises the second
// repeat at 4 bits (about 0.038). The bound sits halfway.
TEST(Crush, AllKeepsTheLoopClean) {
    const auto err = [](float scope) {
        CrushRig r(100.0f);
        r.Set(btparam::kDelayCrushScope, scope);
        return SecondRepeatError(r, 220.0f);
    };
    const float all = err(1.0f), repeats = err(0.0f);
    EXPECT_LE(all, 0.023f);
    EXPECT_GE(repeats, 0.023f);
}

// Wrap: a signal driven past full scale wraps to the opposite rail instead of clipping. DC 0.5 at 24 dB drive is 7.9:
// clipped it holds near +1 / drive, wrapped at 7.9 - 8 = -0.1, one negative 4-bit step.
TEST(Crush, WrapFoldsOverloadToTheOtherRail) {
    const auto settle = [](float wrap) {
        btdsp::Crush c;
        c.Init(kFs);
        btdsp::CrushSettings s;
        s.amount = 1.0f;
        s.driveDb = 24.0f;
        s.wrap = wrap;
        c.Set(s);
        float y = 0.0f;
        for (size_t i = 0; i < Samples(0.1); ++i) y = c.Process(0.5f);
        return y;
    };
    EXPECT_GT(settle(0.0f), 0.05f);
    EXPECT_LT(settle(1.0f), 0.0f);
}

// Knob 6 steps the bit depth 12 -> 8 -> 4 at amounts 0.45 and 0.78, with +-0.01 of hysteresis.
TEST(Crush, BitDepthStepsWithHysteresis) {
    btdsp::Crush c;
    c.Init(kFs);
    const auto at = [&](float amount) {
        btdsp::CrushSettings s;
        s.amount = amount;
        c.Set(s);
        return c.Bits();
    };
    EXPECT_EQ(at(0.2f), 12);
    EXPECT_EQ(at(0.455f), 12);  // inside the band: stays
    EXPECT_EQ(at(0.465f), 8);
    EXPECT_EQ(at(0.445f), 8);  // inside the band on the way down: stays
    EXPECT_EQ(at(0.435f), 12);
    EXPECT_EQ(at(0.785f), 8);  // up two steps' worth, but short of 4 bits' band
    EXPECT_EQ(at(0.795f), 4);
    EXPECT_EQ(at(0.775f), 4);
    EXPECT_EQ(at(0.765f), 8);
    EXPECT_EQ(at(1.0f), 4);
    EXPECT_EQ(at(0.2f), 12);  // a jump crosses both steps at once
    btdsp::Crush fresh;
    fresh.Init(kFs);
    btdsp::CrushSettings full;
    full.amount = 1.0f;
    fresh.Set(full);
    EXPECT_EQ(fresh.Bits(), 4);
}

namespace {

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

// CrushRig at knob 6 = color and a 100 ms delay, with glitches of 200 ms at glitchColor %, rate a minute, no ramp; the
// crush scope and knob 1 (delay mix) as given.
std::vector<float> RenderGlitches(const std::vector<float>& in, float color, float rate, float glitchColor,
                                  float scope = 0.0f, float mix = 100.0f) {
    CrushRig r(color);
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
TEST(Crush, GlitchesReplaceTheColorAtRandom) {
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
TEST(Crush, GlitchesFollowTheScopeAll) {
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
TEST(Crush, GlitchesOnTheClocksBeats) {
    const std::vector<float> in = Sine(Samples(7.0), 220.0f, kAmp);
    const size_t beat = Samples(0.5);
    const auto render = [&](float sync, float rate, bool clock) {
        CrushRig r(0.0f);
        r.Set(btparam::kDelayCrushScope, 1.0f);
        r.Set(btparam::kDelayMix, 0.0f);
        r.Set(btparam::kDelayCrushGlitchSync, sync);
        r.Set(btparam::kDelayCrushGlitchBeats, 4.0f);
        r.Set(btparam::kDelayCrushGlitchRate, rate);
        r.Set(btparam::kDelayCrushGlitchMinTime, 200.0f);
        r.Set(btparam::kDelayCrushGlitchMaxTime, 200.0f);
        r.Set(btparam::kDelayCrushGlitchMinColor, 100.0f);
        r.Set(btparam::kDelayCrushGlitchMaxColor, 100.0f);
        r.Set(btparam::kDelayCrushGlitchRamp, 0.0f);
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
TEST(Crush, GlitchLengthInBeats) {
    const std::vector<float> in = Sine(Samples(8.5), 220.0f, kAmp);
    const size_t beat = Samples(0.5);
    constexpr size_t kNever = ~size_t(0);
    // tempoFrom: the first sample index the engine is told the 500 ms beat.
    const auto render = [&](float sync, float rate, float lengthBeats, bool clock, size_t tempoFrom) {
        CrushRig r(0.0f);
        r.Set(btparam::kDelayCrushScope, 1.0f);
        r.Set(btparam::kDelayMix, 0.0f);
        r.Set(btparam::kDelayCrushGlitchSync, sync);
        r.Set(btparam::kDelayCrushGlitchBeats, 4.0f);
        r.Set(btparam::kDelayCrushGlitchLength, lengthBeats);
        r.Set(btparam::kDelayCrushGlitchRate, rate);
        r.Set(btparam::kDelayCrushGlitchMinTime, 200.0f);
        r.Set(btparam::kDelayCrushGlitchMaxTime, 200.0f);
        r.Set(btparam::kDelayCrushGlitchMinColor, 100.0f);
        r.Set(btparam::kDelayCrushGlitchMaxColor, 100.0f);
        r.Set(btparam::kDelayCrushGlitchRamp, 0.0f);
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
