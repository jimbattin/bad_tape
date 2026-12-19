// The Canyon (reverb_algo 2, factory SW3 up): a native reverb after a reference unit's preset. The
// network follows the algorithm's measured behaviour (impulse, noise and sine responses of an emulated reference;
// no ROM code or tables): six randomly swept delay lines in an orthogonal feedback matrix, the input straight into
// every line, line 2 to L and line 1 to R. The defaults are the preset's front-panel
// values (but MIX, the trims and the glide). Lengths are 48 kHz samples; ms parameters convert with fs, and every
// read distance is clamped to its line's capacity.
//
// Lines j = 0..5 take the trimmed input and read at D_j = B_j + R_j p_j: B_j = DELAY j x MASTER DELAY (the base),
// R_j = DEPTH j x MASTER DEPTH (the sweep's range) and p_j a random walk on [0, 1] (the breathing sweep): it heads
// at a constant speed for a target drawn uniformly from [0, 1], then draws the next, so its tops gather near the
// range and its bottoms near the base, as the source's do. The speed moves D_j by kCanyonSlope x RATE j x MASTER RATE
// seconds per second, a pitch step of about +-1731 x that in cents at each turn (+-3.7 cents on line 2 at the
// defaults). A walk turns on the control tick (at most kReverbControlInterval samples late) and crosses at most its
// whole range in a tick, which caps the speed only on a range under 16 x the speed in samples.
// The reads pass an orthogonal 6 x 6 matrix: the pairs (0, 1), (2, 3), (4, 5) to sums and differences over sqrt 2,
// a 3 x 3 Householder I - 2/3 (the measured entries, +-1 and +-2 over 3 sqrt 2), on the sums and on the differences;
// then the feedback gain g = FEEDBACK (negated by FEEDBACK INVERT), at most kCanyonFbMax, back into the lines. The
// loop has no damping: its high-frequency loss is the swept reads' linear interpolation, as on the reference. With an
// orthogonal matrix and |g| < 1 it is stable for any delays.
// Output: L = y1, R = y0 at kCanyonOutGain, mixed with the trimmed input by MIX (the dry is split so the fold gives
// (1 - mix) x the trimmed input exactly), then OUT TRIM.
// Deviations: FEEDBACK above kCanyonFbMax is kCanyonFbMax (the source: 100 % lossless); the rates are 48 kHz (the
// reference's 44.1 kHz); the reference's REPEAT (hold) is left out, and the glide law is our own.
// Updates: parameters with a table smoothMs smooth at the control rate (every kReverbControlInterval samples; the
// gain, the sweep ranges and the mix and trims ramp across the tick, the walk speeds step); FEEDBACK smooths signed,
// so INVERT passes through 0; the trims smooth as linear gains. The bases: with DELAY GLIDING on they glide (the tape
// glide's law, GLIDE RATE setting its speed, at most kSizeGlideMaxRate read-speed change: under a semitone, so
// canyon_space on knob 3 bends the pitch only slightly); off, a change of more than half a sample cross-fades to the
// new base over kCanyonJumpS (two reads; a change during a cross-fade is picked up when it ends). canyon_space
// (knob 3) is not a DSP parameter: the store turns it into FEEDBACK, MASTER DELAY and MASTER DEPTH (params.h Links).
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

constexpr int kCanyonLines = 6;
// Line capacities in 48 kHz floats (the layout's design rate): a line holds max DELAY + max DEPTH.
constexpr int kCanyonLineCap =
    int((btparam::kParams[btparam::kCanyonDelay1].max + btparam::kParams[btparam::kCanyonDepth1].max) * 48.0f) + 4;
constexpr float kCanyonFbMax = 0.985f;  // the largest |g| (FEEDBACK 98.5 % and up)
constexpr float kCanyonSlope = 3.32e-5f;  // the sweep's delay change in s/s per unit of RATE x MASTER RATE (%)
constexpr float kCanyonJumpS = 0.02f;  // DELAY GLIDING off: the base cross-fade
constexpr float kCanyonGlideSlowS = 2.0f;   // the base glide's time at GLIDE RATE 0
constexpr float kCanyonGlideFastS = 0.02f;  // and at 100 %
constexpr float kCanyonOutGain = 0.59f;  // wet RMS = input RMS on noise at the defaults
constexpr size_t kCanyonFastFloats = size_t(kCanyonLines - 1) * size_t(kCanyonLineCap);
constexpr size_t kCanyonSlowFloats = size_t(kCanyonLineCap);  // line 5

class Canyon final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        fs_ = sampleRate;
        float* f = pool.fast;
        for (int j = 0; j < kCanyonLines - 1; ++j) Carve(f, line_[j], kCanyonLineCap);
        float* s = pool.slow;
        Carve(s, line_[kCanyonLines - 1], kCanyonLineCap);
        gc_.Init(fs_);
        fadeLen_ = std::max(1, int(kCanyonJumpS * fs_));
        Params::ForEachDefault([this](uint8_t id, float v) { SetParam(id, v); });
        Reset();
        Snap();
    }

    void Reset() override {
        for (int j = 0; j < kCanyonLines; ++j) {
            fade_[j] = Crossfade{};
            walkP_[j] = walkV_[j] = walkT_[j] = 0.0f;  // at the base, drawing a target on the first tick
            seed_[j] = 0x9E3779B9u * uint32_t(j + 1);
        }
        ctl_ = 1;
    }

    void SetParam(uint8_t id, float v) override {
        using namespace btparam;
        if (!Params::Owns(id)) return;
        p_.Set(id, v);
        if (id == kCanyonMasterDelay || (id >= kCanyonDelay1 && id <= kCanyonDelay6)) {
            for (int j = 0; j < kCanyonLines; ++j)
                baseT_[j] = p_.T(uint8_t(kCanyonDelay1 + j)) * p_.T(kCanyonMasterDelay) / 100.0f * fs_ / 1000.0f;
        } else if (id == kCanyonGlideRate) {
            const float tau = kCanyonGlideSlowS * std::pow(kCanyonGlideFastS / kCanyonGlideSlowS, v / 100.0f);
            gA_ = TimeCoef(tau, fs_);
        } else if (id == kCanyonInTrim) {
            inT_ = DbToGain(v);
        } else if (id == kCanyonOutTrim) {
            outT_ = DbToGain(v);
        }
    }

    void Snap() override {
        p_.Snap(fs_, [](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        gliding_ = Gliding();
        for (int j = 0; j < kCanyonLines; ++j) {
            base_[j] = baseT_[j];
            glide_[j].Snap(baseT_[j]);
            fade_[j] = Crossfade{};
        }
        Update();
        g_.Snap();
        mix_.Snap();
        in_.Snap();
        out_.Snap();
        for (ReverbTickRamp& d : depth_) d.Snap();
    }

    BT_ITCM_REVERB(canyon) void Process(const float* in, float* outL, float* outR, size_t n) override {
        constexpr float kInvSqrt2 = 0.70710678f, kHouse = 2.0f / 3.0f;
        const bool gl = Gliding();
        if (gl && !gliding_)  // the glides take over from wherever the bases are
            for (int j = 0; j < kCanyonLines; ++j) glide_[j].Snap(base_[j]);
        gliding_ = gl;
        for (size_t i = 0; i < n; ++i) {
            if (--ctl_ == 0) {
                ctl_ = kReverbControlInterval;
                Tick();
            }
            const float xt = in_.Step() * in[i];

            // Every line read before its write.
            float y[kCanyonLines];
            for (int j = 0; j < kCanyonLines; ++j) {
                walkP_[j] += walkV_[j];
                y[j] = Read(j, depth_[j].Step() * walkP_[j]);
            }
            const float g = g_.Step() * kInvSqrt2;
            const float a0 = y[0] + y[1], a1 = y[2] + y[3], a2 = y[4] + y[5];
            const float b0 = y[0] - y[1], b1 = y[2] - y[3], b2 = y[4] - y[5];
            const float ha = kHouse * (a0 + a1 + a2), hb = kHouse * (b0 + b1 + b2);
            const float fb[kCanyonLines] = {a0 - ha, b0 - hb, a1 - ha, b1 - hb, a2 - ha, b2 - hb};
            for (int j = 0; j < kCanyonLines; ++j) line_[j].Write(Flush(xt + g * fb[j]));

            const float mix = mix_.Step(), ot = out_.Step();
            const float dry = (1.0f - mix) * xt * kReverbDry, wet = mix * kCanyonOutGain;
            outL[i] = ot * (wet * y[1] + dry);
            outR[i] = ot * (wet * y[0] + dry);
        }
    }

private:
    using Params = AlgoParams<btparam::kCanyonFeedback, btparam::kCanyonDepth6>;
    static constexpr uint8_t kFirst = Params::kFirst;

    BT_ITCM_REVERB(canyon) bool Gliding() const { return p_.T(btparam::kCanyonDelayGliding) > 0.5f; }

    // Line j at its base + sweep; called once per sample, before the line's write.
    BT_ITCM_REVERB(canyon) float Read(int j, float sweep) {
        Crossfade& f = fade_[j];
        if (!f.on) {
            if (gliding_) {
                base_[j] = glide_[j].Process(baseT_[j], gA_, gc_.b, kSizeGlideMaxRate, 1e-3f);
            } else if (Above(std::fabs(baseT_[j] - base_[j]), 0.5f)) {
                next_[j] = baseT_[j];
                f.Start(fadeLen_);
            }
        }
        float y = Tap(line_[j], base_[j] + sweep, 1.0f);
        if (f.on) {
            y = f.Mix(y, Tap(line_[j], next_[j] + sweep, 1.0f));
            if (f.Advance()) {
                base_[j] = next_[j];
                glide_[j].Snap(next_[j]);  // gliding turned on mid-fade continues from the new base
            }
        }
        return y;
    }

    // What smoother i (a table smoothMs) chases: FEEDBACK signed by INVERT, the trims as linear gains, the rest in
    // their units.
    BT_ITCM_REVERB(canyon) float Target(int i) const {
        using namespace btparam;
        const int id = kFirst + i;
        if (id == kCanyonFeedback) return p_.T(kCanyonFeedbackInvert) > 0.5f ? -p_.At(i) : p_.At(i);
        if (id == kCanyonInTrim) return inT_;
        if (id == kCanyonOutTrim) return outT_;
        return p_.At(i);
    }

    BT_ITCM_REVERB(canyon) void Tick() {
        p_.Tick([](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        Update();
        Steer();
    }

    // The ramp targets and the walk speeds from the smoothed values.
    BT_ITCM_REVERB(canyon) void Update() {
        using namespace btparam;
        g_.Set(Clamp(p_.Smoothed(kCanyonFeedback) / 100.0f, -kCanyonFbMax, kCanyonFbMax));
        mix_.Set(p_.Smoothed(kCanyonMix) / 100.0f);
        in_.Set(p_.Smoothed(kCanyonInTrim));
        out_.Set(p_.Smoothed(kCanyonOutTrim));
        const float speed = kCanyonSlope * p_.Smoothed(kCanyonMasterRate);
        const float depth = p_.Smoothed(kCanyonMasterDepth) / 100.0f * fs_ / 1000.0f;
        for (int j = 0; j < kCanyonLines; ++j) {
            speed_[j] = speed * p_.Smoothed(uint8_t(kCanyonRate1 + j));
            depth_[j].Set(p_.Smoothed(uint8_t(kCanyonDepth1 + j)) * depth);
        }
    }

    // Each walk that reached its target draws the next; every walk heads for its target at its speed, as a fraction
    // of its range per sample (at most the whole range per tick).
    BT_ITCM_REVERB(canyon) void Steer() {
        for (int j = 0; j < kCanyonLines; ++j) {
            if ((walkT_[j] - walkP_[j]) * walkV_[j] <= 0.0f) {
                seed_[j] = seed_[j] * 1664525u + 1013904223u;
                walkT_[j] = float(seed_[j] >> 8) * (1.0f / 16777216.0f);
            }
            const float v = Min(speed_[j] / Max(depth_[j].t, 1.0f), 1.0f / float(kReverbControlInterval));
            walkV_[j] = walkT_[j] < walkP_[j] ? -v : v;
        }
    }

    float fs_ = 0.0f;  // Init
    // Lines.
    Line line_[kCanyonLines];
    // Parameters: table values and smoothers, the bases and their glides.
    Params p_;  // smoothers only for the Smooths() ids; FEEDBACK signed, the trims linear
    float inT_ = 1.0f, outT_ = 1.0f, baseT_[kCanyonLines] = {}, base_[kCanyonLines] = {};
    Glide glide_[kCanyonLines];
    float next_[kCanyonLines] = {};  // DELAY GLIDING off: the base each cross-fade moves to
    Crossfade fade_[kCanyonLines];
    bool gliding_ = true;
    GlideCoefs gc_;
    float gA_ = 0.0f;
    int fadeLen_ = 1, ctl_ = 1;
    float speed_[kCanyonLines] = {};  // the walks' speeds in samples per sample (Update)
    // Ramped per sample (Update sets their targets).
    ReverbTickRamp g_, mix_, in_, out_, depth_[kCanyonLines];  // depth_: the sweep ranges in samples
    // State: the sweeps' random walks (Reset starts them, Steer turns them).
    float walkP_[kCanyonLines] = {}, walkV_[kCanyonLines] = {}, walkT_[kCanyonLines] = {};  // position, step, target
    uint32_t seed_[kCanyonLines] = {};
};

}  // namespace btdsp
