// Bloom (any reverb_algo position, reverb_down/mid/up 6): a long reverb that swells for about the loop time before it
// decays, the network of a reference unit's bloom program in float. Lengths are 48 kHz samples (the reference's 31.25
// kHz delays x 1.536, rounded) at SIZE 100 %, scaled by s = SIZE / 100 (0.5..2).
//
// Input: BANDWIDTH (6 dB/oct lowpass) into a predelay line, read at PREDELAY.
// Loop: u = predelayed input - G x DAMPING(o)[n - 1], o = AP15(...AP1(u)): 15 series Schroeder allpasses (13 to 2083
// reference samples, 434.7 ms in all), every one at gain -1/2 (y = z + v / 2, v = x - z / 2). The feedback is
// negative, as the reference's; G = 10^(-3 T_loop s / DECAY) gives the DC an RT60 of DECAY (the reference's 0.75 at
// the default 10.4 s). The impulse spreads through the chain, so the output builds for about the loop time.
// Output: o through three more allpasses of the same gain per side (L 249/48/21, R 147/43/55 reference samples, x s),
// inverted (the reference's outputs are), times kBloomOutGain.
// Defaults: DAMPING and BANDWIDTH at 3447 Hz put their poles at the reference's 1/2 at its rate, matched in z
// (0.5^(31250 / 48000)); the reference's second bloom program is the default plus a 64 ms PREDELAY. G < 1 (0.976 at
// SIZE 50 %, DECAY 60 s) and both one-poles have gain <= 1, so the loop is stable everywhere. Deviations: the
// reference's 13-bit words and its single-sample delays between stages are left out; SIZE, DECAY, DAMPING and
// BANDWIDTH are ours.
// Updates: DECAY smooths as a rate (1 / RT), DAMPING and BANDWIDTH in Hz, at the control rate; a tick recomputes G and
// the poles only when an input changed bit for bit. SIZE and PREDELAY glide per sample as the Plate's (plate.h): a
// read is its length x the glide's scale plus a trim of up to half a sample (reverb.h SizeReads), on a whole sample at
// rest. bloom_space (knob 3) is not a DSP parameter: the store turns it into DECAY and SIZE (params.h Links).
// Everything counts samples, so the output does not depend on how the caller splits its blocks. No libDaisy, no
// allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "../memory.h"
#include "../params.h"
#include "reverb.h"

namespace btdsp {

enum BloomLine {
    kBloomLoop0,
    kBloomDiffL0 = 15, kBloomDiffL1, kBloomDiffL2, kBloomDiffR0, kBloomDiffR1, kBloomDiffR2, kBloomLines
};
constexpr int kBloomLoopLines = 15;
// 48 kHz samples: the reference's 31.25 kHz delays x 1.536, rounded.
constexpr int kBloomLen[kBloomLines] = {20,   127,  178,  367,  521,  739, 852, 1264, 1534, 1690, 2069,
                                        2401, 2828, 3074, 3199, /* L */ 382, 74, 32, /* R */ 226, 66, 84};
constexpr int kBloomLoopLen = 20863;  // the 15 loop lines
static_assert(
    [] {
        int n = 0;
        for (int k = 0; k < kBloomLoopLines; ++k) n += kBloomLen[kBloomLoop0 + k];
        return n;
    }() == kBloomLoopLen,
    "kBloomLoopLen is the loop's length");
constexpr float kBloomApGain = -0.5f;                         // every allpass, Allpass::Feed's g
constexpr float kBloomSizeMin = 0.5f, kBloomSizeMax = 2.0f;  // bloom_size 50..200 % / 100
constexpr float kBloomOutGain = 1.74f;  // wet RMS = input RMS on noise at the defaults
constexpr int BloomCap(int k) { return int(float(kBloomLen[k]) * kBloomSizeMax) + 6; }
// Every read lies in Line::Read's [1, cap - 2] for s in [kBloomSizeMin, kBloomSizeMax] (within 2 samples of its length
// x s: its trim is at most half of one), so Process reads them unclamped.
constexpr bool BloomReadsInRange() {
    for (int k = 0; k < kBloomLines; ++k)
        if (float(kBloomLen[k]) * kBloomSizeMin - 2.0f < 1.0f ||
            float(kBloomLen[k]) * kBloomSizeMax + 2.0f > float(BloomCap(k) - 2))
            return false;
    return true;
}
static_assert(BloomReadsInRange(), "a Bloom read can leave its line");
// Line capacities in 48 kHz floats.
constexpr size_t kBloomFastFloats = [] {
    size_t n = 0;
    for (int k = 0; k < kBloomLines; ++k) n += size_t(BloomCap(k));
    return n;
}();
constexpr int kBloomInCap = int(btparam::kParams[btparam::kBloomPredelay].max * 48.0f) + 4;  // max predelay
constexpr size_t kBloomSlowFloats = size_t(kBloomInCap);

class Bloom final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        fs_ = sampleRate;
        float* f = pool.fast;
        for (int k = 0; k < kBloomLines; ++k) Carve(f, unit_[k].line, BloomCap(k));
        float* s = pool.slow;
        Carve(s, in_, kBloomInCap);
        gc_.Init(fs_);
        Params::ForEachDefault([this](uint8_t id, float v) { SetParam(id, v); });
        Reset();
        Snap();
    }

    void Reset() override {
        bw_ = fb_ = OnePole{};
        ctl_ = 1;
    }

    void SetParam(uint8_t id, float v) override {
        using namespace btparam;
        if (!Params::Owns(id)) return;
        p_.Set(id, v);
        if (id == kBloomSize) {
            sizeT_ = v / 100.0f;
            reads_.Retarget(size_.Value(), sizeT_, [](int k) { return float(kBloomLen[k]); });
        } else if (id == kBloomPredelay) {
            preT_ = std::clamp(v * fs_ / 1000.0f, 0.0f, float(kBloomInCap - 2));
        }
    }

    void Snap() override {
        p_.Snap(fs_, [](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        size_.Snap(sizeT_);
        Settle();
        pre_.Snap(preT_);
        for (float& v : decayIn_) v = __builtin_nanf("");  // recompute everything
        for (float& v : poleIn_) v = __builtin_nanf("");
        Update();
        g_.Snap();
    }

    BT_ITCM_REVERB(bloom) void Process(const float* in, float* outL, float* outR, size_t n) override {
        const float sizeRate = kSizeGlideMaxRate / float(kBloomLen[kBloomLoop0 + kBloomLoopLines - 1]);
        for (size_t i = 0; i < n; ++i) {
            if (--ctl_ == 0) {
                ctl_ = kReverbControlInterval;
                Tick();
            }
            const float s =
                Clamp(size_.Process(sizeT_, gc_.aSize, gc_.b, sizeRate, 1e-7f), kBloomSizeMin, kBloomSizeMax);
            const float pd = Max(1.0f, pre_.Process(preT_, gc_.a, gc_.b, kGlideMaxRate, 1e-3f));
            const float xp = Tap(in_, pd, 1.0f);
            in_.Write(bw_.Process(in[i], aBw_));
            float x = xp - g_.Step() * fb_.y;  // negative feedback: the damped loop output of the last sample
            for (int k = kBloomLoop0; k < kBloomLoop0 + kBloomLoopLines; ++k)
                x = unit_[k].Feed(x, Rd(k, s), kBloomApGain);
            fb_.Process(x, aDamp_);
            float l = x, r = x;
            for (int j = 0; j < 3; ++j) {
                l = unit_[kBloomDiffL0 + j].Feed(l, Rd(kBloomDiffL0 + j, s), kBloomApGain);
                r = unit_[kBloomDiffR0 + j].Feed(r, Rd(kBloomDiffR0 + j, s), kBloomApGain);
            }
            outL[i] = -kBloomOutGain * l;  // inverted, as the reference's outputs
            outR[i] = -kBloomOutGain * r;
        }
    }

    // For the tests: every SIZE-scaled read, where Process would read it now, lies in its line.
    bool ReadsInRange() const {
        const float s = Clamp(size_.Value(), kBloomSizeMin, kBloomSizeMax);
        for (int k = 0; k < kBloomLines; ++k)
            if (!InLine(unit_[k].line, reads_.gliding ? reads_.Dist(k, s) : float(rest_[k]))) return false;
        return true;
    }

private:
    using Params = AlgoParams<btparam::kBloomDecay, btparam::kBloomGate>;
    static constexpr uint8_t kFirst = Params::kFirst;

    // Line k's read at the SIZE glide's scale s; at rest on its whole sample, exactly as the interpolated read there.
    [[gnu::always_inline]] inline float Rd(int k, float s) const {
        const Line& l = unit_[k].line;
        return reads_.gliding ? l.Read(reads_.Dist(k, s)) : l.ReadAt(rest_[k]);
    }

    // SIZE at rest: every read distance on its whole sample at the current s.
    BT_ITCM_REVERB(bloom) void Settle() {
        reads_.Settle(size_.Value(), [](int k) { return float(kBloomLen[k]); });
        for (int k = 0; k < kBloomLines; ++k) rest_[k] = int(reads_.d0[k]);
    }

    // What smoother i chases: DECAY as a decay rate (1 / RT), the rest in their units.
    BT_ITCM_REVERB(bloom) float Target(int i) const {
        return kFirst + i == btparam::kBloomDecay ? 1.0f / p_.T(btparam::kBloomDecay) : p_.At(i);
    }

    BT_ITCM_REVERB(bloom) void Tick() {
        p_.Tick([](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        if (reads_.Tick(size_, sizeT_)) Settle();
        Update();
    }

    // The loop gain and the poles from the smoothed values and the current SIZE; exp only for inputs that changed.
    BT_ITCM_REVERB(bloom) void Update() {
        using namespace btparam;
        const float s = size_.Value(), rate = p_.Smoothed(kBloomDecay);
        if (Changed({s, rate}, decayIn_)) gain_ = std::exp(-kLn1000 * float(kBloomLoopLen) * s / fs_ * rate);
        g_.Set(gain_);
        const float d = p_.Smoothed(kBloomDamping), b = p_.Smoothed(kBloomBandwidth);
        if (Changed({d, b}, poleIn_)) {
            aDamp_ = OnePoleCoef(d, fs_);
            aBw_ = OnePoleCoef(b, fs_);
        }
    }

    float fs_ = 0.0f;  // Init
    Allpass unit_[kBloomLines];
    Line in_;
    Params p_;  // DECAY smooths as 1 / RT
    float sizeT_ = 1.0f, preT_ = 0.0f;  // glides: scale, samples
    Glide size_, pre_;
    GlideCoefs gc_;
    SizeReads<kBloomLines> reads_;
    int rest_[kBloomLines] = {};  // reads_'s distances at rest (Settle), whole samples
    int ctl_ = 1;
    float gain_ = 0.0f, aDamp_ = 1.0f, aBw_ = 1.0f;
    float decayIn_[2] = {}, poleIn_[2] = {};  // the inputs gain_ and the poles were computed from
    ReverbTickRamp g_;                         // the loop gain, ramped per sample
    OnePole bw_, fb_;
};

}  // namespace btdsp
