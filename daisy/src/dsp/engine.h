// The DSP chain (daisy/README.md "Signal flow"): EQ -> delay -> reverb on the left input, or delay -> reverb -> EQ.
// No libDaisy, no allocation: the same code runs in the firmware's audio callback (daisy/src/bad_tape.cpp), the bench
// (daisy/src/bench.cpp), the host render (host/render.cpp) and under the tests.
//
// EQ (eq.h, off by default): eq_position puts it pre, where it feeds the delay, both dry paths and the reverb, or post,
// where it takes the mixed output (tails included). A placement change fades the EQ out, moves it on a chunk boundary
// and fades it back in.
//
// Delay (delay.h): delay_type (factory SW2) picks its character and delay_color (knob 6, 0 none .. 100 % full) colors
// it: BBD (bbd.h, after the Deluxe Memory Man: compander with pre- and de-emphasis, clocked sample-and-hold with
// transfer loss, filters, a feedback path that darkens every repeat, overload, noise; its base character stays at 0;
// and a triangle clock LFO (delay_bbd_mod_rate, delay_bbd_mod_depth) that bends the pitch regardless of color), tape
// (tape.h: wow and flutter, saturation, HF loss, LF bump, gated hiss, dropouts; and up to four playback heads,
// delay_tape_heads at delay_tape_spacing: RE-201, RE-301, Multivox or Binson, delay.h) or digital (crush.h: bitcrush,
// with glitch.h's glitches replacing its amount at random or on the MIDI clock's beats). Each color sits in the feedback
// loop with its scope (delay_crush_scope, delay_tape_scope, delay_bbd_scope) at repeats (the default), or on the
// chain's input after a pre EQ with all (Delay::ColorInput), where the dry, the delay and every reverb input take it;
// tape wow and flutter and the BBD clock LFO stay on the repeats. Tape and BBD glide the pitch on a time change;
// digital crossfades. delay_mode reverse plays every repeat backwards in windows as long as the delay time, and the SOS
// head backwards (delay.h); forward and reverse crossfade at a switch. delay_mode off stops recording new input while
// the repeats ring out in the last direction (the reverb keeps its input). Sound on sound (delay_sos_mode, delay_sos)
// adds one more head on a long second line (delay.h) into the delay's wet. Ducking (delay_bbd_duck, delay_tape_duck,
// delay_crush_duck for the delay type; delay_duck_threshold, _depth, _release) turns the delay's wet down while the raw
// input is above the threshold (duck.h); the delay mix, OUT R's delay wet, the reverb's input and bypass tails all take
// the ducked wet.
//
// Mixes: the delay mixed by delay_mix, then the reverb reverb_algo selects (its position's algorithm: reverb_down's,
// reverb_mid's or reverb_up's, any of plate.h, rmx.h, hall.h, massive.h, canyon.h, flange.h, bloom.h and abyss.h)
// mixed by reverb_mix.
// Both are equal-power: sqrt(1 - t) dry + sqrt(t)
// wet, t = delay_mix for knob 1 and t = reverb_mix ^ kReverbMixExp for knob 2 (dry and wet equal at reverb_mix 75 %);
// the gains (not t) are smoothed; 0 % and 100 % target exactly 1 and 0. The reverb runs at kReverbRate (half the
// chain's rate) inside a half-band decimator and interpolator (halfband.h HalfRateReverb); its wet is
// kReverbFold * (L + R) back at the chain's rate. The gate (gate.h; plate_gate, rmx_gate, hall_gate, canyon_gate,
// flange_gate, massive_gate, bloom_gate or abyss_gate, the running algorithm's; reverb_gate_threshold, _hold,
// _release, _sync) silences that wet after the reverb (the tank rings on underneath) once the raw input has stayed
// below the threshold for the hold; knob 2's wet, OUT R's reverb wet and the bypass tail all take the gated wet.
//
// Routing selects the reverb's input with a kRouteRampS crossfade: the delay's 100 % wet, the delay mix
// (default) or the dry input (through the EQ when pre, and the input colors).
//
// OUT R (out_r) with a kRouteRampS crossfade: a copy of OUT L (default); the reverb's 100 % wet
// (its input still follows routing), after neither knob 2 nor a post EQ; the delay's 100 % wet, before the mixes and a
// post EQ; or the raw input (no EQ, no input colors). Bypass does not change it: the wets carry the spilling tails.
//
// Algorithm switch: the eight algorithms share one pool (reverb_pool.h), which the engine owns, and one ITCM slot for
// their hot code (../memory.h BT_ITCM_REVERB). The engine zeroes the pool at Init, and a change of the running
// algorithm (reverb_algo between positions running different algorithms, or the running position's reverb_down,
// reverb_mid or reverb_up) ramps the reverb's input and wet down over
// kAlgoFadeSamples, zeroes the pool in slices of kPoolClearPerSample floats per sample (kAlgoClearSamples, the wet
// silent, no algorithm running; the old tail is lost), loads the new algorithm's code into the slot, swaps the
// algorithm (Reset, Snap) and ramps both back up (the new algorithm's input starts from 0, so a running signal does not enter it
// as a step). Returning to the running algorithm during the fade-out ramps straight back up with no clear; a change
// during the clear is honoured when it ends. Every algorithm receives its parameters all the time, so the one switched
// in starts at its current settings.
//
// Bypass passes the raw input (never equalised or crushed) at unity, stops recording, mutes the reverb's input and
// lets the repeats and the reverb tail spill over (dry + sqrt(mix) * delay wet + the knob 2 wet gain * reverb wet); the
// tails pass the EQ when it is post; pre, they were equalised on the way in. The reverb tail is gated (above).
//
// Priming: parameters set between Init and the first Process apply without smoothing (reverb_algo too: no fade, no
// clear).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "../controls.h"
#include "../memory.h"
#include "../params.h"
#include "delay.h"
#include "eq.h"
#include "gate.h"
#include "halfband.h"
#include "reverb_pool.h"

namespace btdsp {

constexpr float kReverbMixExp = 2.4094208f;  // ln 0.5 / ln 0.75: reverb_mix 75 % gives t = 0.5

class Engine {
public:
    static constexpr int kAlgoFadeSamples = int(0.02f * kSampleRate);  // the switch's wet ramp down and back up (20 ms)
    static constexpr size_t kPoolClearPerSample = 64;  // the switch's pool floats zeroed per sample of the clear
    // The switch's clear length, ceil((57 645 + 67 744) / kPoolClearPerSample) = 1 960 samples (~20 ms at 96 kHz):
    // the Space Flange's fast region and Abyss's slow one.
    static constexpr int kAlgoClearSamples =
        int((kReverbPoolFloats + kPoolClearPerSample - 1) / kPoolClearPerSample);

    // Every parameter at its table default. delayMem: btdsp::kDelaySamples floats; sosMem: the sound-on-sound line
    // (btdsp::kSosSamples on the Seed); reverbMem: the reverb pool (reverb_pool.h); all owned by the caller. The
    // reverbs run at sampleRate / 2. Never while Process may run: it loads each algorithm's code in turn (Init calls
    // its Snap), then the default's.
    void Init(float sampleRate, float* delayMem, SosLine sosMem, const ReverbPool& reverbMem) {
        using btctl::Verb;
        fs_ = sampleRate;
        for (const btparam::ParamDef& d : btparam::kParams) param_[d.id] = d.def;
        delay_.Init(sampleRate, delayMem, sosMem);
        for (int v = 0; v < btctl::kVerbs; ++v) {
            LoadCode(Verb(v));
            algos_[v]->Init(sampleRate * 0.5f, reverbMem);
        }
        eq_.Init(sampleRate);
        ClearPool(reverbMem, 0, kReverbPoolFloats);
        pool_ = reverbMem;
        want_ = btparam::RunningVerb(param_);
        Activate(want_);
        fade_ = kAlgoFadeSamples;
        clearPos_ = -1;
        primed_ = false;
        reverse_ = false;
        gate_.Init(sampleRate);
        clockBeatMs_ = 0.0f;
        clockBeats_ = clockOrigin_ = beatsSeen_ = 0;
    }
    // btparam::Clamp()ed; ids >= kParamCount are ignored.
    void SetParam(uint8_t id, float v) {
        using btparam::Group;
        if (id >= btparam::kParamCount) return;
        param_[id] = btparam::Clamp(btparam::kParams[id], v);
        const Group g = btparam::kParams[id].group;
        for (int a = 0; a < btctl::kVerbs; ++a)
            if (g == btparam::kVerbParams[a].group) return algos_[a]->SetParam(id, param_[id]);
        if (g == Group::kEq) eq_.SetParam(id, param_[id]);
    }
    float Param(uint8_t id) const { return id < btparam::kParamCount ? param_[id] : 0.0f; }
    // The MIDI clock's quarter note (ms), 0 none: reverb_gate_sync's beat. Any time; applies at the next Process.
    void SetClockBeatMs(float ms) { clockBeatMs_ = ms; }
    // The MIDI clock's beats (midi_clock.h ClockTracker): beats, every beat played since boot; origin, beats at its
    // last start, so the next beat is the song's beat 0. Any time; a new beats count is a beat for
    // delay_crush_glitch_sync beats at the next Process.
    void SetClockBeats(uint32_t beats, uint32_t origin) {
        clockBeats_ = beats;
        clockOrigin_ = origin;
    }

    // Any n. outR: OUT R per out_r, or nullptr for the left only (host render, tests); in may equal outL or outR (it
    // is copied into xs per chunk before any write).
    BT_ITCM void Process(const float* in, float* outL, float* outR, size_t n) {
        UpdateTargets();
        if (!primed_) Prime();
        for (size_t i0 = 0, k = 0; i0 < n; i0 += k) {
            k = BeginChunk(std::min(kChunk, n - i0));
            const bool clearing = clearPos_ >= 0;
            const bool fadingOut = !clearing && want_ != active_;
            const bool eqPost = eq_.Post();
            constexpr float kFade = float(kAlgoFadeSamples);
            float xs[kChunk], dm[kChunk], mw[kChunk], dw[kChunk], bs[kChunk], sg[kChunk], rin[kChunk], wet[kChunk];
            for (size_t i = 0; i < k; ++i) {  // in is copied here, so in == out is fine
                const float raw = in[i0 + i];
                const float x = delay_.ColorInput(eqPost ? raw : eq_.Process(raw));
                const float w = delay_.Process(x, raw);
                const float gw = delayMix_.wet.Process(delayMix_.wetT);
                const float d = delayMix_.dry.Process(delayMix_.dryT) * x + gw * w;  // the delay mix
                const float b = by_.Process(byT_);
                // The algorithm switch gain, on the reverb's input (the new algorithm's input starts from 0, not with a
                // step) and on its wet.
                float g = 1.0f;
                if (clearing) g = 0.0f;
                else if (fadingOut) g = float(--fade_) / kFade;
                else if (fade_ < kAlgoFadeSamples) g = float(++fade_) / kFade;
                xs[i] = raw;
                dm[i] = d;
                dw[i] = w;
                mw[i] = gw * w;
                bs[i] = b;
                sg[i] = g;
                const float src =
                    toWet_.Process(toWetT_) * w + toMix_.Process(toMixT_) * d + toDry_.Process(toDryT_) * x;
                rin[i] = (1.0f - b) * src * g;  // bypass mutes the reverb's input
            }
            if (clearing) {
                std::fill(wet, wet + k, 0.0f);
                ClearStep(k);
            } else {
                rs_.Process(*reverb_, rin, wet, k);
            }
            for (size_t i = 0; i < k; ++i) {
                const float gg = sg[i] * gate_.Process(xs[i]);  // the algorithm switch gain and the gate's
                const float rw = reverbMix_.wet.Process(reverbMix_.wetT) * wet[i] * gg;
                const float y = reverbMix_.dry.Process(reverbMix_.dryT) * dm[i] + rw;
                // bypass: dry at unity (never equalised or crushed) + tails
                const float l = eqPost ? eq_.Process((1.0f - bs[i]) * y + bs[i] * (mw[i] + rw)) + bs[i] * xs[i]
                                       : (1.0f - bs[i]) * y + bs[i] * (xs[i] + mw[i] + rw);
                outL[i0 + i] = l;
                if (outR)
                    outR[i0 + i] = outL_.Process(outLT_) * l + outRev_.Process(outRevT_) * (wet[i] * gg) +
                                   outDel_.Process(outDelT_) * dw[i] + outDry_.Process(outDryT_) * xs[i];
            }
        }
    }

private:
    static constexpr size_t kChunk = 48;  // samples per reverb call
    static_assert(kChunk <= HalfRateReverb::kMaxBlock, "a chunk fits the resampler");
    static constexpr float kRouteRampS = 0.02f;  // routing and out_r crossfades

    // An equal-power mix's smoothed dry and wet gains and their targets.
    struct MixGains {
        Smoother dry, wet;
        float dryT = 1.0f, wetT = 0.0f;
        BT_ITCM void SetTarget(float t) {
            dryT = std::sqrt(1.0f - t);
            wetT = std::sqrt(t);
        }
        void Snap(float fs, float tauS) {
            dry.Init(fs, tauS, dryT);
            wet.Init(fs, tauS, wetT);
        }
    };

    // Once per Process call: the delay's targets and every target the sample loops chase, from the parameters.
    BT_ITCM void UpdateTargets() {
        using namespace btparam;
        const bool bypass = param_[kBypass] > 0.5f;
        const btctl::DelayMode mode = btctl::ToDelayMode(uint8_t(param_[kDelayMode]));
        if (mode == btctl::DelayMode::kReverse) reverse_ = true;
        else if (mode == btctl::DelayMode::kForward) reverse_ = false;  // off keeps the last direction
        DelayTargets dt;
        dt.timeMs = param_[kDelayTime];
        dt.feedback = param_[kDelayFeedback] / 100.0f;
        dt.type = btctl::ToDelayType(uint8_t(param_[kDelayType]));
        dt.color = param_[kDelayColor] / 100.0f;
        dt.crush.driveDb = param_[kDelayCrushDrive];
        dt.crush.rateHz = param_[kDelayCrushRate];
        dt.crush.aaRatio = param_[kDelayCrushAa];
        dt.crush.toneRatio = param_[kDelayCrushTone];
        dt.crush.open = param_[kDelayCrushOpen];
        dt.crush.clock = param_[kDelayCrushClock];
        dt.crush.wrap = param_[kDelayCrushWrap];
        dt.crush.bits = param_[kDelayCrushBits];
        dt.crush.mask = int(param_[kDelayCrushMask]);
        dt.crushScope = param_[kDelayCrushScope];
        dt.glitch.perMin = param_[kDelayCrushGlitchRate];
        dt.glitch.minMs = param_[kDelayCrushGlitchMinTime];
        dt.glitch.maxMs = param_[kDelayCrushGlitchMaxTime];
        dt.glitch.minAmount = param_[kDelayCrushGlitchMinColor] / 100.0f;
        dt.glitch.maxAmount = param_[kDelayCrushGlitchMaxColor] / 100.0f;
        dt.glitch.rampMs = param_[kDelayCrushGlitchRamp];
        dt.glitch.beats = param_[kDelayCrushGlitchSync] > 0.5f;
        dt.glitch.everyBeats = int(param_[kDelayCrushGlitchBeats]);
        dt.glitch.lengthBeats = int(param_[kDelayCrushGlitchLength]);
        dt.glitch.beatMs = clockBeatMs_;
        dt.tapeScope = param_[kDelayTapeScope];
        dt.bbdScope = param_[kDelayBbdScope];
        dt.duck.on = param_[dt.type == btctl::DelayType::kBbd    ? kDelayBbdDuck
                            : dt.type == btctl::DelayType::kTape ? kDelayTapeDuck
                                                                 : kDelayCrushDuck] > 0.5f;
        dt.duck.thresholdDb = param_[kDelayDuckThreshold];
        dt.duck.depthDb = param_[kDelayDuckDepth];
        dt.duck.releaseMs = param_[kDelayDuckRelease];
        dt.tape.wowMs = param_[kDelayTapeWow];
        dt.tape.flutterMs = param_[kDelayTapeFlutter];
        dt.tape.driveDb = param_[kDelayTapeDrive];
        dt.tape.toneHz = param_[kDelayTapeTone];
        dt.tape.bumpDb = param_[kDelayTapeBump];
        dt.tape.hissDb = param_[kDelayTapeHiss];
        dt.tape.dropoutsPerMin = param_[kDelayTapeDropouts];
        dt.tapeHeads = int(param_[kDelayTapeHeads]);
        dt.tapeSpacing = int(param_[kDelayTapeSpacing]);
        dt.tapeRepeatHeads = int(param_[kDelayTapeRepeatHeads]);
        dt.tapeBinsonMode = int(param_[kDelayTapeBinsonMode]);
        dt.bbd.stages = param_[kDelayBbdStages];
        dt.bbd.toneHz = param_[kDelayBbdTone];
        dt.bbd.driveDb = param_[kDelayBbdDrive];
        dt.bbd.noiseDb = param_[kDelayBbdNoise];
        dt.bbd.clock = param_[kDelayBbdClock];
        dt.bbdMod.rateHz = param_[kDelayBbdModRate];
        dt.bbdMod.depth = param_[kDelayBbdModDepth] / 100.0f;
        dt.inputOn = !bypass && mode != btctl::DelayMode::kOff;
        dt.reverse = reverse_;
        dt.sosMode = btctl::ToSosMode(uint8_t(param_[kDelaySosMode]));
        dt.sosOn = param_[kDelaySos] > 0.5f;
        dt.sosLengthS = param_[kDelaySosLength];
        dt.sosRatio = param_[kDelaySosRatio];
        dt.sosFeedback = param_[kDelaySosFeedback] / 100.0f;
        dt.sosLevel = param_[kDelaySosLevel] / 100.0f;
        delay_.SetTargets(dt);
        if (clockBeats_ != beatsSeen_) {  // a beat since the last Process: its number in the song
            beatsSeen_ = clockBeats_;
            delay_.GlitchBeat(clockBeats_ - 1u - clockOrigin_);
        }
        delayMix_.SetTarget(param_[kDelayMix] / 100.0f);
        reverbMix_.SetTarget(std::pow(param_[kReverbMix] / 100.0f, kReverbMixExp));
        byT_ = bypass ? 1.0f : 0.0f;
        const btctl::Routing route = btctl::ToRouting(uint8_t(param_[kRouting]));
        toWetT_ = route == btctl::Routing::kWet ? 1.0f : 0.0f;
        toMixT_ = route == btctl::Routing::kMix ? 1.0f : 0.0f;
        toDryT_ = route == btctl::Routing::kDry ? 1.0f : 0.0f;
        const btctl::OutR r = btctl::ToOutR(uint8_t(param_[kOutR]));
        outLT_ = r == btctl::OutR::kLeft ? 1.0f : 0.0f;
        outRevT_ = r == btctl::OutR::kReverbWet ? 1.0f : 0.0f;
        outDelT_ = r == btctl::OutR::kDelayWet ? 1.0f : 0.0f;
        outDryT_ = r == btctl::OutR::kDry ? 1.0f : 0.0f;
        want_ = RunningVerb(param_);
        GateSettings gs;
        gs.on = param_[GateParam(want_)] > 0.5f;
        gs.thresholdDb = param_[kReverbGateThreshold];
        const float six = param_[kReverbGateSync];
        gs.holdMs = six > 0.5f && clockBeatMs_ > 0.0f ? six * 0.25f * clockBeatMs_ : param_[kReverbGateHold];
        gs.releaseMs = param_[kReverbGateRelease];
        gate_.Set(gs);
    }

    // The first Process call: every stage, smoother and ramp at its target.
    void Prime() {
        if (want_ != active_) Activate(want_);  // the pool is still zero: switch at once
        delay_.Snap();
        reverb_->Snap();
        eq_.Snap();
        gate_.Snap();  // a gate that is on starts closed
        delayMix_.Snap(fs_, btparam::SmoothSeconds(btparam::kDelayMix));
        reverbMix_.Snap(fs_, btparam::SmoothSeconds(btparam::kReverbMix));
        toWet_.Init(fs_, kRouteRampS, toWetT_);
        toMix_.Init(fs_, kRouteRampS, toMixT_);
        toDry_.Init(fs_, kRouteRampS, toDryT_);
        outL_.Init(fs_, kRouteRampS, outLT_);
        outRev_.Init(fs_, kRouteRampS, outRevT_);
        outDel_.Init(fs_, kRouteRampS, outDelT_);
        outDry_.Init(fs_, kRouteRampS, outDryT_);
        by_.Init(fs_, kEnableRampS, byT_);
        primed_ = true;
    }

    // A chunk of at most k samples starts: the algorithm clear starts once faded out, and the chunk ends where the
    // clear, the algorithm fade-out or the EQ's fade-out does (each phase ends on a chunk boundary, whatever the
    // caller's blocks); a faded-out EQ moves now. Returns the chunk's length.
    BT_ITCM size_t BeginChunk(size_t k) {
        if (clearPos_ < 0 && want_ != active_ && fade_ == 0) clearPos_ = 0;
        if (clearPos_ >= 0) {
            const size_t left = kReverbPoolFloats - size_t(clearPos_);
            k = std::min(k, (left + kPoolClearPerSample - 1) / kPoolClearPerSample);
        } else if (want_ != active_) {
            k = std::min(k, size_t(fade_));
        }
        const int mv = eq_.SamplesToMove();
        if (mv == 0) eq_.Move();
        else if (mv > 0) k = std::min(k, size_t(mv));
        return k;
    }

    // k samples of the algorithm clear: k x kPoolClearPerSample pool floats zeroed; the slice crossing the middle loads
    // the new algorithm's code (a block in the middle of the clear runs no reverb, so the copy takes no reverb's time;
    // the clear lasts kAlgoClearSamples, ~61 blocks), the last swaps the algorithm (loading again if want_ changed).
    BT_ITCM void ClearStep(size_t k) {
        constexpr size_t kMiddle = kReverbPoolFloats / 2;
        const size_t m = std::min(k * kPoolClearPerSample, kReverbPoolFloats - size_t(clearPos_));
        ClearPool(pool_, size_t(clearPos_), m);
        if (size_t(clearPos_) < kMiddle && size_t(clearPos_) + m >= kMiddle) LoadCode(want_);
        clearPos_ += long(m);
        if (size_t(clearPos_) == kReverbPoolFloats) {
            clearPos_ = -1;
            Activate(want_);
            reverb_->Snap();
        }
    }

    // v's code into the ITCM reverb slot (../memory.h); never while an algorithm runs.
    void LoadCode(btctl::Verb v) {
        btmem::LoadReverbCode(v);
        loaded_ = v;
    }

    // Makes `a` the running algorithm: its code in the ITCM reverb slot (loaded here unless it is already: no algorithm
    // runs here, Init, Prime or the end of the pool clear), its state outside the pool and the resampler's zeroed, so it
    // starts exactly as at power-on (Reset on the concrete class: a call through reverb_ trips GCC's
    // -Wstringop-overflow on its speculative devirtualisation). noinline: cold, it stays in SRAM rather than in
    // Process's ITCM.
    [[gnu::noinline]] void Activate(btctl::Verb a) {
        if (a != loaded_) LoadCode(a);
        active_ = a;
        rs_.Reset();
        switch (a) {
            case btctl::Verb::kPlate:
                plate_.Reset();
                reverb_ = &plate_;
                break;
            case btctl::Verb::kHall:
                hall_.Reset();
                reverb_ = &hall_;
                break;
            case btctl::Verb::kCanyon:
                canyon_.Reset();
                reverb_ = &canyon_;
                break;
            case btctl::Verb::kFlange:
                flange_.Reset();
                reverb_ = &flange_;
                break;
            case btctl::Verb::kMassive:
                massive_.Reset();
                reverb_ = &massive_;
                break;
            case btctl::Verb::kBloom:
                bloom_.Reset();
                reverb_ = &bloom_;
                break;
            case btctl::Verb::kAbyss:
                abyss_.Reset();
                reverb_ = &abyss_;
                break;
            default:
                rmx_.Reset();
                reverb_ = &rmx_;
                break;
        }
    }

    float param_[btparam::kParamCount];
    float fs_ = 0.0f;  // Init
    bool primed_ = false;
    bool reverse_ = false;
    Delay delay_;
    Plate plate_;
    Rmx rmx_;
    Hall hall_;
    Canyon canyon_;
    Flange flange_;
    Massive massive_;
    Bloom bloom_;
    Abyss abyss_;
    Reverb* const algos_[btctl::kVerbs] = {&plate_,  &rmx_,     &hall_,  &canyon_,
                                           &flange_, &massive_, &bloom_, &abyss_};  // in Verb order
    Eq eq_;
    btctl::Verb active_ = btctl::Verb::kHall;
    btctl::Verb want_ = btctl::Verb::kHall;    // reverb_algo with reverb_mid and reverb_up as of UpdateTargets
    btctl::Verb loaded_ = btctl::Verb::kHall;  // the algorithm whose code is in the ITCM reverb slot (LoadCode)
    Reverb* reverb_ = nullptr;
    HalfRateReverb rs_;  // reverb_ at half the rate
    ReverbPool pool_{nullptr, nullptr};
    int fade_ = kAlgoFadeSamples;  // the algorithm switch gain x kAlgoFadeSamples
    long clearPos_ = -1;           // the next pool float the algorithm clear zeroes; -1: no clear
    MixGains delayMix_;            // knob 1
    MixGains reverbMix_;           // knob 2
    float toWetT_ = 0.0f, toMixT_ = 1.0f, toDryT_ = 0.0f, byT_ = 0.0f;
    Ramp toWet_, toMix_, toDry_;  // routing: the reverb-input gains
    float outLT_ = 1.0f, outRevT_ = 0.0f, outDelT_ = 0.0f, outDryT_ = 0.0f;
    Ramp outL_, outRev_, outDel_, outDry_;  // out_r: OUT R's source gains
    Ramp by_;                     // bypass
    ReverbGate gate_;             // the reverb wet's gate
    float clockBeatMs_ = 0.0f;    // the MIDI clock's quarter note (ms), 0 when there is none
    uint32_t clockBeats_ = 0, clockOrigin_ = 0;  // SetClockBeats
    uint32_t beatsSeen_ = 0;                     // clockBeats_ as of the last Process
};

}  // namespace btdsp
