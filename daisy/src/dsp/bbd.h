// delay_type BBD (factory SW2 down): the delay's bucket-brigade (BBD) character, after the Electro-Harmonix Deluxe
// Memory Man (two MN3005 chips between the halves of an NE570 compander), inside the feedback loop like the bitcrush
// (crush.h), so every repeat passes through it again, or on the chain's input with delay_bbd_scope all (delay.h
// ColorInput, a second Bbd clocked from the delay time). The path per pass: pre-emphasis -> 2:1 compressor ->
// anti-alias lowpass -> the chips (a sample-and-hold clocked from the delay time, with overload, transfer loss and
// noise) -> reconstruction lowpass -> 1:2 expander; the feedback tap is there, the de-emphasis after it on the wet
// output only (Output), and the feedback returns through its own filter (Feedback). The corners named below are the
// Memory Man's at toneHz 4 kHz and scale with toneHz. Per sample:
// - pre-emphasis (Process) and de-emphasis (Output): a +6 dB shelf from kBbdPreHz / 2 to kBbdPreHz ahead of the
//   compressor, so the highs drive it and the chips harder, and a shelf down to kBbdDeGain (pole kBbdDeHz) on the wet
//   output; together they leave a slight lift around 2.5 kHz on the first repeat;
// - feedback path (Feedback, on what the loop feeds back): lowpasses at kBbdFbLp1Hz (the mix node, which lifts the
//   input's highs and not the feedback's) and kBbdFbLp2Hz (the feedback network) and a highpass at kBbdFbHpHz, so each
//   later repeat is darker and a little thinner than the one before: with the pre-emphasis, 0.6 dB down at 1 kHz and
//   4 dB at 2.5 kHz per pass, before the chips' own loss;
// - compander (NE570): the compressor is the feedback type, its gain kBbdRef / env with env the average of the signal
//   it hands the chips; the expander's gain is env' / kBbdRef with env' the average of the signal it gets back. Both
//   averages are full-wave over kBbdDetectorS (the NE570's 10 kOhm into 1 uF), scaled to a sine's peak. The pair
//   cancels except where the chips change the signal in between (filtering, overload, noise): the BBD's breathing
//   noise floor and its soft attacks. Below kBbdFloor the compressor's gain stops rising, so a dying tail fades out
//   faster (downward expansion);
// - anti-alias and reconstruction lowpasses: the circuit's 3 and 5 poles (kBbdAa*, kBbdRe*), each 3 dB down at toneHz,
//   with a 1 dB lift between them around 0.6 toneHz;
// - the clock: stages / (2 x the delay in samples) of fs and never below kBbdClockFloorHz (a longer delay adds stages
//   instead: 8192 stages reach the floor at 512 ms), times clock^amount, at most fs; the delay is set by SetDelay at
//   the control rate. Color lowers it below the filters and the repeats alias: the sample degradation. Each sample is
//   taken at its exact clock instant (linear interpolation between the two fs samples around it) and the output joins
//   the samples with straight lines, one clock period late, read at the fs instants: the fs grid adds no timing jitter
//   of its own;
// - transfer loss: every stage leaves a little charge behind, which smears the samples along the chain: a one-pole
//   across the clocked samples, kBbdTransferLoss for kBbdChipStages stages and in proportion for more. Its corner
//   follows the clock, so longer delays and more color are darker;
// - clock LFO (BbdLfo, driven by delay.h): a triangle swinging the clock by +-depth, which bends the pitch;
//   independent of amount. It runs for every type; Delay fades its depth to 0 off BBD;
// - overload: a soft clipper driven by kBbdDriveDb + driveDb x amount, undone after it (small-signal gain 1);
// - noise: uniform noise at noiseDb x (kBbdNoiseBase + (1 - kBbdNoiseBase) x amount) RMS inside the compander (so the
//   expander makes it breathe with the signal), gated like the tape hiss by a NoiseGate on the input: exactly 0 once
//   the input has stayed below kNoiseGateFloor for the gate's release.
// Amount 0 (knob 6 fully counter-clockwise) keeps every part at its base: the BBD still sounds like one. Deviations
// from the circuit: the de-emphasis is one shelf fitted to its two poles and zero (within 0.1 dB to 6 kHz), the
// feedback network's two highpasses (31 and 36 Hz) are one, and the output joins its samples with straight lines
// where the chips hold them. Every random draw is counted per sample, so the output does not depend on the caller's
// block size. No libDaisy, no allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "../memory.h"
#include "blocks.h"

namespace btdsp {

constexpr float kBbdRef = 0.1f;          // the compander's unity level, a sine's peak (-20 dBFS, about guitar level)
constexpr float kBbdFloor = 1e-3f;       // compressed-domain envelope below which the compressor's gain stops rising
constexpr float kBbdDetectorS = 0.010f;  // the compander's averaging time, both envelopes
constexpr float kBbdDriveDb = 3.0f;      // the chips' overload at amount 0
constexpr float kBbdNoiseBase = 0.1f;    // the noise at amount 0, relative to noiseDb
constexpr uint32_t kBbdSeed = 0x6A09E667u;
constexpr float kBbdToneRef = 4000.0f;   // toneHz at which the corners below are the Memory Man's
constexpr float kBbdPreHz = 2653.0f;     // pre-emphasis: the shelf's pole; its zero an octave below
constexpr float kBbdDeHz = 2360.0f;      // de-emphasis: the shelf's pole; its zero at kBbdDeHz / kBbdDeGain (5.55 kHz)
constexpr float kBbdDeGain = 0.425f;     // de-emphasis: the gain above the shelf (-7.4 dB)
constexpr float kBbdFbLp1Hz = 1326.0f;   // feedback path: the mix node's lowpass
constexpr float kBbdFbLp2Hz = 4200.0f;   // feedback path: the feedback network's lowpass
constexpr float kBbdFbHpHz = 48.0f;      // feedback path: the coupling highpass (not scaled by toneHz)
constexpr float kBbdClockFloorHz = 8000.0f;  // the lowest clock at amount 0
constexpr float kBbdChipStages = 8192.0f;    // two MN3005s
// Stages x the charge fraction a transfer leaves behind, for kBbdChipStages: fitted, with the output's straight
// lines between samples, to the repeats of a vintage unit at 278 and 415 ms.
constexpr float kBbdTransferLoss = 0.22f;
// The anti-alias (one 2-pole section, k = 1 / Q, and a real pole) and reconstruction (two sections around a real pole)
// lowpasses at kBbdToneRef.
constexpr float kBbdAaHz = 3648.0f, kBbdAaK = 0.990f, kBbdAaPoleHz = 4823.0f;
constexpr float kBbdRe1Hz = 3684.0f, kBbdRe1K = 0.634f, kBbdRePoleHz = 7205.0f;
constexpr float kBbdRe2Hz = 3747.0f, kBbdRe2K = 1.622f;
constexpr float kBbdModMaxRate = 0.25f;  // the clock LFO's |d offset / dn| limit: read speed 0.75..1.25
constexpr float kBbdModOff = 1e-7f;      // smoothed depths below this send the LFO's offset back to 0

struct BbdSettings {
    float amount = 0.0f;     // 0..1 (knob 6)
    float stages = 8192.0f;  // the rest: defaults = the params.h defaults
    float toneHz = 4000.0f;
    float driveDb = 12.0f;    // added to kBbdDriveDb at amount 1
    float noiseDb = -60.0f;   // at amount 1
    float clock = 0.25f;      // clock multiplier at amount 1
    bool operator==(const BbdSettings& o) const {
        return amount == o.amount && stages == o.stages && toneHz == o.toneHz && driveDb == o.driveDb &&
               noiseDb == o.noiseDb && clock == o.clock;
    }
};

// The clock LFO's settings; defaults = the params.h defaults.
struct BbdModSettings {
    float rateHz = 0.2f;   // triangle rate
    float depth = 0.005f;  // clock swing as a fraction of the clock, 0..0.25
};

// The BBD's clock LFO (Deluxe Memory Man style, with a continuous rate): a triangle tri in [-1, 1] sets the clock to
// (1 + depth x tri) of its set value. A sample leaves the chips once the clock has ticked a fixed count since it went
// in, so a head d samples back reads D back, where the clock's integral over the last D samples is d: Process returns
// D - d. The pitch a repeat plays at is clock now / clock when it went in: it bends by about +-4 x rate x depth x delay
// while rate x delay is under half a cycle, and never by more than (1 + depth) / (1 - depth): a delay of whole LFO
// cycles does not bend at all. Process takes one Newton step on D per sample (the triangle's integral is in closed
// form, assuming the present rate over the last D samples, so the caller smooths the rate); the offset moves at most
// kBbdModMaxRate per sample (read speed 0.75..1.25 whatever the settings: a settings change glides, and a swing past
// 11 % is held there). The phase advances every sample, so the output does not depend on the caller's block size. No
// libDaisy, no allocation.
class BbdLfo {
public:
    void Init(float sampleRate) {
        invFs_ = 1.0f / sampleRate;
        inc_ = invInc_ = depth_ = 0.0f;
        Reset();
    }
    // The phase at the triangle's zero crossing, the offset at 0.
    void Reset() {
        phase_ = 0.25f;
        off_ = 0.0f;
    }
    // Control rate. depth: the smoothed swing; below kBbdModOff the offset returns to exactly 0.
    BT_ITCM void Set(float rateHz, float depth) {
        inc_ = rateHz * invFs_;
        invInc_ = inc_ > 0.0f ? 1.0f / inc_ : 0.0f;
        depth_ = depth < kBbdModOff ? 0.0f : depth;
    }
    // The offset at its solution for a head d samples back, with no slew (after Reset and Set).
    void Snap(float d) {
        off_ = 0.0f;
        if (depth_ > 0.0f)
            for (int i = 0; i < 8; ++i) off_ = Solve(d);
    }
    // Per sample: the read-position offset in samples for a head d samples back.
    BT_ITCM float Process(float d) {
        phase_ += inc_;
        if (!Below(phase_, 1.0f)) phase_ -= 1.0f;
        if (IsZero(depth_) && IsZero(off_)) return 0.0f;
        const float target = IsPositive(depth_) ? Solve(d) : 0.0f;
        off_ += Clamp(target - off_, -kBbdModMaxRate, kBbdModMaxRate);
        return off_;
    }
    // The clock now, as a fraction of its set value.
    BT_ITCM float Clock() const { return 1.0f + depth_ * Tri(phase_); }

private:
    // The triangle at phase p in [0, 1]: 1 at 0, -1 at 0.5.
    BT_ITCM static float Tri(float p) { return 4.0f * std::fabs(p - 0.5f) - 1.0f; }
    // Its integral from 0 to p, in cycles (0 at 0, 0.5 and 1).
    BT_ITCM static float Area(float p) {
        const float q = p - 0.5f;
        return q * (2.0f * std::fabs(q) - 1.0f);
    }
    // One Newton step from off_ on g(o) = o + depth / inc x (Area(phase) - Area(phase - (d + o) inc)), the clock's
    // integral over the last d + o samples less d; g' = 1 + y, y = depth x Tri at the far end, and 1 / g' is taken as
    // 1 - y + y^2 (within 2 % at the deepest swing; the next sample's step takes up the rest).
    BT_ITCM float Solve(float d) const {
        float lag = phase_ - (d + off_) * inc_;
        lag -= float(int(lag));          // (-1, 1)
        if (Bits(lag) < 0) lag += 1.0f;  // [0, 1]
        const float y = depth_ * Tri(lag);
        const float g = off_ + depth_ * invInc_ * (Area(phase_) - Area(lag));
        return off_ - g * (1.0f - y + y * y);
    }

    float invFs_ = 0.0f, inc_ = 0.0f, invInc_ = 0.0f, phase_ = 0.25f, depth_ = 0.0f, off_ = 0.0f;  // invFs_: Init
};

class Bbd {
public:
    void Init(float sampleRate) {
        fs_ = sampleRate;
        det_ = TimeCoef(kBbdDetectorS, fs_);
        floorInc_ = kBbdClockFloorHz / fs_;
        fbHpA_ = OnePoleCoef(kBbdFbHpHz, fs_);
        gate_.Init(fs_);
        rng_ = XorShift32{kBbdSeed};
        d_ = 2.0f;
        ratio_ = 1.0f;
        last_.amount = -1.0f;
        last_.toneHz = -1.0f;
        Reset();
        Set(BbdSettings{});
    }

    // Clears the signal state (envelopes, filters, the held sample); keeps the settings.
    void Reset() {
        envC_ = envE_ = h0_ = h1_ = prev_ = phase_ = 0.0f;
        preLp_.y = deLp_.y = fbLp1_.y = fbLp2_.y = fbHp_.y = aaLp_.y = reLp_.y = 0.0f;
        gate_.Clear();
        aa_.Clear();
        re1_.Clear();
        re2_.Clear();
    }

    // Control rate; returns early when nothing changed.
    BT_ITCM void Set(const BbdSettings& s) {
        if (s == last_) return;
        if (s.toneHz != last_.toneHz) {
            const float r = s.toneHz / kBbdToneRef, rn = r / fs_;
            aa_.Set(std::min(kBbdAaHz * rn, kMaxCutoff), kBbdAaK);
            re1_.Set(std::min(kBbdRe1Hz * rn, kMaxCutoff), kBbdRe1K);
            re2_.Set(std::min(kBbdRe2Hz * rn, kMaxCutoff), kBbdRe2K);
            aaA_ = OnePoleCoef(kBbdAaPoleHz * r, fs_);
            reA_ = OnePoleCoef(kBbdRePoleHz * r, fs_);
            preA_ = OnePoleCoef(kBbdPreHz * r, fs_);
            deA_ = OnePoleCoef(kBbdDeHz * r, fs_);
            fbA1_ = OnePoleCoef(kBbdFbLp1Hz * r, fs_);
            fbA2_ = OnePoleCoef(kBbdFbLp2Hz * r, fs_);
        }
        last_ = s;
        const float a = std::clamp(s.amount, 0.0f, 1.0f);
        stages_ = s.stages;
        mult_ = std::pow(s.clock, a);
        drive_ = DbToGain(kBbdDriveDb + s.driveDb * a);
        invDrive_ = 1.0f / drive_;
        noiseAmp_ = DbToGain(s.noiseDb) * (kBbdNoiseBase + (1.0f - kBbdNoiseBase) * a) * kUniformPeakPerRms;
        SetDelay(d_, ratio_);
    }

    // Control rate: the delay in samples, which sets the clock, and the clock LFO's swing (BbdLfo::Clock).
    BT_ITCM void SetDelay(float d, float ratio = 1.0f) {
        d_ = std::max(d, 1.0f);
        ratio_ = ratio;
        const float base = std::max(stages_ / (2.0f * d_), floorInc_);  // ticks per sample before color and the LFO
        inc_ = std::min(1.0f, base * mult_ * ratio);
        // 2 d base: the stages the delay takes at that clock (stages, or more on the floor).
        xfer_ = 1.0f / (1.0f + (kBbdTransferLoss / kBbdChipStages) * 2.0f * d_ * base);
    }

    // Per sample, in the loop or on the input: from the pre-emphasis to the expander.
    BT_ITCM float Process(float v) {
        gate_.Follow(v);
        v += v - preLp_.Process(v, preA_);
        const float g = kBbdRef / Max(envC_, kBbdFloor);
        const float s = SoftClip(drive_ * aaLp_.Process(aa_.Process(v * g), aaA_)) * invDrive_;
        envC_ = Follow(envC_, s);
        phase_ += inc_;
        if (!Below(phase_, 1.0f)) {
            phase_ -= 1.0f;
            h1_ = h0_;
            // The clock ticked phase_ / inc_ samples ago; the chain's transfer loss smears that sample into the last.
            h0_ = Flush(h0_ + xfer_ * (s + (phase_ / inc_) * (prev_ - s) - h0_));
        }
        prev_ = s;
        float n = h1_ + phase_ * (h0_ - h1_);  // one clock period ago, between the last two samples
        if (gate_.Open()) n += noiseAmp_ * gate_.Level() * rng_.Bipolar();
        const float p = re2_.Process(reLp_.Process(re1_.Process(n), reA_));
        envE_ = Follow(envE_, p);
        return p * envE_ * (1.0f / kBbdRef);
    }

    // Per sample: the feedback path, on what the loop feeds back into Process.
    BT_ITCM float Feedback(float v) {
        v = fbLp2_.Process(fbLp1_.Process(v, fbA1_), fbA2_);
        return v - fbHp_.Process(v, fbHpA_);
    }

    // Per sample: the de-emphasis, on the wet output (after the feedback tap).
    BT_ITCM float Output(float v) { return kBbdDeGain * v + (1.0f - kBbdDeGain) * deLp_.Process(v, deA_); }

private:
    // The full-wave average of x, as a sine's peak.
    BT_ITCM float Follow(float e, float x) const { return Flush(e + det_ * (kHalfPi * std::fabs(x) - e)); }

    float fs_ = 0.0f, det_ = 1.0f, floorInc_ = 0.0f, fbHpA_ = 1.0f;  // Init
    BbdSettings last_;
    // The corners that follow toneHz: the emphasis, the feedback path and the two lowpasses' real poles.
    float preA_ = 1.0f, deA_ = 1.0f, fbA1_ = 1.0f, fbA2_ = 1.0f, aaA_ = 1.0f, reA_ = 1.0f;
    float stages_ = 8192.0f, mult_ = 1.0f, d_ = 2.0f, ratio_ = 1.0f, inc_ = 1.0f, xfer_ = 1.0f;
    float drive_ = 1.0f, invDrive_ = 1.0f, noiseAmp_ = 0.0f;
    float envC_ = 0.0f, envE_ = 0.0f, h0_ = 0.0f, h1_ = 0.0f, prev_ = 0.0f, phase_ = 0.0f;
    OnePole preLp_, deLp_, fbLp1_, fbLp2_, fbHp_, aaLp_, reLp_;
    NoiseGate gate_;
    XorShift32 rng_{kBbdSeed};
    Svf aa_, re1_, re2_;  // anti-alias, reconstruction
};

}  // namespace btdsp
