// Abyss (dsp/abyss.h) against the reference's section delays and decay: the undiffused impulse arrives after
// every section's delay, the defaults decay like the reference per band, SIZE scales the swell, DIFF lengthens the
// decay, the pair is decorrelated, the wet level matches the input, every corner decays, a SIZE sweep does not click,
// any split of the input into calls gives the same bits while everything moves, a DIFF drop does not burst, and Space
// runs from a small room to twice the defaults' decay at one level and bends the pitch without a click. No parameter
// sequence takes a read out of its line, and a lowered DEPTH leaves the walks walking and, at RATE 0, eases every time.
#include "dsp/abyss.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using namespace btparam;
using AbyssRig = ReverbRig<btdsp::Abyss>;

void SetBoth(AbyssRig& r, uint8_t a, float v) {
    r.Set(a, v);
    r.Set(uint8_t(a + 1), v);
}

std::vector<float> ImpulseResponse(AbyssRig& r, double seconds) {
    return r.Render(Impulse(Samples(seconds, kReverbFs), 0.5f));
}

// The mean time of the impulse response's energy, s, without its first 10 ms (the undelayed path).
double Swell(const std::vector<float>& y) {
    double e = 0.0, t = 0.0;
    for (size_t i = Samples(0.01, kReverbFs); i < y.size(); ++i) {
        e += double(y[i]) * y[i];
        t += double(i) * y[i] * y[i];
    }
    return t / e / kReverbFs;
}

// The decay at hz, s, without the undelayed path.
double Decay(const std::vector<float>& y, float hz) {
    return Rt60(std::vector<float>(y.begin() + long(Samples(0.05, kReverbFs)), y.end()), hz, kReverbFs);
}

}  // namespace

// At DIFF 0 every section is its delay alone: the impulse arrives after the sum of the reference's sixteen.
TEST(Abyss, UndiffusedImpulseCrossesEverySection) {
    for (float scale : {1.0f, 0.5f}) {
        SCOPED_TRACE(scale);
        AbyssRig r;
        r.Set(kAbyssSizeA, 91.0f * scale);
        r.Set(kAbyssSizeB, 100.0f * scale);
        SetBoth(r, kAbyssDiffA, 0.0f);
        SetBoth(r, kAbyssDepthA, 0.0f);
        std::vector<float> l, rr;
        r.Render(Impulse(Samples(1.0, kReverbFs), 0.5f), l, rr);
        EXPECT_NEAR(double(Onset(l)), 35294.0 * scale, scale == 1.0f ? 0.0 : 16.0);  // a sample per section rounded
        EXPECT_NEAR(double(Onset(rr)), 34629.0 * scale, scale == 1.0f ? 0.0 : 16.0);
    }
}

TEST(Abyss, DefaultsDecayLikeReference) {
    AbyssRig r;
    const std::vector<float> y = ImpulseResponse(r, 10.0);
    const struct {
        float hz;
        double rt;
    } bands[] = {{125.0f, 6.54}, {250.0f, 6.66}, {500.0f, 6.18}, {1000.0f, 6.03}, {2000.0f, 5.76}, {4000.0f, 5.16},
                 {8000.0f, 3.91}};
    for (const auto& b : bands) {
        SCOPED_TRACE(b.hz);
        const double m = Rt60(y, b.hz, kReverbFs);
        EXPECT_NEAR(m / b.rt, 1.0, 0.1) << "measured " << m;
    }
}

TEST(Abyss, SizeScalesSwell) {
    const auto swell = [](float size) {
        AbyssRig r;
        SetBoth(r, kAbyssSizeA, size);
        return Swell(ImpulseResponse(r, 6.0));
    };
    const double s100 = swell(100.0f);
    EXPECT_NEAR(swell(50.0f) / s100, 0.5, 0.06);
    EXPECT_NEAR(swell(150.0f) / s100, 1.5, 0.18);
}

TEST(Abyss, DiffLengthensDecay) {
    double last = 0.0;
    for (float diff : {60.0f, 80.0f, 100.0f, 108.0f}) {
        SCOPED_TRACE(diff);
        AbyssRig r;
        SetBoth(r, kAbyssDiffA, diff);
        const double m = Decay(ImpulseResponse(r, 12.0), 1000.0f);
        EXPECT_GT(m, 1.5 * last);
        last = m;
    }
}

TEST(Abyss, StereoIsDecorrelated) { EXPECT_LT(StereoCorrelation<btdsp::Abyss>(), 0.5); }

TEST(Abyss, WetLevelMatchesInputAtDefaults) {
    AbyssRig r;
    const std::vector<float> in = Noise(Samples(6.0, kReverbFs), 0.1f, 3);
    const std::vector<float> y = r.Render(in);
    const size_t a = Samples(4.0, kReverbFs), b = Samples(6.0, kReverbFs);
    EXPECT_NEAR(20.0 * std::log10(Rms(y, a, b) / Rms(in, a, b)), 0.0, 0.5);
}

TEST(Abyss, DecayStableAtEveryCorner) {
    constexpr uint8_t kIds[] = {kAbyssSizeA, kAbyssSizeB, kAbyssDiffA, kAbyssDiffB, kAbyssDepthB,
                                kAbyssHicut};
    ExpectDecayStableAtCorners<btdsp::Abyss>(kIds);
}

TEST(Abyss, DecayStableAtEveryModulationCorner) {
    constexpr uint8_t kIds[] = {kAbyssSizeB, kAbyssDiffB, kAbyssDepthA, kAbyssDepthB,
                                kAbyssRate,  kAbyssSpread, kAbyssGlide};
    ExpectDecayStableAtCorners<btdsp::Abyss>(kIds);
}

namespace {

// At DIFF 0 and HICUT open the output is the input delayed: a ramp in reads the summed delay of a side's 16 sections.
// Runs calls of 16 samples (chunks), before(call, r) first, and returns the largest change of that delay per sample.
template <class F> double LargestDelayStep(AbyssRig& r, size_t calls, F before) {
    SetBoth(r, kAbyssDiffA, 0.0f);
    r.Set(kAbyssHicut, 20000.0f);
    constexpr size_t kN = 16, kLongest = 1 << 16;  // kLongest: past the longest side's delay, 58 000 samples
    float in[kN], l[kN], rr[kN];
    double last = 0.0, most = 0.0;
    for (size_t i = 0; i < calls; ++i) {
        before(i, r);
        for (size_t j = 0; j < kN; ++j) in[j] = float(i * kN + j) * 1e-3f;
        r.Process(in, l, rr, kN);
        for (size_t j = 0; j < kN; ++j) {
            const double y = double(l[j]) / btdsp::kAbyssOutGain * 1e3;
            if (i * kN > kLongest) most = std::max(most, std::fabs(y - last - 1.0));
            last = y;
        }
    }
    return most;
}

}  // namespace

// SIZE thrown between its ends and back mid-glide, on a tone: with the sections as plain delays (DIFF 0), where a jump
// of one sample in one of them would be a click of 0.016, and with the defaults' diffusion.
TEST(Abyss, SizeSweepDoesNotClick) {
    const std::vector<float> in = Sine(Samples(4.0, kReverbFs), 220.0f, 0.25f, kReverbFs);
    for (float diff : {0.0f, 100.0f}) {
        SCOPED_TRACE(diff);
        AbyssRig held, r;
        SetBoth(held, kAbyssDiffA, diff);
        SetBoth(r, kAbyssDiffA, diff);
        const std::vector<float> still = held.Render(in);
        std::vector<float> l(in.size()), rr(in.size());
        size_t k = 0;
        for (size_t i = 0; i < in.size(); i += kBlock, ++k) {
            if (i >= in.size() / 2 && k % 250 == 0) SetBoth(r, kAbyssSizeA, (k / 250) & 1 ? 150.0f : 10.0f);
            r.Process(in.data() + i, l.data() + i, rr.data() + i, kBlock);
        }
        const size_t from = in.size() / 2;
        EXPECT_LE(Click(l, from), 2.0f * Click(still, from));
        EXPECT_LE(Click(rr, from), 2.0f * Click(still, from));
    }
}

TEST(Abyss, AnySplitGivesTheSameBits) {
    const std::vector<float> in = Noise(Samples(1.5, kReverbFs), 0.3f, 9);
    constexpr size_t kStep = 4800;  // parameter changes, whole chunks apart
    const auto run = [&in](const std::vector<size_t>& calls) {
        AbyssRig r;
        r.Set(kAbyssRate, 100.0f);
        std::vector<float> l(in.size()), rr(in.size());
        size_t call = 0;
        for (size_t i = 0; i < in.size();) {
            if (i % kStep == 0) {
                const size_t k = i / kStep;
                r.Set(kAbyssSizeA, k & 1 ? 150.0f : 10.0f);
                r.Set(kAbyssSizeB, k & 2 ? 150.0f : 10.0f);
                r.Set(kAbyssDiffA, float(k % 3) * 50.0f);
                r.Set(kAbyssDepthB, k & 1 ? 10.0f : 0.0f);
            }
            const size_t n = std::min({calls[call++ % calls.size()], kStep - i % kStep, in.size() - i});
            r.Process(in.data() + i, l.data() + i, rr.data() + i, n);
            i += n;
        }
        l.insert(l.end(), rr.begin(), rr.end());
        return l;
    };
    const std::vector<float> whole = run({16});
    EXPECT_TRUE(BitIdentical(whole, run({1})));
    EXPECT_TRUE(BitIdentical(whole, run({7, 48, 3, 16, 29})));
}

// A falling DIFF releases what the lines hold: no louder than twice the steady level (the plain allpass, w = x + g v,
// peaked at up to ten times on these).
TEST(Abyss, DiffDropDoesNotBurst) {
    const size_t n = Samples(7.0, kReverbFs), drop = Samples(5.0, kReverbFs);
    std::vector<float> chord(n);
    for (float hz : {110.0f, 164.8f, 277.2f}) {
        const std::vector<float> s = Sine(n, hz, 0.1f, kReverbFs);
        for (size_t i = 0; i < n; ++i) chord[i] += s[i];
    }
    for (const std::vector<float>& in : {chord, Sine(n, 1000.0f, 0.25f, kReverbFs), Noise(n, 0.25f, 3)}) {
        for (const auto& [from, to] : {std::pair{108.0f, 0.0f}, std::pair{100.0f, 80.0f}}) {
            SCOPED_TRACE(from);
            AbyssRig r, low;
            SetBoth(r, kAbyssDiffA, from);
            SetBoth(low, kAbyssDiffA, to);
            const std::vector<float> after = low.Render(in);
            std::vector<float> l(n), rr(n);
            for (size_t i = 0; i < n; i += kBlock) {
                if (i == drop) SetBoth(r, kAbyssDiffA, to);
                r.Process(in.data() + i, l.data() + i, rr.data() + i, kBlock);
            }
            for (size_t i = 0; i < n; ++i) l[i] = btdsp::kReverbFold * (l[i] + rr[i]);
            const float steady = std::max(MaxAbs(l, drop / 2, drop), MaxAbs(after, drop / 2, n));
            EXPECT_LE(MaxAbs(l, drop, n), 2.0f * steady);
        }
    }
}

// Space at noon is the defaults; from end to end every step is a larger space (a later centre of energy, a longer
// decay), from a room of under a second to twice noon's decay, without the undelayed path taking over or the level
// moving.
TEST(Abyss, SpaceGrowsSwellAndDecay) {
    for (const Link& l : kLinks) {
        if (l.source == kAbyssSpace) {
            EXPECT_EQ(LinkValue(l, 50.0f), kParams[l.target].def) << kParams[l.target].name;
        }
    }
    const std::vector<float> noise = Noise(Samples(12.0, kReverbFs), 0.1f, 5);
    double lastSwell = 0.0, lastRt = 0.0, noon = 0.0;
    for (float n : {0.0f, 10.0f, 25.0f, 50.0f, 75.0f, 90.0f, 100.0f}) {
        SCOPED_TRACE(n);
        AbyssRig r, loud;
        SetSpace(r, kAbyssSpace, n);
        SetSpace(loud, kAbyssSpace, n);
        const std::vector<float> y = ImpulseResponse(r, 15.0);
        const double swell = Swell(y), rt = Decay(y, 1000.0f);
        EXPECT_GT(swell, 1.05 * lastSwell);
        EXPECT_GT(rt, 1.05 * lastRt);
        lastSwell = swell;
        lastRt = rt;
        if (n == 0.0f) {
            EXPECT_LT(rt, 1.0);
        } else if (n == 50.0f) {
            noon = rt;
        }
        const size_t ms10 = Samples(0.01, kReverbFs);
        EXPECT_LT(std::pow(Rms(y, 0, ms10) / Rms(y, 0, y.size()), 2) * double(ms10) / double(y.size()), 0.15);
        const std::vector<float> wet = loud.Render(noise);
        const size_t from = noise.size() / 2;
        EXPECT_NEAR(20.0 * std::log10(Rms(wet, from, wet.size()) / Rms(noise, from, noise.size())), 0.0, 1.0);
    }
    EXPECT_GT(lastRt, 1.7 * noon);
}

// Space thrown from end to end under a tone: the size glide bends the pitch (down as the space grows, up as it shrinks)
// without a step or a kink, which the fourth difference shows far above a bent tone's.
TEST(Abyss, SpaceTurnBendsWithoutClick) {
    std::vector<float> in(Samples(6.0, kReverbFs));  // phase in double: a float's rounding would hide a small kink
    for (size_t i = 0; i < in.size(); ++i) in[i] = float(0.25 * std::sin(2.0 * M_PI * 220.0 * double(i) / kReverbFs));
    const size_t turn = in.size() / 2;
    const auto kink = [turn](const std::vector<float>& y) {
        float m = 0.0f;
        for (size_t i = turn; i < y.size(); ++i)
            m = std::max(m, std::fabs(y[i] - 4.0f * y[i - 1] + 6.0f * y[i - 2] - 4.0f * y[i - 3] + y[i - 4]));
        return m;
    };
    float held = 0.0f;
    for (float n : {0.0f, 100.0f}) {
        AbyssRig r;
        SetSpace(r, kAbyssSpace, n);
        held = std::max(held, kink(r.Render(in)));
    }
    for (float to : {0.0f, 100.0f}) {
        SCOPED_TRACE(to);
        AbyssRig r;
        SetSpace(r, kAbyssSpace, 100.0f - to);
        std::vector<float> l(in.size()), rr(in.size());
        for (size_t i = 0; i < in.size(); i += kBlock) {
            if (i == turn) SetSpace(r, kAbyssSpace, to);
            r.Process(in.data() + i, l.data() + i, rr.data() + i, kBlock);
        }
        EXPECT_LE(kink(l), 8.0f * held);  // a tone bent up to 407 Hz has (407 / 220)^4 = 12 times the difference
        EXPECT_LE(kink(rr), 8.0f * held);
        const double bent = Frequency(l, turn + Samples(0.5, kReverbFs), turn + Samples(1.0, kReverbFs), kReverbFs);
        EXPECT_GT(to == 0.0f ? bent / 220.0 : 220.0 / bent, 1.2);
    }
}

// SIZE re-aimed right beside where its glide is, while it moves: the delays must go on smoothly. Every section moves at
// most 2 samples a chunk, so a side's 16 at most 2 samples a sample.
TEST(Abyss, SizeRetargetMidGlideStaysInRange) {
    btdsp::GlideCoefs gc;
    gc.Init(kReverbFs / 16.0f);
    for (float beside : {-1e-5f, -2e-6f, 2e-6f, 1e-5f}) {
        SCOPED_TRACE(beside);
        AbyssRig r;
        r.Set(kAbyssSizeB, 10.0f);
        SetBoth(r, kAbyssDepthA, 0.0f);
        btdsp::Glide twin;  // SIZE B's glide, stepped alongside: where to aim
        twin.Snap(0.1f);
        float target = 0.1f;
        bool inRange = true;
        const double step = LargestDelayStep(r, 12000, [&](size_t i, AbyssRig& b) {
            inRange = inRange && b.rev.ReadsInRange();
            if (i >= 5000 && i % 1000 == 0) target = 1.5f;
            if (i >= 5000 && i % 1000 == 500) target = twin.Value() + beside;
            b.Set(kAbyssSizeB, 100.0f * target);
            twin.Process(target, gc.aSize, gc.b, 1.0f / btdsp::kAbyssLongest[1], 1e-6f);
        });
        EXPECT_TRUE(inRange);
        EXPECT_LE(step, 2.0);
    }
}

// Every parameter that moves a delay thrown at random, up to every chunk, for a minute; then Space rocked end to end in
// a knob's 12-bit steps for two.
TEST(Abyss, ReadsStayInRangeUnderAnyMoves) {
    constexpr uint8_t kIds[] = {kAbyssSizeA, kAbyssSizeB, kAbyssDepthA, kAbyssDepthB,
                                kAbyssRate,  kAbyssSpread, kAbyssGlide};
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const std::vector<float> in = Noise(16, 0.3f, 4);
    float l[16], rr[16];
    size_t bad = 0;
    {
        AbyssRig r;
        for (size_t i = 0; i < 180000; ++i) {
            if (u(rng) < ((i / 3000) % 3 == 0 ? 1.0f : 0.02f)) {
                const ParamDef& d = kParams[kIds[rng() % std::size(kIds)]];
                const float w = u(rng);  // the ends a third of the time each
                r.Set(d.id, w < 0.33f ? d.min : w < 0.67f ? d.max : d.min + u(rng) * (d.max - d.min));
            }
            r.Process(in.data(), l, rr, 16);
            bad += !r.rev.ReadsInRange() || !std::isfinite(l[15]) || !std::isfinite(rr[15]);
        }
    }
    AbyssRig r;
    double phase = 0.0;
    float last = -1.0f;
    for (size_t i = 0; i < 360000; ++i) {
        phase += (0.05 + 0.4 * double((i / 9000) % 5)) / 3000.0;  // turns a second
        const float n = std::round(4095.0f * float(0.5 - 0.5 * std::cos(2.0 * M_PI * phase))) / 40.95f;
        if (n != last) SetSpace(r, kAbyssSpace, n);
        last = n;
        r.Process(in.data(), l, rr, 16);
        bad += !r.rev.ReadsInRange() || !std::isfinite(l[15]) || !std::isfinite(rr[15]);
    }
    EXPECT_EQ(bad, 0u);
}

// At RATE 0 a walk beyond a lowered DEPTH still arrives, so the next drop eases in like the first. If one stays a
// fraction of a sample beyond, the returns start at full speed: the summed delay's speed jumps by over a sample a chunk.
TEST(Abyss, DepthDropsEaseAtRateZero) {
    AbyssRig r;
    SetBoth(r, kAbyssDiffA, 0.0f);
    r.Set(kAbyssHicut, 20000.0f);
    SetBoth(r, kAbyssDepthA, 10.0f);
    r.Set(kAbyssRate, 100.0f);
    constexpr size_t kFirst = 5000, kSecond = 10000, kEnd = 15000;  // chunks; a side's delay is under 3 000
    float in[16], l[16], rr[16];
    double last = 0.0, lastSpeed = 0.0, most = 0.0;
    for (size_t i = 0; i < kEnd; ++i) {
        if (i == kFirst) {
            r.Set(kAbyssRate, 0.0f);
            SetBoth(r, kAbyssDepthA, 6.0f);
        }
        if (i == kSecond) SetBoth(r, kAbyssDepthA, 2.0f);
        for (size_t j = 0; j < 16; ++j) in[j] = float(i * 16 + j) * 1e-3f;
        r.Process(in, l, rr, 16);
        const double y = double(l[15]) / btdsp::kAbyssOutGain * 1e3, speed = y - last;
        if (i >= kSecond) most = std::max(most, std::fabs(speed - lastSpeed));
        last = y;
        lastSpeed = speed;
    }
    EXPECT_LT(most, 0.6);
}

// DEPTH falling below where the walks are heading: they come back and walk on inside it.
TEST(Abyss, LoweredDepthKeepsWalking) {
    AbyssRig r;
    SetBoth(r, kAbyssDepthA, 10.0f);
    r.Set(kAbyssRate, 100.0f);
    size_t still = 0, chunks = 0;
    constexpr size_t kLower = 6000, kSettled = 12000, kEnd = 18000;
    float in[16], l[16], rr[16], last = 0.0f;
    SetBoth(r, kAbyssDiffA, 0.0f);
    r.Set(kAbyssHicut, 20000.0f);
    for (size_t i = 0; i < kEnd; ++i) {
        if (i == kLower) {
            r.Set(kAbyssDepthA, 0.6f);
            r.Set(kAbyssDepthB, 0.8f);
        }
        for (size_t j = 0; j < 16; ++j) in[j] = float(i * 16 + j) * 1e-3f;
        r.Process(in, l, rr, 16);
        // Per chunk the ramp rises by 16 less the summed delay's change: with one walk in 16 moving, at most 0.25.
        const double move = double(l[15] - last) / btdsp::kAbyssOutGain * 1e3 - 16.0;
        last = l[15];
        if (i >= kSettled) {
            ++chunks;
            still += std::fabs(move) < 0.26;
        }
    }
    EXPECT_LT(double(still) / double(chunks), 0.6);
}
