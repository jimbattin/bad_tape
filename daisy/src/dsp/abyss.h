// Abyss (any reverb_algo position, reverb_down/mid/up 7): a very long, slowly swelling reverb without a feedback
// loop, the network of a reference unit's preset in float. The mono input feeds two independent sides; each side runs
// diffusor A, then diffusor B:
//   8 series Schroeder allpasses, then HICUT, a one-pole lowpass z += a (x - z)
//   allpass: v = the line read d samples back (linear between two samples), w = c x + g v into the line, y = c v - g x,
//   c = sqrt(1 - g^2)
// d is the section's delay in kAbyssMs x SIZE, in whole samples at rest, plus its random walk; g = 0.9 DIFF (0.972
// at 108 %), the same in all 16 sections of a diffusor. The interpolation sits inside the recursion, so a walking
// delay damps the highs of every recirculation, as in the reference. The reference's two -3 dB levels are part of
// kAbyssOutGain. The sides differ only in their delays: that is the stereo width.
// The walk: a section's extra delay ramps linearly to a random target in [0, DEPTH], then to the next one, at
//   RATE / 64 x (1 - SPREAD (7 - k) / 8) samples per sample, section k = 0..7;
// the two sides of a diffusor share their walks (as the reference's do), so there are 16.
//
// Deviations from the reference:
// - Its allpass is w = x + g v, y = v - g w: the same response while g rests, but its line holds the input's level / c,
//   which a falling DIFF would let out as a burst of 4-8 times the level. Here [c g; -g c] is a rotation: every sample
//   leaves as much energy in the line and the output as came in, whatever g does.
// - Its delays step every 32 samples; here every read position ramps linearly across a chunk, so SIZE and DEPTH changes
//   have no zipper. SIZE glides as the other reverbs' (Glide, kSizeGlideS), limited by GLIDE: at 100 % the longest line
//   moves 1/16 sample per sample, the reference's fixed glide speed. A delay is always its length x the glide's scale,
//   less a part of a sample that eases to put it on a whole sample at rest, so no SIZE change makes it jump. A
//   section whose walk lies outside a smaller DEPTH returns at up to that speed too.
// - No saturation in the lines (the reference clips its w and y at full scale): float has the headroom. No 24-bit
//   rounding.
// - DIFF and HICUT (in ln Hz) are smoothed; g ramps per sample while it moves. DEPTH is not rounded to whole samples.
// The rotation keeps the energy whether g moves or not, g < 1, and the interpolation and both lowpasses have gain <= 1,
// so the tail decays. (Only a lengthening delay adds energy, by playing its line slower: at most 1/16 per pass, and
// only until it arrives.)
//
// Cost (32 sections): time runs in chunks of kReverbControlInterval samples counted from Reset, and each section runs
// over a whole chunk before the next (every delay is far longer than a chunk), so a chunk reads and writes each line in
// one sequential burst and the inner loop holds everything in registers. Every ramp is a function of the sample's
// place in its chunk, so the output does not depend on how the caller splits its blocks.
// - Tick, at a chunk's start, splits every read position (fixed point, kAbyssOne to a sample: the slowest walk's
//   steps are below a float's resolution at these distances) into a line index, a fraction and the fraction's step.
//   Whole chunks where the index just advances and g rests, nearly all of them, take the unrolled RunSteady; the
//   others, and partial chunks, RunAny, which splits every sample's position. Both do the same arithmetic.
// - Lines are whole chunks long, so writes never wrap; reads that wrap inside the chunk go through a copy.
// - Both write every multiply-add as MulAdd, so the compiler cannot round them differently.
// - Aim lets no delay move more than kMaxMove a chunk, whatever the parameters do: the reads stay in Window's range.
// - No float compare, flush (FPSCR.FZ handles denormals), libm call or double per sample.
// - The 18 lines that fit D2 SRAM are diffusor A's and two of B's; kAbyssOrder alternates them with the 14 in SDRAM
//   (B left's sections between A right's, B right's two D2 lines among its own), and each section preloads the next
//   one's cache lines, so an SDRAM burst loads mostly while a D2 section computes. The write positions wrap at
//   different lengths, so no set of lines stays on the same D-cache sets.
// abyss_space (knob 3) is not a DSP parameter: the store turns it into SIZE, DIFF, DEPTH and RATE (params.h Links).
// It stops short of the highest DIFF: gA^16 gB^16 of the input's energy passes every allpass undelayed, under 1 % at
// the defaults but 40 % at 108 %, so more DIFF would trade the swell for dry signal. No libDaisy, no allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "../memory.h"
#include "../params.h"
#include "reverb.h"

namespace btdsp {

constexpr int kAbyssSections = 8, kAbyssLines = 32;  // sections per diffusor and side; 2 diffusors, 2 sides
// Delays in ms at SIZE 100 %: [diffusor][side][section].
constexpr float kAbyssMs[2][2][kAbyssSections] = {
    {{30.0f, 30.3f, 31.0f, 32.0f, 33.6f, 35.5f, 37.8f, 40.5f},
     {30.1f, 30.6f, 31.5f, 32.8f, 34.5f, 36.6f, 39.1f, 42.0f}},
    {{45.3f, 49.0f, 53.6f, 57.6f, 62.5f, 67.8f, 73.6f, 79.7f},
     {43.6f, 47.1f, 51.0f, 55.3f, 60.0f, 65.1f, 70.7f, 76.6f}}};
constexpr float kAbyssPerMs = kReverbRate / 1000.0f;  // samples per ms
constexpr float kAbyssLongest[2] = {42.0f * kAbyssPerMs, 79.7f * kAbyssPerMs};  // per diffusor
constexpr float kAbyssGainPerDiff = 0.009f;          // g per DIFF %
constexpr float kAbyssGlidePerPct = 1.0f / 1600.0f;  // samples per sample per GLIDE %
constexpr float kAbyssWalkPerPct = 1.0f / 6400.0f;   // samples per sample per RATE %
constexpr float kAbyssOutGain = 2.23f;               // wet RMS = input RMS on noise at the defaults
constexpr int kAbyssPosBits = 19;                    // read positions: 13.19 fixed point, up to 8192 samples
constexpr float kAbyssOne = float(1 << kAbyssPosBits);

struct AbyssSlot {
    uint8_t diffusor, side, section;
    // Whether the line is in the fast region.
    constexpr bool Fast() const { return diffusor == 0 || (side == 1 && (section == 2 || section == 5)); }
    constexpr float Ms() const { return kAbyssMs[diffusor][side][section]; }
};
struct AbyssSlots {
    AbyssSlot s[kAbyssLines];
};
// The order the sections run in: A left; B left and A right in turns; B right.
constexpr AbyssSlots kAbyssOrder = [] {
    AbyssSlots o{};
    int n = 0;
    for (uint8_t k = 0; k < kAbyssSections; ++k) o.s[n++] = {0, 0, k};
    for (uint8_t k = 0; k < kAbyssSections; ++k) {
        o.s[n++] = {1, 0, k};
        o.s[n++] = {0, 1, k};
    }
    for (uint8_t k = 0; k < kAbyssSections; ++k) o.s[n++] = {1, 1, k};
    return o;
}();

// The longest delay of a section with ms at SIZE 100 %, samples.
constexpr int AbyssMaxDelay(AbyssSlot s) {
    using namespace btparam;
    return int(s.Ms() * kAbyssPerMs * kParams[s.diffusor ? kAbyssSizeB : kAbyssSizeA].max / 100.0f +
               kParams[s.diffusor ? kAbyssDepthB : kAbyssDepthA].max * kAbyssPerMs) + 1;
}
// A line: the longest delay, the interpolation's second sample and the chunk being written, in whole chunks.
constexpr int AbyssCap(AbyssSlot s) {
    constexpr int kChunk = kReverbControlInterval;
    return (AbyssMaxDelay(s) + 2 + kChunk + kChunk - 1) / kChunk * kChunk;
}
constexpr size_t AbyssFloats(bool fast) {
    size_t n = 0;
    for (const AbyssSlot& s : kAbyssOrder.s)
        if (s.Fast() == fast) n += size_t(AbyssCap(s));
    return n;
}
constexpr size_t kAbyssFastFloats = AbyssFloats(true), kAbyssSlowFloats = AbyssFloats(false);
static_assert(
    [] {
        for (const AbyssSlot& s : kAbyssOrder.s) {
            const float size = btparam::kParams[s.diffusor ? btparam::kAbyssSizeB : btparam::kAbyssSizeA].min;
            if (AbyssMaxDelay(s) >= 1 << (32 - kAbyssPosBits) ||
                s.Ms() * kAbyssPerMs * size / 100.0f < float(2 * kReverbControlInterval + 1))
                return false;
        }
        return true;
    }(),
    "an Abyss delay overflows its fixed point or reads the chunk being written");

class Abyss final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        fs_ = sampleRate;
        float *fast = pool.fast, *slow = pool.slow;
        for (int i = 0; i < kAbyssLines; ++i) {
            const AbyssSlot o = kAbyssOrder.s[i];
            Section& s = sec_[i];
            float*& p = o.Fast() ? fast : slow;
            s.buf = p;
            s.cap = AbyssCap(o);
            p += s.cap;
            s.diffusor = o.diffusor;
            s.side = o.side;
            s.walk = uint8_t(o.diffusor * kAbyssSections + o.section);
            s.len = o.Ms() * kAbyssPerMs;
            s.last = o.section == kAbyssSections - 1;
        }
        gc_.Init(fs_ / float(kChunk));  // the SIZE glides step once a chunk
        Params::ForEachDefault([this](uint8_t id, float v) { SetParam(id, v); });
        Reset();
        Snap();
    }

    void Reset() override {
        for (Section& s : sec_) s.w = 0;
        for (Walk& w : walk_) w.pos = w.target = 0;
        return_[0] = return_[1] = 0;
        for (auto& d : z_)
            for (float& z : d) z = 0.0f;
        rng_.s = 0x9E3779B9u;
        phase_ = 0;
    }

    void SetParam(uint8_t id, float v) override {
        using namespace btparam;
        if (!Params::Owns(id)) return;
        p_.Set(id, v);
        if (id == kAbyssSizeA || id == kAbyssSizeB) {
            const int d = id - kAbyssSizeA;
            sizeT_[d] = v / 100.0f;
            sizing_[d] = true;
        } else if (id == kAbyssDepthA || id == kAbyssDepthB) {
            depth_[id - kAbyssDepthA] = int32_t(v * kAbyssPerMs * kAbyssOne);
        } else if (id == kAbyssRate || id == kAbyssSpread) {
            const float r = p_.T(kAbyssRate) * (kAbyssWalkPerPct * float(kChunk) * kAbyssOne);
            const float drop = p_.T(kAbyssSpread) * (0.01f / float(kAbyssSections));
            for (int k = 0; k < kAbyssSections; ++k)
                walkStep_[k] = int32_t(r * (1.0f - drop * float(kAbyssSections - 1 - k)));
        } else if (id == kAbyssHicut) {
            hicutT_ = std::log(v);
        } else if (id == kAbyssGlide) {
            const float perChunk = v * (kAbyssGlidePerPct * float(kChunk));
            for (int d = 0; d < 2; ++d) sizeRate_[d] = perChunk / kAbyssLongest[d];
            depthStep_ = int32_t(perChunk * kAbyssOne);
        }
    }

    void Snap() override {
        p_.Snap(fs_, [](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        poleIn_[0] = __builtin_nanf("");  // recompute
        UpdatePole();
        for (int d = 0; d < 2; ++d) {
            size_[d].Snap(sizeT_[d]);
            sizing_[d] = false;
            const float g = kAbyssGainPerDiff * p_.T(uint8_t(btparam::kAbyssDiffA + d));
            gain_[d].Ramp(g);
            gain_[d].Ramp(g);  // at rest
            for (int k = 0; k < kAbyssSections; ++k) {
                Walk& w = walk_[d * kAbyssSections + k];
                w.pos = std::min(w.pos, depth_[d]);
            }
        }
        for (Section& s : sec_) {
            s.trim = Trim(s);
            s.base = Base(s);
            s.pos = s.base + uint32_t(walk_[s.walk].pos);
            Aim(s, s.pos);
        }
    }

    // For the tests: every section's reads for the chunk lie in its line, clear of the chunk being written, and in
    // Window.
    bool ReadsInRange() const {
        for (const Section& s : sec_) {
            const float d = float(s.pos) / kAbyssOne;
            if (s.r < 0 || s.r >= s.cap || d < float(2 * kChunk) || d > float(s.cap - kChunk - 2) ||
                std::fabs(s.df) * float(kChunk) > float(kMaxMove))
                return false;
        }
        return true;
    }

    BT_ITCM_REVERB(abyss) void Process(const float* in, float* outL, float* outR, size_t n) override {
        while (n > 0) {
            if (phase_ == 0) Tick();
            const int c = int(std::min(n, size_t(kChunk - phase_)));
            float x[2][kChunk];
            for (int j = 0; j < c; ++j) x[0][j] = x[1][j] = in[j];
            for (Section *s = sec_, *end = sec_ + kAbyssLines; s != end; ++s) {
                if (s + 1 != end) Preload(s[1]);
                float* const y = x[s->side];
                const Gain& g = gain_[s->diffusor];
                if (s->steady && c == kChunk) RunSteady(*s, g.g1, g.c1, y);
                else RunAny(*s, g, y, phase_, c);
                if (s->last) z_[s->diffusor][s->side] = HighCut(z_[s->diffusor][s->side], y, c);
            }
            for (int j = 0; j < c; ++j) {
                outL[j] = kAbyssOutGain * x[0][j];
                outR[j] = kAbyssOutGain * x[1][j];
            }
            in += c;
            outL += c;
            outR += c;
            n -= size_t(c);
            phase_ = (phase_ + c) & (kChunk - 1);
        }
    }

private:
    using Params = AlgoParams<btparam::kAbyssSizeA, btparam::kAbyssGate>;
    static constexpr int kChunk = kReverbControlInterval;
    static constexpr int kEaseChunks = 32;  // DIFF and a walk's return start and stop over about this long, 11 ms
    static constexpr int kWeightBits = 23;
    static constexpr float kWeightOne = float(1 << kWeightBits);
    static_assert(kAbyssOne * float(kChunk) == kWeightOne, "a weight's step is a multiple of 2^-23");
    static constexpr int kMaxMove = 2;  // samples a delay moves in a chunk: SIZE's glide 1, a walk 1
    // A chunk's reads: its samples, the one before, and those a shrinking delay skips.
    static constexpr int kWindow = kChunk + 1 + kMaxMove;
    static constexpr int32_t kTrimStep = (1 << kAbyssPosBits) / 64;  // a trim's change per chunk: under 2 cents

    // One allpass.
    struct Section {
        float* buf;
        int cap, w;     // the line's floats; the chunk's first write
        int r;          // the chunk's first read, the older of its two samples: w - whole delay - 1, in [0, cap)
        float f, df;    // the chunk's first weight of the older sample, its step: multiples of 2^-23, exact ramps
        float len;      // the delay at SIZE 100 %, samples
        int32_t trim;   // in (-1, 0] sample, x kAbyssOne: at rest, puts the scaled delay on a whole sample
        uint32_t base;  // the SIZE-scaled delay with its trim, x kAbyssOne
        uint32_t pos;   // the delay at the chunk's end, x kAbyssOne
        uint8_t diffusor, side, walk;
        bool last;    // the diffusor's last: HICUT follows
        bool steady;  // this chunk: r only advances, g rests
    };
    // A diffusor's gains g and c = sqrt(1 - g^2): over the chunk, at its end, and whether they move in it.
    struct Gain {
        float g[kChunk], c[kChunk], g1, c1;
        bool moving;
        // The next chunk: from the last one's end to `to`. c ramps as g does, so g^2 + c^2 <= 1 in between.
        [[gnu::always_inline]] inline void Ramp(float to) {
            const float cTo = std::sqrt(1.0f - to * to);
            moving = !SameBits(to, g1);
            for (int j = 0; j < kChunk; ++j) {
                const float back = float(kChunk - 1 - j) * (1.0f / float(kChunk));
                g[j] = to - back * (to - g1);
                c[j] = cTo - back * (cTo - c1);
            }
            g1 = to;
            c1 = cTo;
        }
    };
    struct Walk {
        int32_t pos, target;  // samples x kAbyssOne
    };
    // The trim that puts the section on a whole sample (rounded down, as the reference) at the SIZE target.
    [[gnu::always_inline]] inline int32_t Trim(const Section& s) const {
        const float d = s.len * sizeT_[s.diffusor];
        return int32_t((uint32_t(d) << kAbyssPosBits) - uint32_t(d * kAbyssOne));
    }
    // The section's delay at the SIZE glide's scale now, clamped to the range the lines are made for.
    [[gnu::always_inline]] inline uint32_t Base(const Section& s) const {
        using namespace btparam;
        constexpr float kMin[2] = {kParams[kAbyssSizeA].min / 100.0f, kParams[kAbyssSizeB].min / 100.0f};
        constexpr float kMax[2] = {kParams[kAbyssSizeA].max / 100.0f, kParams[kAbyssSizeB].max / 100.0f};
        const int d = s.diffusor;
        return uint32_t(s.len * Clamp(size_[d].Value(), kMin[d], kMax[d]) * kAbyssOne) + uint32_t(s.trim);
    }

    // The section's reads for the chunk: from s.pos, ramping toward `to`, at most kMaxMove away.
    [[gnu::always_inline]] inline void Aim(Section& s, uint32_t to) {
        constexpr uint32_t kMask = (1u << kAbyssPosBits) - 1u;
        constexpr int32_t kMost = int32_t(kMaxMove) << kAbyssPosBits;
        const int32_t move = std::clamp(int32_t(to - s.pos), -kMost, kMost);
        to = s.pos + uint32_t(move);
        const int r = s.w - int(s.pos >> kAbyssPosBits) - 1;
        s.r = r < 0 ? r + s.cap : r;
        s.f = float(int(s.pos & kMask)) * (1.0f / kAbyssOne);
        s.df = float(move) * (1.0f / (kAbyssOne * float(kChunk)));
        s.steady = ((s.pos ^ to) >> kAbyssPosBits) == 0u && !gain_[s.diffusor].moving;
        s.pos = to;
    }

    // What smoother i chases: HICUT in ln Hz (in Hz, a jump up from a low HICUT would kink the signal), DIFF in %.
    [[gnu::always_inline]] inline float Target(int i) const {
        return Params::kFirst + i == btparam::kAbyssHicut ? hicutT_ : p_.At(i);
    }

    [[gnu::always_inline]] inline void UpdatePole() {
        if (Changed({p_.Smoothed(btparam::kAbyssHicut)}, poleIn_)) a_ = OnePoleCoef(std::exp(poleIn_[0]), fs_);
    }

    // A chunk's start.
    BT_ITCM_REVERB(abyss) void Tick() {
        p_.Tick([](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        UpdatePole();
        for (int d = 0; d < 2; ++d) {
            // A second pole after DIFF's smoother: a jump starts g without a kink.
            const float gT = kAbyssGainPerDiff * p_.Smoothed(uint8_t(btparam::kAbyssDiffA + d));
            const float g = gain_[d].g1 + (gT - gain_[d].g1) * (1.0f / float(kEaseChunks));
            if (!SameBits(g, gain_[d].g1) || gain_[d].moving) gain_[d].Ramp(g);  // once more when g stops
            size_[d].Process(sizeT_[d], gc_.aSize, gc_.b, sizeRate_[d], 1e-6f);
            bool beyond = false;
            for (int k = 0; k < kAbyssSections; ++k)
                beyond |= Step(walk_[d * kAbyssSections + k], depth_[d], walkStep_[k], return_[d]);
            return_[d] = beyond ? std::min(return_[d] + depthStep_ / kEaseChunks, depthStep_) : 0;
        }
        if (sizing_[0] || sizing_[1]) {
            const bool sizing[2] = {sizing_[0], sizing_[1]};
            for (int d = 0; d < 2; ++d) sizing_[d] = sizing[d] && !(IsZero(size_[d].e) && IsZero(size_[d].v));
            for (Section& s : sec_) {
                if (!sizing[s.diffusor]) continue;
                const int32_t left = Trim(s) - s.trim;
                s.trim += std::clamp(left, -kTrimStep, kTrimStep);
                sizing_[s.diffusor] |= left != 0;  // until every section is on its whole sample
                s.base = Base(s);
            }
        }
        for (Section& s : sec_) {
            s.w = s.w + kChunk == s.cap ? 0 : s.w + kChunk;
            Aim(s, s.base + uint32_t(walk_[s.walk].pos));
        }
    }

    // One chunk of a walk. A position beyond a smaller depth (returned: whether it is) comes back faster than it walks,
    // at up to `fast`, slowing as it arrives.
    [[gnu::always_inline]] inline bool Step(Walk& w, int32_t depth, int32_t step, int32_t fast) {
        // The next target on arrival, or when DEPTH fell below the one it was heading for.
        if (w.pos == w.target || w.target > depth) w.target = std::min(int32_t(rng_.Uniform() * float(depth)), depth);
        const bool beyond = w.pos > depth;
        if (beyond) step = std::max(step, std::min(fast, (w.pos - depth) / kEaseChunks));
        w.pos += std::clamp(w.target - w.pos, -step, step);
        return beyond;
    }

    // The cache lines the section's reads touch.
    [[gnu::always_inline]] static inline void Preload(const Section& s) {
        const float* const p = s.buf + s.r;
        __builtin_prefetch(p);
        __builtin_prefetch(p + 8);
        __builtin_prefetch(p + 16);
    }

    // The chunk's reads from s.r on, contiguous.
    [[gnu::always_inline]] static inline const float* Window(const Section& s, float* copy) {
        if (s.r + kWindow <= s.cap) return s.buf + s.r;
        for (int j = 0; j < kWindow; ++j) copy[j] = s.buf[s.r + j < s.cap ? s.r + j : s.r + j - s.cap];
        return copy;
    }

    // a b + c, rounded once where the hardware fuses it (the Seed), wherever the compiler puts it.
    [[gnu::always_inline]] static inline float MulAdd(float a, float b, float c) {
#ifdef __FP_FAST_FMAF
        return __builtin_fmaf(a, b, c);
#else
        return a * b + c;
#endif
    }

    // N samples of an allpass, x in place: reads a (older) and b, a's weight f, the gains g and c, the line's writes to
    // wr. Stage by stage, so at N = 4 the samples' results do not wait on each other.
    template <int N>
    [[gnu::always_inline]] static inline void Pass(const float (&a)[N], const float (&b)[N], const float (&f)[N],
                                                   const float (&g)[N], const float (&c)[N], float* __restrict x,
                                                   float* __restrict wr) {
        float v[N], w[N];
        for (int j = 0; j < N; ++j) v[j] = MulAdd(f[j], a[j] - b[j], b[j]);
        for (int j = 0; j < N; ++j) w[j] = MulAdd(g[j], v[j], c[j] * x[j]);
        for (int j = 0; j < N; ++j) x[j] = MulAdd(c[j], v[j], -(g[j] * x[j]));
        for (int j = 0; j < N; ++j) wr[j] = w[j];
    }

    // A whole chunk of one section, x in place; its reads step one sample at a time, its gains rest.
    [[gnu::always_inline]] static inline void RunSteady(const Section& s, float g, float c, float* __restrict x) {
        float copy[kWindow];
        const float* __restrict rd = Window(s, copy);
        float* __restrict wr = s.buf + s.w;
        const float df = s.df;
        float f0 = s.f, b0 = *rd++;
#pragma GCC unroll 4
        for (int j = 0; j < kChunk; j += 4, x += 4, rd += 4, wr += 4) {
            const float b1 = rd[0], b2 = rd[1], b3 = rd[2], b4 = rd[3];
            const float f1 = f0 + df, f2 = f1 + df, f3 = f2 + df;
            Pass<4>({b0, b1, b2, b3}, {b1, b2, b3, b4}, {f0, f1, f2, f3}, {g, g, g, g}, {c, c, c, c}, x,
                    wr);
            b0 = b4;
            f0 = f3 + df;
        }
    }

    // Samples [from, from + n) of a chunk of one section, x[0, n) in place, gains per sample; the reads skip or
    // repeat a sample where the weight leaves [0, 1).
    BT_ITCM_REVERB(abyss) static void RunAny(const Section& s, const Gain& gain, float* __restrict x, int from,
                                                 int n) {
        float copy[kWindow];
        const float* __restrict rd = Window(s, copy) + from;
        float* __restrict wr = s.buf + s.w + from;
        const int32_t step = int32_t(s.df * kWeightOne);
        int32_t f = int32_t(s.f * kWeightOne) + from * step;
        const float *__restrict g = gain.g + from, *__restrict c = gain.c + from;
        const auto older = [&](int j) { return rd + j - ((f + j * step) >> kWeightBits); };
        const auto weight = [&](int j) {
            return float((f + j * step) & ((1 << kWeightBits) - 1)) * (1.0f / kWeightOne);
        };
        for (; n >= 4; n -= 4, rd += 4, g += 4, c += 4, x += 4, wr += 4, f += 4 * step) {
            const float *const p0 = older(0), *const p1 = older(1), *const p2 = older(2), *const p3 = older(3);
            Pass<4>({p0[0], p1[0], p2[0], p3[0]}, {p0[1], p1[1], p2[1], p3[1]},
                    {weight(0), weight(1), weight(2), weight(3)}, {g[0], g[1], g[2], g[3]},
                    {c[0], c[1], c[2], c[3]}, x, wr);
        }
        for (; n > 0; --n, ++rd, ++g, ++c, ++x, ++wr, f += step)
            Pass<1>({older(0)[0]}, {older(0)[1]}, {weight(0)}, {g[0]}, {c[0]}, x, wr);
    }

    // HICUT over c samples from state z; returns the new state.
    [[gnu::always_inline]] inline float HighCut(float z, float* x, int c) const {
        const float a = a_, p = 1.0f - a_;
        for (int j = 0; j < c; ++j) x[j] = z = MulAdd(a, x[j], p * z);
        return z;
    }

    float fs_ = 0.0f;  // Init
    Section sec_[kAbyssLines] = {};  // in kAbyssOrder
    Gain gain_[2] = {};                  // per diffusor
    // HICUT: target (ln Hz), coefficient, the smoothed ln Hz it was computed from.
    float hicutT_ = 0.0f, a_ = 1.0f, poleIn_[1] = {};
    float z_[2][2] = {};               // HICUT's state [diffusor][side]
    int phase_ = 0;                    // samples into the chunk
    // The walks [diffusor x 8 + section].
    Walk walk_[2 * kAbyssSections] = {};
    // x kAbyssOne, steps per chunk: DEPTH, the walks' speeds, the return's limit (GLIDE) and its speed now.
    int32_t depth_[2] = {}, walkStep_[kAbyssSections] = {}, depthStep_ = 0, return_[2] = {};
    XorShift32 rng_{1u};
    // SIZE per diffusor: target (1 = 100 %), glide, its limit per chunk, whether delays still follow it.
    float sizeT_[2] = {1.0f, 1.0f}, sizeRate_[2] = {};
    Glide size_[2];
    GlideCoefs gc_;
    bool sizing_[2] = {};
    Params p_;  // smoothed: DIFF, HICUT
};

}  // namespace btdsp
