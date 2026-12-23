// The RMX (reverb_mid 0, or any position whose parameter picks it): a native reverb after a reference
// unit's ambience program. The network is that program's microcode decompiled into a float signal graph, not a
// firmware emulation: its delay times, gains and outputs, and the DECAY, HI and LO coefficient tables of its front
// panel, are the reference's, read from its loaded program in an emulator. The RMX runs at
// 40 kHz; lengths here are its 40 kHz sample counts x kRmxRateRatio (48 kHz samples), x s = rmx_size / 100.
//
// Network (13 nodes; every edge delayed at least one sample, so the order inside a sample does not matter; D(k) the
// read distance k at 48 kHz x s, the 1- and 3-sample reads structural and unscaled; c the unit's coefficients / 64):
//   Inp   = (1 - bHi) in[predelay] + bHi Inp[1]                   (HI one-pole after the predelay)
//   A1    = 0.5 Inp[D 40] + c5 A1[D 1583] + c61 Lp[D 42] + c57 Lo[3]
//   A2    = -0.5 A1[1] + c6 A1[D 1583 + 1] + c10 A2[D 664]
//   A3    = -0.5 A2[1] + c26 A2[D 664 + 1] + c30 A3[D 192]
//   A4    = -0.625 A3[1] + c38 A3[D 192 + 1] + c42 A4[D 77]
//   A4o   = -0.625 A4[1] + c37 A4[D 77 + 1]
//   A5    = A4o[D 1240] + c45 A5[D 2287]
//   A5o   = -0.625 A5[1] + c32 A5[D 2287 + 1]
//   Cmb   = A5o[D 40] + c13 CmbLp[D 4927]
//   CmbLp = (1 - bHi) Cmb[D 42] + bHi CmbLp[1]                     (HI one-pole inside the comb)
//   CmbO  = -0.625 Cmb[1] + c17 CmbLp[D 4927 + 1]
//   Lp    = (1 - bL) CmbO[D 5480] + bL Lp[1]                       (HI one-pole, c53, before the feedback)
//   Lo    = (1 - bO) Lp[D 40] + bO Lo[1]                           (the LO path's 2/64 one-pole, about 200 Hz)
// (distances in 40 kHz samples). Four chained near-allpasses (A1-A4o), a delay and a fifth (A5), a damped allpass
// around a comb (Cmb, CmbLp, CmbO), 5480 samples more through a one-pole and back into A1 at c61, with the LO path
// beside it at c57. Outputs, rear OUTPUT 1 (L, the DSP's 0xFF02 latch) and OUTPUT 2 (R, 0xFF01):
//   L = A5o[D 42] + A4o[D 1240] + A4o[D 841] + CmbO[D 440] + CmbO[D 2720] + CmbO[D 4360]
//   R = A5o[D 42] + A4o[D 1240] + A4o[D 80]  + CmbO[D 160] + CmbO[D 3360] + CmbO[D 4760]
// then a kRmxDcHz DC block and kRmxOutGain.
// Conversion: the poles keep the 40 kHz pole's time constant (b48 = b40^kRmxPolePow); the input's 1 ms behind the A/D
// (the RMX's pre-delay tap sits 40 samples back) is part of rmx_predelay's read.
// DECAY: the unit's table rows (kRmxDecayCells, kRmxC53, kRmxC57), placed at a fractional row position and blended
// linearly between the two rows around it. rmx_decay is the RT60 at 1 kHz: the position comes from kRmxKnots (RT60s
// measured on this network at HI -4, LO 0, size 100 %, interpolated in log RT between knots) at rmx_decay / s, since
// every delay, so every row's RT, scales with s. Below the first knot the shortest row stays (at size 200 % the
// shortest RT is about 1.2 s). Other HI and LO settings change the RT as they do on the unit.
// HI (-9..0, continuous between the unit's steps): c0 = c18 (bHi, kRmxHiPole) and c53 (bL, by row and HI); LO (-9..+9):
// c57 (by row and LO), as weak as the unit's. Stability: the loop from Lp back to Lp is (c61 + c57 LO(f) z^-1) / 64 x
// H(f), with |H| <= 1 (near-allpasses and one-poles); every row and every blend keeps |c61 + c57 LO(f)| below 64
// (tests: Rmx.DecayStableAtEveryCorner).
// Grit (rmx_grit): the unit's arithmetic on its 16-bit words. The input through a 12-bit gain-ranging A/D (AdcWord: a
// 12-bit word shifted by 1-4 bits), every node written as a 16-bit word rounded toward minus infinity (Word, the
// multiplier's truncation), the outputs saturated at the word's range. Off (the default), the network is clean
// float. The DC block runs in both: the floor arithmetic's offset needs it, and it leaves the clean mode unchanged
// above 20 Hz.
// Updates: rmx_decay (as a decay rate, 1 / RT), rmx_hi and rmx_lo smooth at the control rate (every
// kReverbControlInterval samples); a tick recomputes the coefficients only when one of them or the SIZE glide changed
// bit for bit, and the coefficients ramp across that tick (at rest they stop stepping). SIZE (kSizeGlideS: at most 5 %
// read speed) and PREDELAY glide per sample; every read distance is its length x the glide's scale plus a trim of up
// to half a sample, easing to put it on a whole sample at the target (reverb.h SizeReads); once both are at rest a tick
// sets it to that sample exactly, so at rest every read is exact (a fractional loop read would low-pass the loop on
// every pass) and reads its word directly, without the interpolation's arithmetic. rmx_space (knob 3) is not a DSP
// parameter: the store turns it into rmx_decay and rmx_size (params.h Links). rmx_grit applies from the next Process
// call. Everything counts samples, so the output does not depend on how the caller splits its blocks. No libDaisy, no
// allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>

#include "../memory.h"
#include "../params.h"
#include "reverb.h"

namespace btdsp {

constexpr float kRmxRateRatio = 1.2f;  // 48 kHz / the RMX's 40 kHz
constexpr float kRmxSizeMin = btparam::kParams[btparam::kRmxSize].min / 100.0f;  // 0.5
constexpr float kRmxSizeMax = btparam::kParams[btparam::kRmxSize].max / 100.0f;  // 2
constexpr float kRmxPolePow = 40.0f / 48.0f;  // b48 = b40^(40/48): the 40 kHz pole's time constant
constexpr float kRmxOutGain = 1.59f;  // wet RMS = input RMS on noise at the defaults
constexpr float kRmxDcHz = 5.0f;
constexpr float kRmxWordMax = 32767.0f / 32768.0f;  // the 16-bit word's largest value

enum RmxLine { kLnInp, kLnA1, kLnA2, kLnA3, kLnA4, kLnA4o, kLnA5, kLnA5o, kLnCmb, kLnCmbLp, kLnCmbO, kLnLp, kLnLo,
               kRmxLines };
// The SIZE-scaled reads: what reads where (comments: reader <- line).
enum RmxRead {
    kRdInp,     // A1 <- Inp
    kRdA1,      // A1 <- A1, A2 <- A1 (+1)
    kRdA2,      // A2 <- A2, A3 <- A2 (+1)
    kRdA3,      // A3 <- A3, A4 <- A3 (+1)
    kRdA4,      // A4 <- A4, A4o <- A4 (+1)
    kRdA4o,     // A5 <- A4o, both outputs
    kRdA4oL,    // L <- A4o
    kRdA4oR,    // R <- A4o
    kRdA5,      // A5 <- A5, A5o <- A5 (+1)
    kRdA5oC,    // Cmb <- A5o
    kRdA5oOut,  // both outputs <- A5o
    kRdCmb,     // CmbLp <- Cmb
    kRdComb,    // Cmb <- CmbLp, CmbO <- CmbLp (+1)
    kRdLp,      // Lp <- CmbO
    kRdFb,      // A1 <- Lp
    kRdLo,      // Lo <- Lp
    kRdOutL0, kRdOutL1, kRdOutL2,  // L <- CmbO
    kRdOutR0, kRdOutR1, kRdOutR2,  // R <- CmbO
    kRmxReads
};
// The reads' 40 kHz distances (the reference's), the
// lines they read, and whether an allpass also reads one sample further.
constexpr int kRmxD40[kRmxReads] = {40, 1583, 664, 192, 77, 1240, 841, 80, 2287, 40, 42,
                                    42, 4927, 5480, 42, 40, 440, 2720, 4360, 160, 3360, 4760};
constexpr RmxLine kRmxReadLine[kRmxReads] = {kLnInp,  kLnA1,   kLnA2,   kLnA3,   kLnA4,   kLnA4o,  kLnA4o, kLnA4o,
                                             kLnA5,   kLnA5o,  kLnA5o,  kLnCmb,  kLnCmbLp, kLnCmbO, kLnLp, kLnLp,
                                             kLnCmbO, kLnCmbO, kLnCmbO, kLnCmbO, kLnCmbO, kLnCmbO};
constexpr bool RmxApTap(int k) {
    return k == kRdA1 || k == kRdA2 || k == kRdA3 || k == kRdA4 || k == kRdA5 || k == kRdComb;
}
// 48 kHz samples at size 100 %.
constexpr float RmxBase(int k) { return float(kRmxD40[k]) * kRmxRateRatio; }

// Line capacities in 48 kHz floats: the longest read at kRmxSizeMax, its allpass tap, the interpolation's second sample
// and margin; Lo is read 1 and 3 back only.
constexpr int RmxCap(int line) {
    if (line == kLnLo) return 6;
    float m = 0.0f;
    for (int k = 0; k < kRmxReads; ++k)
        if (kRmxReadLine[k] == line) m = std::max(m, RmxBase(k) * kRmxSizeMax);
    return int(m) + 5;
}
// Every read lies in Line::Read's [1, cap - 2] for s in [kRmxSizeMin, kRmxSizeMax]: a read is within half a sample
// of its length x s, at rest and gliding, its allpass tap one sample further. So Process reads them unclamped.
constexpr bool RmxReadsInRange() {
    for (int k = 0; k < kRmxReads; ++k) {
        if (RmxBase(k) * kRmxSizeMin - 0.5f < 2.0f) return false;
        if (RmxBase(k) * kRmxSizeMax + 0.5f + (RmxApTap(k) ? 1.0f : 0.0f) > float(RmxCap(kRmxReadLine[k]) - 2))
            return false;
    }
    return RmxCap(kLnLo) - 2 >= 3;
}
static_assert(RmxReadsInRange(), "an RMX read can leave its line");
constexpr size_t kRmxFastFloats = [] {
    size_t n = 0;
    for (int l = 0; l < kRmxLines; ++l) n += size_t(RmxCap(l));
    return n;
}();
// The predelay line: the A/D's 1 ms + max rmx_predelay.
constexpr int kRmxInCap = int((1.0f + btparam::kParams[btparam::kRmxPredelay].max) * 48.0f) + 4;
constexpr size_t kRmxSlowFloats = size_t(kRmxInCap);

// The reference's front-panel tables (integer coefficients, value / 64), by the DECAY rows the RMX keeps (row = the
// lowest DECAY setting, in tenths of a second, with these cells; rows 0, 1, 10, 12 and 91 left out: no or non-monotone
// RT, RT within 1.3 % of row 8's, near-infinite).
constexpr int kRmxRows = 18;
// c5, c6, c10, c13, c17, c26, c30, c32, c37, c38, c42, c45, c61 by kept DECAY row.
enum RmxCell { kC5, kC6, kC10, kC13, kC17, kC26, kC30, kC32, kC37, kC38, kC42, kC45, kC61, kRmxCells };
constexpr int8_t kRmxDecayCells[kRmxRows][kRmxCells] = {
    {4, 8, 4, 5, 8, 8, 5, 8, 8, 8, 5, 5, 3},              // row 2
    {10, 20, 10, 10, 16, 20, 15, 24, 24, 24, 15, 15, 5},  // row 4
    {20, 40, 20, 15, 24, 40, 20, 32, 32, 32, 20, 20, 6},  // row 6
    {20, 40, 28, 20, 32, 56, 30, 32, 32, 48, 20, 20, 8},  // row 8
    {24, 48, 30, 20, 32, 60, 40, 32, 40, 64, 25, 20, 22}, // row 14
    {26, 52, 30, 25, 40, 60, 40, 40, 40, 64, 25, 25, 25}, // row 16
    {28, 56, 30, 25, 40, 60, 40, 40, 48, 64, 30, 25, 28}, // row 17
    {30, 60, 30, 30, 48, 60, 40, 48, 48, 64, 30, 30, 30}, // row 19
    {30, 60, 30, 30, 48, 60, 40, 56, 56, 64, 35, 35, 33}, // row 21
    {30, 60, 32, 35, 56, 64, 40, 56, 56, 64, 35, 35, 36}, // row 26
    {30, 60, 32, 35, 56, 64, 40, 56, 56, 64, 35, 35, 39}, // row 31
    {30, 60, 32, 35, 56, 64, 40, 56, 56, 64, 35, 35, 42}, // row 36 (factory 4.0)
    {30, 60, 32, 35, 56, 64, 40, 56, 64, 64, 40, 35, 44}, // row 41
    {30, 60, 32, 35, 56, 64, 40, 56, 64, 64, 40, 35, 47}, // row 46
    {30, 60, 32, 35, 56, 64, 40, 56, 64, 64, 40, 35, 50}, // row 51
    {32, 64, 32, 40, 64, 64, 40, 64, 64, 64, 40, 40, 54}, // row 61
    {32, 64, 32, 40, 64, 64, 40, 64, 64, 64, 40, 40, 58}, // row 71
    {32, 64, 32, 40, 64, 64, 40, 64, 64, 64, 40, 40, 63}, // row 81
};
// c53 (Lp's pole; c49 = 64 - c53) by kept row x HI -9..0.
constexpr int8_t kRmxC53[kRmxRows][10] = {
    {64, 64, 64, 63, 63, 62, 62, 62, 60, 58}, {64, 63, 63, 63, 62, 61, 60, 60, 58, 54},
    {64, 63, 63, 62, 62, 61, 60, 59, 57, 52}, {63, 63, 63, 62, 61, 60, 58, 58, 55, 49},
    {62, 60, 58, 55, 51, 48, 45, 42, 35, 31}, {61, 59, 58, 53, 49, 46, 43, 39, 33, 15},
    {60, 58, 56, 51, 47, 43, 39, 35, 31, 0},  {59, 57, 55, 50, 45, 41, 37, 33, 31, 0},
    {58, 56, 53, 47, 42, 37, 34, 32, 31, 0},  {58, 55, 52, 45, 39, 34, 32, 31, 15, 0},
    {56, 53, 49, 42, 35, 32, 31, 31, 0, 0},   {55, 50, 47, 38, 33, 31, 31, 15, 0, 0},
    {53, 49, 45, 35, 31, 31, 15, 0, 0, 0},    {51, 46, 41, 33, 31, 15, 0, 0, 0, 0},
    {48, 42, 37, 31, 15, 0, 0, 0, 0, 0},      {42, 35, 32, 15, 0, 0, 0, 0, 0, 0},
    {33, 31, 15, 0, 0, 0, 0, 0, 0, 0},        {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};
// c57 (the LO feedback) by kept row x LO -9..+9.
constexpr int8_t kRmxC57[kRmxRows][19] = {
    {-3, -3, -3, -3, -3, -2, -2, -2, -1, -1, 0, 2, 5, 8, 10, 15, 20, 23, 26},          // row 2
    {-5, -5, -5, -5, -5, -3, -3, -2, -1, -1, 0, 3, 6, 9, 12, 18, 22, 25, 28},          // row 4
    {-6, -6, -6, -6, -6, -4, -3, -2, -1, -1, 0, 3, 7, 10, 13, 18, 23, 26, 29},         // row 6
    {-8, -8, -8, -8, -7, -5, -4, -3, -2, -1, 0, 4, 7, 11, 14, 19, 23, 27, 29},         // row 8
    {-22, -22, -19, -15, -13, -7, -5, -4, -2, -1, 1, 5, 9, 12, 15, 19, 22, 25, 27},    // row 14
    {-24, -24, -20, -16, -14, -7, -5, -4, -2, -1, 1, 5, 9, 12, 15, 18, 21, 23, 25},    // row 16
    {-26, -26, -21, -16, -14, -7, -5, -4, -2, -1, 1, 5, 8, 11, 14, 17, 20, 22, 24},    // row 17
    {-27, -27, -22, -16, -14, -7, -5, -4, -2, -1, 1, 4, 8, 11, 13, 17, 19, 21, 22},    // row 19
    {-29, -29, -23, -17, -14, -7, -5, -3, -2, -1, 1, 4, 8, 10, 12, 16, 18, 19, 21},    // row 21
    {-30, -30, -23, -16, -14, -7, -5, -3, -2, -1, 1, 4, 7, 10, 11, 14, 16, 18, 19},    // row 26
    {-31, -31, -22, -16, -13, -6, -5, -3, -2, -1, 1, 4, 7, 9, 10, 13, 15, 16, 17},     // row 31
    {-31, -31, -22, -15, -12, -6, -4, -3, -2, -1, 1, 3, 6, 8, 9, 12, 13, 14, 15},      // row 36
    {-30, -30, -21, -14, -12, -6, -4, -3, -2, -1, 0, 3, 5, 7, 9, 11, 12, 13, 14},      // row 41
    {-29, -29, -19, -13, -11, -5, -4, -3, -1, -1, 0, 2, 5, 6, 7, 9, 10, 11, 12},       // row 46
    {-27, -27, -17, -11, -9, -4, -3, -2, -1, -1, 0, 2, 4, 5, 6, 7, 8, 9, 10},          // row 51
    {-22, -22, -14, -9, -7, -3, -3, -2, -1, -1, 0, 1, 3, 4, 4, 5, 6, 6, 7},            // row 61
    {-15, -15, -9, -6, -5, -2, -2, -1, -1, -1, 0, 1, 1, 2, 2, 3, 3, 4, 4},             // row 71
    {-3, -3, -2, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0},               // row 81
};
// c0 = c18 (CmbLp's and Inp's poles) by HI -9..0.
constexpr int8_t kRmxHiPole[10] = {44, 42, 40, 36, 32, 28, 24, 16, 6, 0};
constexpr int8_t kRmxLoPole = 62;  // Lo's pole (c50; c46 = 2 its input)

struct RmxKnot {
    float pos, rt;  // row position (fractional: a blend of the two rows), measured RT60 (s) at size 100 %, HI -4, LO 0
};
constexpr RmxKnot kRmxKnots[] = {
    {0, 0.611f},       {1, 0.670f},        {2, 0.742f},           {3, 0.891f},     {4, 1.047f},      {5, 1.280f},
    {6, 1.397f},       {6.5f, 1.547f},     {7, 1.758f},           {8, 2.107f},     {8.5f, 2.411f},   {9, 2.787f},
    {10, 2.984f},      {11, 3.284f},       {12, 3.800f},          {13, 4.368f},    {14, 4.995f},     {14.25f, 5.916f},
    {14.5f, 7.281f},   {14.75f, 9.750f},   {14.875f, 12.035f},    {14.9375f, 13.749f}, {15, 16.48f}, {15.5f, 20.13f},
    {16, 25.78f},      {16.25f, 31.27f},   {16.5f, 40.56f},       {16.75f, 58.01f}, {16.875f, 74.79f}, {17, 105.7f},
};
constexpr int kRmxKnotCount = int(std::size(kRmxKnots));

class Rmx final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        fs_ = sampleRate;
        float* f = pool.fast;
        for (int l = 0; l < kRmxLines; ++l) Carve(f, ln_[l], RmxCap(l));
        float* s = pool.slow;
        Carve(s, in_, kRmxInCap);
        gc_.Init(fs_);
        aDc_ = OnePoleCoef(kRmxDcHz, fs_);
        bO_ = std::pow(float(kRmxLoPole) / 64.0f, kRmxPolePow);
        Params::ForEachDefault([this](uint8_t id, float v) { SetParam(id, v); });
        Reset();
        Snap();
    }

    void Reset() override {
        dcL_ = dcR_ = OnePole{};
        ctl_ = 1;
    }

    void SetParam(uint8_t id, float v) override {
        using namespace btparam;
        if (!Params::Owns(id)) return;
        p_.Set(id, v);
        if (id == kRmxSize) {
            sizeT_ = v / 100.0f;
            reads_.Retarget(size_.Value(), sizeT_, [](int k) { return RmxBase(k); });
        } else if (id == kRmxPredelay) {
            preT_ = std::clamp((1.0f + v) * fs_ / 1000.0f, 1.0f, float(kRmxInCap - 2));
        } else if (id == kRmxGrit) {
            grit_ = v > 0.5f;
        }
    }

    void Snap() override {
        p_.Snap(fs_, [](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        size_.Snap(sizeT_);
        Settle();
        pre_.Snap(preT_);
        for (float& v : key_) v = __builtin_nanf("");  // recompute everything
        Update();
        for (int j = 0; j < kKCount; ++j) {
            k_[j].Snap();
            kv_[j] = k_[j].v;
        }
        moving_ = false;
    }

    BT_ITCM_REVERB(rmx) void Process(const float* in, float* outL, float* outR, size_t n) override {
        if (grit_) Run<true>(in, outL, outR, n);
        else Run<false>(in, outL, outR, n);
    }

    // For the tests: every SIZE-scaled read, where Process would read it now, lies in its line.
    bool ReadsInRange() const {
        const float s = Clamp(size_.Value(), kRmxSizeMin, kRmxSizeMax);
        for (int k = 0; k < kRmxReads; ++k) {
            const float d = reads_.gliding ? reads_.Dist(k, s) : float(rest_[k]);
            const Line& l = ln_[kRmxReadLine[k]];
            if (!InLine(l, d) || (RmxApTap(k) && !InLine(l, d + 1.0f))) return false;
        }
        return true;
    }

private:
    using Params = AlgoParams<btparam::kRmxDecay, btparam::kRmxGrit>;
    static constexpr uint8_t kFirst = Params::kFirst;
    // The ramped coefficients: the cells' gains (kRmxCells order), then c57, the HI pole (c0 = c18) and Lp's (c53).
    enum { kKLo = kRmxCells, kKHi, kKLp, kKCount };

    // Read k at the SIZE glide's scale s (its allpass tap one sample further: ap); at rest on its whole
    // sample, exactly as the interpolated read there.
    template <int K, int Ap = 0> [[gnu::always_inline]] inline float Rd(float s) const {
        const Line& l = ln_[kRmxReadLine[K]];
        if (!reads_.gliding) return l.ReadAt(rest_[K] + Ap);
        return l.Read(reads_.Dist(K, s) + float(Ap));
    }

    // SIZE at rest: every read on its whole sample at the current s.
    BT_ITCM_REVERB(rmx) void Settle() {
        reads_.Settle(size_.Value(), [](int k) { return RmxBase(k); });
        for (int k = 0; k < kRmxReads; ++k) rest_[k] = int(reads_.d0[k]);
    }

    // The unit's 12-bit gain-ranging A/D on a 16-bit word: the smallest shift (1-4) that fits the word in 12 bits,
    // integer compares only. The word is rounded to nearest even (1.5 x 2^23 added: the float's mantissa holds the
    // integer, exact for |v| <= 32768 < 2^22), as lrintf would, with no libm call.
    static BT_ITCM_REVERB(rmx) float AdcWord(float x) {
        const int32_t v = Bits(Clamp(x, -1.0f, kRmxWordMax) * 32768.0f + 12582912.0f) - 0x4B400000;
        const int32_t a = v ^ (v >> 31);  // |v|, minus 1 for negatives: v >> e fits 12 bits while a < 2^(11 + e)
        const int e = 1 + (a >= 4096) + (a >= 8192) + (a >= 16384);
        return float((v >> e) * (int32_t(1) << e)) * (1.0f / 32768.0f);
    }
    // A node written as a 16-bit word, rounded toward minus infinity (zero stays zero).
    static BT_ITCM_REVERB(rmx) float Word(float v) {
        return Clamp(std::floor(v * 32768.0f), -32768.0f, 32767.0f) * (1.0f / 32768.0f);
    }
    template <bool kGrit> [[gnu::always_inline]] static inline float Store(float v) {
        if constexpr (kGrit) return Word(v);
        else return Flush(v);
    }

    template <bool kGrit> [[gnu::always_inline]] inline void Run(const float* in, float* outL, float* outR, size_t n) {
        constexpr float sizeRate = kSizeGlideMaxRate / RmxBase(kRdLp);
        for (size_t i = 0; i < n; ++i) {
            if (--ctl_ == 0) {
                ctl_ = kReverbControlInterval;
                Tick();
            }
            // 1. Glides and the coefficient ramps.
            const float s = Clamp(size_.Process(sizeT_, gc_.aSize, gc_.b, sizeRate, 1e-7f), kRmxSizeMin, kRmxSizeMax);
            const float pd = Max(1.0f, pre_.Process(preT_, gc_.a, gc_.b, kGlideMaxRate, 1e-3f));
            if (moving_)  // kv_ holds the ramps' values: at rest nothing is stepped
                for (int j = 0; j < kKCount; ++j) kv_[j] = k_[j].Step();
            const float* const c = kv_;
            const float bHi = c[kKHi], bL = c[kKLp];

            // 2. Input.
            float x = in[i];
            if constexpr (kGrit) x = AdcWord(x);

            // 3. Every read before any write.
            const float xin = Tap(in_, pd, 1.0f);
            const float inp1 = ln_[kLnInp].ReadAt(1), inpD = Rd<kRdInp>(s);
            const float a1_1 = ln_[kLnA1].ReadAt(1), a1D = Rd<kRdA1>(s), a1D1 = Rd<kRdA1, 1>(s);
            const float a2_1 = ln_[kLnA2].ReadAt(1), a2D = Rd<kRdA2>(s), a2D1 = Rd<kRdA2, 1>(s);
            const float a3_1 = ln_[kLnA3].ReadAt(1), a3D = Rd<kRdA3>(s), a3D1 = Rd<kRdA3, 1>(s);
            const float a4_1 = ln_[kLnA4].ReadAt(1), a4D = Rd<kRdA4>(s), a4D1 = Rd<kRdA4, 1>(s);
            const float a4oD = Rd<kRdA4o>(s);
            const float a5_1 = ln_[kLnA5].ReadAt(1), a5D = Rd<kRdA5>(s), a5D1 = Rd<kRdA5, 1>(s);
            const float a5oC = Rd<kRdA5oC>(s);
            const float cmb1 = ln_[kLnCmb].ReadAt(1), cmbD = Rd<kRdCmb>(s);
            const float clp1 = ln_[kLnCmbLp].ReadAt(1), combD = Rd<kRdComb>(s), combD1 = Rd<kRdComb, 1>(s);
            const float cmboD = Rd<kRdLp>(s);
            const float lp1 = ln_[kLnLp].ReadAt(1), fbD = Rd<kRdFb>(s), loD = Rd<kRdLo>(s);
            const float lo1 = ln_[kLnLo].ReadAt(1), lo3 = ln_[kLnLo].ReadAt(3);

            // 4. The nodes.
            const float vInp = xin + bHi * (inp1 - xin);
            const float vA1 = 0.5f * inpD + c[kC5] * a1D + c[kC61] * fbD + c[kKLo] * lo3;
            const float vA2 = -0.5f * a1_1 + c[kC6] * a1D1 + c[kC10] * a2D;
            const float vA3 = -0.5f * a2_1 + c[kC26] * a2D1 + c[kC30] * a3D;
            const float vA4 = -0.625f * a3_1 + c[kC38] * a3D1 + c[kC42] * a4D;
            const float vA4o = -0.625f * a4_1 + c[kC37] * a4D1;
            const float vA5 = a4oD + c[kC45] * a5D;
            const float vA5o = -0.625f * a5_1 + c[kC32] * a5D1;
            const float vCmb = a5oC + c[kC13] * combD;
            const float vCmbLp = cmbD + bHi * (clp1 - cmbD);
            const float vCmbO = -0.625f * cmb1 + c[kC17] * combD1;
            const float vLp = cmboD + bL * (lp1 - cmboD);
            const float vLo = loD + bO_ * (lo1 - loD);

            // 5. The outputs (read before the writes too).
            const float common = Rd<kRdA5oOut>(s) + a4oD;
            float yL = common + Rd<kRdA4oL>(s) + Rd<kRdOutL0>(s) + Rd<kRdOutL1>(s) + Rd<kRdOutL2>(s);
            float yR = common + Rd<kRdA4oR>(s) + Rd<kRdOutR0>(s) + Rd<kRdOutR1>(s) + Rd<kRdOutR2>(s);

            // 6. Writes.
            in_.Write(x);
            ln_[kLnInp].Write(Store<kGrit>(vInp));
            ln_[kLnA1].Write(Store<kGrit>(vA1));
            ln_[kLnA2].Write(Store<kGrit>(vA2));
            ln_[kLnA3].Write(Store<kGrit>(vA3));
            ln_[kLnA4].Write(Store<kGrit>(vA4));
            ln_[kLnA4o].Write(Store<kGrit>(vA4o));
            ln_[kLnA5].Write(Store<kGrit>(vA5));
            ln_[kLnA5o].Write(Store<kGrit>(vA5o));
            ln_[kLnCmb].Write(Store<kGrit>(vCmb));
            ln_[kLnCmbLp].Write(Store<kGrit>(vCmbLp));
            ln_[kLnCmbO].Write(Store<kGrit>(vCmbO));
            ln_[kLnLp].Write(Store<kGrit>(vLp));
            ln_[kLnLo].Write(Store<kGrit>(vLo));

            // 7. The output latch (saturating with grit), the DC block, the gain.
            if constexpr (kGrit) {
                yL = Clamp(yL, -1.0f, kRmxWordMax);
                yR = Clamp(yR, -1.0f, kRmxWordMax);
            }
            outL[i] = kRmxOutGain * (yL - dcL_.Process(yL, aDc_));
            outR[i] = kRmxOutGain * (yR - dcR_.Process(yR, aDc_));
        }
    }

    // What smoother i (a table smoothMs: rmx_decay, rmx_hi, rmx_lo) chases: rmx_decay as a decay rate (1 / RT, so a
    // jump from the shortest RT does not lengthen most of the way in one tick), the rest in their units.
    BT_ITCM_REVERB(rmx) float Target(int i) const { return i == btparam::kRmxDecay - kFirst ? 1.0f / p_.At(i) : p_.At(i); }

    BT_ITCM_REVERB(rmx) void Tick() {
        p_.Tick([](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        if (reads_.Tick(size_, sizeT_)) Settle();
        Update();
    }

    // The row position (0 .. kRmxRows - 1, fractional) whose RT60 at size 100 % is rt (kRmxKnots, log RT between
    // knots).
    static BT_ITCM_REVERB(rmx) float RowPosition(float rt) {
        if (!(rt > kRmxKnots[0].rt)) return kRmxKnots[0].pos;
        for (int j = 0; j + 1 < kRmxKnotCount; ++j) {
            const RmxKnot a = kRmxKnots[j], b = kRmxKnots[j + 1];
            if (rt < b.rt) return a.pos + (b.pos - a.pos) * std::log(rt / a.rt) / std::log(b.rt / a.rt);
        }
        return kRmxKnots[kRmxKnotCount - 1].pos;
    }

    // The coefficients from the smoothed values and the current SIZE; recomputed only when one of them changed.
    BT_ITCM_REVERB(rmx) void Update() {
        using namespace btparam;
        const float rate = p_.Smoothed(kRmxDecay), hi = p_.Smoothed(kRmxHi), lo = p_.Smoothed(kRmxLo);
        const float s = Clamp(size_.Value(), kRmxSizeMin, kRmxSizeMax);
        if (!Changed({rate, hi, lo, s}, key_)) {
            // The last tick's ramps have run their kReverbControlInterval steps: at rest, they stop stepping.
            if (moving_) {
                for (int j = 0; j < kKCount; ++j) {
                    k_[j].Snap();
                    kv_[j] = k_[j].v;
                }
                moving_ = false;
            }
            return;
        }
        moving_ = true;
        // Delays scale with s, so a row's RT does too.
        const float pos = RowPosition(1.0f / (rate * s));
        const int k0 = std::min(int(pos), kRmxRows - 2);
        const float f = pos - float(k0);
        for (int j = 0; j < kRmxCells; ++j) {
            const float a = float(kRmxDecayCells[k0][j]), b = float(kRmxDecayCells[k0 + 1][j]);
            k_[j].Set((a + f * (b - a)) * (1.0f / 64.0f));
        }
        const float hp = Clamp(hi + 9.0f, 0.0f, 9.0f), lp = Clamp(lo + 9.0f, 0.0f, 18.0f);
        const int h0 = std::min(int(hp), 8), l0 = std::min(int(lp), 17);
        const float fh = hp - float(h0), fl = lp - float(l0);
        const float c53 = Bilerp(kRmxC53[k0], kRmxC53[k0 + 1], f, h0, fh);
        const float c57 = Bilerp(kRmxC57[k0], kRmxC57[k0 + 1], f, l0, fl);
        const float c0 = float(kRmxHiPole[h0]) + fh * float(kRmxHiPole[h0 + 1] - kRmxHiPole[h0]);
        k_[kKLo].Set(c57 * (1.0f / 64.0f));
        k_[kKHi].Set(Pole(c0));
        k_[kKLp].Set(Pole(c53));
    }
    // Rows r0 and r1 blended by f, each between columns i and i + 1 by fi.
    static BT_ITCM_REVERB(rmx) float Bilerp(const int8_t* r0, const int8_t* r1, float f, int i, float fi) {
        const float a = float(r0[i]) + fi * float(r0[i + 1] - r0[i]);
        const float b = float(r1[i]) + fi * float(r1[i + 1] - r1[i]);
        return a + f * (b - a);
    }
    // A 40 kHz one-pole's pole c / 64 at 48 kHz (0 stays 0: flat).
    static BT_ITCM_REVERB(rmx) float Pole(float c) { return std::pow(c * (1.0f / 64.0f), kRmxPolePow); }

    float fs_ = 0.0f;  // Init
    Line ln_[kRmxLines], in_;
    // Parameters: table values and smoothers, glides and their targets.
    Params p_;  // smoothers only for the Smooths() ids; rmx_decay as 1 / RT
    float sizeT_ = 1.0f, preT_ = 48.0f;  // glides: scale, samples
    Glide size_, pre_;
    GlideCoefs gc_;
    bool grit_ = false;
    SizeReads<kRmxReads> reads_;  // read distances following the SIZE glide
    int rest_[kRmxReads] = {};    // reads_'s distances at rest (Settle), whole samples
    int ctl_ = 1;
    // Coefficients (Update), ramped across the tick; the inputs they were computed from (1 / RT, HI, LO, s).
    ReverbTickRamp k_[kKCount];
    float kv_[kKCount] = {};  // k_'s values: what the nodes read
    bool moving_ = false;     // a ramp is between its value and its target
    float key_[4] = {};
    float aDc_ = 0.0f, bO_ = 0.0f;
    // State.
    OnePole dcL_, dcR_;
};

}  // namespace btdsp
