// Helpers shared by the test files: sample counts, test signals, levels, a click measure, a normalised correlation, a
// tone's amplitude, peak and onset measures, bit-identity, an engine rig with the engine render and the delay rig built
// on it, the color scopes' loop probe, a rig running one reverb algorithm on its own zeroed pool with its Space macro,
// an RT60 measure, the checks every reverb algorithm meets and those of a gliding SIZE.
#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>

#include "dsp/blocks.h"
#include "dsp/engine.h"
#include "dsp/reverb_pool.h"
#include "params.h"

namespace bttest {

constexpr float kFs = btdsp::kSampleRate;
constexpr float kReverbFs = btdsp::kReverbRate;  // the reverbs' rate (the engine runs them at half kFs)
constexpr size_t kBlock = btdsp::kBlockSize;

// One algorithm R on a zeroed pool of its own, at kReverbFs.
template <class R> struct ReverbRig {
    std::vector<float> fast = std::vector<float>(btdsp::kReverbFastFloats);
    std::vector<float> slow = std::vector<float>(btdsp::kReverbSlowFloats);
    R rev;
    bool primed = false;
    ReverbRig() { rev.Init(kReverbFs, btdsp::ReverbPool{fast.data(), slow.data()}); }
    void Set(uint8_t id, float v) { rev.SetParam(id, btparam::Clamp(btparam::kParams[id], v)); }
    // Like the engine: parameters set before the first call apply without smoothing.
    void Process(const float* in, float* l, float* r, size_t n) {
        if (!primed) rev.Snap();
        primed = true;
        rev.Process(in, l, r, n);
    }
    // L and R of in, in kBlock-sample blocks.
    void Render(const std::vector<float>& in, std::vector<float>& l, std::vector<float>& r) {
        l.assign(in.size(), 0.0f);
        r.assign(in.size(), 0.0f);
        for (size_t i = 0; i < in.size(); i += kBlock)
            Process(in.data() + i, l.data() + i, r.data() + i, std::min(kBlock, in.size() - i));
    }
    // The mono fold, kReverbFold * (L + R).
    std::vector<float> Render(const std::vector<float>& in) {
        std::vector<float> l, r;
        Render(in, l, r);
        for (size_t i = 0; i < l.size(); ++i) l[i] = btdsp::kReverbFold * (l[i] + r[i]);
        return l;
    }
};

// Every target of the Space macro source at its law's value for n (%), as the store writes them.
template <class R> void SetSpace(ReverbRig<R>& r, uint8_t source, float n) {
    for (const btparam::Link& l : btparam::kLinks)
        if (l.source == source) r.Set(l.target, btparam::LinkValue(l, n));
}

inline size_t Samples(double s, float fs = kFs) { return size_t(std::lround(s * fs)); }

inline std::vector<float> Noise(size_t n, float amp, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(-amp, amp);
    std::vector<float> x(n);
    for (float& v : x) v = u(rng);
    return x;
}

inline std::vector<float> Impulse(size_t n, float amp) {
    std::vector<float> x(n, 0.0f);
    x[0] = amp;
    return x;
}

inline double Rms(const std::vector<float>& y, size_t from, size_t to) {
    double acc = 0.0;
    for (size_t i = from; i < to; ++i) acc += double(y[i]) * y[i];
    return std::sqrt(acc / double(to - from));
}

// n samples of a sine at hz with peak amp.
inline std::vector<float> Sine(size_t n, float hz, float amp, float fs = kFs) {
    std::vector<float> x(n);
    for (size_t i = 0; i < n; ++i) x[i] = amp * std::sin(2.0f * float(M_PI) * hz * float(i) / fs);
    return x;
}

inline float MaxAbsDiff(const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to) {
    float m = 0.0f;
    for (size_t i = from; i < to; ++i) m = std::max(m, std::fabs(a[i] - b[i]));
    return m;
}

// The peak |y| over [from, to).
inline float MaxAbs(const std::vector<float>& y, size_t from, size_t to) {
    float m = 0.0f;
    for (size_t i = from; i < to; ++i) m = std::max(m, std::fabs(y[i]));
    return m;
}

// a and b the same size and bit-identical over [from, to) (to 0: the end).
inline bool BitIdentical(const std::vector<float>& a, const std::vector<float>& b, size_t from = 0, size_t to = 0) {
    if (a.size() != b.size()) return false;
    if (to == 0) to = a.size();
    return std::memcmp(a.data() + from, b.data() + from, (to - from) * sizeof(float)) == 0;
}

// The first index with |y| above floor (y.size() if none).
inline size_t Onset(const std::vector<float>& y, float floor = 0.0f) {
    size_t i = 0;
    while (i < y.size() && std::fabs(y[i]) <= floor) ++i;
    return i;
}

// The largest second difference from sample `from` on: a step or kink shows up here far above a smooth signal's level.
inline float Click(const std::vector<float>& y, size_t from = 0) {
    float m = 0.0f;
    for (size_t i = std::max<size_t>(from, 2); i < y.size(); ++i)
        m = std::max(m, std::fabs(y[i] - 2.0f * y[i - 1] + y[i - 2]));
    return m;
}

// Normalised correlation of a[0, n) (read backwards if reverseA) with b[0, n).
inline double Corr(const float* a, const float* b, size_t n, bool reverseA) {
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double va = a[reverseA ? n - 1 - i : i], vb = b[i];
        ab += va * vb;
        aa += va * va;
        bb += vb * vb;
    }
    return ab / std::sqrt(aa * bb);
}

// The amplitude of y[from, to) at hz (Goertzel; a sine of peak a reads a).
inline double Amplitude(const std::vector<float>& y, size_t from, size_t to, double hz, float fs = kFs) {
    const double w = 2.0 * M_PI * hz / fs, c = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (size_t i = from; i < to; ++i) {
        const double s0 = y[i] + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double re = s1 - s2 * std::cos(w), im = s2 * std::sin(w);
    return 2.0 * std::sqrt(re * re + im * im) / double(to - from);
}

// Rising crossings of y[from, to) with +-0.05 hysteresis: the mean frequency between the first and the last.
inline double Frequency(const std::vector<float>& y, size_t from, size_t to, float fs = kFs) {
    bool low = false;
    size_t first = 0, last = 0, n = 0;
    for (size_t i = from; i < to; ++i) {
        if (y[i] < -0.05f) {
            low = true;
        } else if (low && y[i] > 0.05f) {
            low = false;
            if (n++ == 0) first = i;
            last = i;
        }
    }
    return n < 2 ? 0.0 : double(n - 1) * fs / double(last - first);
}

// The SOS line the rigs use by default: 2^15 samples (0.34 s), so the rigs of NoClickOnParamJump stay fast;
// the SOS tests pass btdsp::kSosSamples.
constexpr size_t kTestSosSamples = size_t(1) << 15;

// The whole chain on zeroed memory, initialised at kFs, with an SOS line of sosSamples.
struct EngineRig {
    std::vector<float> mem = std::vector<float>(btdsp::kDelaySamples);
    std::vector<float> sos;
    std::vector<float> fast = std::vector<float>(btdsp::kReverbFastFloats);
    std::vector<float> slow = std::vector<float>(btdsp::kReverbSlowFloats);
    btdsp::Engine e;
    explicit EngineRig(size_t sosSamples = kTestSosSamples) : sos(sosSamples) {
        e.Init(kFs, mem.data(), btdsp::SosLine{sos.data(), sos.size()},
               btdsp::ReverbPool{fast.data(), slow.data()});
    }
    void Set(uint8_t id, float v) { e.SetParam(id, v); }
    void Process(const float* in, float* out, size_t n) { e.Process(in, out, nullptr, n); }
    // in[from, to) into out, in blocks of block.
    void Feed(const std::vector<float>& in, std::vector<float>& out, size_t from, size_t to, size_t block = kBlock) {
        for (size_t i = from; i < to; i += block)
            e.Process(in.data() + i, out.data() + i, nullptr, std::min(block, to - i));
    }
    // in through the chain, in kBlock blocks.
    std::vector<float> Render(const std::vector<float>& in) {
        std::vector<float> out(in.size());
        Feed(in, out, 0, in.size());
        return out;
    }
    // in through the chain in blocks of block: OUT L returned, OUT R into right.
    std::vector<float> Render(const std::vector<float>& in, std::vector<float>& right, size_t block = kBlock) {
        std::vector<float> out(in.size());
        right.assign(in.size(), 0.0f);
        for (size_t i = 0; i < in.size(); i += block)
            e.Process(in.data() + i, out.data() + i, right.data() + i, std::min(block, in.size() - i));
        return out;
    }
};

// The delay tests' signal amplitude.
constexpr float kAmp = 0.25f;

// An engine with the delay at 100 % wet, no feedback, digital without color, forward; the tape and BBD colors in the
// loop (scope repeats; the scope tests set all).
struct DelayRig : EngineRig {
    explicit DelayRig(size_t sosSamples = kTestSosSamples) : EngineRig(sosSamples) {
        Set(btparam::kReverbMix, 0.0f);  // the delay alone
        Set(btparam::kDelayMix, 100.0f);
        Set(btparam::kDelayFeedback, 0.0f);
        Set(btparam::kDelayType, 2.0f);
        Set(btparam::kDelayColor, 0.0f);
        Set(btparam::kDelayMode, 2.0f);
        Set(btparam::kDelayTapeScope, 0.0f);
        Set(btparam::kDelayBbdScope, 0.0f);
    }
};

// The color scopes' loop probe: a 50 ms burst of hz at kAmp through r at 100 ms and 50 % feedback; the largest
// |second repeat - 0.5 x first repeat| over the burst (0 for a linear loop at unity).
inline float SecondRepeatError(EngineRig& r, float hz) {
    std::vector<float> in = Sine(Samples(0.05), hz, kAmp);
    in.resize(Samples(0.4), 0.0f);
    r.Set(btparam::kDelayTime, 100.0f);
    r.Set(btparam::kDelayFeedback, 50.0f);
    const std::vector<float> out = r.Render(in);
    const size_t d = Samples(0.1);
    float m = 0.0f;
    for (size_t i = 0; i < Samples(0.05); ++i) m = std::max(m, std::fabs(out[2 * d + i] - 0.5f * out[d + i]));
    return m;
}

// RT60 at hz: y through two cascaded SVF bandpasses at hz, levels in 20 ms blocks, and a least-squares line over the
// blocks after the peak from 5 dB to 35 dB below it; -1 when fewer than 2 blocks fall in that range. An approximation
// of tools/features.py rt60(), not a copy.
inline double Rt60(const std::vector<float>& y, float hz, float fs = kFs) {
    btdsp::Svf f[2];
    constexpr float k = 0.7071f;
    for (btdsp::Svf& s : f) s.Set(hz / fs, k);
    const size_t blk = Samples(0.02, fs);
    std::vector<double> lv;
    double acc = 0.0;
    for (size_t i = 0; i < y.size(); ++i) {
        float b;
        f[0].Process(y[i], b);
        f[1].Process(k * b, b);
        acc += double(k * b) * (k * b);
        if ((i + 1) % blk == 0) {
            lv.push_back(10.0 * std::log10(acc / double(blk) + 1e-30));
            acc = 0.0;
        }
    }
    const size_t ip = size_t(std::max_element(lv.begin(), lv.end()) - lv.begin());
    std::vector<double> t, l;
    for (size_t i = ip + 1; i < lv.size() && lv[i] >= lv[ip] - 35.0; ++i) {
        if (lv[i] > lv[ip] - 5.0) continue;
        t.push_back(double(i) * 0.02);
        l.push_back(lv[i]);
    }
    if (t.size() < 2) return -1.0;
    double mt = 0, ml = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        mt += t[i];
        ml += l[i];
    }
    mt /= double(t.size());
    ml /= double(t.size());
    double num = 0, den = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        num += (t[i] - mt) * (l[i] - ml);
        den += (t[i] - mt) * (t[i] - mt);
    }
    const double slope = num / den;
    return slope < 0.0 ? -60.0 / slope : -1.0;
}

// The sample index of the peak 10 ms RMS block.
inline size_t EnvelopePeak(const std::vector<float>& y, float fs = kFs) {
    const size_t blk = Samples(0.01, fs);
    size_t best = 0;
    double bestRms = -1.0;
    for (size_t i = 0; i + blk <= y.size(); i += blk) {
        const double r = Rms(y, i, i + blk);
        if (r > bestRms) {
            bestRms = r;
            best = i;
        }
    }
    return best;
}

// Every 2^N min/max corner of the N loop parameters ids: finite, bounded (peaks at most maxPeak on a 0.5 noise
// burst), and decaying. The decay is measured on the L and R energy, not the fold: the tank's energy never grows, but
// at the slowest corners (the Hall's RT x BASS MULT 80 s in a 1 m room) the fold's L/R phase relation drifts by about
// 1 dB while the tank barely decays.
template <class R, size_t N> void ExpectDecayStableAtCorners(const uint8_t (&ids)[N], float maxPeak = 4.0f) {
    using btparam::kParams;
    std::vector<float> in = Noise(Samples(3.0, kReverbFs), 0.5f, 7);
    std::fill(in.begin() + Samples(0.05, kReverbFs), in.end(), 0.0f);
    for (unsigned corner = 0; corner < (1u << N); ++corner) {
        SCOPED_TRACE(corner);
        ReverbRig<R> r;
        for (size_t b = 0; b < N; ++b) r.Set(ids[b], (corner >> b) & 1 ? kParams[ids[b]].max : kParams[ids[b]].min);
        std::vector<float> l, rr, e(in.size());
        r.Render(in, l, rr);
        float peak = 0.0f;
        size_t bad = 0;
        for (size_t i = 0; i < in.size(); ++i) {
            bad += !std::isfinite(l[i]) || !std::isfinite(rr[i]);
            const float fold = btdsp::kReverbFold * (l[i] + rr[i]);
            peak = std::max({peak, std::fabs(l[i]), std::fabs(rr[i]), std::fabs(fold)});
            e[i] = std::sqrt(0.5f * (l[i] * l[i] + rr[i] * rr[i]));
        }
        EXPECT_EQ(bad, 0u);
        EXPECT_LE(peak, maxPeak);
        EXPECT_LE(Rms(e, Samples(2.5, kReverbFs), Samples(3.0, kReverbFs)),
                  Rms(e, Samples(0.5, kReverbFs), Samples(1.0, kReverbFs)) + 1e-9);
    }
}

// |correlation| of L and R for 2 s of noise, after the first 0.5 s.
template <class R> double StereoCorrelation() {
    ReverbRig<R> r;
    std::vector<float> l, rr;
    r.Render(Noise(Samples(2.0, kReverbFs), 0.5f, 8), l, rr);
    double ll = 0, rrs = 0, lr = 0;
    for (size_t i = Samples(0.5, kReverbFs); i < l.size(); ++i) {
        ll += double(l[i]) * l[i];
        rrs += double(rr[i]) * rr[i];
        lr += double(l[i]) * rr[i];
    }
    return std::fabs(lr) / std::sqrt(ll * rrs);
}

// An algorithm's SIZE for the glide checks below: its parameter, decay and Space macro, the scale the glide runs in for
// a value in % (as SetParam computes it) and back, and the longest scaled line, 48 kHz samples (kSizeGlideMaxRate
// limits its read speed).
struct SizeLaw {
    uint8_t size, decay, space;
    float (*scale)(float percent);
    float (*percent)(float scale);
    float longest;
};

constexpr size_t kRandomTicks = 60000;  // 20 s of control ticks

// One algorithm R on noise with its SIZE moved between control ticks: after every tick the reads must lie in their
// lines and the output be finite and bounded. A twin of the SIZE glide runs alongside and tells where the glide is.
template <class R> class SizeProbe {
public:
    SizeProbe(const SizeLaw& law, float percent) : law_(law) {
        gc_.Init(kReverbFs);
        SetSize(percent);
        twin_.Snap(target_);
    }
    void SetSize(float percent) {
        const btparam::ParamDef& d = btparam::kParams[law_.size];
        r_.Set(law_.size, percent);
        target_ = law_.scale(btparam::Clamp(d, percent));
    }
    void SetSpaceTo(float n) {
        SetSpace(r_, law_.space, n);
        for (const btparam::Link& l : btparam::kLinks)
            if (l.source == law_.space && l.target == law_.size)
                target_ = law_.scale(btparam::Clamp(btparam::kParams[l.target], btparam::LinkValue(l, n)));
    }
    // SIZE to where its glide is now, plus beside (in scale).
    void AimBeside(float beside) { SetSize(law_.percent(twin_.Value() + beside)); }
    void Run(size_t ticks) {
        for (size_t t = 0; t < ticks; ++t) {
            float l[kTick], r[kTick];
            r_.Process(in_.data() + at_, l, r, kTick);
            at_ = (at_ + kTick) % in_.size();
            for (size_t i = 0; i < kTick; ++i) {
                twin_.Process(target_, gc_.aSize, gc_.b, btdsp::kSizeGlideMaxRate / law_.longest, 1e-7f);
                finite_ = finite_ && std::isfinite(l[i]) && std::isfinite(r[i]);
                peak_ = std::max({peak_, std::fabs(l[i]), std::fabs(r[i])});
            }
            outOfRange_ += !r_.rev.ReadsInRange();
        }
    }
    void ExpectSound() const {
        EXPECT_EQ(outOfRange_, 0u);
        EXPECT_TRUE(finite_);
        EXPECT_LE(peak_, 4.0f);  // on noise of 0.3 peak
    }

private:
    static constexpr size_t kTick = btdsp::kReverbControlInterval;
    SizeLaw law_;
    ReverbRig<R> r_;
    btdsp::GlideCoefs gc_;
    btdsp::Glide twin_;
    float target_ = 1.0f, peak_ = 0.0f;
    std::vector<float> in_ = Noise(Samples(0.5, kReverbFs), 0.3f, 4);
    size_t at_ = 0, outOfRange_ = 0;
    bool finite_ = true;
};

// SIZE re-aimed right beside where its glide is, while it moves at full speed: its inertia carries it past the new
// target, and the reads must follow without leaving their lines. At four places of a glide up and of one down.
template <class R> void ExpectSizeRetargetInRange(const SizeLaw& law) {
    const btparam::ParamDef& d = btparam::kParams[law.size];
    for (float mag : {1e-7f, 1e-6f, 1e-5f, 1e-4f, 1e-3f}) {
        for (float beside : {-mag, mag}) {
            for (bool up : {true, false}) {
                SCOPED_TRACE(::testing::Message() << "beside " << beside << (up ? " up" : " down"));
                SizeProbe<R> p(law, up ? d.min : d.max);
                p.Run(1);
                for (int k = 0; k < 4; ++k) {
                    p.SetSize(up ? d.max : d.min);
                    p.Run(400);  // 0.13 s: the inertia is 20 ms
                    p.AimBeside(beside);
                    p.Run(300);
                }
                p.ExpectSound();
            }
        }
    }
}

// 20 s of Space turned from end to end and back in steps, as a MIDI CC (127) or a knob (4095) sends it, every turn at a
// speed of its own, 0.05-3.2 s. A re-aim rarely lands right beside the glide by chance: the callers' seeds are ones
// that do.
template <class R> void ExpectSpaceRockingInRange(const SizeLaw& law, int steps, unsigned seed) {
    SizeProbe<R> p(law, btparam::kParams[law.size].def);
    std::mt19937 rng(seed);
    double pos = 1.0, turn = 1.0;  // the place in a turn, 0 to 1; its length, s
    bool up = false;
    long last = -1;
    for (size_t i = 0; i < kRandomTicks; ++i) {
        if (pos >= 1.0) {
            pos = 0.0;
            up = !up;
            turn = 0.05 * std::pow(2.0, 6.0 * double(rng() % 65536) / 65535.0);
        }
        pos += double(btdsp::kReverbControlInterval) / kReverbFs / turn;
        const double x = 0.5 - 0.5 * std::cos(M_PI * std::min(pos, 1.0));
        const long step = std::lround(double(steps) * (up ? x : 1.0 - x));
        if (step != last) p.SetSpaceTo(100.0f * float(step) / float(steps));
        last = step;
        p.Run(1);
    }
    p.ExpectSound();
}

// 20 s of SIZE thrown at random over its range, every 5 ms on average (the seed as above).
template <class R> void ExpectRandomSizesInRange(const SizeLaw& law, unsigned seed) {
    const btparam::ParamDef& d = btparam::kParams[law.size];
    SizeProbe<R> p(law, d.def);
    std::mt19937 rng(seed);
    for (size_t i = 0; i < kRandomTicks; ++i) {
        if (rng() % 15 == 0) p.SetSize(d.min + float(rng() % 65536) / 65535.0f * (d.max - d.min));
        p.Run(1);
    }
    p.ExpectSound();
}

// A held 220 Hz sine while SIZE moves, by the largest second difference of either output. A glide re-aimed all the way,
// at its ends and right beside itself, is no rougher than twice the smooth full glides (which bend the tone, so they
// are above the still level); and as a glide comes to rest, its reads settling on whole samples, the tone is within
// 25 % of the one that never moved: a read jumping by 0.03 samples would about double it. At 1 s of decay, so the bent
// tail is gone by then.
template <class R> void ExpectSizeMovesDoNotClick(const SizeLaw& law) {
    const btparam::ParamDef& d = btparam::kParams[law.size];
    // Renders seconds from SIZE `from`, before(tick, rig, twin's value) moving it; the click from second `after` on.
    const auto click = [&law](double seconds, double after, float from, auto before) {
        constexpr size_t kTick = btdsp::kReverbControlInterval;
        ReverbRig<R> r;
        btdsp::GlideCoefs gc;
        gc.Init(kReverbFs);
        btdsp::Glide twin;
        float percent = from;
        r.Set(law.decay, 1.0f);
        r.Set(law.size, percent);
        twin.Snap(law.scale(percent));
        const size_t n = Samples(seconds, kReverbFs) / kTick * kTick;
        std::vector<float> in(n), l(n), rr(n);
        for (size_t i = 0; i < n; ++i)  // the phase in whole samples: a float's would be a click by itself
            in[i] = float(0.25 * std::sin(2.0 * M_PI * double(i * 220 % size_t(kReverbFs)) / double(kReverbFs)));
        for (size_t i = 0; i < n; i += kTick) {
            const float next = before(double(i) / double(kReverbFs), percent, twin.Value());
            if (next != percent) r.Set(law.size, percent = next);
            r.Process(in.data() + i, l.data() + i, rr.data() + i, kTick);
            for (size_t j = 0; j < kTick; ++j)
                twin.Process(law.scale(percent), gc.aSize, gc.b, btdsp::kSizeGlideMaxRate / law.longest, 1e-7f);
        }
        return std::max(Click(l, Samples(after, kReverbFs)), Click(rr, Samples(after, kReverbFs)));
    };
    const auto glide = [&](float from, float to) {
        return click(5.0, 2.0, from, [=](double t, float, float) { return t < 2.0 ? from : to; });
    };
    const float smooth = std::max(glide(d.min, d.max), glide(d.max, d.min));
    size_t aims = 0;
    const float reaimed = click(6.0, 2.0, d.min, [&](double t, float now, float at) {
        if (t < 2.0 + 0.15 * double(aims)) return now;
        constexpr float kBeside[] = {1e-5f, -1e-5f, 1e-3f, -1e-3f};
        const size_t k = aims++;
        if (k % 2) return btparam::Clamp(btparam::kParams[law.size], law.percent(at + kBeside[k / 2 % 4]));
        return k % 8 < 4 ? d.max : d.min;
    });
    EXPECT_LE(reaimed, 2.0f * smooth);

    const float to = d.def * 0.93f;
    const float still = click(12.0, 6.0, to, [](double, float now, float) { return now; });
    const float settling = click(12.0, 6.0, d.def, [=](double t, float now, float) { return t < 1.0 ? now : to; });
    EXPECT_LE(settling, 1.25f * still);
}

}  // namespace bttest
