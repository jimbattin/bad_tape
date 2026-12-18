// Massive (reverb_algo 1, factory SW3 middle, while reverb_mid is 2): after a reference unit's ROM preset of four
// units in parallel, summed: A Hall Reverb, B Large Plate, C Large Room Rev and D Small Room Rev. Each unit's
// microcode (86 steps a sample at 35 720.93 Hz, 48 kHz x 32/43) is decompiled into float statements, the pipeline
// resolved; its coefficients are the GPR values the reference's OS writes for the preset, and its parameter laws were
// read from the OS's GPR writes over a sweep of every value. Each
// unit's Run* is its listing statement for statement: tN the listing's temporaries, gXX its registers (MassiveRegs*,
// read as the previous sample's values and assigned at the end), kXX its coefficients (raw Q23 / 2^23), L<n>[k] a read
// k source frames back on line n (Rd), L<n> <- v a write (Wr), TAPI the modulated read (RdI).
//
// Rate: the units run at kMassiveRate, 24 kHz, inside a half-band decimator and interpolator of their own
// (HalfRateReverb, within the engine's: Massive holds MassiveNet), so the four networks cost half what they would at
// the reverbs' 48 kHz. kMassiveRatio = kMassiveRate / the reference's rate (r = 43/64): a read k frames back reads
// MassiveS(k) samples back (rounded, at least 1). Allpass, feedback and mixing gains are kept; every one-pole
// y = a x + b y[-1] (the decay and input-bandwidth pairs below, and the fixed LF pairs) becomes b' = b^(1/r),
// a' = a (1 - b') / (1 - b): its time constant and DC gain. The LFO's increment k6A becomes k6A / r. A modulated tap
// TAPI(L, c + E g) reads (c + E g) r samples back, linear between the two samples around it, as the reference does (an
// integer/fraction split, two reads).
// Lines: every unit's lines share one ring of 16-bit words (MassiveWord), as the reference's DRAM: one write index (base_)
// that steps down a sample at a time, as DBASE does; line l's write lands at base_ + MassiveOff(l), a read k frames
// back at base_ + MassiveOff(l) + MassiveS(k). A write rounds to the nearest word and saturates at the word's range.
// Coefficients that are another's negative (k72 = -k71, k70 = -k6F, ...) are written as subtractions of it: the same
// result bit for bit, half the constants.
// The input: one float line (in_), each unit's predelay tap (PRE) (2 + 35.5 ms) r samples back, its own glide.
//
// Laws (verified against every dumped GPR value; indices are floats, so the macros are continuous). The macros offset
// every unit's stored value (kMassiveUnits) in the reference's front-panel steps (ms for predelay), clamped to its range:
//   decay idx (0-127):       k6E = idx / 128; A, C, D also k6F = clamp(idx, 12, 64) / 128 (the diffusers, k70 = -k6F)
//                            and k5B = clamp(LF, -idx, 127 - idx) / 128 (LF the stored LF decay); B: k6E alone
//   HF damping h (0-127):    (k6C, k6D) = ((127 - h) / 128, h / 128), rate-converted
//   HF bandwidth b (2-127):  (k73, k74) = (b / 128, (127 - b) / 128), rate-converted (B: its output filter)
//   predelay (ms):           the tap (2 + 35.5 ms) r samples back (A 0-450, B 0-430, C 0-450, D 0-450 ms)
//   detune (A, C, D):        the excursion E = clamp(E_stored + massive_detune / 2, 0, 63.5) frames (E_stored the
//                            reference's floor(Depth / 2)); the LFO rate stays the preset's
//   level (dB, -40 = off):   each unit's share of the sum, kMassiveOutGain x sum of gain x (k7C kA4, k7C kA5) x the
//                            unit's output registers
// Every other unit parameter (diffusion, definition, early reflections, sends and position, LF decay, detune rate, the
// Plate's early-reflection levels, Mix) stays at the preset's value, baked into the listings' constants.
//
// Deviations from the reference, each with a minimal audible difference:
// - The networks run at 24 kHz, not the reference's 35.7 kHz: the wet stops at about 11 kHz (the reference's at about 16 kHz,
//   where its own HF bandwidth filters and damping already leave little of a guitar's tail), and every delay rounds to a
//   whole 24 kHz sample.
// - Only each unit's wet: the reference's output also carries unit C's dry (its Mix 23/127); knob 2 supplies the dry here.
// - Mono: the input is mono and the wet is folded to mono (Massive's own HalfRateReverb, so both outputs carry the
//   fold), so each unit's two input lines (A's L75 and L27, C's and D's L37 and L11) and their bandwidth registers are
//   one; A, B and C each delayed the input in a line of their own, and one shared line (in_) gives identical taps.
// - B and D emit R one frame after L on the reference (the END multiply); both channels here use the same sample.
// - The reference truncates a word toward minus infinity; rounding to the nearest removes its -1/2 LSB bias.
// - The predelay tap drops the reference's floor (1 + floor(35.5 ms) frames after a one-frame input register).
// - Float arithmetic does not saturate at +-1 between line writes (the reference's 24-bit ALU does), so overload behaves
//   differently.
// Updates: massive_decay, massive_hf_damping, massive_hf_bandwidth and the levels smooth at the control rate (every
// kReverbControlInterval samples); a tick recomputes the coefficients only when one of them changed bit for bit, and
// they ramp across the tick. Predelay and the excursion glide per sample (kGlideMaxRate: a read speed change of at most
// 0.25). massive_space (knob 3) is not a DSP parameter: the store turns it into massive_decay (params.h Links).
// Everything counts samples, so the output does not depend on how the caller splits its blocks. No libDaisy, no
// allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "../memory.h"
#include "../params.h"
#include "halfband.h"
#include "reverb.h"

namespace btdsp {

constexpr double kMassiveSourceRate = 48000.0 * 32.0 / 43.0;  // the source's sample rate, 35 720.93 Hz
constexpr float kMassiveRate = kReverbRate * 0.5f;    // the rate the four units run at (24 kHz)
// Samples at kMassiveRate per source frame (43/64), exact in float.
constexpr float kMassiveRatio = float(double(kMassiveRate) / kMassiveSourceRate);
constexpr float kMassiveOutGain = 3.80f;  // wet RMS = input RMS on noise at the defaults

// A read k source frames back, in samples (rounded, at least 1).
constexpr int MassiveS(int frames) { return std::max(1, int(float(frames) * kMassiveRatio + 0.5f)); }

// The four units' lines in write order, as the listings name them (kMv<unit><line>).
enum MassiveLine : uint8_t {
    kMvA5, kMvA6, kMvA10, kMvA11, kMvA13, kMvA14, kMvA15, kMvA22, kMvA24, kMvA26, kMvA27, kMvA33, kMvA35, kMvA37,
    kMvA38, kMvA61, kMvA62, kMvA63, kMvA70, kMvA72, kMvA74,
    kMvB3, kMvB5, kMvB6, kMvB9, kMvB11, kMvB12, kMvB15, kMvB18, kMvB19, kMvB21, kMvB23, kMvB25, kMvB26, kMvB29,
    kMvB31, kMvB32, kMvB54, kMvB75,
    kMvC5, kMvC6, kMvC8, kMvC10, kMvC11, kMvC16, kMvC17, kMvC20, kMvC25, kMvC29, kMvC30, kMvC31, kMvC34, kMvC36,
    kMvC67, kMvC68, kMvC71, kMvC76, kMvC77, kMvC78,
    kMvD5, kMvD6, kMvD8, kMvD10, kMvD11, kMvD16, kMvD17, kMvD19, kMvD21, kMvD22, kMvD29, kMvD31, kMvD34, kMvD36,
    kMvD66, kMvD67, kMvD69, kMvD71, kMvD72, kMvD78,
    kMassiveLines
};
// Each line's longest read in source frames (a modulated line's: its centre + 64, the excursion's 63.5 and the
// interpolation's second sample).
constexpr int kMassiveLineFrames[kMassiveLines] = {
    16, 1512, 1574, 860, 500, 2032, 540, 205, 329, 1461, 4261, 1572, 1436, 1256, 988, 344, 1944, 780, 239, 392,  // A
    1045,
    42, 141, 378, 2179, 671, 4452, 1399, 3719, 2344, 2047, 34, 106, 276, 2179, 907, 4953, 2655, 2425,  // B
    788, 718, 629, 494, 533, 632, 971, 390, 239, 394, 26, 756, 430, 859, 223, 1015, 270, 205, 329, 505,  // C
    788, 718, 388, 494, 391, 632, 599, 390, 239, 394, 26, 756, 430, 530, 223, 626, 270, 205, 329, 505,  // D
};
// A line's words: its longest read, the write slot and margin.
constexpr int MassiveCap(int l) { return MassiveS(kMassiveLineFrames[l]) + 2; }
constexpr int MassiveOff(int l) {
    int o = 0;
    for (int i = 0; i < l; ++i) o += MassiveCap(i);
    return o;
}
// The ring: 2^16 words, so an index wraps as a uint16_t (no compare); the lines take 49 563 of them.
constexpr int kMassiveRingWords = 1 << 16;
static_assert(MassiveOff(kMassiveLines) <= kMassiveRingWords, "Massive's lines overflow the 16-bit ring");
constexpr size_t kMassiveFastFloats = size_t(kMassiveRingWords) / 2;
// The input line: the longest predelay tap, (2 + 35.5 x 450 ms) r samples, and margin.
constexpr int kMassiveInCap = int((2.0f + 35.5f * 450.0f) * kMassiveRatio) + 4;
constexpr size_t kMassiveSlowFloats = size_t(kMassiveInCap);

// One ring word (the reference's 16-bit DRAM), laid over the pool's floats.
typedef int16_t __attribute__((may_alias)) MassiveWord;

// The ring as one sample sees it: its words and the write index. Passed by value, so the compiler keeps both in
// registers across the word stores (a MassiveWord store may alias any object in memory, a member included).
struct MassiveRing {
    MassiveWord* w;
    int base;
    [[gnu::always_inline]] static inline uint16_t Wrap(int i) { return uint16_t(i); }
    // Line L read K source frames back.
    template <MassiveLine L, int K> [[gnu::always_inline]] inline float Rd() const {
        constexpr int o = MassiveOff(L) + MassiveS(K);
        return float(w[Wrap(base + o)]) * (1.0f / 32768.0f);
    }
    // Line L read d samples back (d >= 1), linear between the two samples around it.
    template <MassiveLine L> [[gnu::always_inline]] inline float RdI(float d) const {
        const int di = int(d);
        const float f = d - float(di);
        const int j = base + MassiveOff(L) + di;
        const float a = float(w[Wrap(j)]), b = float(w[Wrap(j + 1)]);
        return (a + f * (b - a)) * (1.0f / 32768.0f);
    }
    // Line L's write: clamped to the word's range, rounded to the nearest word (1.5 x 2^23 added: the float's low 16
    // bits are the word).
    template <MassiveLine L> [[gnu::always_inline]] inline void Wr(float v) const {
        const float x = Clamp(v, -1.0f, 32767.0f / 32768.0f) * 32768.0f + 12582912.0f;
        w[Wrap(base + MassiveOff(L))] = MassiveWord(Bits(x));
    }
};

// A unit's stored settings in the preset: Decay, LF Decay, HF Damping, HF Bandwidth (front-panel steps), Predelay
// and its range's top (ms), the detune excursion (frames, floor(Depth / 2); B has none).
struct MassiveUnit {
    float decay, lfDecay, damping, bandwidth, predelay, predelayMax, excursion;
};
constexpr MassiveUnit kMassiveUnits[4] = {
    {83, -4, 40, 112, 139, 450, 24},  // A Hall Reverb
    {97, 0, 35, 48, 48, 430, 0},      // B Large Plate
    {26, 3, 57, 95, 24, 450, 10},     // C Large Room Rev
    {29, -7, 94, 82, 0, 450, 9},      // D Small Room Rev
};
// Each unit's wet gains before its level: k7C kA4 (L) and k7C kA5 (R).
constexpr float kMassiveUnitOut[4][2] = {
    {1671168.0f / 8388608.0f * (8388607.0f / 8388608.0f),  // A
     1671168.0f / 8388608.0f * (8388607.0f / 8388608.0f)},
    {2654208.0f / 8388608.0f * (8192000.0f / 8388608.0f),  // B
     2654208.0f / 8388608.0f * (8388352.0f / 8388608.0f)},
    {245760.0f / 8388608.0f * (8388607.0f / 8388608.0f),  // C
     245760.0f / 8388608.0f * (8388607.0f / 8388608.0f)},
    {3735552.0f / 8388608.0f * (8388607.0f / 8388608.0f),  // D
     3735552.0f / 8388608.0f * (8388607.0f / 8388608.0f)},
};

// Unit A's registers (Hall Reverb), named as in its listing.
struct MassiveRegsA {
    float g07 = 0.0f, g10 = 0.0f, g28 = 0.0f, g4C = 0.0f, g4D = 0.0f, g4E = 0.0f, g58 = 0.0f, g59 = 0.0f, g5A = 0.0f,
          g5C = 0.0f, g5D = 0.0f;
};
// Unit B's registers (Large Plate), named as in its listing.
struct MassiveRegsB {
    float g5F = 0.0f, g61 = 0.0f, g62 = 0.0f, g63 = 0.0f, g64 = 0.0f;
};
// Unit C's registers (Large Room Rev), named as in its listing.
struct MassiveRegsC {
    float g0C = 0.0f, g0E = 0.0f, g2A = 0.0f, g30 = 0.0f, g41 = 0.0f, g48 = 0.0f, g59 = 0.0f, g5A = 0.0f, g5C = 0.0f,
          g5D = 0.0f, g5E = 0.0f, g5F = 0.0f, g60 = 0.0f, g62 = 0.0f, g63 = 0.0f;
};
// Unit D's registers (Small Room Rev), named as in its listing.
struct MassiveRegsD {
    float g0C = 0.0f, g0E = 0.0f, g40 = 0.0f, g41 = 0.0f, g4C = 0.0f, g56 = 0.0f, g5C = 0.0f, g5D = 0.0f, g5E = 0.0f,
          g5F = 0.0f, g60 = 0.0f, g61 = 0.0f, g62 = 0.0f, g64 = 0.0f, g65 = 0.0f;
};

// The four units at kMassiveRate (Massive runs it inside its half-band pair).
class MassiveNet final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        fs_ = sampleRate;
        ring_ = reinterpret_cast<MassiveWord*>(pool.fast);
        float* s = pool.slow;
        Carve(s, in_, kMassiveInCap);
        gc_.Init(fs_);
        // The fixed LF pairs (A k22/k1F, C k27/k26, D k28/k27: 0.125 / 0.875) and the LFOs' increments (A, C, D).
        for (Pole& p : lf_) p = Convert(0.125f, 0.875f);
        constexpr float kRate[3] = {808.0f, 244.0f, 97.0f};
        for (int j = 0; j < 3; ++j) k6A_[j] = kRate[j] / 8388608.0f / kMassiveRatio;
        Params::ForEachDefault([this](uint8_t id, float v) { SetParam(id, v); });
        Reset();
        Snap();
    }

    void Reset() override {
        a_ = MassiveRegsA{};
        b_ = MassiveRegsB{};
        c_ = MassiveRegsC{};
        d_ = MassiveRegsD{};
        a_.g07 = c_.g0C = d_.g0C = 1.0f;  // the LFOs at (1, 0)
        base_ = 0;
        ctl_ = 1;
    }

    void SetParam(uint8_t id, float v) override {
        using namespace btparam;
        if (!Params::Owns(id)) return;
        p_.Set(id, v);
        if (id == kMassivePredelay) {
            for (int u = 0; u < 4; ++u) {
                const MassiveUnit& m = kMassiveUnits[u];
                preT_[u] = (2.0f + 35.5f * std::clamp(m.predelay + v, 0.0f, m.predelayMax)) * kMassiveRatio;
            }
        } else if (id == kMassiveDetune) {
            for (int j = 0; j < 3; ++j)
                evT_[j] = std::clamp(kMassiveUnits[kModUnit[j]].excursion + 0.5f * v, 0.0f, 63.5f) * kMassiveRatio;
        }
    }

    void Snap() override {
        p_.Snap(fs_, [](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        for (int u = 0; u < 4; ++u) pre_[u].Snap(preT_[u]);
        for (int j = 0; j < 3; ++j) ev_[j].Snap(evT_[j]);
        for (float& v : key_) v = __builtin_nanf("");  // recompute everything
        for (float& v : poleKey_) v = __builtin_nanf("");
        for (float& v : levelKey_) v = __builtin_nanf("");
        Update();
        for (int j = 0; j < kKCount; ++j) {
            k_[j].Snap();
            kv_[j] = k_[j].v;
        }
        moving_ = false;
    }

    BT_ITCM_REVERB(massive) void Process(const float* in, float* outL, float* outR, size_t n) override {
        MassiveWord* const words = ring_;
        int base = base_;
        for (size_t i = 0; i < n; ++i) {
            if (--ctl_ == 0) {
                ctl_ = kReverbControlInterval;
                Tick();
            }
            // 1. The coefficient ramps (kv_ holds their values: at rest nothing is copied), the predelay taps and the
            // excursions.
            if (moving_)
                for (int j = 0; j < kKCount; ++j) kv_[j] = k_[j].Step();
            const float* const c = kv_;
            float pre[4];
            for (int u = 0; u < 4; ++u)
                pre[u] = Tap(in_, pre_[u].Process(preT_[u], gc_.a, gc_.b, kGlideMaxRate, 1e-3f), 1.0f);
            float ev[3];
            for (int j = 0; j < 3; ++j) ev[j] = ev_[j].Process(evT_[j], gc_.a, gc_.b, kGlideMaxRate, 1e-4f);
            // 2. The outputs, from the registers at the start of the sample.
            const float gA = c[kKGain], gB = c[kKGain + 1], gC = c[kKGain + 2], gD = c[kKGain + 3];
            const float yL = gA * kMassiveUnitOut[0][0] * a_.g4C + gB * kMassiveUnitOut[1][0] * b_.g63 +
                             gC * kMassiveUnitOut[2][0] * c_.g5C + gD * kMassiveUnitOut[3][0] * d_.g5E;
            const float yR = gA * kMassiveUnitOut[0][1] * a_.g4D + gB * kMassiveUnitOut[1][1] * b_.g64 +
                             gC * kMassiveUnitOut[2][1] * c_.g5D + gD * kMassiveUnitOut[3][1] * d_.g5F;
            // 3. The four units (every read at least a sample old, every write at this sample's slot: their order
            // inside the sample does not matter), then the input and the ring's next slot.
            const MassiveRing r{words, base};
            RunA(r, c + kKA, pre[0], ev[0]);
            RunB(r, c + kKB, pre[1]);
            RunC(r, c + kKC, pre[2], ev[1]);
            RunD(r, c + kKD, pre[3], ev[2]);
            in_.Write(in[i]);
            base = (base - 1) & (kMassiveRingWords - 1);
            outL[i] = kMassiveOutGain * yL;
            outR[i] = kMassiveOutGain * yR;
        }
        base_ = base;
    }

private:
    using Params = AlgoParams<btparam::kMassiveDecay, btparam::kMassiveLevelD>;
    static constexpr uint8_t kFirst = Params::kFirst;
    static constexpr int kModUnit[3] = {0, 2, 3};  // the units with an LFO: A, C, D
    // A unit's ramped coefficients (B has the first five), then the four levels.
    enum { kO6E, kO6C, kO6D, kO73, kO74, kO6F, kO5B };
    enum { kKA = 0, kKB = 7, kKC = 12, kKD = 19, kKGain = 26, kKCount = 30 };
    static constexpr int kKUnit[4] = {kKA, kKB, kKC, kKD};
    struct Pole {
        float a = 0.0f, b = 0.0f;  // y = a x + b y[-1]
    };

    // A source one-pole pair at kMassiveRate: the same time constant and DC gain.
    static BT_ITCM_REVERB(massive) Pole Convert(float a, float b) {
        const float b1 = std::pow(b, 1.0f / kMassiveRatio);
        return {a * (1.0f - b1) / (1.0f - b), b1};
    }

    // Unit A, Hall Reverb: its listing, statement for statement.
    [[gnu::always_inline]] inline void RunA(MassiveRing r, const float* c, float pre, float ev) {
        MassiveRegsA s = a_;
        const float k6E = c[kO6E], k6F = c[kO6F], k5B = c[kO5B];
        const float k6C = c[kO6C], k6D = c[kO6D], k73 = c[kO73], k74 = c[kO74];
        const float k22 = lf_[0].a, k1F = lf_[0].b, k6A = k6A_[0];
        constexpr float k71 = 3604480.0f / 8388608.0f;
        constexpr float k75 = 5308416.0f / 8388608.0f;
        constexpr float k77 = 4194304.0f / 8388608.0f;
        constexpr float k8A = -8257536.0f / 8388608.0f;
        constexpr float k8B = -4557708.0f / 8388608.0f;
        constexpr float k8C = -4293508.0f / 8388608.0f;
        constexpr float kA0 = 5046272.0f / 8388608.0f;
        constexpr float kA2 = 4915200.0f / 8388608.0f;
        constexpr float kA3 = -6029312.0f / 8388608.0f;
        const float l13_500 = r.Rd<kMvA13, 500>();
        const float l6_1512 = r.Rd<kMvA6, 1512>();
        const float t3 = (l13_500 + l6_1512 * k6F);
        const float t4 = (l6_1512 - t3 * k6F);
        const float l11_860 = r.Rd<kMvA11, 860>();
        const float t5 = (t3 + l11_860 * k71);
        r.Wr<kMvA5>(t4);
        const float t6 = (l11_860 - t5 * k71);
        r.Wr<kMvA6>(t6);
        const float t7 = (t5 + s.g28 * k71);
        const float t8 = (s.g28 - t7 * k71);
        r.Wr<kMvA10>(t7);
        const float l26_1461 = r.Rd<kMvA26, 1461>();
        const float l15_540 = r.Rd<kMvA15, 540>();
        const float t9 = (l26_1461 + l15_540 * k6F);
        r.Wr<kMvA11>(t8);
        const float t10 = (l15_540 - t9 * k6F);
        r.Wr<kMvA13>(t10);
        const float l14_2032 = r.Rd<kMvA14, 2032>();
        const float t11 = (t9 + l14_2032 * k71);
        r.Wr<kMvA14>(t11);
        const float t12 = (l14_2032 - t11 * k71);
        r.Wr<kMvA15>(t12);
        const float t13 = s.g5A * k8A;
        const float t14 = (t13 + s.g5C * k6E);
        const float t15 = (t14 + k5B * s.g5D);
        const float l27_2131 = r.Rd<kMvA27, 2131>();
        const float t16 = (t15 + l27_2131 * k8B);
        const float l27_4261 = r.Rd<kMvA27, 4261>();
        const float t17 = (t16 + l27_4261 * k8C);
        const float l22_205 = r.Rd<kMvA22, 205>();
        const float t18 = (t17 + l22_205 * k75);
        const float t19 = (l22_205 - t18 * k75);
        r.Wr<kMvA22>(t18);
        const float l24_329 = r.Rd<kMvA24, 329>();
        const float t20 = (t19 + l24_329 * k77);
        const float t21 = (l24_329 - t20 * k77);
        r.Wr<kMvA24>(t20);
        const float t22 = pre * k73;
        const float t23 = Flush(t22 + s.g5A * k74);
        r.Wr<kMvA26>(t21);
        const float l33_1572 = r.Rd<kMvA33, 1572>();
        const float t24 = l33_1572 * k6C;
        r.Wr<kMvA27>(t23);
        const float t25 = Flush(t24 + s.g5C * k6D);
        const float t26 = l33_1572 * k22;
        const float t27 = Flush(t26 + s.g5D * k1F);
        const float l61_344 = r.Rd<kMvA61, 344>();
        const float l35_1436 = r.Rd<kMvA35, 1436>();
        const float t28 = (l61_344 + l35_1436 * k6F);
        const float t29 = (l35_1436 - t28 * k6F);
        r.Wr<kMvA33>(t29);
        const float l38_988 = r.Rd<kMvA38, 988>();
        const float t30 = (t28 + l38_988 * k71);
        const float t31 = (l38_988 - t30 * k71);
        r.Wr<kMvA35>(t31);
        const float t32 = (t30 + s.g4E * k71);
        r.Wr<kMvA37>(t32);
        const float t33 = (s.g4E - t32 * k71);
        r.Wr<kMvA38>(t33);
        const float t34 = k6A * s.g10;
        const float t36 = (s.g07 + t34);
        const float t38 = k6A * t36;
        const float l33_548 = r.Rd<kMvA33, 548>();
        const float t39 = l33_548 * kA3;
        const float t40 = (s.g10 - t38);
        const float l74_2 = r.Rd<kMvA74, 2>();
        const float t41 = (t39 + l74_2 * kA0);
        const float l13_192 = r.Rd<kMvA13, 192>();
        const float t43 = (t41 - l13_192 * kA2);
        const float l61_40 = r.Rd<kMvA61, 40>();
        const float t44 = (t43 + l61_40 * kA2);
        const float l61_312 = r.Rd<kMvA61, 312>();
        const float t46 = l61_312 * kA2;
        const float l5_8 = r.Rd<kMvA5, 8>();
        const float t48 = (t46 + l5_8 * kA3);
        const float l26_314 = r.Rd<kMvA26, 314>();
        const float t50 = (t48 + l26_314 * kA0);
        const float l13_468 = r.Rd<kMvA13, 468>();
        const float t52 = (t50 - l13_468 * kA2);
        const float t56 = r.RdI<kMvA10>(1510.0f * kMassiveRatio + ev * s.g07);
        const float t59 = r.RdI<kMvA37>(1192.0f * kMassiveRatio + ev * s.g07);
        const float l74_1045 = r.Rd<kMvA74, 1045>();
        const float l63_780 = r.Rd<kMvA63, 780>();
        const float t60 = (l74_1045 + l63_780 * k6F);
        const float t61 = (l63_780 - t60 * k6F);
        r.Wr<kMvA61>(t61);
        const float l62_1944 = r.Rd<kMvA62, 1944>();
        const float t62 = (t60 + l62_1944 * k71);
        r.Wr<kMvA62>(t62);
        const float t63 = (l62_1944 - t62 * k71);
        r.Wr<kMvA63>(t63);
        const float t65 = (t13 + s.g58 * k6E);
        const float t66 = (t65 + k5B * s.g59);
        const float t67 = (t66 + l27_2131 * k8B);
        const float t68 = (t67 + l27_4261 * k8C);
        const float l70_239 = r.Rd<kMvA70, 239>();
        const float t69 = (t68 + l70_239 * k75);
        const float t70 = (l70_239 - t69 * k75);
        r.Wr<kMvA70>(t69);
        const float l72_392 = r.Rd<kMvA72, 392>();
        const float t71 = (t70 + l72_392 * k77);
        const float t72 = (l72_392 - t71 * k77);
        r.Wr<kMvA72>(t71);
        r.Wr<kMvA74>(t72);
        const float l5_16 = r.Rd<kMvA5, 16>();
        const float t75 = l5_16 * k6C;
        const float t76 = Flush(t75 + s.g58 * k6D);
        const float t77 = l5_16 * k22;
        const float t78 = Flush(t77 + s.g59 * k1F);
        s.g07 = t36;
        s.g10 = t40;
        s.g28 = t56;
        s.g4C = t52;
        s.g4D = t44;
        s.g4E = t59;
        s.g58 = t76;
        s.g59 = t78;
        s.g5A = t23;
        s.g5C = t25;
        s.g5D = t27;
        a_ = s;
    }

    // Unit B, Large Plate: its listing, statement for statement.
    [[gnu::always_inline]] inline void RunB(MassiveRing r, const float* c, float pre) {
        MassiveRegsB s = b_;
        const float k6E = c[kO6E], k6C = c[kO6C], k6D = c[kO6D], k73 = c[kO73], k74 = c[kO74];
        constexpr float k56 = 3145728.0f / 8388608.0f;
        constexpr float k57 = -2617246.0f / 8388608.0f;
        constexpr float k58 = 2357198.0f / 8388608.0f;
        constexpr float k5A = 2617245.0f / 8388608.0f;
        constexpr float k5B = -2357199.0f / 8388608.0f;
        constexpr float k5C = 2097152.0f / 8388608.0f;
        constexpr float k71 = 3276800.0f / 8388608.0f;
        constexpr float k75 = 5242880.0f / 8388608.0f;
        constexpr float k77 = 5767168.0f / 8388608.0f;
        const float l3_42 = r.Rd<kMvB3, 42>();
        const float t1 = (s.g5F - l3_42 * k75);
        const float t2 = (l3_42 + t1 * k75);
        r.Wr<kMvB3>(t1);
        const float l5_141 = r.Rd<kMvB5, 141>();
        const float t3 = (t2 - l5_141 * k77);
        const float t4 = (l5_141 + t3 * k77);
        r.Wr<kMvB5>(t3);
        const float l6_378 = r.Rd<kMvB6, 378>();
        const float t5 = (t4 - l6_378 * k75);
        r.Wr<kMvB6>(t5);
        const float t6 = (l6_378 + t5 * k75);
        const float t7 = -k6E;
        const float l9_2179 = r.Rd<kMvB9, 2179>();
        const float l75_2425 = r.Rd<kMvB75, 2425>();
        const float t8 = (l9_2179 + l75_2425 * t7);
        r.Wr<kMvB9>(t6);
        const float l11_671 = r.Rd<kMvB11, 671>();
        const float t9 = (t8 + l11_671 * k71);
        const float t10 = (l11_671 - t9 * k71);
        r.Wr<kMvB11>(t9);
        const float l12_4452 = r.Rd<kMvB12, 4452>();
        const float t11 = l12_4452 * k6C;
        r.Wr<kMvB12>(t10);
        const float t12 = Flush(t11 + s.g61 * k6D);
        const float t13 = k6E * t12;
        const float l15_1399 = r.Rd<kMvB15, 1399>();
        const float t14 = (t13 + l15_1399 * k71);
        r.Wr<kMvB15>(t14);
        const float t15 = (l15_1399 - t14 * k71);
        const float l18_3719 = r.Rd<kMvB18, 3719>();
        const float t17 = l18_3719 * k6E;
        r.Wr<kMvB18>(t15);
        const float l19_2344 = r.Rd<kMvB19, 2344>();
        const float t18 = (t17 + l19_2344 * k71);
        r.Wr<kMvB19>(t18);
        const float t19 = (l19_2344 - t18 * k71);
        r.Wr<kMvB21>(t19);
        const float l23_34 = r.Rd<kMvB23, 34>();
        const float t20 = (s.g5F - l23_34 * k75);
        const float t21 = (l23_34 + t20 * k75);
        const float l29_2179 = r.Rd<kMvB29, 2179>();
        const float t22 = -l29_2179;
        r.Wr<kMvB23>(t20);
        const float l25_106 = r.Rd<kMvB25, 106>();
        const float t23 = (t21 - l25_106 * k77);
        const float t24 = (l25_106 + t23 * k77);
        r.Wr<kMvB25>(t23);
        const float l26_276 = r.Rd<kMvB26, 276>();
        const float t25 = (t24 - l26_276 * k77);
        r.Wr<kMvB26>(t25);
        const float t26 = (l26_276 + t25 * k77);
        const float l21_2047 = r.Rd<kMvB21, 2047>();
        const float t28 = (t22 + l21_2047 * k6E);
        r.Wr<kMvB29>(t26);
        const float l31_907 = r.Rd<kMvB31, 907>();
        const float t29 = (t28 + l31_907 * k71);
        const float t30 = (l31_907 - t29 * k71);
        r.Wr<kMvB31>(t29);
        const float l32_4953 = r.Rd<kMvB32, 4953>();
        const float t31 = l32_4953 * k6C;
        r.Wr<kMvB32>(t30);
        const float t32 = Flush(t31 + s.g62 * k6D);
        const float t33 = k6E * t32;
        const float l54_2655 = r.Rd<kMvB54, 2655>();
        const float t34 = (t33 + l54_2655 * k71);
        const float t35 = (l54_2655 - t34 * k71);
        const float l12_285 = r.Rd<kMvB12, 285>();
        const float t36 = l12_285 * k56;
        const float l12_1919 = r.Rd<kMvB12, 1919>();
        const float t37 = (t36 + l12_1919 * k57);
        const float l12_3566 = r.Rd<kMvB12, 3566>();
        const float t38 = (t37 + l12_3566 * k58);
        const float l15_701 = r.Rd<kMvB15, 701>();
        const float t39 = (t38 - l15_701 * k56);
        const float l18_1059 = r.Rd<kMvB18, 1059>();
        const float t40 = (t39 + l18_1059 * k5A);
        const float l18_2923 = r.Rd<kMvB18, 2923>();
        const float t41 = (t40 + l18_2923 * k58);
        const float l19_714 = r.Rd<kMvB19, 714>();
        const float t42 = (t41 + l19_714 * k56);
        const float l21_230 = r.Rd<kMvB21, 230>();
        const float t43 = (t42 + l21_230 * k57);
        const float l21_1961 = r.Rd<kMvB21, 1961>();
        const float t44 = (t43 + l21_1961 * k58);
        const float l32_820 = r.Rd<kMvB32, 820>();
        const float t45 = (t44 - l32_820 * k56);
        const float l32_2292 = r.Rd<kMvB32, 2292>();
        const float t46 = (t45 + l32_2292 * k5A);
        const float l32_3956 = r.Rd<kMvB32, 3956>();
        const float t47 = (t46 + l32_3956 * k58);
        const float l54_986 = r.Rd<kMvB54, 986>();
        const float t48 = (t47 + l54_986 * k56);
        const float l54_2543 = r.Rd<kMvB54, 2543>();
        const float t49 = (t48 + l54_2543 * k57);
        const float l75_1556 = r.Rd<kMvB75, 1556>();
        const float t50 = (t49 + l75_1556 * k58);
        r.Wr<kMvB54>(t34);
        const float t51 = t50 * k73;
        const float t52 = Flush(t51 + s.g63 * k74);
        const float l12_1157 = r.Rd<kMvB12, 1157>();
        const float t53 = -(l12_1157 * k56);
        const float l12_2604 = r.Rd<kMvB12, 2604>();
        const float t54 = (t53 + l12_2604 * k5A);
        const float l12_4340 = r.Rd<kMvB12, 4340>();
        const float t55 = (t54 + l12_4340 * k58);
        const float l18_183 = r.Rd<kMvB18, 183>();
        const float t56 = (t55 - l18_183 * k56);
        const float l18_2012 = r.Rd<kMvB18, 2012>();
        const float t57 = (t56 + l18_2012 * k5A);
        const float l18_3663 = r.Rd<kMvB18, 3663>();
        const float t58 = (t57 + l18_3663 * k5B);
        const float l19_1778 = r.Rd<kMvB19, 1778>();
        const float t59 = (t58 + l19_1778 * k56);
        const float l21_1153 = r.Rd<kMvB21, 1153>();
        const float t60 = (t59 + l21_1153 * k5B);
        const float l31_595 = r.Rd<kMvB31, 595>();
        const float t61 = (t60 + l31_595 * k56);
        const float l32_1671 = r.Rd<kMvB32, 1671>();
        const float t62 = (t61 + l32_1671 * k5A);
        const float l32_3347 = r.Rd<kMvB32, 3347>();
        const float t63 = (t62 + l32_3347 * k5B);
        const float l32_4892 = r.Rd<kMvB32, 4892>();
        const float t64 = (t63 + l32_4892 * k5C);
        const float l54_1667 = r.Rd<kMvB54, 1667>();
        const float t65 = (t64 - l54_1667 * k56);
        const float l75_633 = r.Rd<kMvB75, 633>();
        const float t66 = (t65 + l75_633 * k5A);
        const float l75_2369 = r.Rd<kMvB75, 2369>();
        const float t67 = (t66 + l75_2369 * k58);
        r.Wr<kMvB75>(t35);
        const float t68 = t67 * k73;
        const float t69 = Flush(t68 + s.g64 * k74);
        s.g5F = pre;
        s.g61 = t12;
        s.g62 = t32;
        s.g63 = t52;
        s.g64 = t69;
        b_ = s;
    }

    // Unit C, Large Room Rev: its listing, statement for statement.
    [[gnu::always_inline]] inline void RunC(MassiveRing r, const float* c, float pre, float ev) {
        MassiveRegsC s = c_;
        const float k6E = c[kO6E], k6F = c[kO6F], k5B = c[kO5B];
        const float k6C = c[kO6C], k6D = c[kO6D], k73 = c[kO73], k74 = c[kO74];
        const float k27 = lf_[1].a, k26 = lf_[1].b, k6A = k6A_[1];
        constexpr float k71 = 1638400.0f / 8388608.0f;
        constexpr float k75 = 4980736.0f / 8388608.0f;
        constexpr float k77 = 6488064.0f / 8388608.0f;
        constexpr float k8A = 8323072.0f / 8388608.0f;
        constexpr float k8B = -1321258.0f / 8388608.0f;
        constexpr float k8C = -1717558.0f / 8388608.0f;
        constexpr float kA0 = 1900544.0f / 8388608.0f;
        constexpr float kA1 = 2949120.0f / 8388608.0f;
        constexpr float kA3 = 2555904.0f / 8388608.0f;
        const float l16_632 = r.Rd<kMvC16, 632>();
        const float l6_718 = r.Rd<kMvC6, 718>();
        const float t3 = (l16_632 + l6_718 * k6F);
        const float t4 = (l6_718 - t3 * k6F);
        const float l10_494 = r.Rd<kMvC10, 494>();
        const float t5 = (t3 + l10_494 * k71);
        r.Wr<kMvC5>(t4);
        const float t6 = (l10_494 - t5 * k71);
        r.Wr<kMvC6>(t6);
        const float t7 = (t5 + s.g30 * k71);
        const float t8 = (s.g41 - t7 * k71);
        r.Wr<kMvC8>(t7);
        const float t9 = pre * k73;
        const float t10 = Flush(t9 + s.g5E * k74);
        r.Wr<kMvC10>(t8);
        const float l5_788 = r.Rd<kMvC5, 788>();
        const float t11 = l5_788 * k6C;
        r.Wr<kMvC11>(t10);
        const float t12 = Flush(t11 + s.g5F * k6D);
        const float t13 = l5_788 * k27;
        const float t14 = Flush(t13 + s.g60 * k26);
        const float l20_390 = r.Rd<kMvC20, 390>();
        const float t15 = (s.g2A + l20_390 * k6F);
        const float t16 = (l20_390 - t15 * k6F);
        r.Wr<kMvC16>(t16);
        const float t17 = (t15 + s.g59 * k71);
        r.Wr<kMvC17>(t17);
        const float t18 = (s.g59 - t17 * k71);
        const float t19 = t10 * k8A;
        const float l11_391 = r.Rd<kMvC11, 391>();
        const float t20 = (t19 + l11_391 * k8B);
        r.Wr<kMvC20>(t18);
        const float l11_533 = r.Rd<kMvC11, 533>();
        const float t21 = (t20 + l11_533 * k8C);
        const float t22 = (t21 + s.g62 * k6E);
        const float t23 = (t22 + s.g63 * k5B);
        const float l25_239 = r.Rd<kMvC25, 239>();
        const float t24 = (t23 + l25_239 * k75);
        const float t25 = (l25_239 - t24 * k75);
        r.Wr<kMvC25>(t24);
        const float l29_394 = r.Rd<kMvC29, 394>();
        const float t26 = (t25 + l29_394 * k77);
        const float t27 = (l29_394 - t26 * k77);
        const float l31_756 = r.Rd<kMvC31, 756>();
        const float l67_223 = r.Rd<kMvC67, 223>();
        const float t28 = (l31_756 - l67_223 * k6F);
        r.Wr<kMvC29>(t26);
        const float t29 = (l67_223 + t28 * k6F);
        r.Wr<kMvC30>(t28);
        const float l34_430 = r.Rd<kMvC34, 430>();
        const float t30 = (l34_430 - t29 * k71);
        r.Wr<kMvC31>(t30);
        const float t31 = (t29 + t30 * k71);
        const float t32 = (s.g48 - t31 * k71);
        const float t33 = (t31 + t32 * k71);
        r.Wr<kMvC34>(t32);
        r.Wr<kMvC36>(t33);
        const float l30_26 = r.Rd<kMvC30, 26>();
        const float t36 = l30_26 * k6C;
        const float t37 = Flush(t36 + s.g62 * k6D);
        const float t38 = l30_26 * k27;
        const float t39 = Flush(t38 + s.g63 * k26);
        const float t40 = k6A * s.g0E;
        const float t42 = (s.g0C + t40);
        const float t44 = k6A * t42;
        const float t45 = l5_788 * kA3;
        const float t46 = (s.g0E - t44);
        const float l16_477 = r.Rd<kMvC16, 477>();
        const float t47 = (t45 - l16_477 * kA1);
        const float l67_84 = r.Rd<kMvC67, 84>();
        const float t49 = (t47 + l67_84 * kA1);
        const float t50 = (t49 + t27 * kA0);
        const float l30_20 = r.Rd<kMvC30, 20>();
        const float t52 = l30_20 * kA3;
        const float t54 = (t52 + l67_223 * kA1);
        const float l16_615 = r.Rd<kMvC16, 615>();
        const float t56 = (t54 - l16_615 * kA1);
        const float l78_1 = r.Rd<kMvC78, 1>();
        const float t58 = (t56 + l78_1 * kA0);
        const float t62 = r.RdI<kMvC8>(565.0f * kMassiveRatio + ev * s.g0C);
        const float t66 = r.RdI<kMvC36>(795.0f * kMassiveRatio + ev * s.g0C);
        const float t69 = r.RdI<kMvC17>(907.0f * kMassiveRatio + ev * s.g0C);
        const float t71 = r.RdI<kMvC68>(951.0f * kMassiveRatio + ev * s.g0C);
        const float l78_505 = r.Rd<kMvC78, 505>();
        const float l71_270 = r.Rd<kMvC71, 270>();
        const float t72 = (l78_505 + l71_270 * k6F);
        const float t73 = (l71_270 - t72 * k6F);
        r.Wr<kMvC67>(t73);
        const float t74 = (t72 + s.g5A * k71);
        r.Wr<kMvC68>(t74);
        const float t75 = (s.g5A - t74 * k71);
        r.Wr<kMvC71>(t75);
        const float t79 = (t21 + t12 * k6E);
        const float t80 = (t79 + t14 * k5B);
        const float l76_205 = r.Rd<kMvC76, 205>();
        const float t81 = (t80 + l76_205 * k75);
        const float t82 = (l76_205 - t81 * k75);
        r.Wr<kMvC76>(t81);
        const float l77_329 = r.Rd<kMvC77, 329>();
        const float t83 = (t82 + l77_329 * k77);
        r.Wr<kMvC77>(t83);
        const float t84 = (l77_329 - t83 * k77);
        r.Wr<kMvC78>(t84);
        s.g0C = t42;
        s.g0E = t46;
        s.g2A = t27;
        s.g30 = t62;
        s.g41 = t62;
        s.g48 = t66;
        s.g59 = t69;
        s.g5A = t71;
        s.g5C = t58;
        s.g5D = t50;
        s.g5E = t10;
        s.g5F = t12;
        s.g60 = t14;
        s.g62 = t37;
        s.g63 = t39;
        c_ = s;
    }

    // Unit D, Small Room Rev: its listing, statement for statement.
    [[gnu::always_inline]] inline void RunD(MassiveRing r, const float* c, float pre, float ev) {
        MassiveRegsD s = d_;
        const float k6E = c[kO6E], k6F = c[kO6F], k5B = c[kO5B];
        const float k6C = c[kO6C], k6D = c[kO6D], k73 = c[kO73], k74 = c[kO74];
        const float k28 = lf_[2].a, k27 = lf_[2].b, k6A = k6A_[2];
        constexpr float k71 = 2228224.0f / 8388608.0f;
        constexpr float k75 = 4587520.0f / 8388608.0f;
        constexpr float k77 = 4980736.0f / 8388608.0f;
        constexpr float k8A = 8323072.0f / 8388608.0f;
        constexpr float k8B = -3170658.0f / 8388608.0f;
        constexpr float k8C = -1915708.0f / 8388608.0f;
        constexpr float kA0 = 458752.0f / 8388608.0f;
        constexpr float kA2 = 1376256.0f / 8388608.0f;
        constexpr float kA3 = 5505024.0f / 8388608.0f;
        const float l16_632 = r.Rd<kMvD16, 632>();
        const float l6_718 = r.Rd<kMvD6, 718>();
        const float t3 = (l16_632 + l6_718 * k6F);
        const float t4 = (l6_718 - t3 * k6F);
        const float l10_494 = r.Rd<kMvD10, 494>();
        const float t5 = (t3 + l10_494 * k71);
        r.Wr<kMvD5>(t4);
        const float t6 = (l10_494 - t5 * k71);
        r.Wr<kMvD6>(t6);
        const float t7 = (t5 + s.g41 * k71);
        const float t8 = (s.g4C - t7 * k71);
        r.Wr<kMvD8>(t7);
        const float t9 = pre * k73;
        const float t10 = Flush(t9 + s.g60 * k74);
        r.Wr<kMvD10>(t8);
        const float l5_788 = r.Rd<kMvD5, 788>();
        const float t11 = l5_788 * k6C;
        r.Wr<kMvD11>(t10);
        const float t12 = Flush(t11 + s.g61 * k6D);
        const float t13 = l5_788 * k28;
        const float t14 = Flush(t13 + s.g62 * k27);
        const float l19_390 = r.Rd<kMvD19, 390>();
        const float t15 = (s.g40 + l19_390 * k6F);
        const float t16 = (l19_390 - t15 * k6F);
        r.Wr<kMvD16>(t16);
        const float t17 = (t15 + s.g5C * k71);
        r.Wr<kMvD17>(t17);
        const float t18 = (s.g5C - t17 * k71);
        r.Wr<kMvD19>(t18);
        const float l21_239 = r.Rd<kMvD21, 239>();
        const float t19 = (t10 + l21_239 * k75);
        const float t20 = (l21_239 - t19 * k75);
        r.Wr<kMvD21>(t19);
        const float l22_394 = r.Rd<kMvD22, 394>();
        const float t21 = (t20 + l22_394 * k77);
        r.Wr<kMvD22>(t21);
        const float t22 = (l22_394 - t21 * k77);
        const float t23 = t22 * k8A;
        const float l11_285 = r.Rd<kMvD11, 285>();
        const float t24 = (t23 + l11_285 * k8B);
        const float l11_391 = r.Rd<kMvD11, 391>();
        const float t25 = (t24 + l11_391 * k8C);
        const float t26 = (t25 + s.g64 * k6E);
        const float t27 = (t26 + s.g65 * k5B);
        const float l31_756 = r.Rd<kMvD31, 756>();
        const float l66_223 = r.Rd<kMvD66, 223>();
        const float t28 = (l31_756 - l66_223 * k6F);
        r.Wr<kMvD29>(t28);
        const float t29 = (l66_223 + t28 * k6F);
        const float l34_430 = r.Rd<kMvD34, 430>();
        const float t30 = (l34_430 - t29 * k71);
        r.Wr<kMvD31>(t30);
        const float t31 = (t29 + t30 * k71);
        const float t32 = (s.g56 - t31 * k71);
        const float t33 = (t31 + t32 * k71);
        r.Wr<kMvD34>(t32);
        r.Wr<kMvD36>(t33);
        const float l29_26 = r.Rd<kMvD29, 26>();
        const float t36 = l29_26 * k6C;
        const float t37 = Flush(t36 + s.g64 * k6D);
        const float t38 = l29_26 * k28;
        const float t39 = Flush(t38 + s.g65 * k27);
        const float t40 = k6A * s.g0E;
        const float t42 = (s.g0C + t40);
        const float t44 = k6A * t42;
        const float l5_278 = r.Rd<kMvD5, 278>();
        const float t45 = l5_278 * kA3;
        const float t46 = (s.g0E - t44);
        const float l16_7 = r.Rd<kMvD16, 7>();
        const float t47 = (t45 + l16_7 * kA2);
        const float l66_4 = r.Rd<kMvD66, 4>();
        const float t49 = (t47 - l66_4 * kA2);
        const float t50 = (t49 + t27 * kA0);
        const float l29_20 = r.Rd<kMvD29, 20>();
        const float t52 = l29_20 * kA3;
        const float l66_88 = r.Rd<kMvD66, 88>();
        const float t54 = (t52 - l66_88 * kA2);
        const float l16_615 = r.Rd<kMvD16, 615>();
        const float t56 = (t54 + l16_615 * kA2);
        const float l78_1 = r.Rd<kMvD78, 1>();
        const float t58 = (t56 + l78_1 * kA0);
        const float t62 = r.RdI<kMvD8>(324.0f * kMassiveRatio + ev * s.g0C);
        const float t66 = r.RdI<kMvD36>(466.0f * kMassiveRatio + ev * s.g0C);
        const float t69 = r.RdI<kMvD17>(535.0f * kMassiveRatio + ev * s.g0C);
        const float t71 = r.RdI<kMvD67>(562.0f * kMassiveRatio + ev * s.g0C);
        const float l78_505 = r.Rd<kMvD78, 505>();
        const float l69_270 = r.Rd<kMvD69, 270>();
        const float t72 = (l78_505 + l69_270 * k6F);
        const float t73 = (l69_270 - t72 * k6F);
        r.Wr<kMvD66>(t73);
        const float t74 = (t72 + s.g5D * k71);
        r.Wr<kMvD67>(t74);
        const float t75 = (s.g5D - t74 * k71);
        r.Wr<kMvD69>(t75);
        const float l71_205 = r.Rd<kMvD71, 205>();
        const float t76 = (t10 + l71_205 * k75);
        const float t77 = (l71_205 - t76 * k75);
        r.Wr<kMvD71>(t76);
        const float l72_329 = r.Rd<kMvD72, 329>();
        const float t78 = (t77 + l72_329 * k77);
        r.Wr<kMvD72>(t78);
        const float t79 = (l72_329 - t78 * k77);
        const float t80 = t79 * k8A;
        const float t81 = (t80 + l11_285 * k8B);
        const float t82 = (t81 + l11_391 * k8C);
        const float t83 = (t82 + t12 * k6E);
        const float t84 = (t83 + t14 * k5B);
        r.Wr<kMvD78>(t84);
        s.g0C = t42;
        s.g0E = t46;
        s.g40 = t27;
        s.g41 = t62;
        s.g4C = t62;
        s.g56 = t66;
        s.g5C = t69;
        s.g5D = t71;
        s.g5E = t58;
        s.g5F = t50;
        s.g60 = t10;
        s.g61 = t12;
        s.g62 = t14;
        s.g64 = t37;
        s.g65 = t39;
        d_ = s;
    }

    // What smoother i (a table smoothMs: decay, damping, bandwidth, the levels) chases.
    BT_ITCM_REVERB(massive) float Target(int i) const { return p_.At(i); }

    BT_ITCM_REVERB(massive) void Tick() {
        p_.Tick([](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        Update();
    }

    // The law-driven coefficients from the smoothed macros, recomputed only when one of them changed: the pole pairs
    // (powf) only when damping or bandwidth did, the level gains only when a level did.
    BT_ITCM_REVERB(massive) void Update() {
        using namespace btparam;
        const float decay = p_.Smoothed(kMassiveDecay), damping = p_.Smoothed(kMassiveHfDamping),
                    bandwidth = p_.Smoothed(kMassiveHfBandwidth);
        const float level[4] = {p_.Smoothed(kMassiveLevelA), p_.Smoothed(kMassiveLevelB),
                                p_.Smoothed(kMassiveLevelC), p_.Smoothed(kMassiveLevelD)};
        if (!Changed({decay, damping, bandwidth, level[0], level[1], level[2], level[3]}, key_)) {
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
        const bool poles = Changed({damping, bandwidth}, poleKey_);
        const bool levels = Changed({level[0], level[1], level[2], level[3]}, levelKey_);
        for (int u = 0; u < 4; ++u) {
            const MassiveUnit& m = kMassiveUnits[u];
            ReverbTickRamp* k = k_ + kKUnit[u];
            const float idx = Clamp(m.decay + decay, 0.0f, 127.0f);
            k[kO6E].Set(idx * (1.0f / 128.0f));
            if (poles) {
                const float h = Clamp(m.damping + damping, 0.0f, 127.0f);
                dp_[u] = Convert((127.0f - h) * (1.0f / 128.0f), h * (1.0f / 128.0f));
                const float bw = Clamp(m.bandwidth + bandwidth, 2.0f, 127.0f);
                bp_[u] = Convert(bw * (1.0f / 128.0f), (127.0f - bw) * (1.0f / 128.0f));
            }
            k[kO6C].Set(dp_[u].a);
            k[kO6D].Set(dp_[u].b);
            k[kO73].Set(bp_[u].a);
            k[kO74].Set(bp_[u].b);
            if (u != 1) {  // A, C, D: the diffusers and the LF decay follow the decay too
                k[kO6F].Set(Clamp(idx, 12.0f, 64.0f) * (1.0f / 128.0f));
                k[kO5B].Set(Clamp(m.lfDecay, -idx, 127.0f - idx) * (1.0f / 128.0f));
            }
            // The smoother stalls a few ULPs above the table's -40 (off), so off is anything within 1e-3 dB of it.
            if (levels) gain_[u] = level[u] < kParams[kMassiveLevelA].min + 1e-3f ? 0.0f : DbToGain(level[u]);
            k_[kKGain + u].Set(gain_[u]);
        }
    }

    float fs_ = 0.0f;  // Init
    MassiveWord* ring_ = nullptr;
    int base_ = 0;  // the ring's write index (DBASE), one down a sample
    Line in_;
    // Parameters: table values and smoothers; the predelay and excursion glides (samples) and their targets.
    Params p_;  // smoothers only for the Smooths() ids
    float preT_[4] = {}, evT_[3] = {};
    Glide pre_[4], ev_[3];
    GlideCoefs gc_;
    int ctl_ = 1;
    // Coefficients (Update), ramped across the tick; the inputs they were computed from.
    ReverbTickRamp k_[kKCount];
    float kv_[kKCount] = {};  // k_'s values: what the units read
    bool moving_ = false;     // a ramp is between its value and its target
    float key_[7] = {}, poleKey_[2] = {}, levelKey_[4] = {};
    Pole dp_[4], bp_[4];       // per unit: the damping and bandwidth pairs, converted
    float gain_[4] = {};       // per unit: the level as a gain, 0 off
    Pole lf_[3];         // A, C, D: the fixed LF pairs, converted
    float k6A_[3] = {};  // A, C, D: the LFO increments, converted
    // The units' registers.
    MassiveRegsA a_;
    MassiveRegsB b_;
    MassiveRegsC c_;
    MassiveRegsD d_;
};

// Massive: MassiveNet at half the reverbs' rate, inside its own half-band pair. Both outputs carry the fold, scaled so
// the engine's fold (kReverbFold (L + R)) returns it.
class Massive final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        net_.Init(sampleRate * 0.5f, pool);
        hr_.Reset();
    }
    void Reset() override {
        net_.Reset();
        hr_.Reset();
    }
    void SetParam(uint8_t id, float v) override { net_.SetParam(id, v); }
    void Snap() override { net_.Snap(); }
    BT_ITCM_REVERB(massive) void Process(const float* in, float* outL, float* outR, size_t n) override {
        float m[HalfRateReverb::kMaxBlock];
        for (size_t i = 0; i < n; i += HalfRateReverb::kMaxBlock) {
            const size_t k = std::min(HalfRateReverb::kMaxBlock, n - i);
            hr_.Process(net_, in + i, m, k);
            for (size_t j = 0; j < k; ++j) outL[i + j] = outR[i + j] = m[j] * kReverbDry;
        }
    }

private:
    MassiveNet net_;
    HalfRateReverb hr_;
};

}  // namespace btdsp
