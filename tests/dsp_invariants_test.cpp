// The engine invariants every DSP stage meets: block-size independence, finite output with no subnormals, bounded
// impulse response, and no click when a parameter that can act on the stage jumps between its extremes; the rest
// provably inert. Stages are exercised through the engine with one parameter set; StageTypes lists them.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "test_util.h"

namespace {

using namespace bttest;
using namespace btparam;

// The engine with parameter Id at Value, Id2 at Value2 and Id3 at Value3 before the first Process (an id of -1: left
// at its default).
template <int Id, int Value, int Id2 = -1, int Value2 = 0, int Id3 = -1, int Value3 = 0> struct Stage : EngineRig {
    Stage() {
        if (Id >= 0) Set(uint8_t(Id), float(Value));
        if (Id2 >= 0) Set(uint8_t(Id2), float(Value2));
        if (Id3 >= 0) Set(uint8_t(Id3), float(Value3));
    }
};

// The EQ on at eq_position Position, every section live: low +8, bell 1 +9, high -6, bell 2 -6, bell 3 +4 at Q 4.
template <int Position> struct EqStage : EngineRig {
    EqStage() {
        Set(kEqEnable, 1.0f);
        Set(kEqPosition, float(Position));
        Set(kEqLowGain, 8.0f);
        Set(kEqMidGain1, 9.0f);
        Set(kEqHighGain, -6.0f);
        Set(kEqMidGain2, -6.0f);
        Set(kEqMidGain3, 4.0f);
        Set(kEqMidQ3, 4.0f);
    }
};

// The defaults (tape, color 0); knob 6 fully clockwise on each delay type (tape age 1 and the BBD fully degraded, each
// in the loop, delay_tape_scope / delay_bbd_scope repeats (the default), and on the input, all; the bitcrush at its
// maximum in the loop, delay_crush_scope repeats, and on the input, delay_crush_scope all) and the BBD at color 0;
// delay_mode reverse (reverb grains); the Plate (reverb_algo 0), the Canyon (reverb_algo 2) and the Space Flange
// (reverb_up 1); Massive (reverb_mid 2), Bloom (reverb_mid 6) and Abyss (reverb_mid 7) with their gates on; the EQ
// on, pre and post; sound on sound on in overdub (the rig's short line clamps the loop to 0.34 s) and in 501, and on in
// 301, 501 and overdub with delay_mode reverse (the SOS reverse grains); the middle algorithm's gate on; the digital
// type with glitches at 120 a minute (knob 6 at 0); all three tape heads at 25 % feedback, at RE-301 spacing forward and
// at RE-201 spacing in reverse; all four Multivox heads heard and feeding the loop at the default 35 % feedback, forward
// and in reverse;
// the Binson in swell with heads 1 and 3 heard (all four feeding the loop: the loop split) at the default feedback,
// and with head 1 heard in reverse.
// NoClickOnParamJump also jumps delay_type 0 -> 2 and reverb_algo 0 -> 2 on every stage, and every EQ
// parameter with the EQ live in both places.
using StageTypes =
    ::testing::Types<Stage<-1, 0>, Stage<kDelayColor, 100>, Stage<kDelayColor, 100, kDelayTapeScope, 1>,
                     Stage<kDelayType, 2, kDelayColor, 100>, Stage<kDelayType, 2, kDelayCrushGlitchRate, 120>,
                     Stage<kDelayType, 2, kDelayColor, 100, kDelayCrushScope, 1>, Stage<kDelayType, 0>,
                     Stage<kDelayType, 0, kDelayColor, 100>, Stage<kDelayType, 0, kDelayColor, 100, kDelayBbdScope, 1>,
                     Stage<kDelayMode, 0>, Stage<kReverbAlgo, 0>, Stage<kReverbAlgo, 2>,
                     Stage<kReverbAlgo, 2, kReverbUp, 1>, EqStage<0>, EqStage<1>,
                     Stage<kDelaySosMode, 3, kDelaySos, 1, kDelaySosFeedback, 50>,
                     Stage<kDelaySosMode, 2, kDelaySos, 1>, Stage<kDelaySosMode, 1, kDelaySos, 1, kDelayMode, 0>,
                     Stage<kDelaySosMode, 2, kDelaySos, 1, kDelayMode, 0>,
                     Stage<kDelaySosMode, 3, kDelaySos, 1, kDelayMode, 0>, Stage<kHallGate, 1>,
                     Stage<kReverbMid, 0, kRmxGate, 1>, Stage<kReverbMid, 2, kMassiveGate, 1>,
                     Stage<kReverbMid, 6, kBloomGate, 1>, Stage<kReverbMid, 7, kAbyssGate, 1>,
                     Stage<kDelayTapeHeads, 7, kDelayTapeSpacing, 1, kDelayFeedback, 25>,
                     Stage<kDelayTapeHeads, 7, kDelayFeedback, 25, kDelayMode, 0>,
                     Stage<kDelayTapeHeads, 15, kDelayTapeSpacing, 2, kDelayTapeRepeatHeads, 15>,
                     Stage<kDelayTapeHeads, 15, kDelayTapeSpacing, 2, kDelayMode, 0>,
                     Stage<kDelayTapeHeads, 5, kDelayTapeSpacing, 3, kDelayTapeBinsonMode, 2>,
                     Stage<kDelayTapeSpacing, 3, kDelayTapeBinsonMode, 2, kDelayMode, 0>>;

// Processes in[from, to) into out in chunks of block.
template <class S> void Run(S& s, const std::vector<float>& in, std::vector<float>& out, size_t from, size_t to,
                            size_t block) {
    for (size_t i = from; i < to; i += block) s.Process(in.data() + i, out.data() + i, std::min(block, to - i));
}

// A fresh stage over the whole input.
template <class S> std::vector<float> Render(const std::vector<float>& in, size_t block) {
    S s;
    std::vector<float> out(in.size());
    Run(s, in, out, 0, in.size(), block);
    return out;
}

static_assert(kDelaySosLevel == kDelaySosMode + 5, "the SOS settings are contiguous");
static_assert(kDelayDuckRelease == kDelayDuckThreshold + 2, "the duck settings are contiguous");
static_assert(kReverbGateSync == kReverbGateThreshold + 3, "the reverb gate settings are contiguous");
static_assert(kDelayTapeDropouts == kDelayTapeWow + 6, "the tape color settings are contiguous");
static_assert(kDelayCrushGlitchLength == kDelayCrushGlitchMinTime + 7, "the glitch settings are contiguous");

// Whether parameter d can change the output in a stage configured like e. Rejected:
// - the store's own: the Space macros (their links write other parameters), preset and preset_glide, and the knob,
//   switch, FS2, pedal and MIDI IN assignments;
// - each algorithm's parameters while another runs, the EQ's while eq_enable is off, out_r (the rigs render OUT L);
// - reverb_down, reverb_mid and reverb_up but the running position's; the shared reverb gate settings while the
//   running algorithm's gate is off; the duck settings while the delay type's ducker is off; the SOS settings while
//   delay_sos is off;
// - each delay type's delay_bbd_ / delay_tape_ / delay_crush_ parameters while another type runs; on tape, the repeat
//   heads but at spacing 2, the Binson mode but at spacing 3, and the color settings (wow .. dropouts, scope) at
//   delay_color 0; on digital, the glitch settings (min time .. length) while glitches neither run by time nor sync.
// UnsweptParamsAreInert checks every parameter this rejects.
bool Live(const btdsp::Engine& e, const ParamDef& d) {
    const auto on = [&e](uint8_t id) { return e.Param(id) > 0.5f; };
    if (IsSpace(d.id) || d.id == kPreset || d.id == kPresetGlide) return false;
    switch (d.group) {
        case Group::kKnobs:
        case Group::kMidi: return false;
        case Group::kHall: return e.Param(kReverbAlgo) == 1.0f && e.Param(kReverbMid) == 1.0f;
        case Group::kRmx: return e.Param(kReverbAlgo) == 1.0f && e.Param(kReverbMid) == 0.0f;
        case Group::kPlate: return e.Param(kReverbAlgo) == 0.0f;
        case Group::kCanyon: return e.Param(kReverbAlgo) == 2.0f && e.Param(kReverbUp) == 0.0f;
        case Group::kFlange: return e.Param(kReverbAlgo) == 2.0f && e.Param(kReverbUp) == 1.0f;
        case Group::kMassive: return e.Param(kReverbAlgo) == 1.0f && e.Param(kReverbMid) == 2.0f;
        case Group::kBloom: return e.Param(kReverbAlgo) == 1.0f && e.Param(kReverbMid) == 6.0f;
        case Group::kAbyss: return e.Param(kReverbAlgo) == 1.0f && e.Param(kReverbMid) == 7.0f;
        case Group::kEq: return d.id == kEqEnable || e.Param(kEqEnable) == 1.0f;
        default: break;
    }
    if (d.id == kOutR) return false;
    if (d.id == kReverbDown || d.id == kReverbMid || d.id == kReverbUp)
        return d.id == PositionParam(btctl::ToAlgo(uint8_t(e.Param(kReverbAlgo))));
    if (d.id >= kReverbGateThreshold && d.id <= kReverbGateSync) {
        const btctl::Verb running = btctl::ToVerb(uint8_t(e.Param(kReverbAlgo)), uint8_t(e.Param(kReverbDown)),
                                                  uint8_t(e.Param(kReverbMid)), uint8_t(e.Param(kReverbUp)));
        return on(GateParam(running));
    }
    const float type = e.Param(kDelayType);
    if (d.id >= kDelayDuckThreshold && d.id <= kDelayDuckRelease)
        return on(type == 0.0f ? kDelayBbdDuck : type == 1.0f ? kDelayTapeDuck : kDelayCrushDuck);
    if (d.id >= kDelaySosMode && d.id <= kDelaySosLevel && d.id != kDelaySos) return on(kDelaySos);
    const auto prefixed = [&d](const char* p) { return std::strncmp(d.name, p, std::strlen(p)) == 0; };
    if (prefixed("delay_bbd_")) return type == 0.0f;
    if (prefixed("delay_tape_")) {
        if (type != 1.0f) return false;
        const float spacing = e.Param(kDelayTapeSpacing);
        if (d.id == kDelayTapeRepeatHeads) return spacing == 2.0f;
        if (d.id == kDelayTapeBinsonMode) return spacing == 3.0f;
        if ((d.id >= kDelayTapeWow && d.id <= kDelayTapeDropouts) || d.id == kDelayTapeScope)
            return e.Param(kDelayColor) > 0.0f;
        return true;
    }
    if (prefixed("delay_crush_")) {
        if (type != 2.0f) return false;
        if (d.id >= kDelayCrushGlitchMinTime && d.id <= kDelayCrushGlitchLength)
            return e.Param(kDelayCrushGlitchRate) > 0.0f || on(kDelayCrushGlitchSync);
        return true;
    }
    return true;
}

}  // namespace

template <class S> class DspInvariants : public ::testing::Test {};
TYPED_TEST_SUITE(DspInvariants, StageTypes);

TYPED_TEST(DspInvariants, BlockSizeIndependent) {
    const std::vector<float> in = Noise(size_t(kFs), 0.5f, 1);
    const std::vector<float> ref = Render<TypeParam>(in, 1);
    for (size_t block : {48u, 64u}) {
        const std::vector<float> y = Render<TypeParam>(in, block);
        EXPECT_EQ(std::memcmp(ref.data(), y.data(), ref.size() * sizeof(float)), 0) << "block " << block;
    }
}

TYPED_TEST(DspInvariants, FiniteNoSubnormal) {
    const size_t n = size_t(2 * kFs);
    const std::vector<std::vector<float>> inputs = {std::vector<float>(n, 0.0f), Noise(n, 1.0f, 2),
                                                    std::vector<float>(n, 1.0f), std::vector<float>(n, -1.0f)};
    for (size_t k = 0; k < inputs.size(); ++k) {
        const std::vector<float> y = Render<TypeParam>(inputs[k], 48);
        size_t bad = 0;
        for (float v : y) bad += !std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL;
        EXPECT_EQ(bad, 0u) << "input " << k << " (silence, noise, DC +1, DC -1)";
    }
}

TYPED_TEST(DspInvariants, ImpulseBounded) {
    std::vector<float> in(size_t(1 + 5 * kFs), 0.0f);
    in[0] = 1.0f;
    const std::vector<float> y = Render<TypeParam>(in, 48);
    float peak = 0.0f;
    for (float v : y) peak = std::max(peak, std::fabs(v));
    EXPECT_LE(peak, 4.0f);
    const size_t half = size_t(kFs / 2);
    EXPECT_LE(Rms(y, y.size() - half, y.size()), Rms(y, 0, half) + 1e-12f);
}

TYPED_TEST(DspInvariants, NoClickOnParamJump) {
    const size_t half = size_t(kFs / 2);
    const std::vector<float> in = Sine(2 * half, 220.0f, 0.25f);
    const TypeParam probe;
    for (const btparam::ParamDef& d : btparam::kParams) {
        if (!Live(probe.e, d)) continue;
        SCOPED_TRACE(d.name);
        std::vector<float> held[2];
        for (int e = 0; e < 2; ++e) {
            TypeParam s;
            s.Set(d.id, e ? d.max : d.min);
            held[e].resize(in.size());
            Run(s, in, held[e], 0, in.size(), 48);
        }
        TypeParam s;
        s.Set(d.id, d.min);
        std::vector<float> jump(in.size());
        Run(s, in, jump, 0, half, 48);
        s.Set(d.id, d.max);
        Run(s, in, jump, half, in.size(), 48);
        EXPECT_LE(Click(jump), 2.0f * std::max(Click(held[0]), Click(held[1])) + 1e-3f);
    }
}

// The parameters NoClickOnParamJump skips do nothing here: all of them at their minimum, then all at their maximum,
// leave the output bit-identical to the stage's own.
TYPED_TEST(DspInvariants, UnsweptParamsAreInert) {
    const std::vector<float> in = Sine(size_t(kFs), 220.0f, 0.25f);
    const std::vector<float> ref = Render<TypeParam>(in, 48);
    for (int e = 0; e < 2; ++e) {
        TypeParam s;
        for (const ParamDef& d : kParams)
            if (!Live(s.e, d)) s.Set(d.id, e ? d.max : d.min);
        std::vector<float> y(in.size());
        Run(s, in, y, 0, in.size(), 48);
        EXPECT_EQ(std::memcmp(ref.data(), y.data(), ref.size() * sizeof(float)), 0) << (e ? "max" : "min");
    }
}
