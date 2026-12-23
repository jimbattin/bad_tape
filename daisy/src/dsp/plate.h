// The Plate (reverb_algo 0, factory SW3 down): a native plate reverb. The network, its delay times, gains and output
// taps are the reference unit's, as its loaded microcode runs them (traced and checked against its impulse response);
// the controls follow its slider laws. Lengths are 48 kHz samples at the factory SIZE, scaled by s = kPlateSizeMin + (1
// - kPlateSizeMin) x size / 70: 1 at the default 70 %, 1/4.25 at 0 % (the reference's SIZE 00) and kPlateSizeMax at 100
// % (about its 7C). ms parameters convert with fs, and every read distance stays inside its line's capacity
// (PlateReadsInRange; the predelay is clamped).
//
// Input: HF BANDWIDTH (6 dB/oct lowpass) into a predelay line, read at PREDELAY x kPlateInGain, then three series
// allpasses per side (L 64/216/579, R 52/162/423 x s, as the reference scales them; gains -min(0.8125, kPlateDiffScale
// x DIFFUSION / 50): the reference's 24/32, 20/32, 12/32 (L) and 24/32, 20/32, 20/32 (R) at the default 50 %); the R
// side is then inverted, into the tank and into the output.
// Tank, a figure-8 of five segments, every loop allpass at gain c:
//   side A: x_L - B2(D2B) -> AP1A -> D1A -> TREBLE DECAY one-pole -> A1 -> AP2A -> D2A -> A2 -> AP3A -> D3A
//   side B: x_R + A3(D3A) -> AP1B -> D1B -> TREBLE DECAY one-pole -> B1 -> AP2B -> D2B -> (B2 into side A)
// Segment k (AP + D, T_k samples x s) has gain g = 10^(-3 T_k / (MID DECAY fs)). Segment A1 alone is a crossover shelf
// y -> g y + (gl - g) LP(y), LP a one-pole at CROSSOVER, gl giving the whole loop the LF DECAY rate within
// [kPlateLfGainMin, max(kPlateLfGainMax, g)] (the reference's one LF coefficient, 1/32 to 31/32: the bass decays 0.44
// to 1.23 times the MID DECAY time at the factory settings); max(g, gl) < 1, so the loop is stable for any pair. TREBLE
// DECAY and HF BANDWIDTH fade their pole out over their top octave: at 16 kHz the filter is bypassed (the reference's
// sliders at FE). CHORUS sweeps D1A and D1B by up to kPlateChorusMax samples with two slow sines (the reference has no
// modulation: the default is 0). Loop allpass gain c (the reference's group-1 law): min(kPlateApMax, kPlateApPerMid x
// the mean segment gain at MID DECAY, kPlateApPerDef x (1 - DEFINITION / 100)) - the DECAY OPT reduction, at least 0.
// It stays at 0.5 until DEFINITION
// passes about 71 % or MID DECAY falls below about 0.9 s at the factory size.
// Output per side: the 15 output taps (kPlateTapTable, at their lengths x s) plus DEPTH's attack weight x the
// diffused input (kPlateAttack x 2 (1 - depth / 100): 15/32 at the default 40 %), a kPlateToneHz one-pole and
// kPlateOutGain.
// DECAY OPT (the reference's detector): every kPlateOptTicks control ticks the input's peak since the last
// one is compared with a held level, which follows every new peak and otherwise falls at the MID DECAY rate (60 dB per
// RT). A peak kPlateOptDropDb or more below the held level starts the reduction: c falls by 1/32 every
// kPlateOptStepLoop x the loop time (71 ms at the factory size; kPlateOptSlowStepS when the held level rose
// kPlateOptOnsetDb within the last kPlateOptHistory ticks) to kPlateOptMax (0.5 -> 0.125). A peak at or above the held
// level ends it: back at the same pace, or by 2/32 every kPlateOptFastStepS when that peak is above kPlateOptFastDb.
// Playing staccato it runs between notes; in silence the held level reaches the floor and c returns, about 3 s after
// loud input. STOP DECAY: once the input gate (kPlateGateDb, kPlateGateReleaseS release) has been closed for STOP
// DELAY, MID and LF decay move to their STOP values (as the reference's gated stop).
// Updates: parameters with a table smoothMs smooth at the control rate (every kReverbControlInterval samples; the
// chorus depth and attack weight ramp across the tick); MID and LF DECAY smooth as decay rates (1 / RT), each chasing
// its STOP value while stopped. A tick recomputes the decay coefficients (SIZE, MID and LF DECAY, DEFINITION) and the
// filter poles (CROSSOVER, TREBLE DECAY, HF BANDWIDTH) only when one of their inputs changed bit for bit, so a settled
// Plate runs no exp or log at the control rate. SIZE (kSizeGlideS: at most 5 % read speed) and PREDELAY glide per
// sample, so a SIZE change bends the tail's pitch slightly and never clears it. Every line's read distance (the
// diffusers' included) is its length x the glide's scale plus a trim of up to half a sample, easing to put it on a
// whole sample at the target (reverb.h SizeReads); once both are at rest a tick sets it to that sample exactly: at rest
// every read is exact, and every read but the two modulated ones reads its word without interpolation. A fractional
// loop read interpolates, which would low-pass the loop on every pass (an 8 kHz RT60 of 1.4-1.7 s against 2.4 s at MID
// DECAY 2.4 s). plate_space (knob 3) is not a DSP parameter: the store turns it into MID and LF DECAY, SIZE and DEPTH
// (params.h Links).
// Everything counts samples, so the output does not depend on how the caller splits its blocks. No libDaisy, no
// allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "../memory.h"
#include "../params.h"
#include "reverb.h"

namespace btdsp {

enum PlateLine {
    kPlateDiffL0, kPlateDiffL1, kPlateDiffL2, kPlateDiffR0, kPlateDiffR1, kPlateDiffR2,
    kPlateAp1A, kPlateD1A, kPlateAp2A, kPlateD2A, kPlateAp3A, kPlateD3A,
    kPlateAp1B, kPlateD1B, kPlateAp2B, kPlateD2B, kPlateLines
};
// 48 kHz samples at the factory SIZE: the reference's at its 31 314.98 Hz, x 48000 / 31314.98, rounded.
constexpr int kPlateLen[kPlateLines] = {64,   216,  579,  52,   162,  423,  1029, 6815,
                                        2143, 5693, 3590, 3133, 1389, 7583, 4065, 3712};
struct PlateTap {
    int line, delay;
    float gain;
};
constexpr int kPlateTaps = 15;
// The reference's output taps (L = DAC A, R = DAC C), their delays converted as kPlateLen.
constexpr PlateTap kPlateTapTable[2][kPlateTaps] = {
    {{kPlateD1A, 437, 0.375f},     {kPlateD1A, 2938, -0.3125f},  {kPlateD1A, 5460, 0.28125f},
     {kPlateAp2A, 1075, -0.375f},  {kPlateD2A, 1622, 0.3125f},   {kPlateD2A, 4476, 0.28125f},
     {kPlateAp3A, 1094, 0.375f},   {kPlateD3A, 353, -0.3125f},   {kPlateD3A, 3003, 0.28125f},
     {kPlateD1B, 1257, -0.375f},   {kPlateD1B, 3510, 0.3125f},   {kPlateD1B, 6058, 0.28125f},
     {kPlateAp2B, 1511, 0.375f},   {kPlateAp2B, 3895, -0.3125f}, {kPlateD2B, 2384, 0.28125f}},
    {{kPlateD1A, 1772, -0.375f},   {kPlateD1A, 3987, 0.3125f},   {kPlateD1A, 6645, 0.28125f},
     {kPlateD2A, 281, -0.375f},    {kPlateD2A, 3081, 0.3125f},   {kPlateD2A, 5609, -0.28125f},
     {kPlateAp3A, 2724, 0.375f},   {kPlateD3A, 1766, -0.28125f}, {kPlateAp1B, 912, 0.375f},
     {kPlateD1B, 2560, 0.3125f},   {kPlateD1B, 5126, -0.28125f}, {kPlateD1B, 7491, 0.25f},
     {kPlateAp2B, 2554, -0.375f},  {kPlateD2B, 970, 0.3125f},    {kPlateD2B, 3628, 0.28125f}}};
// Input diffuser gain per DIFFUSION / 50, L and R, before the cap.
constexpr float kPlateDiffScale[2][3] = {{0.75f, 0.625f, 0.375f}, {0.75f, 0.625f, 0.625f}};
constexpr float kPlateDiffMax = 0.8125f;  // 26/32, the reference's cap
constexpr float kPlateInGain = 0.5f;      // the predelay tap's gain
constexpr float kPlateAttack = 0.390625f;  // diffused input in the output at DEPTH 50 % (25/64)
constexpr float kPlateToneHz = 12000.0f;
constexpr float kPlateBypassFromHz = 8000.0f;  // TREBLE DECAY and HF BANDWIDTH fade their pole out from here to 16 kHz
constexpr float kPlateSizeMin = 1.0f / 4.25f;  // the SIZE scale at 0 % (the reference's SIZE 00 against its factory 5A)
constexpr float kPlateSizeFactory = 70.0f;     // SIZE % at the factory lengths (s = 1)
constexpr float kPlateSizeMax = kPlateSizeMin + (1.0f - kPlateSizeMin) * 100.0f / kPlateSizeFactory;  // 1.3277
constexpr int kPlateChorusMax = 160;  // samples, peak-to-peak sweep of D1A/D1B at CHORUS 100 %
constexpr float kPlateChorusHz[2] = {0.53f, 0.71f};
// Loop allpass gain law and LF shelf bounds (the reference's group-1 and LF DECAY coefficients).
constexpr float kPlateApMax = 0.5f;        // 16/32
constexpr float kPlateApPerMid = 1.75f;    // 7/4 x the mean segment gain
constexpr float kPlateApPerDef = 1.74316f;  // 7 x 255 / 1024: x (1 - DEFINITION / 100)
constexpr float kPlateLfGainMin = 1.0f / 32.0f, kPlateLfGainMax = 31.0f / 32.0f;
constexpr float kPlateGateDb = -50.0f;  // input gate threshold (STOP DECAY)
constexpr float kPlateGateReleaseS = 0.05f;
// DECAY OPT (the reference's level ticks, about 14 ms; its levels in its log code, 16 units per 6 dB).
constexpr int kPlateOptTicks = 43;             // control ticks per level tick (14.3 ms)
constexpr int kPlateOptHistory = 10;           // level ticks of held levels kept (the onset test)
constexpr float kPlateOptDrop = 0.387258f;     // kPlateOptDropDb -8.25 dB (22 code units)
constexpr float kPlateOptOnsetRise = 2.81838f;  // kPlateOptOnsetDb +9 dB (24 units)
constexpr float kPlateOptFloorLevel = 8.9125e-5f;  // -81 dBFS: the converter's silence code
constexpr float kPlateOptFastLevel = 0.0079433f;   // kPlateOptFastDb -42 dBFS (code 80h)
constexpr float kPlateOptMax = 0.375f;         // 12/32
constexpr float kPlateOptStepLoop = 0.0875f;   // seconds per 1/32 step, per second of loop time
constexpr float kPlateOptSlowStepS = 0.215f;   // after an onset (15 level ticks)
constexpr float kPlateOptFastStepS = 0.003f;   // per 2/32 on loud new input
constexpr float kPlateOutGain = 2.29f;  // wet RMS = input RMS on noise at the defaults

// Segments A1, A2, A3, B1, B2: the allpass and the line each loop gain covers.
constexpr int kPlateSegAp[5] = {kPlateAp1A, kPlateAp2A, kPlateAp3A, kPlateAp1B, kPlateAp2B};
constexpr int PlateCap(int k) {
    return int(float(kPlateLen[k]) * kPlateSizeMax) + 6 + (k == kPlateD1A || k == kPlateD1B ? kPlateChorusMax : 0);
}
// Every read lies in Line::Read's [1, cap - 2] for s in [kPlateSizeMin, kPlateSizeMax]: a line's read within 2 samples
// of its length x s (its trim is at most half of one), D1A and D1B with the full chorus sweep plus
// 0.01 for the LFO's rounding. So Process reads them unclamped.
constexpr bool PlateReadsInRange() {
    for (int k = 0; k < kPlateLines; ++k) {
        const float sweep = k == kPlateD1A || k == kPlateD1B ? float(kPlateChorusMax) + 0.01f : 0.0f;
        if (float(kPlateLen[k]) * kPlateSizeMin - 2.0f < 1.0f ||
            float(kPlateLen[k]) * kPlateSizeMax + 2.0f + sweep > float(PlateCap(k) - 2))
            return false;
    }
    for (const auto& side : kPlateTapTable)
        for (const PlateTap& t : side)
            if (float(t.delay) * kPlateSizeMin < 1.0f || float(t.delay) * kPlateSizeMax > float(PlateCap(t.line) - 2))
                return false;
    return true;
}
static_assert(PlateReadsInRange(), "a Plate read can leave its line");
// Line capacities in 48 kHz floats (the layout's design rate).
constexpr size_t kPlateFastFloats = [] {
    size_t n = 0;
    for (int k = 0; k < kPlateLines; ++k) n += size_t(PlateCap(k));
    return n;
}();
constexpr int kPlateInCap = int(btparam::kParams[btparam::kPlatePredelay].max * 48.0f) + 4;  // max predelay
constexpr size_t kPlateSlowFloats = size_t(kPlateInCap);

class Plate final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        fs_ = sampleRate;
        float* f = pool.fast;
        for (int k = 0; k < kPlateLines; ++k) Carve(f, unit_[k].line, PlateCap(k));
        float* s = pool.slow;
        Carve(s, in_, kPlateInCap);
        gc_.Init(fs_);
        aTone_ = OnePoleCoef(kPlateToneHz, fs_);
        rel_ = std::exp(-1.0f / (kPlateGateReleaseS * fs_));
        thr_ = DbToGain(kPlateGateDb);
        for (int j = 0; j < 2; ++j) lfo_[j].SetRate(2.0f * kPi * kPlateChorusHz[j] / fs_);
        Params::ForEachDefault([this](uint8_t id, float v) { SetParam(id, v); });
        Reset();
        Snap();
    }

    void Reset() override {
        bw_ = OnePole{};
        env_ = 0.0f;
        for (OnePole& p : tr_) p = OnePole{};
        for (OnePole& p : tone_) p = OnePole{};
        lp_ = OnePole{};
        quiet_ = 0;
        peak_ = 0.0f;
        held_ = kPlateOptFloorLevel;
        for (float& h : hist_) h = kPlateOptFloorLevel;
        hi_ = 0;
        lvl_ = kPlateOptTicks;
        r_ = 0.0f;
        falling_ = fast_ = slow_ = false;
        lfo_[0].c = 1.0f;  // phase 0
        lfo_[0].s = 0.0f;
        lfo_[1].c = 0.0f;  // phase pi / 2
        lfo_[1].s = 1.0f;
        ctl_ = 1;
    }

    void SetParam(uint8_t id, float v) override {
        using namespace btparam;
        if (!Params::Owns(id)) return;
        p_.Set(id, v);
        if (id == kPlateSize) {
            sizeT_ = kPlateSizeMin + (1.0f - kPlateSizeMin) * v / kPlateSizeFactory;
            reads_.Retarget(size_.Value(), sizeT_, [](int k) { return float(kPlateLen[k]); });
        } else if (id == kPlatePredelay) {
            preT_ = std::clamp(v * fs_ / 1000.0f, 0.0f, float(kPlateInCap - 2));
        }
    }

    void Snap() override {
        p_.Snap(fs_, [](int i) { return Ticked(i); }, [this](int i) { return Target(i); });
        size_.Snap(sizeT_);
        Settle();
        pre_.Snap(preT_);
        for (float& v : decayIn_) v = __builtin_nanf("");  // recompute everything
        for (float& v : poleIn_) v = __builtin_nanf("");
        Update();
        amp_.Snap();
        att_.Snap();
    }

    BT_ITCM_REVERB(plate) void Process(const float* in, float* outL, float* outR, size_t n) override {
        const float sizeRate = kSizeGlideMaxRate / float(kPlateLen[kPlateD1B]);
        for (size_t i = 0; i < n; ++i) {
            if (--ctl_ == 0) {
                ctl_ = kReverbControlInterval;
                Tick();
            }
            // 1. Glides.
            const float s =
                Clamp(size_.Process(sizeT_, gc_.aSize, gc_.b, sizeRate, 1e-7f), kPlateSizeMin, kPlateSizeMax);
            const float pd = Max(1.0f, pre_.Process(preT_, gc_.a, gc_.b, kGlideMaxRate, 1e-3f));

            // 2. Input: HF BANDWIDTH, predelay, the level detectors.
            const float x = in[i];
            const float ax = std::fabs(x);
            const float bw = bw_.Process(x, aBw_);
            const float xp = kPlateInGain * Tap(in_, pd, 1.0f);
            in_.Write(bw);
            env_ = Flush(Max(ax, env_ * rel_));
            peak_ = Max(peak_, ax);
            if (Below(env_, thr_)) quiet_ = std::min(quiet_ + 1, kQuietMax);  // thr_ > 0
            else quiet_ = 0;

            // 3. Input diffusers; R inverted.
            float xL = xp, xR = xp;
            for (int j = 0; j < 3; ++j) {
                const int kl = kPlateDiffL0 + j, kr = kPlateDiffR0 + j;
                xL = unit_[kl].Feed(xL, Rd(kl, s), gD_[0][j]);
                xR = unit_[kr].Feed(xR, Rd(kr, s), gD_[1][j]);
            }
            xR = -xR;

            // 4. Tank: every line read before its write.
            for (Oscillator& o : lfo_) o.Step();
            const float amp = amp_.Step();
            const float r1a = Ln(kPlateD1A).Read(reads_.Dist(kPlateD1A, s) + amp * (1.0f - lfo_[0].c));
            const float r1b = Ln(kPlateD1B).Read(reads_.Dist(kPlateD1B, s) + amp * (1.0f - lfo_[1].c));
            const float r2a = Rd(kPlateD2A, s), r2b = Rd(kPlateD2B, s), r3a = Rd(kPlateD3A, s);
            const float g = c_;
            Ln(kPlateD1A).Write(Flush(unit_[kPlateAp1A].Feed(xL - g_[4] * r2b, Rd(kPlateAp1A, s), g)));
            Ln(kPlateD1B).Write(Flush(unit_[kPlateAp1B].Feed(xR + g_[2] * r3a, Rd(kPlateAp1B, s), g)));
            const float t1a = tr_[0].Process(r1a, aTr_), t1b = tr_[1].Process(r1b, aTr_);
            const float a1 = g_[0] * t1a + (gl_ - g_[0]) * lp_.Process(t1a, aX_);
            Ln(kPlateD2A).Write(Flush(unit_[kPlateAp2A].Feed(a1, Rd(kPlateAp2A, s), g)));
            Ln(kPlateD2B).Write(Flush(unit_[kPlateAp2B].Feed(g_[3] * t1b, Rd(kPlateAp2B, s), g)));
            Ln(kPlateD3A).Write(Flush(unit_[kPlateAp3A].Feed(g_[1] * r2a, Rd(kPlateAp3A, s), g)));

            // 5. Output: the taps, the attack, the tone one-pole.
            const float y0 = Taps<0>(s, std::make_index_sequence<kPlateTaps>{});
            const float y1 = Taps<1>(s, std::make_index_sequence<kPlateTaps>{});
            const float att = att_.Step();
            outL[i] = kPlateOutGain * tone_[0].Process(y0 + att * xL, aTone_);
            outR[i] = kPlateOutGain * tone_[1].Process(y1 + att * xR, aTone_);
        }
    }

    // For the tests: every SIZE-scaled read, where Process would read it now, lies in its line.
    bool ReadsInRange() const {
        const float s = Clamp(size_.Value(), kPlateSizeMin, kPlateSizeMax);
        for (int k = 0; k < kPlateLines; ++k) {
            float d = reads_.gliding ? reads_.Dist(k, s) : float(rest_[k]);
            if (k == kPlateD1A || k == kPlateD1B)
                d = reads_.Dist(k, s) + amp_.v * (1.0f - lfo_[k == kPlateD1A ? 0 : 1].c);
            if (!InLine(unit_[k].line, d)) return false;
        }
        for (int side = 0; side < 2; ++side)
            for (int t = 0; t < kPlateTaps; ++t) {
                const PlateTap& tap = kPlateTapTable[side][t];
                const float d = reads_.gliding ? float(tap.delay) * s : float(tapI_[side][t]) + tapF_[side][t];
                if (!InLine(unit_[tap.line].line, d)) return false;
            }
        return true;
    }

private:
    using Params = AlgoParams<btparam::kPlateMidDecay, btparam::kPlateStopDelay>;
    static constexpr uint8_t kFirst = Params::kFirst;
    static constexpr int kQuietMax = 1 << 30;  // quiet_'s cap: no int overflow in long silence

    BT_ITCM_REVERB(plate) Line& Ln(int k) { return unit_[k].line; }

    // Line k's read at the SIZE glide's scale s; at rest on its whole sample, exactly as the interpolated read there.
    [[gnu::always_inline]] inline float Rd(int k, float s) const {
        const Line& l = unit_[k].line;
        return reads_.gliding ? l.Read(reads_.Dist(k, s)) : l.ReadAt(rest_[k]);
    }

    // SIZE at rest: every read distance on its whole sample at the current s, and the output taps' distances at the s
    // Process runs at, split as Line::Read splits them.
    BT_ITCM_REVERB(plate) void Settle() {
        reads_.Settle(size_.Value(), [](int k) { return float(kPlateLen[k]); });
        for (int k = 0; k < kPlateLines; ++k) rest_[k] = int(reads_.d0[k]);
        const float s = Clamp(size_.Value(), kPlateSizeMin, kPlateSizeMax);
        for (int side = 0; side < 2; ++side)
            for (int t = 0; t < kPlateTaps; ++t) {
                const float d = float(kPlateTapTable[side][t].delay) * s;
                tapI_[side][t] = int(d);
                tapF_[side][t] = d - float(tapI_[side][t]);
            }
    }

    // Side's output taps at SIZE scale s, summed in table order; compile-time indices, so the line, delay and gain of
    // each tap are constants. At rest the distances are Settle's, bit for bit the same reads.
    template <int Side, size_t... I>
    [[gnu::always_inline]] inline float Taps(float s, std::index_sequence<I...>) {
        float acc = 0.0f;
        if (reads_.gliding)
            ((acc += kPlateTapTable[Side][I].gain *
                     Ln(kPlateTapTable[Side][I].line).Read(float(kPlateTapTable[Side][I].delay) * s)),
             ...);
        else
            ((acc += kPlateTapTable[Side][I].gain *
                     Ln(kPlateTapTable[Side][I].line).ReadSplit(tapI_[Side][I], tapF_[Side][I])),
             ...);
        return acc;
    }

    BT_ITCM_REVERB(plate) bool Stopped() const {
        return p_.T(btparam::kPlateStopDecay) > 0.5f &&
               float(quiet_) >= p_.T(btparam::kPlateStopDelay) * fs_ / 1000.0f;
    }

    // Whether value i smooths at the control rate: a table smoothMs, except the STOP decays, which MID and LF DECAY's
    // smoothers chase instead.
    static BT_ITCM_REVERB(plate) bool Ticked(int i) {
        const int id = kFirst + i;
        return Params::Smooths(i) && id != btparam::kPlateLfStopDecay && id != btparam::kPlateMidStopDecay;
    }
    // What smoother i chases: MID and LF DECAY as decay rates (1 / RT, their STOP values while stopped), the rest in
    // their units.
    BT_ITCM_REVERB(plate) float Target(int i) const {
        using namespace btparam;
        const int id = kFirst + i;
        if (id == kPlateMidDecay) return 1.0f / (Stopped() ? p_.T(kPlateMidStopDecay) : p_.T(kPlateMidDecay));
        if (id == kPlateLfDecay) return 1.0f / (Stopped() ? p_.T(kPlateLfStopDecay) : p_.T(kPlateLfDecay));
        return p_.At(i);
    }

    BT_ITCM_REVERB(plate) void Tick() {
        p_.Tick([](int i) { return Ticked(i); }, [this](int i) { return Target(i); });
        if (reads_.Tick(size_, sizeT_)) Settle();
        StepOpt();
        Update();
        for (Oscillator& o : lfo_) o.Renormalize();  // keep the rotations on the unit circle
    }

    // DECAY OPT: the level tick (the held level, the trigger and the restore) and the reduction's ramp.
    BT_ITCM_REVERB(plate) void StepOpt() {
        using namespace btparam;
        const bool on = p_.T(kPlateDecayOpt) > 0.5f;
        if (--lvl_ == 0) {
            lvl_ = kPlateOptTicks;
            constexpr float kLevelTick = float(kPlateOptTicks * kReverbControlInterval);
            const float p = std::max(peak_, kPlateOptFloorLevel);
            peak_ = 0.0f;
            held_ = std::max(held_ * std::exp(-kLn1000 * kLevelTick / fs_ * p_.Smoothed(kPlateMidDecay)),
                             kPlateOptFloorLevel);
            const float old = hist_[hi_];
            if (p >= held_) {
                held_ = p;
                falling_ = false;
                if (r_ > 0.0f && p >= kPlateOptFastLevel) fast_ = true;
            } else if (on && !falling_ && p < held_ * kPlateOptDrop) {
                falling_ = true;
                fast_ = false;
                slow_ = held_ >= old * kPlateOptOnsetRise;
            }
            hist_[hi_] = held_;
            hi_ = hi_ + 1 == kPlateOptHistory ? 0 : hi_ + 1;
        }
        if (!on) falling_ = false;
        constexpr float kTick = float(kReverbControlInterval);
        if (fast_ && !falling_) {
            r_ -= kTick * (2.0f / 32.0f) / (kPlateOptFastStepS * fs_);
            if (r_ <= 0.0f) {
                r_ = 0.0f;
                fast_ = false;
            }
            return;
        }
        const float step = kTick / (32.0f * fs_ * (slow_ ? kPlateOptSlowStepS : kPlateOptStepLoop * tloop_));
        r_ = falling_ ? std::min(kPlateOptMax, r_ + step) : std::max(0.0f, r_ - step);
    }

    // The fade of a one-pole at hz to a bypass over its top octave below 16 kHz.
    BT_ITCM_REVERB(plate) float FadedPole(float hz) const {
        const float a = OnePoleCoef(hz, fs_);
        return a + (1.0f - a) * Clamp(std::log2(hz / kPlateBypassFromHz), 0.0f, 1.0f);
    }

    // The coefficients from the smoothed values, the current SIZE and the DECAY OPT reduction; the exp and log work
    // only for inputs that changed.
    BT_ITCM_REVERB(plate) void Update() {
        using namespace btparam;
        const float s = size_.Value();
        const float rateMid = p_.Smoothed(kPlateMidDecay), rateLf = p_.Smoothed(kPlateLfDecay);  // 1 / RT
        const float def = p_.Smoothed(kPlateDefinition);
        if (Changed({s, rateMid, rateLf, def}, decayIn_)) {
            float loop = 0.0f, len0 = 0.0f;
            for (int k = 0; k < 5; ++k) {
                const float len = float(kPlateLen[kPlateSegAp[k]] + kPlateLen[kPlateSegAp[k] + 1]) * s / fs_;
                g_[k] = std::exp(-kLn1000 * len * rateMid);
                loop += len;
                if (k == 0) len0 = len;
            }
            tloop_ = loop;
            // A1's LF gain: the whole loop at the LF DECAY rate, the other four segments at MID DECAY's.
            gl_ = Clamp(std::exp(-kLn1000 * (loop * rateLf - (loop - len0) * rateMid)), kPlateLfGainMin,
                        std::max(kPlateLfGainMax, g_[0]));
            const float mean = std::exp(-kLn1000 * loop * rateMid / 5.0f);  // the mean segment gain
            apBase_ = std::min({kPlateApMax, kPlateApPerMid * mean, kPlateApPerDef * (1.0f - def / 100.0f)});
        }
        const float xov = p_.Smoothed(kPlateCrossover), treble = p_.Smoothed(kPlateTrebleDecay),
                    hfbw = p_.Smoothed(kPlateHfBandwidth);
        if (Changed({xov, treble, hfbw}, poleIn_)) {
            aX_ = OnePoleCoef(xov, fs_);
            aTr_ = FadedPole(treble);
            aBw_ = FadedPole(hfbw);
        }
        const float d = p_.Smoothed(kPlateDiffusion);
        for (int a = 0; a < 2; ++a)
            for (int j = 0; j < 3; ++j) gD_[a][j] = -std::min(kPlateDiffMax, kPlateDiffScale[a][j] * d / 50.0f);
        c_ = std::max(0.0f, apBase_ - r_);
        amp_.Set(float(kPlateChorusMax) * p_.Smoothed(kPlateChorus) / 100.0f * 0.5f);
        att_.Set(kPlateAttack * 2.0f * (1.0f - p_.Smoothed(kPlateDepth) / 100.0f));
    }

    float fs_ = 0.0f;  // Init
    // Lines: the diffusers and the tank's allpasses are Allpass units; a tank delay's unit is only its line.
    Allpass unit_[kPlateLines];
    Line in_;
    // Parameters: table values and smoothers, glides and their targets.
    Params p_;  // smoothers only for the Ticked() ids; MID and LF DECAY as 1 / RT
    float sizeT_ = 1.0f, preT_ = 0.0f;  // glides: scale, samples
    Glide size_, pre_;
    GlideCoefs gc_;
    // Read distances following the SIZE glide.
    SizeReads<kPlateLines> reads_;
    int rest_[kPlateLines] = {};  // reads_'s distances at rest (Settle), whole samples
    int tapI_[2][kPlateTaps] = {};    // the output taps' distances at rest (Settle): whole samples
    float tapF_[2][kPlateTaps] = {};  // and fractions
    float rel_ = 0.0f, thr_ = 0.0f;
    int ctl_ = 1;
    // Coefficients (Update).
    float g_[5] = {}, gl_ = 0.0f, aX_ = 0.0f, aTr_ = 1.0f, aBw_ = 1.0f, aTone_ = 1.0f, c_ = 0.0f, tloop_ = 1.0f;
    float apBase_ = 0.0f;                      // c before the DECAY OPT reduction
    float decayIn_[4] = {}, poleIn_[3] = {};  // the inputs the decay coefficients and the poles were computed from
    float gD_[2][3] = {};
    ReverbTickRamp amp_, att_;  // chorus depth, attack weight: ramped per sample
    // State.
    OnePole bw_, tr_[2], lp_, tone_[2];
    float env_ = 0.0f;
    Oscillator lfo_[2];  // the chorus sines, D1A and D1B (Reset sets their phases)
    int quiet_ = 0;
    // DECAY OPT: the peak since the last level tick, the held level and its history, the reduction of c.
    float peak_ = 0.0f, held_ = 0.0f, hist_[kPlateOptHistory] = {}, r_ = 0.0f;
    int hi_ = 0, lvl_ = 1;
    bool falling_ = false, fast_ = false, slow_ = false;
};

}  // namespace btdsp
