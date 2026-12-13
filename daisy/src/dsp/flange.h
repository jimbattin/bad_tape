// The Space Flange (reverb_algo 2 while reverb_up is the Space Flange): a native port of the reference unit's swept
// reverb algorithm, with the reference preset's stored values as its defaults (no patches or soft functions): FEEDBACK
// -84 %, MASTER DELAY 100 %, MASTER RATE 3, MASTER DEPTH 100 %, MIX 100 %, in and out 0 dB, GLIDE RATE 25.00, DELAY
// GLIDING on, DELAY 0,0,0,0,0,200 ms, DEPTH 6,6,6,6,6,40 ms, RATE 9,8,7,10,9,9. The network is read from the
// signal-processor programs the algorithm loads, the control laws from the host code; reverb_up picks it against the
// Canyon (canyon.h), exactly as reverb_mid picks the RMX against the Hall.
//
// How it flanges: lines 1-5 sit at their region offsets alone (0.11-1.16 ms) and sweep 6 ms under -84 % feedback, a
// moving comb; the outputs are L = line 2 and R = line 1. Line 6 is a 200 ms echo through the matrix, so the decay is a
// train of flanged 200 ms echoes: -30.8 dB/s on the reference (a 50 ms noise burst, the (L + R) fold's energy in 200 ms
// windows, a line over windows 1-10; -30.7 dB/s on a later revision; -28.7 dB/s here). MASTER DELAY moves only line 6.
// Space (knob 3, params.h Links): below noon it scales the flange (MASTER DEPTH 25-100 %, FEEDBACK -50 to -84 %);
// above noon it adds a tail (FEEDBACK to -95 %, DELAY 5 to 120 ms, a second long line); OUT TRIM holds the wet level.
//
// Structure: six delay lines, no damping or filtering anywhere, each read by linear interpolation between two adjacent
// words (Line::Read). Per sample, with y_j line j's read and x the input (trimmed):
//     w_k = 0.5 x + c sum_j M[k][j] y_j,   line k <- clip(w_k, +-1)
// M is the reference's matrix (kFlangeM): M M^T = 9/8 I, so kFlangeMatrixScale x M is orthogonal. The host writes c =
// FEEDBACK x kFlangeMatrixScale / 100, so the loop gain per pass is exactly FEEDBACK / 100 and +-100 % is lossless (an
// infinite hold), as on the reference unit; the line writes saturate at full scale as the reference's do. Output: L =
// y_2 (line index 1), R = y_1 (index 0), 100 % wet, crossfaded with the dry by MIX (linear), then OUT TRIM.
//
// Lines: D_j = (DELAY j x MASTER DELAY / 100 x kFlangeMsScale ms) + (kFlangeRegion[j] + kFlangePipeline) ROM samples
// (each line's region offset in delay memory, and the reference's pipeline: every line's loop is D + 4 frames), all at
// the reference's 44.1 kHz and converted to seconds. Sweep: D_j walks between its base B_j and B_j + R_j, R_j = DEPTH j
// x MASTER DEPTH / 100 x kFlangeMsScale ms. The walk moves D_j at a constant slope kFlangeSlope x RATE j x MASTER RATE
// seconds per second toward a target B_j + r R_j; on reaching it, it draws the next, r = |int16(a)| / 32768 from the
// reference's cat map (b += a; a += b on uint16, seeded a = 0x0011, b = 0x000D, one step a draw).
// Glide (DELAY GLIDING on): a base change slews each line it moves linearly to its new base at kFlangeGlideSlope x
// GLIDE RATE seconds per second (at least kFlangeGlideMin of it), that line's walk suspended until it arrives; the
// other lines keep walking. Gliding off: a base change of more than half a sample cross-fades over kFlangeJumpS to the
// new base.
// Reads: Line::Read through Tap, positions kept in double so the slowest walk (RATE 1 x MASTER RATE 1: 3e-5 samples per
// sample) never falls under float resolution.
//
// Deviations from the reference: 48 kHz in float (the times are kept in seconds; no 16-bit truncation); a glide suspends
// only the walks of the lines it moves, each resuming when its line arrives (the ROM suspends every walk during any
// glide and restarts them all by a timer estimate, never below GLIDE RATE 1.00: a knob 3 move above noon would snap
// the flange's sweep back to its bases); a base change with gliding off cross-fades instead of jumping (no clicks);
// parameters smooth at the control rate; the walks' targets are continuous (the ROM's are whole samples); the PRNG
// steps once a draw (the ROM steps it twice every 3 frames); the REPEAT (hold) and the input mode are left out
// (neither is a preset parameter); the output gain is normalised (kFlangeOutGain: wet RMS = input RMS on noise at the
// defaults).
// flange_space (knob 3) is not a DSP parameter: the store turns it into FEEDBACK, MASTER DEPTH, DELAY 5 and OUT TRIM
// (params.h Links).
// Everything counts samples, so the output does not depend on how the caller splits its blocks. No libDaisy, no
// allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "../memory.h"
#include "../params.h"
#include "reverb.h"

namespace btdsp {

constexpr int kFlangeLines = 6;
constexpr float kFlangeRomRate = 44100.0f;         // the reference's rate: ROM sample counts convert with it
constexpr float kFlangeMsScale = 0.995663f;        // the ROM's delay and depth law: R15(ms x 44, 327 x pct) at 44.1 kHz
constexpr float kFlangeRegion[kFlangeLines] = {47, 13, 5, 1, 23, 17};  // the ROM's region offsets, ROM samples
constexpr float kFlangePipeline = 4.0f;            // the reference's pipeline: every line's loop is D + 4 ROM samples
constexpr float kFlangeSlope = 3.33313e-5f;        // the walk's slope (s/s) per unit of RATE x MASTER RATE
constexpr float kFlangeGlideSlope = 3.33323e-3f;   // the glide's slope (s/s) per unit of GLIDE RATE
constexpr float kFlangeGlideMin = 0.21f;           // the ROM's smallest nonzero glide step: GLIDE RATE 0 glides at this
constexpr float kFlangeMatrixScale = 0.94280904f;  // 2 sqrt 2 / 3: the reference's matrix x this is orthogonal
// The reference's feedback matrix: row k is line k's input, column j the read y_j.
constexpr float kFlangeM[kFlangeLines][kFlangeLines] = {
    {-0.25f, +0.25f, +0.50f, +0.50f, +0.50f, +0.50f}, {-0.50f, +0.50f, +0.25f, +0.25f, -0.50f, -0.50f},
    {+0.25f, +0.25f, +0.50f, -0.50f, +0.50f, -0.50f}, {+0.50f, +0.50f, +0.25f, -0.25f, -0.50f, +0.50f},
    {+0.50f, +0.50f, -0.50f, +0.50f, +0.25f, -0.25f}, {+0.50f, -0.50f, +0.50f, +0.50f, -0.25f, -0.25f}};
constexpr float kFlangeJumpS = 0.02f;  // DELAY GLIDING off: the base cross-fade
// Wet RMS = input RMS on white noise at the defaults (Flange.WetLevelMatchesInputAtDefaults).
constexpr float kFlangeOutGain = 1.63f;
// Line capacities in 48 kHz floats (the layout's design rate): a line holds the largest delay, its depth and its
// region offset and pipeline.
constexpr int kFlangeLineCap =
    int(((btparam::kParams[btparam::kFlangeDelay1].max + btparam::kParams[btparam::kFlangeDepth1].max) * kFlangeMsScale *
             1e-3f +
         (47.0f + kFlangePipeline) / kFlangeRomRate) *
        48000.0f) +
    4;
constexpr size_t kFlangeFastFloats = size_t(kFlangeLines - 1) * size_t(kFlangeLineCap);  // lines 0-4
constexpr size_t kFlangeSlowFloats = size_t(kFlangeLineCap);                            // line 5

class Flange final : public Reverb {
public:
    void Init(float sampleRate, const ReverbPool& pool) override {
        fs_ = sampleRate;
        float* f = pool.fast;
        for (int j = 0; j < kFlangeLines - 1; ++j) Carve(f, line_[j], kFlangeLineCap);
        float* s = pool.slow;
        Carve(s, line_[kFlangeLines - 1], kFlangeLineCap);
        fadeLen_ = std::max(1, int(kFlangeJumpS * fs_));
        Params::ForEachDefault([this](uint8_t id, float v) { SetParam(id, v); });
        Reset();
        Snap();
    }

    void Reset() override {
        for (int j = 0; j < kFlangeLines; ++j) {
            fade_[j] = Crossfade{};
            vel_[j] = 0.0;
            gliding_[j] = false;
        }
        prngA_ = 0x0011;
        prngB_ = 0x000D;
        ctl_ = 1;
    }

    void SetParam(uint8_t id, float v) override {
        using namespace btparam;
        if (!Params::Owns(id)) return;
        p_.Set(id, v);
        if (id == kFlangeMasterDelay || (id >= kFlangeDelay1 && id <= kFlangeDelay6)) {
            for (int j = 0; j < kFlangeLines; ++j) {
                const double ms = double(p_.T(uint8_t(kFlangeDelay1 + j))) * double(p_.T(kFlangeMasterDelay)) / 100.0 *
                                  double(kFlangeMsScale);
                baseT_[j] = (ms * 1e-3 + double(kFlangeRegion[j] + kFlangePipeline) / double(kFlangeRomRate)) * double(fs_);
            }
        } else if (id == kFlangeGlideRate) {
            glideSpeed_ = double(kFlangeGlideSlope) * double(std::max(v, kFlangeGlideMin));
        } else if (id == kFlangeInTrim) {
            inT_ = DbToGain(v);
        } else if (id == kFlangeOutTrim) {
            outT_ = DbToGain(v);
        }
    }

    void Snap() override {
        p_.Snap(fs_, [](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        for (int j = 0; j < kFlangeLines; ++j) {
            base_[j] = pos_[j] = tgt_[j] = lo_[j] = hi_[j] = baseT_[j];
            vel_[j] = 0.0;
            fade_[j] = Crossfade{};
            gliding_[j] = false;
        }
        Update();
        g_.Snap();
        mix_.Snap();
        in_.Snap();
        out_.Snap();
    }

    BT_ITCM_REVERB(flange) void Process(const float* in, float* outL, float* outR, size_t n) override {
        for (size_t i = 0; i < n; ++i) {
            if (--ctl_ == 0) {
                ctl_ = kReverbControlInterval;
                Tick();
            }
            const float xt = in_.Step() * in[i];

            // Every line read before its write; each walk stops exactly at its target.
            float y[kFlangeLines];
            for (int j = 0; j < kFlangeLines; ++j) {
                pos_[j] = std::fmin(std::fmax(pos_[j] + vel_[j], lo_[j]), hi_[j]);
                y[j] = Read(j);
            }
            const float g = g_.Step() * kFlangeMatrixScale, hx = 0.5f * xt;
            for (int k = 0; k < kFlangeLines; ++k) {
                float s = 0.0f;
                for (int j = 0; j < kFlangeLines; ++j) s += kFlangeM[k][j] * y[j];
                line_[k].Write(Flush(Clamp(hx + g * s, -1.0f, 1.0f)));
            }

            const float mix = mix_.Step(), ot = out_.Step();
            const float dry = (1.0f - mix) * xt * kReverbDry, wet = mix * kFlangeOutGain;
            outL[i] = ot * (wet * y[1] + dry);
            outR[i] = ot * (wet * y[0] + dry);
        }
    }

private:
    using Params = AlgoParams<btparam::kFlangeFeedback, btparam::kFlangeDepth6>;
    static constexpr uint8_t kFirst = Params::kFirst;

    BT_ITCM_REVERB(flange) bool Gliding() const { return p_.T(btparam::kFlangeDelayGliding) > 0.5f; }

    // Line j at its current delay; called once per sample, before the line's write.
    BT_ITCM_REVERB(flange) float Read(int j) {
        float y = Tap(line_[j], float(pos_[j]), 1.0f);
        Crossfade& f = fade_[j];
        if (f.on) {
            y = f.Mix(Tap(line_[j], old_[j], 1.0f), y);
            f.Advance();
        }
        return y;
    }

    // What smoother i (a table smoothMs) chases: the trims as linear gains, the rest in their units (FEEDBACK is
    // signed already).
    BT_ITCM_REVERB(flange) float Target(int i) const {
        using namespace btparam;
        const int id = kFirst + i;
        if (id == kFlangeInTrim) return inT_;
        if (id == kFlangeOutTrim) return outT_;
        return p_.At(i);
    }

    BT_ITCM_REVERB(flange) void Tick() {
        p_.Tick([](int i) { return Params::Smooths(i); }, [this](int i) { return Target(i); });
        Update();
        Steer();
    }

    // The ramp targets, the walk slopes and the sweep ranges from the smoothed values.
    BT_ITCM_REVERB(flange) void Update() {
        using namespace btparam;
        g_.Set(p_.Smoothed(kFlangeFeedback) * 0.01f);
        mix_.Set(p_.Smoothed(kFlangeMix) * 0.01f);
        in_.Set(p_.Smoothed(kFlangeInTrim));
        out_.Set(p_.Smoothed(kFlangeOutTrim));
        const double speed = double(kFlangeSlope) * double(p_.Smoothed(kFlangeMasterRate));
        const double depth = double(p_.Smoothed(kFlangeMasterDepth)) * 0.01 * double(kFlangeMsScale) * 1e-3 * double(fs_);
        for (int j = 0; j < kFlangeLines; ++j) {
            walkSpeed_[j] = speed * double(p_.Smoothed(uint8_t(kFlangeRate1 + j)));
            range_[j] = double(p_.Smoothed(uint8_t(kFlangeDepth1 + j))) * depth;
        }
    }

    // Line j to base `to` at once, with a cross-fade from where it reads now.
    BT_ITCM_REVERB(flange) void Jump(int j, double to) {
        old_[j] = float(pos_[j]);
        base_[j] = pos_[j] = tgt_[j] = to;
        fade_[j].Start(fadeLen_);
    }

    // Once per tick, after Update: per line, a base change (a glide or a jump), then its heading and slope.
    BT_ITCM_REVERB(flange) void Steer() {
        const bool glide = Gliding();
        for (int j = 0; j < kFlangeLines; ++j) {
            const bool fading = fade_[j].on;  // a change is picked up when the fade ends
            if (base_[j] != baseT_[j]) {
                if (glide) {
                    base_[j] = baseT_[j];
                    gliding_[j] = true;
                } else if (!fading) {
                    const double d = baseT_[j] - base_[j];
                    if (std::fabs(d) > 0.5) {
                        Jump(j, baseT_[j]);
                    } else {
                        base_[j] += d;
                        pos_[j] += d;
                        tgt_[j] += d;
                    }
                }
            } else if (!glide && gliding_[j] && pos_[j] != base_[j] && !fading) {  // gliding turned off mid-glide
                Jump(j, base_[j]);
            }
            // Gliding off: the glide ends, unless the line is mid cross-fade and cannot jump yet (pending).
            if (!glide && !(fading && gliding_[j] && pos_[j] != base_[j])) gliding_[j] = false;
            if (gliding_[j] && pos_[j] == base_[j]) gliding_[j] = false;  // arrived: its walk resumes

            double speed;
            if (gliding_[j]) {
                tgt_[j] = base_[j];
                speed = glideSpeed_;
            } else {
                if (pos_[j] == tgt_[j]) {
                    prngB_ = uint16_t(prngB_ + prngA_);
                    prngA_ = uint16_t(prngA_ + prngB_);
                    const double r = double(std::abs(int(int16_t(prngA_)))) * (1.0 / 32768.0);
                    tgt_[j] = base_[j] + r * range_[j];
                }
                speed = walkSpeed_[j];
            }
            vel_[j] = tgt_[j] > pos_[j] ? speed : -speed;
            lo_[j] = std::fmin(pos_[j], tgt_[j]);
            hi_[j] = std::fmax(pos_[j], tgt_[j]);
        }
    }

    float fs_ = 0.0f;  // Init
    // Lines.
    Line line_[kFlangeLines];
    // Parameters: table values and smoothers.
    Params p_;  // smoothers only for the Smooths() ids; FEEDBACK signed, the trims linear
    float inT_ = 1.0f, outT_ = 1.0f;
    // Delays in samples (double: the slowest walk steps under float resolution at a few thousand samples). baseT_: the
    // base the parameters give; base_: the base the walks and glides are relative to; pos_: the read delay; tgt_: where
    // it is heading; vel_: its step per sample; lo_, hi_: pos_'s bounds until the next tick (min and max of its
    // position and target at the tick).
    double baseT_[kFlangeLines] = {}, base_[kFlangeLines] = {}, pos_[kFlangeLines] = {}, tgt_[kFlangeLines] = {};
    double vel_[kFlangeLines] = {}, lo_[kFlangeLines] = {}, hi_[kFlangeLines] = {};
    double walkSpeed_[kFlangeLines] = {}, range_[kFlangeLines] = {}, glideSpeed_ = 0.0;  // samples per sample, samples
    float old_[kFlangeLines] = {};  // a base jump's cross-fade: the frozen read it fades from
    Crossfade fade_[kFlangeLines];
    bool gliding_[kFlangeLines] = {};  // line j is slewing to its base, its walk suspended
    uint16_t prngA_ = 0x0011, prngB_ = 0x000D;
    int fadeLen_ = 1, ctl_ = 1;
    // Ramped per sample (Update sets their targets).
    ReverbTickRamp g_, mix_, in_, out_;
};

}  // namespace btdsp
