// The delay: one line in caller-provided memory (SDRAM on the Seed), read with 4-point Hermite interpolation. Its type
// (delay_type, btctl::DelayType) sets how a time change sounds and which color knob 6 drives. Digital: a time change
// crossfades from the playing read head to a second one at the new time (kXfadeMs, smoothstep), so the read speed never
// changes and the pitch never glides; a change during a fade starts the next fade when this one ends. Tape and BBD: a
// time change glides the read head instead, overdamped over about kGlideS with the read speed held to 1 +-
// kTapeGlideMaxRate, so the pitch bends like a capstan or a BBD clock changing speed; the tape's wow and flutter offset
// the read position. The BBD's clock LFO (bbd.h BbdLfo) offsets the read position the same way, on the forward head and
// the reverse grains, with its depth faded over 150 ms when the type changes and its rate smoothed over the same. A
// fade running when the type changes to tape or BBD completes first; a change to digital mid-glide crossfades from
// where the head is.
// The loop: input (enable ramp) + feedback * forward wet (tape dropouts; with the BBD, through its feedback path,
// bbd.h Feedback) -> tape record (saturation, HF loss) -> DC blocker -> bitcrush (crush.h) -> BBD (bbd.h, its three
// parts crossfaded in and out over kXfadeMs when the type changes) -> soft limiter (ceiling 1.0) -> line, so feedback
// above 100 % self-oscillates and stays bounded. SetTargets sets the tape age and the crush amount to 0 unless their
// type is selected. The output is the wet through the BBD's de-emphasis (bbd.h Output), the crush's bit inversion and
// tape playback (LF bump, hiss), which never feed back. delay_crush_scope moves the crush: repeats keeps
// it in the loop; all sets the loop crush's amount to 0 and gives the amount to a second crush on the chain's input
// (ColorInput, with its own bit inversion); a scope change moves the amount from one to the other over its smoothing.
// The digital type's glitches (glitch.h) replace the crush amount on the control tick, before the scope splits it.
// delay_tape_scope and delay_bbd_scope move the tape color and the BBD stage onto the input the same way (a second
// Tape and Bbd in ColorInput). Tape wow and flutter stay on the read head as well and also wobble the input (a short
// line in ColorInput); the BBD's clock LFO stays on the read head only.
// Tape heads (delay_tape_heads, delay_tape_spacing, delay_tape_repeat_heads, delay_tape_binson_mode; the tape type
// only, the others play head 1 alone at the delay time): up to four playback heads on the one line, after a Roland Space
// Echo (three), a Multivox MX-201/312 (four) and a Binson Echorec (four heads on a drum, 1 : 2 : 3 : 4). The delay time
// is the farthest head's delay (head 3 at the RE spacings, head 4 at the four-head ones), so no head is ever past it;
// the tape speed puts head 1 at the delay time / the farthest ratio and the others at kTapeHeadRatio x head 1
// (TapeHeadPlace). Each head has two gains, the wet's and the loop's, each ramping over kXfadeMs when it switches.
// At the RE spacings both follow the heads heard, so the active heads sum into the forward wet and into the feedback
// alike and more heads self-oscillate sooner, as on the hardware. At Multivox spacing the loop takes the Repeat heads
// (delay_tape_repeat_heads) instead, independently of the heads heard. At Binson spacing the Echorec's selector
// (delay_tape_binson_mode) picks the loop's heads: echo none (one repeat per head heard), repeat the heads heard, swell
// all four whichever are heard. At both four-head spacings each bus is a passive mixer
// (MultivoxBus): with n heads selected each plays at 1.5 / (n + 0.5). The Binson's drum has no wow, flutter or
// dropouts: SetTargets sets them to 0 at its spacing, the input's wobble (ColorInput) included.
// Heads 2 to 4 glide to their places like head 1 (the same law and read-speed limit, so a farther head, with farther to
// go, settles later), take the same wow, flutter and dropouts (one tape, one capstan), and switch on at the tape's
// current speed (head 1's place x their ratio). A type or spacing change that moves head 1 crossfades it to its new
// place (as the digital type does a time change); a spacing change fades the other heads that move out where they
// are, moves them and fades them back in; a head at the same place keeps playing. Heads 2 to 4 read with linear
// interpolation (ReadLinear). In reverse each heard head plays its own grains in windows of the delay time, read at its
// distance behind head 1, the heads' launches 1/n of a window apart (n the spacing's heads: a third, a quarter at the
// four-head spacings (Multivox, Binson)) and, from a delay time of 60 ms up (80 ms at the four-head spacings), never
// crossfading at once (ReverseHeads), which bounds the SDRAM reads; shorter windows stretch while launches wait. The
// loop takes the forward heads in either direction. With head 1 alone in both the wet and the loop and the other heads
// faded out, Process skips the heads code (MixHeads and ReverseHeads run out of line while headsLive_), so the output
// is bit-identical to a one-head delay. Every line read preloads the cache line it reaches next (kFwdAhead, kRevAhead).
// Reverse (ReverseGrains): the heard wet crossfades between the forward and reverse reads over kXfadeMs (smoothstep);
// forward skips the grains entirely. The caller decides the direction (the engine keeps the last one while delay_mode
// is off). The SOS head reverses on its own grains over the SOS line, turning around where the head plays (overdub: at
// 2, one pass newer), then in windows of delay_sos_length capped at SosRevMaxHop (301: 60.05 s; a longer length gets
// 60.05 s windows and a shorter first grain, 53 ms at 120 s), the head's delay (501, wobbling) or half the loop
// (overdub). The SOS line records forward, and the 501 feedback and the overdub keep take the forward head.
// The ducker (duck.h) scales the main head's wet before the output colors, keyed by the caller's raw input; the loop and
// the SOS head are never ducked.
// Sound on sound (delay_sos_mode, delay_sos): a second line (SosLine, caller-provided; 44 MiB of SDRAM on the Seed)
// records what the loop writes, every sample in every mode, and one more head reads it into the wet, through the same
// output-only colors as the repeats (BBD de-emphasis, bit inversion, tape bump and hiss). delay_sos fades the head in
// and out over kXfadeMs. 301: the head is delay_sos_length back and plays once. 501: the head is at delay_sos_ratio x
// the delay time, wobbles and glides like the main head, and feeds back into the loop at the delay feedback. Overdub:
// the head is delay_sos_length back and the line writes what the loop writes plus delay_sos_feedback x what the head
// plays (soft limited), so switching on loops the last delay_sos_length and keeps layering. A length, ratio or mode
// change crossfades the head (a 501 time change on tape or BBD glides it). delay_mode off and bypass stop the input,
// and the SOS head keeps playing in the last direction. With SOS off and faded out the output is bit-identical to a
// delay without it. Live, the head runs out of line (ProcessSos); its ramps, smoothers and 501 glide step on the
// control tick (SosTick), its gains ramp linearly across each tick.
// Every update counts samples (per sample, or every kControlInterval samples), so the output does not depend on how the
// caller splits its blocks. No libDaisy, no allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "../controls.h"
#include "../memory.h"
#include "../params.h"
#include "bbd.h"
#include "blocks.h"
#include "crush.h"
#include "duck.h"
#include "glitch.h"
#include "tape.h"

namespace btdsp {

// 2^20 floats (4 MiB, 10.9 s at 96 kHz): 2 s of head reach (delay_time, every tape head within it), the reverse grains
// in windows of delay_time, which read up to 2 x delay_time back, and the tape heads' grains, read their head's distance
// behind head 1 (the static_asserts below).
constexpr size_t kDelaySamples = size_t(1) << 20;
constexpr size_t kDelayMask = kDelaySamples - 1;
// Read's preload distance, samples: one line (8 floats) past the four Hermite points in the read's direction.
constexpr int kFwdAhead = 12, kRevAhead = -14;
constexpr float kXfadeMs = 20.0f;       // read-head crossfade on a time change, and the direction crossfade
constexpr int kRevMaxFade = 2048;       // reverse: longest grain crossfade, samples (kXfadeMs: 1 920 at 96 kHz)
constexpr long kRevMaxHop = long(kDelaySamples / 2) - 2 * kRevMaxFade;  // reverse: longest window, samples
constexpr float kEnableRampS = 0.005f;  // input enable (delay_mode off, bypass) ramp
constexpr float kDcHz = 10.0f;          // feedback-loop DC blocker corner
constexpr float kLimitKnee = 0.5f;      // soft limiter: unity below, ceiling 1.0
constexpr float kTapeGlideMaxRate = 0.5f;  // tape mode: |dDelay/dn| limit, read speed 0.5..1.5
// The input tape's wow line (ColorInput): delays up to 2 x (delay_tape_wow + delay_tape_flutter) at their maxima
// (1 056 samples at 96 kHz), plus the newest sample and the interpolation's second point.
constexpr int kTapeInputLine = 2048;
static_assert(2.0f * (btparam::kParams[btparam::kDelayTapeWow].max + btparam::kParams[btparam::kDelayTapeFlutter].max) *
                          kSampleRate / 1000.0f + 3.0f <= float(kTapeInputLine),
              "the wow line holds the deepest wobble");
// Tape heads (delay_tape_heads, delay_tape_spacing): each head's delay as a multiple of head 1's, by spacing (the
// hardware's ratios; delay_time is the farthest head's delay, so head 1 sits at delay_time / the farthest ratio,
// TapeHeadPlace). RE-201: the Roland-licensed UAD model's ranges, 69 / 131 / 189 ms (fastest) and 177 / 337 / 489 ms
// (slowest): 1 : 1.90 : 2.75, so 727 / 1382 / 2000 ms at a delay_time of 2000 ms. RE-301: its service notes (1979, 1-4
// DELAY TIME), PH-1 / PH-2 / PH-3 at the centre repeat rate, 60 / 120 / 320 ms: 1 : 2 : 5.33 (40 / 80 / 210 ms at the
// fastest, 130 / 260 / 720 ms at the slowest), so 375 / 750 / 2000 ms. Multivox: the MX-312 owner's manual, 100-800 ms
// over 12-24 cm/s, so four heads at an even pitch, 1 : 2 : 3 : 4, so 500 / 1000 / 1500 / 2000 ms. Binson: the Echorec 2
// T7E, heads 34 mm apart on a drum at 18 ips, 74 / 148 / 222 / 296 ms: 1 : 2 : 3 : 4, exact, the Multivox's places. The
// RE rows' 0.0f is no head 4 (never on).
constexpr int kTapeHeads = 4, kTapeSpacings = 4, kMultivoxSpacing = 2, kBinsonSpacing = 3;
// delay_tape_binson_mode: the Echorec's selector.
constexpr int kBinsonEcho = 0, kBinsonRepeat = 1, kBinsonSwell = 2;
// The heads each spacing has: the Space Echoes three, the Multivox and the Binson four.
constexpr int kTapeHeadCount[kTapeSpacings] = {3, 3, 4, 4};
constexpr float kTapeHeadRatio[kTapeSpacings][kTapeHeads] = {{1.0f, 1.90f, 2.75f, 0.0f},
                                                             {1.0f, 2.0f, 5.33f, 0.0f},
                                                             {1.0f, 2.0f, 3.0f, 4.0f},
                                                             {1.0f, 2.0f, 3.0f, 4.0f}};
// The Multivox's Echo and Repeat buses: a 47 kOhm resistor per head into a load of about 94 kOhm, so with n heads
// selected each plays at (1 + kMultivoxBusLoad) / (n + kMultivoxBusLoad): one head at unity, four at 1/3 (1.33 x summed).
// The Binson's buses take the same law.
constexpr float kMultivoxBusLoad = 0.5f;
constexpr float MultivoxBus(int n) { return (1.0f + kMultivoxBusLoad) / (float(n) + kMultivoxBusLoad); }
// Head k's place at spacing s as a fraction of delay_time, the farthest head's delay (1 for the farthest head, 0 for
// the RE spacings' missing head 4).
constexpr float TapeHeadPlace(int s, int k) { return kTapeHeadRatio[s][k] / kTapeHeadRatio[s][kTapeHeadCount[s] - 1]; }
// The farthest head's ratio over every spacing.
constexpr float MaxTapeHeadRatio() {
    float m = 0.0f;
    for (const auto& row : kTapeHeadRatio)
        for (float r : row) m = std::max(m, r);
    return m;
}
constexpr float kMaxTimeSamples = btparam::kParams[btparam::kDelayTime].max * kSampleRate / 1000.0f;
// Digital and BBD: head 1 at delay_time; a grain reads 2 + 2 hop (hop = delay_time) + kRevMaxFade back, and the BBD
// clock LFO moves every read by the main head's offset, at most depth / (1 - depth) of delay_time.
constexpr float kBbdMaxSwing = btparam::kParams[btparam::kDelayBbdModDepth].max / 100.0f;
static_assert((2.0f + kBbdMaxSwing / (1.0f - kBbdMaxSwing)) * kMaxTimeSamples + 2.0f * float(kRevMaxFade) + 5.0f <=
                  float(kDelaySamples),
              "the line holds head 1's reverse grains");
// The tape: every head within delay_time; head k's grains read up to (1 - 1/r) delay_time behind head 1 (r the farthest
// ratio, at most MaxTapeHeadRatio()) plus 2 + 2 hop, a launch waits for at most the other three heads' crossfades (24
// fades of margin), and wow and flutter add up to 2 x their maxima.
static_assert((3.0f - 1.0f / MaxTapeHeadRatio()) * kMaxTimeSamples + 24.0f * float(kRevMaxFade) +
                      2.0f *
                          (btparam::kParams[btparam::kDelayTapeWow].max +
                           btparam::kParams[btparam::kDelayTapeFlutter].max) *
                          kSampleRate / 1000.0f +
                      5.0f <=
                  float(kDelaySamples),
              "the line holds the farthest tape head's reverse grains");

// The sound-on-sound line (Delay::Init's SosLine on the Seed): 11 x 2^20 floats (44 MiB, 120.15 s at 96 kHz).
constexpr size_t kSosSamples = size_t(11) << 20;
static_assert(btparam::kParams[btparam::kDelaySosLength].max * kSampleRate + 3.0f <= float(kSosSamples),
              "the SOS line holds the longest length");
// The longest SOS reverse window (301, 501) on a line of n samples: a grain reads at most 2 + 2 hop + 2 kRevMaxFade
// <= n - 3 back. The Seed's line: 5 765 117 samples, 60.05 s at 96 kHz.
constexpr long SosRevMaxHop(size_t n) { return std::max(1L, long((n - 5) / 2) - kRevMaxFade); }
static_assert(SosRevMaxHop(kSosSamples) >= long(60.0f * kSampleRate), "301 reverses windows of at least 60 s");
// Caller-owned memory for the SOS line: any length >= 8 samples; lengths and heads clamp to it.
struct SosLine {
    float* mem;
    size_t samples;
};

// 4-point Hermite through x0..x3 (x1 at f = 0, x2 at f = 1; x0 is the newer neighbour).
BT_ITCM inline float Hermite(float x0, float x1, float x2, float x3, float f) {
    const float c1 = 0.5f * (x2 - x0);
    const float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * f + c2) * f + c1) * f + x1;
}

// Unity up to kLimitKnee, C1 at the knee, approaching 1.0, which it reaches at kLimitKnee + 3 (1 - kLimitKnee) = 2.0.
BT_ITCM inline float SoftLimit(float v) {
    const float a = std::fabs(v);
    if (!Above(a, kLimitKnee)) return v;
    return std::copysign(kLimitKnee + (1.0f - kLimitKnee) * SoftClip((a - kLimitKnee) / (1.0f - kLimitKnee)), v);
}

struct DcBlocker {
    float r = 1.0f, x1 = 0.0f, y1 = 0.0f;
    void Init(float sampleRate) {
        r = 1.0f - 2.0f * kPi * kDcHz / sampleRate;
        x1 = y1 = 0.0f;
    }
    BT_ITCM float Process(float x) {
        const float y = Flush(x - x1 + r * y1);
        x1 = x;
        y1 = y;
        return y;
    }
};

// Everything the delay takes once per engine block. crush.amount, crush.delayS, tape.age, tape.colorShare and
// bbd.amount are ignored: SetTargets and the scopes derive them.
struct DelayTargets {
    float timeMs = 350.0f, feedback = 0.35f;  // ms; gain 0..1.1
    btctl::DelayType type = btctl::DelayType::kTape;
    float color = 0.0f;  // knob 6, 0..1
    CrushSettings crush;
    // delay_crush_scope, delay_tape_scope, delay_bbd_scope: 0 in the loop, 1 on the input (ColorInput).
    float crushScope = 0.0f, tapeScope = 0.0f, bbdScope = 0.0f;
    // The digital color's glitches (glitch.h); SetTargets zeroes perMin and everyBeats unless the type is digital.
    GlitchSettings glitch;
    TapeSettings tape;
    BbdSettings bbd;
    BbdModSettings bbdMod;
    bool inputOn = true, reverse = false;
    // Sound on sound: delay_sos_mode, delay_sos, delay_sos_length (s), delay_sos_ratio (x the delay time),
    // delay_sos_feedback and delay_sos_level (0..1).
    btctl::SosMode sosMode = btctl::SosMode::kOff;
    bool sosOn = false;
    float sosLengthS = 15.0f, sosRatio = 2.5f, sosFeedback = 0.9f, sosLevel = 1.0f;
    DuckSettings duck;  // The ducker (duck.h): on is the delay type's delay_*_duck.
    // Tape heads (the parameters' defaults: head 3 alone at RE-201): delay_tape_heads (bit k = head k + 1; SetTargets
    // plays head 1 alone unless the type is tape), delay_tape_spacing (an index into kTapeHeadRatio),
    // delay_tape_repeat_heads (the heads feeding the loop, the same bits), read at Multivox spacing only, and
    // delay_tape_binson_mode (kBinsonEcho, kBinsonRepeat, kBinsonSwell), read at Binson spacing only.
    int tapeHeads = 4, tapeSpacing = 0, tapeRepeatHeads = 1, tapeBinsonMode = kBinsonRepeat;
};

// A settings field and the parameter whose smoothMs it smooths with.
template <class S> struct SmoothField {
    float S::*field;
    uint8_t id;
};
// The crush options fade over their own smoothMs; the delay time (clock) glides with the hold rate it sets.
inline constexpr SmoothField<CrushSettings> kCrushSmooth[] = {
    {&CrushSettings::amount, btparam::kDelayColor},      {&CrushSettings::driveDb, btparam::kDelayCrushDrive},
    {&CrushSettings::rateHz, btparam::kDelayCrushRate},  {&CrushSettings::aaRatio, btparam::kDelayCrushAa},
    {&CrushSettings::toneRatio, btparam::kDelayCrushTone}, {&CrushSettings::open, btparam::kDelayCrushOpen},
    {&CrushSettings::clock, btparam::kDelayCrushClock},  {&CrushSettings::wrap, btparam::kDelayCrushWrap},
    {&CrushSettings::bits, btparam::kDelayCrushBits},    {&CrushSettings::delayS, btparam::kDelayCrushRate}};
// dropoutsPerMin is a rate: not smoothed.
inline constexpr SmoothField<TapeSettings> kTapeSmooth[] = {
    {&TapeSettings::age, btparam::kDelayColor},        {&TapeSettings::wowMs, btparam::kDelayTapeWow},
    {&TapeSettings::flutterMs, btparam::kDelayTapeFlutter}, {&TapeSettings::driveDb, btparam::kDelayTapeDrive},
    {&TapeSettings::toneHz, btparam::kDelayTapeTone},  {&TapeSettings::bumpDb, btparam::kDelayTapeBump},
    {&TapeSettings::hissDb, btparam::kDelayTapeHiss}};
inline constexpr SmoothField<BbdSettings> kBbdSmooth[] = {
    {&BbdSettings::amount, btparam::kDelayColor},     {&BbdSettings::stages, btparam::kDelayBbdStages},
    {&BbdSettings::toneHz, btparam::kDelayBbdTone},   {&BbdSettings::driveDb, btparam::kDelayBbdDrive},
    {&BbdSettings::noiseDb, btparam::kDelayBbdNoise}, {&BbdSettings::clock, btparam::kDelayBbdClock}};

// sm[i] at target's field f[i], with f[i]'s parameter's smoothMs at ctlRate.
template <class S, size_t N>
void InitSmoothers(Smoother (&sm)[N], const SmoothField<S> (&f)[N], float ctlRate, const S& target) {
    for (size_t i = 0; i < N; ++i) sm[i].Init(ctlRate, btparam::SmoothSeconds(f[i].id), target.*f[i].field);
}
// target with each field f[i] replaced by sm[i] stepped toward it (always_inline: a template's out-of-line copy loses
// BT_ITCM, ../memory.h).
template <class S, size_t N>
[[gnu::always_inline]] inline S StepSmoothers(Smoother (&sm)[N], const SmoothField<S> (&f)[N], const S& target) {
    S s = target;
    for (size_t i = 0; i < N; ++i) s.*f[i].field = sm[i].Process(target.*f[i].field);
    return s;
}

// The reverse read: the loop still records forward; only the output reads the line backwards, so every repeat plays
// reversed. Two grains read backwards at 1x (delay 2, growing by 2 per sample), one launched every hop (the delay
// time, at most kRevMaxHop samples); at a launch the new grain fades in and the old one out with equal-power gains
// over min(maxFade, hop/2, kRevMaxFade). A shorter hop applies at once, a longer one from the next launch; a launch
// waits for the running fade, so at most two grains play, and while the caller holds it back (mayLaunch). Wow,
// flutter and the BBD clock LFO offset the grains too
// (the caller's read mapping), dropouts scale them; they never glide. Reset(d) starts the next grain d back for the
// rest of a window (until 2 + 2 hop, at least 1 sample); later grains start at 2.
class ReverseGrains {
public:
    // maxFade: the longest grain crossfade, samples.
    void Init(int maxFade) {
        maxFade_ = maxFade;
        hop_ = 2;
        Reset();
    }
    // No grain playing; the next Process launches one, d samples back.
    BT_ITCM void Reset(float d = 2.0f) {
        grain_[0].on = grain_[1].on = false;
        newest_ = 0;
        count_ = 0;
        fading_ = false;
        fade_.c = 1.0f;
        fade_.s = 0.0f;
        first_ = d;
    }
    // Both grains are off only between a Reset and the next Process.
    BT_ITCM bool Idle() const { return !grain_[0].on && !grain_[1].on; }
    // A launch's crossfade is running (two grains read).
    BT_ITCM bool Fading() const { return fading_; }
    // The launch period, samples.
    BT_ITCM void SetHop(long hop) { hop_ = hop; }

    // One reverse sample; read(d): the line d samples back, after the caller's read-position mapping. A launch that is
    // due waits while mayLaunch is false (the window runs on; the tape heads keep their crossfades apart). always_inline:
    // a template's out-of-line copy loses BT_ITCM (memory.h), and this runs every reverse sample.
    template <class R> [[gnu::always_inline]] inline float Process(const R& read, bool mayLaunch = true) {
        if (count_ > hop_) count_ = hop_;
        if (count_ <= 0 && !fading_ && mayLaunch) Launch();
        const float gNew = fading_ ? fade_.s : 1.0f;
        const float gOld = fading_ ? fade_.c : 0.0f;
        Grain& gn = grain_[newest_];
        Grain& go = grain_[newest_ ^ 1];
        float w = 0.0f;
        if (gn.on) {
            w += gNew * read(gn.d);
            gn.d += 2.0f;
        }
        if (go.on) {
            w += gOld * read(go.d);
            go.d += 2.0f;
        }
        if (fading_) {
            if (++fadePos_ >= fadeLen_) {
                fading_ = false;
                fade_.c = 0.0f;
                fade_.s = 1.0f;
                go.on = false;
            } else {
                fade_.Step();
            }
        }
        --count_;
        return w;
    }

private:
    struct Grain {
        float d = 2.0f;
        bool on = false;
    };

    // Starts a grain at the newest recorded sample; the previous one fades out over fadeLen_ samples. always_inline (also
    // Delay::ReadSos): GCC's unit growth limit otherwise leaves it out of line.
    [[gnu::always_inline]] BT_ITCM void Launch() {
        const int k = newest_ ^ 1;
        grain_[k] = Grain{first_, true};
        newest_ = k;
        fadeLen_ = std::clamp(std::min(maxFade_, int(hop_ / 2)), 1, kRevMaxFade);
        const float dlt = kHalfPi / float(fadeLen_);
        fade_.c = 1.0f;
        fade_.s = 0.0f;
        fade_.rc = std::cos(dlt);
        fade_.rs = std::sin(dlt);
        fadePos_ = 0;
        fading_ = true;
        count_ = std::max(1L, hop_ - long((first_ - 2.0f) * 0.5f));
        first_ = 2.0f;
    }

    Grain grain_[2];
    int newest_ = 0;  // the grain launched last
    long count_ = 0, hop_ = 2;
    float first_ = 2.0f;  // the next launch's depth (Reset)
    int maxFade_ = 1, fadeLen_ = 1, fadePos_ = 0;
    bool fading_ = false;
    Oscillator fade_;  // (c, s): the old and the new grain's gains, rotated by pi/2 / fadeLen_ per sample
};

class Delay {
public:
    // mem: kDelaySamples floats; sos: the SOS line. Both cleared here (the SDRAM sections are NOLOAD).
    void Init(float sampleRate, float* mem, SosLine sos) {
        fs_ = sampleRate;
        mem_ = mem;
        std::memset(mem_, 0, kDelaySamples * sizeof(float));
        wpos_ = 0;
        sos_ = sos.mem;
        sosN_ = sos.samples;
        sosMax_ = float(sosN_ - 3);
        sosRevMaxHop_ = SosRevMaxHop(sosN_);
        std::memset(sos_, 0, sosN_ * sizeof(float));
        sosW_ = 0;
        sosMode_ = btctl::SosMode::kOff;
        sosOnT_ = m501T_ = mOdT_ = 0.0f;
        sosLevelT_ = 1.0f;
        sosFbT_ = 0.9f;
        sosTargetD_ = 2.0f;
        sosGlides_ = false;
        dc_.Init(fs_);
        crush_.Init(fs_);
        crushIn_.Init(fs_);
        glitch_.Init(fs_ / kControlInterval);
        bbd_.Init(fs_);
        bbdIn_.Init(fs_);
        bbdLfo_.Init(fs_);
        tape_.Init(fs_);
        tapeIn_.Init(fs_, kTapeInputSeed);
        std::fill(std::begin(tapeBuf_), std::end(tapeBuf_), 0.0f);
        tapeLine_ = Line{tapeBuf_, kTapeInputLine, 0};
        fadeLen_ = int(std::lround(kXfadeMs * fs_ / 1000.0f));
        grains_.Init(fadeLen_);
        for (ReverseGrains& gr : headGrains_) gr.Init(fadeLen_);
        sosGrains_.Init(fadeLen_);
        gc_.Init(fs_);
        duck_.Init(fs_);
        sosGc_.Init(fs_ / kControlInterval);
        ctl_ = 1;
        targetD_ = 2.0f;
        fbT_ = inT_ = 0.0f;
        crushT_ = CrushSettings{};
        crushScopeT_ = tapeScopeT_ = bbdScopeT_ = 0.0f;
        tapeT_ = TapeSettings{};
        bbdT_ = BbdSettings{};
        bbdModT_ = BbdModSettings{};
        glideT_ = false;
        bbdOnT_ = 0.0f;
        revT_ = 0.0f;
        spacing_ = 0;
        tapeType_ = false;
        headJump_ = false;
        for (int k = 0; k < kTapeHeads; ++k) {
            heads_[k].on = k == 0 ? 1.0f : 0.0f;
            heads_[k].fbOn = k == 0 ? 1.0f : 0.0f;
            heads_[k].target = 2.0f;
        }
        Snap();
    }

    // Once per engine Process call: the type glides (tape, BBD) or crossfades (digital) a time change and switches
    // the BBD stage in or out; color drives the selected type's color (the others' amounts are 0, the BBD's amount
    // is color whatever the type, so it is set when the stage fades in).
    BT_ITCM void SetTargets(const DelayTargets& t) {
        // delay_time in samples: head 1's delay for digital and BBD, the farthest head's for the tape (head 1 at
        // TapeHeadPlace of it). The reverse windows and the crush clock follow delay_time whatever the type.
        const float d = std::clamp(t.timeMs * fs_ / 1000.0f, 2.0f, float(kDelaySamples - 3));
        const bool tape = t.type == btctl::DelayType::kTape;
        const int spacing = std::clamp(t.tapeSpacing, 0, kTapeSpacings - 1);
        targetD_ = tape ? std::max(TapeHeadPlace(spacing, 0) * d, 2.0f) : d;
        // Head 1's place changes with the type or the spacing: it crossfades there instead of gliding, once a digital
        // crossfade running finishes. Once per block: the float compares are no stall.
        if (tape != tapeType_ || (tape && TapeHeadPlace(spacing, 0) != TapeHeadPlace(spacing_, 0))) headJump_ = true;
        if (headJump_ && !fade_.on) {
            if (!SameBits(targetD_, head_[active_])) {
                head_[active_ ^ 1] = targetD_;
                fade_.Start(fadeLen_);
            }
            headJump_ = false;
        }
        revHop_ = std::min(long(std::lround(d)), kRevMaxHop);
        grains_.SetHop(revHop_);
        for (ReverseGrains& gr : headGrains_) gr.SetHop(revHop_);
        fbT_ = t.feedback;
        glideT_ = t.type != btctl::DelayType::kDigital;
        bbdOnT_ = t.type == btctl::DelayType::kBbd ? 1.0f : 0.0f;
        crushT_ = t.crush;
        crushT_.amount = t.type == btctl::DelayType::kDigital ? t.color : 0.0f;
        crushT_.delayS = d / fs_;
        GlitchSettings gs = t.glitch;
        if (t.type != btctl::DelayType::kDigital) {
            gs.perMin = 0.0f;
            gs.everyBeats = 0;
        }
        glitch_.Set(gs);
        crushScopeT_ = t.crushScope;
        tapeScopeT_ = t.tapeScope;
        bbdScopeT_ = t.bbdScope;
        // Tape heads: the other types play head 1 alone.
        tapeT_ = t.tape;
        tapeT_.age = tape ? t.color : 0.0f;
        // The Binson's drum: no wow, flutter or dropouts (the loop's tape and the input's, ColorInput)
        if (spacing == kBinsonSpacing) tapeT_.wowMs = tapeT_.flutterMs = tapeT_.dropoutsPerMin = 0.0f;
        bbdT_ = t.bbd;
        bbdT_.amount = t.color;
        bbdModT_ = t.bbdMod;
        inT_ = t.inputOn ? 1.0f : 0.0f;
        revT_ = t.reverse ? 1.0f : 0.0f;
        duck_.Set(t.duck);
        // A spacing or type change moves the heads whose place changes through silence (jump).
        const int all = (1 << kTapeHeadCount[spacing]) - 1;
        const int heads = tape ? t.tapeHeads & all : 1;
        // The Multivox: its own Repeat heads feed the loop. The Binson: its selector (echo none, repeat the heads heard,
        // swell all four). Both mix each bus passively (MultivoxBus). Otherwise the loop takes the heads heard at unity.
        const bool mvx = tape && spacing == kMultivoxSpacing, binson = tape && spacing == kBinsonSpacing;
        const int repeats = mvx      ? t.tapeRepeatHeads & all
                            : binson ? (t.tapeBinsonMode == kBinsonEcho    ? 0
                                        : t.tapeBinsonMode == kBinsonSwell ? all
                                                                           : heads)
                                     : heads;
        const bool passive = mvx || binson;
        const float gE = passive ? MultivoxBus(__builtin_popcount(unsigned(heads))) : 1.0f;
        const float gR = passive ? MultivoxBus(__builtin_popcount(unsigned(repeats))) : 1.0f;
        bool apart = false;  // a head feeds the loop at another gain than it plays at
        for (int k = 0; k < kTapeHeads; ++k) {
            TapeHead& h = heads_[k];
            h.on = (heads >> k) & 1 ? gE : 0.0f;
            h.fbOn = (repeats >> k) & 1 ? gR : 0.0f;
            h.target = std::clamp(TapeHeadPlace(spacing, k) * d, 2.0f, float(kDelaySamples - 3));
            apart = apart || h.fbOn != h.on;
            const bool sounding = h.gain.Value() > 0.0f || (loopSplit_ && h.fbGain.Value() > 0.0f);
            // Only a head that moves jumps: one at the same place relative to delay_time (the farthest head between
            // RE-201 and RE-301, every head between Multivox and Binson) keeps playing, its gains ramping. On a type
            // change the sounding heads hold their place while they fade out. Once per block: the float compare is no
            // stall.
            if (k > 0 && (TapeHeadPlace(spacing, k) != TapeHeadPlace(spacing_, k) || tape != tapeType_) && sounding)
                h.jump = true;
        }
        // The loop's gains leave the wet's: they start from where the wet's are (the loop has been taking those).
        if (apart && !loopSplit_) {
            for (TapeHead& h : heads_) h.fbGain = h.gain;
            loopSplit_ = true;
        }
        spacing_ = spacing;
        tapeType_ = tape;
        WalkHeads();
        headsLive_ = headsLive_ || !HeadsIdle();
        // SOS: mode off fades the head out with the old mode's behaviour (sosMode_ and the weights stay).
        const bool armed = t.sosMode != btctl::SosMode::kOff;
        sosOnT_ = armed && t.sosOn ? 1.0f : 0.0f;
        if (armed) {
            if (t.sosMode != sosMode_) {
                sosJump_ = true;
                sosMode_ = t.sosMode;
            }
            m501T_ = sosMode_ == btctl::SosMode::k501 ? 1.0f : 0.0f;
            mOdT_ = sosMode_ == btctl::SosMode::kOverdub ? 1.0f : 0.0f;
        }
        sosTargetD_ = sosMode_ == btctl::SosMode::k501
                          ? std::clamp(t.sosRatio * d, 2.0f, sosMax_)
                          : std::clamp(float(std::lround(t.sosLengthS * fs_)), 2.0f, sosMax_);
        // SOS reverse windows: overdub half the loop (a grain spans one pass and the next starts at the same loop
        // position one pass newer); 301 and 501 the head's delay, at most sosRevMaxHop_ (301 above 60.05 s reverses
        // 60.05 s windows).
        const long sosD = std::lround(sosTargetD_);
        sosGrains_.SetHop(sosMode_ == btctl::SosMode::kOverdub ? std::max(1L, sosD / 2)
                                                                : std::min(sosD, sosRevMaxHop_));
        sosGlides_ = glideT_ && sosMode_ == btctl::SosMode::k501;
        sosLevelT_ = t.sosLevel;
        sosFbT_ = t.sosFeedback;
        if (!sosLive_) SnapSosHeads();  // idle: nothing has moved them since
        sosLive_ = sosLive_ || sosOnT_ > 0.0f;
    }

    // The MIDI clock played beat n of the song (0 its first): delay_crush_glitch_sync beats (glitch.h Glitch::Beat).
    // After SetTargets.
    BT_ITCM void GlitchBeat(uint32_t n) { glitch_.Beat(n); }

    // Jumps every smoothed value to its target.
    void Snap() {
        head_[0] = head_[1] = targetD_;
        active_ = 0;
        fade_ = Crossfade{};
        headJump_ = false;  // head 1 is at its target
        glide_.Snap(targetD_);
        fb_.Init(fs_, btparam::SmoothSeconds(btparam::kDelayFeedback), fbT_);
        const float ctlRate = fs_ / kControlInterval;
        InitSmoothers(crushS_, kCrushSmooth, ctlRate, crushT_);
        crushScopeS_.Init(ctlRate, btparam::SmoothSeconds(btparam::kDelayCrushScope), crushScopeT_);
        SetCrushes(crushT_, crushScopeT_);
        crush_.SnapMask();
        crushIn_.SnapMask();
        InitSmoothers(tapeS_, kTapeSmooth, ctlRate, tapeT_);
        SetTapes(tapeT_, tapeScopeT_);
        tape_.SnapBlend();
        tapeIn_.SnapBlend();
        tapeScopeR_.Init(fs_, btparam::SmoothSeconds(btparam::kDelayTapeScope), tapeScopeT_);
        InitSmoothers(bbdS_, kBbdSmooth, ctlRate, bbdT_);
        bbd_.Set(bbdT_);
        bbd_.SetDelay(targetD_);
        bbd_.Reset();
        bbdIn_.Set(bbdT_);
        bbdIn_.SetDelay(targetD_);
        bbdIn_.Reset();
        bbdInLive_ = false;
        bbdScopeR_.Init(fs_, btparam::SmoothSeconds(btparam::kDelayBbdScope), bbdScopeT_);
        bbdOn_.Init(fs_, kXfadeMs * 1e-3f, bbdOnT_);
        bbdModS_.Init(ctlRate, btparam::SmoothSeconds(btparam::kDelayBbdModDepth), bbdOnT_ * bbdModT_.depth);
        bbdRateS_.Init(ctlRate, btparam::SmoothSeconds(btparam::kDelayBbdModRate), bbdModT_.rateHz);
        bbdLfo_.Reset();
        bbdLfo_.Set(bbdRateS_.Value(), bbdModS_.Value());
        bbdLfo_.Snap(targetD_);
        bbdLive_ = false;
        in_.Init(fs_, kEnableRampS, inT_);
        rev_.Init(fs_, kXfadeMs * 1e-3f, revT_);
        grains_.Reset();
        ResetHeadGrains();
        sosGrains_.Reset();
        SnapSosHeads();
        sosOn_.Init(ctlRate, kXfadeMs * 1e-3f, sosOnT_);
        m501_.Init(ctlRate, kXfadeMs * 1e-3f, m501T_);
        mOd_.Init(ctlRate, kXfadeMs * 1e-3f, mOdT_);
        sosLevel_.Init(ctlRate, btparam::SmoothSeconds(btparam::kDelaySosLevel), sosLevelT_);
        sosFb_.Init(ctlRate, btparam::SmoothSeconds(btparam::kDelaySosFeedback), sosFbT_);
        SetSosGains();
        sosOut_.Snap();
        sosFbIn_.Snap();
        sosKeep_.Snap();
        sosLive_ = sosOnT_ > 0.0f;
        duck_.Snap();
        for (int k = 0; k < kTapeHeads; ++k) {
            TapeHead& h = heads_[k];
            h.gain.Init(fs_, kXfadeMs * 1e-3f, h.on);
            h.fbGain.Init(fs_, kXfadeMs * 1e-3f, h.fbOn);
            h.glide.Snap(h.target);
            h.d = h.target;
            h.cold = h.on == 0.0f && h.fbOn == 0.0f;
            h.jump = false;
        }
        loopSplit_ = !LoopFollowsWet();
        WalkHeads();
        headsLive_ = !HeadsIdle();
    }

    // One sample in (x), the ducker's key (the raw input), the wet out. Live heads run out of line (MixHeads,
    // ReverseHeads), so the idle path keeps its registers.
    BT_ITCM float Process(float x, float key) {
        duck_.Follow(key);
        const float tsc = tapeScopeR_.Process(tapeScopeT_);
        // The loop BBD's share (its stage, feedback path and de-emphasis): the type's crossfade, less the scope.
        const float bon = bbdOn_.Process(bbdOnT_) * (1.0f - bbdScopeR_.Process(bbdScopeT_));
        const float fb = fb_.Process(fbT_);
        if (--ctl_ == 0) {
            ctl_ = kControlInterval;
            CrushSettings cs = StepSmoothers(crushS_, kCrushSmooth, crushT_);
            cs.amount = glitch_.Apply(cs.amount);
            SetCrushes(cs, crushScopeS_.Process(crushScopeT_));
            SetTapes(StepSmoothers(tapeS_, kTapeSmooth, tapeT_), tsc);
            tape_.Tick();
            tapeIn_.Tick();
            duck_.Tick();
            if (loopSplit_ && LoopFollowsWet()) loopSplit_ = false;  // the loop's gains back on the wet's, exactly
            if (headsLive_ && HeadsIdle()) headsLive_ = false;       // head 1 alone again, its gain exactly 1
            bbdLfo_.Set(bbdRateS_.Process(bbdModT_.rateHz), bbdModS_.Process(bbdOnT_ * bbdModT_.depth));
            if (bbdOnT_ > 0.0f || bbdOn_.Value() > 0.0f) {  // the smoothers resume from where they stopped
                const BbdSettings bs = StepSmoothers(bbdS_, kBbdSmooth, bbdT_);
                bbd_.Set(bs);
                bbd_.SetDelay(head_[active_], bbdLfo_.Clock());
                bbdIn_.Set(bs);
                bbdIn_.SetDelay(head_[active_]);  // the input chip is clocked like the delay's, without the clock LFO
            }
        }
        const float g = in_.Process(inT_);
        // Every sample regardless of mode, so the tape's state advances by sample count.
        const bool tapeOn = tape_.Active();
        const float mod = tape_.ReadOffset();
        const float drop = tape_.Dropout();
        // The glide owns the active head except during a digital crossfade; every other place that sets the head
        // re-snaps it.
        if (!fade_.on) {
            if (glideT_) {
                head_[active_] = glide_.Process(targetD_, gc_.a, gc_.b, kTapeGlideMaxRate, 1e-3f);
            } else if (!SameBits(targetD_, head_[active_])) {  // heads >= 2: same bits is equality
                head_[active_ ^ 1] = targetD_;
                fade_.Start(fadeLen_);
            }
        }
        const float boff = bbdLfo_.Process(head_[active_]);  // every sample: the LFO counts samples
        const bool moved = tapeOn || !IsZero(boff);
        const float off = (tapeOn ? mod : 0.0f) + boff;
        const auto pos = [&](float h) { return moved ? Clamp(h + off, 2.0f, float(kDelaySamples - 3)) : h; };
        float wF = Read<kFwdAhead>(pos(head_[active_]));
        if (fade_.on) {
            wF = fade_.Mix(wF, Read<kFwdAhead>(pos(head_[active_ ^ 1])));
            if (fade_.Advance()) {
                active_ ^= 1;
                glide_.Snap(head_[active_]);
            }
        }
        if (headsLive_) wF = MixHeads(wF, moved, off);  // out of line: the idle path keeps its registers
        if (tapeOn) wF *= drop;
        // The loop's forward read: the Repeat heads at Multivox spacing, the selector's at Binson, else the heard heads.
        const float wL = headsLive_ ? (tapeOn ? headsLoop_ * drop : headsLoop_) : wF;
        float w = wF, r = 0.0f;  // r: the direction ramp, 0 forward .. 1 reverse
        if (IsPositive(revT_) || IsPositive(rev_.Value())) {  // a branch, not a zero gain: forward stays bit-identical
            float wR = headsLive_ ? ReverseHeads(moved, off)
                                  : grains_.Process([&](float d) { return Read<kRevAhead>(pos(d)); });
            if (tapeOn) wR *= drop;
            r = rev_.Process(revT_);
            w = wF + SmoothStep(r) * (wR - wF);
            if (IsZero(r) && IsZero(revT_)) {
                grains_.Reset();
                ResetHeadGrains();
                sosGrains_.Reset();
            }
        }
        w *= duck_.Step();  // the ducker: the heard repeats only (the loop takes wL; the SOS head is added after)
        // SOS: idle, the loop is exactly the delay's own (a branch, not a zero gain, so the output stays bit-identical)
        // and the line just records; live, out of line (inlined, its registers cost the idle path ~25 ‰ on the bench).
        if (sosLive_) return ProcessSos(g * x, fb, wL, w, bon, moved, off, r);
        StoreSos(WriteLoop(g * x, fb * wL, bon));
        return tape_.Playback(crush_.InvertBits(BbdOut(bbd_, bon, w)));
    }

    // The chain's input (after a pre EQ) through the input colors: tape (delay_tape_scope all: wow and flutter on a
    // short line, dropouts, saturation, HF loss, bump, hiss), bitcrush (delay_crush_scope all, with its bit inversion)
    // and BBD (delay_bbd_scope all, crossfaded with the BBD stage, through its de-emphasis); x exactly while all three
    // are off. Once per sample, before Process, whatever the scopes: the wobble ramps count samples (an idle tape or
    // crush runs no filters and starts them warm). Settings move on Process's control ticks. always_inline: GCC's unit
    // growth limit otherwise leaves it out of the engine's per-sample loop.
    [[gnu::always_inline]] BT_ITCM float ColorInput(float x) {
        const float off = tapeIn_.ReadOffset();
        const float span = tapeIn_.WobbleSpan();
        const float drop = tapeIn_.Dropout();
        tapeLine_.Write(x);
        // After Write, delay 1 is x itself: no wobble reads x exactly.
        float v = tapeIn_.Active() ? Tap(tapeLine_, 1.0f + span + off, 1.0f) * drop : x;
        v = tapeIn_.Playback(tapeIn_.Record(v));
        const float c = crushIn_.InvertBits(crushIn_.Process(v));
        if (crushIn_.Active()) v = c;
        const float on = bbdOn_.Value() * bbdScopeR_.Value();
        return BbdOut(bbdIn_, on, ThroughBbd(bbdIn_, bbdInLive_, on, v));
    }

private:
    // Both crushes from cs, the amount split by the scope (all: 0 in the loop .. 1 on the input).
    BT_ITCM void SetCrushes(CrushSettings cs, float all) {
        const float a = cs.amount;
        cs.amount = a * (1.0f - all);
        crush_.Set(cs);
        cs.amount = a * all;
        crushIn_.Set(cs);
    }

    // Both tapes from ts, split by the scope (all as above): the loop's keeps wow and flutter at the full age and
    // colors with the share 1 - all; the input's runs at age x all.
    BT_ITCM void SetTapes(TapeSettings ts, float all) {
        ts.colorShare = 1.0f - all;
        tape_.Set(ts);
        ts.colorShare = 1.0f;
        ts.age *= all;
        tapeIn_.Set(ts);
    }

    // v crossfaded by on (0..1) into stage b's output. b runs only while on > 0 and is reset when on falls to 0, so the
    // next switch-in starts from silence (live: b ran since its last reset).
    BT_ITCM static float ThroughBbd(Bbd& b, bool& live, float on, float v) {
        if (IsPositive(on)) {
            live = true;
            return v + on * (b.Process(v) - v);
        }
        if (live) {
            b.Reset();
            live = false;
        }
        return v;
    }

    // v crossfaded by on into stage b's de-emphasis (its state is ThroughBbd's to reset).
    BT_ITCM static float BbdOut(Bbd& b, float on, float v) {
        return IsPositive(on) ? v + on * (b.Output(v) - v) : v;
    }

    // The loop from its input (in) and what it feeds back (fbv, with the BBD's share bon through its feedback path):
    // tape record, DC blocker, crush, BBD, soft limiter, written to the line; returns the written sample.
    // always_inline: the idle path stays the delay's own.
    [[gnu::always_inline]] inline float WriteLoop(float in, float fbv, float bon) {
        if (IsPositive(bon)) fbv += bon * (bbd_.Feedback(fbv) - fbv);
        float v = crush_.Process(dc_.Process(tape_.Record(in + fbv)));
        v = SoftLimit(ThroughBbd(bbd_, bbdLive_, bon, v));
        mem_[wpos_] = v;
        wpos_ = (wpos_ + 1) & kDelayMask;
        return v;
    }

    // Writes v at the SOS line's write slot and advances it. always_inline: the idle path stays the delay's own.
    [[gnu::always_inline]] inline void StoreSos(float v) {
        sos_[sosW_] = v;
        sosW_ = sosW_ + 1 == sosN_ ? 0 : sosW_ + 1;
    }

    // The rest of Process while SOS is live: gx the loop's input (g x), fb the feedback, wL the loop's forward read, w
    // the main wet (ducked), bon the loop BBD's share, moved and off the main head's wobble (tape wow and flutter, the
    // BBD clock LFO), applied to a 501 head, r the direction ramp (0 forward .. 1 reverse): the SOS wet crossfades
    // between its forward head and its reverse grains like the main head. Returns the wet. Per sample only the head,
    // its read, three linear gain steps and, in reverse, the grains; the rest is SosTick's, on Process's control ticks.
    [[gnu::noinline]] BT_ITCM float ProcessSos(float gx, float fb, float wL, float w, float bon, bool moved,
                                               float off, float r) {
        if (ctl_ == kControlInterval) SosTick();  // Process ticked this sample
        const float gOut = sosOut_.Step(), gFb = sosFbIn_.Step(), gKeep = sosKeep_.Step();
        sosHead_[sosActive_] += sosStep_;
        const auto sp = [&](int k) {
            return sosWob_[k] && moved ? Clamp(sosHead_[k] + off, 2.0f, sosMax_) : sosHead_[k];
        };
        float s = ReadSos(sp(sosActive_));
        if (sosFade_.on) {
            s = sosFade_.Mix(s, ReadSos(sp(sosActive_ ^ 1)));
            if (sosFade_.Advance()) {
                sosActive_ ^= 1;
                sosGlide_.Snap(sosHead_[sosActive_]);
                sosStep_ = 0.0f;
            }
        }
        float heard = s;  // the SOS wet: the forward head, or crossfaded to the reverse grains by the delay_mode ramp
        if (IsPositive(r)) {
            // Fresh grains turn around where the head plays (overdub: at 2, the same loop position one pass newer,
            // which keeps the grains on the loop's grid).
            if (sosGrains_.Idle()) sosGrains_.Reset(sosMode_ == btctl::SosMode::kOverdub ? 2.0f : sosHead_[sosActive_]);
            const bool wob = moved && sosMode_ == btctl::SosMode::k501;  // 501's grains wobble like its head
            const float sR = sosGrains_.Process(
                [&](float d) { return ReadSos(Min(wob ? Max(d + off, 2.0f) : d, sosMax_)); });
            heard = s + SmoothStep(r) * (sR - s);
        }
        const float v = WriteLoop(gx, fb * (wL + gFb * s), bon);  // 501: the forward head feeds the loop
        StoreSos(IsPositive(gKeep) ? SoftLimit(v + gKeep * s) : v);  // overdub: the line keeps its forward loop
        return tape_.Playback(crush_.InvertBits(BbdOut(bbd_, bon, w + gOut * heard)));
    }

    // Once per control tick while live: the on/off, mode and level ramps, the gains' next targets (reached linearly over
    // the tick), and the head: a 501 glide step on tape or BBD (spread over the tick's samples), or a crossfade to its
    // target (a mode change always crossfades). Faded out, it ends the live state (the gains are exactly 0).
    [[gnu::noinline]] BT_ITCM void SosTick() {
        sosOut_.Snap();
        sosFbIn_.Snap();
        sosKeep_.Snap();
        if (sosOnT_ == 0.0f && sosOn_.Value() == 0.0f) {
            sosLive_ = false;
            sosGrains_.Reset();  // the next reverse switch-on turns around fresh
            sosStep_ = 0.0f;
            return;
        }
        sosOn_.Process(sosOnT_);
        m501_.Process(m501T_);
        mOd_.Process(mOdT_);
        sosLevel_.Process(sosLevelT_);
        sosFb_.Process(sosFbT_);
        SetSosGains();
        sosStep_ = 0.0f;
        if (sosFade_.on) return;
        if (sosJump_ || !sosGlides_) {
            if (sosTargetD_ != sosHead_[sosActive_]) {
                const int o = sosActive_ ^ 1;
                sosHead_[o] = sosTargetD_;
                sosWob_[o] = sosMode_ == btctl::SosMode::k501;
                sosFade_.Start(fadeLen_);
            }
            sosJump_ = false;
        } else {
            const float next = sosGlide_.Process(sosTargetD_, sosGc_.a, sosGc_.b,
                                                 kTapeGlideMaxRate * float(kControlInterval), 1e-3f);
            sosStep_ = (next - sosHead_[sosActive_]) * (1.0f / float(kControlInterval));
        }
    }

    // The SOS gains' targets from the ramps and smoothers: the wet (on x level), the 501 feedback (on x 501) and the
    // overdub's keep (on x overdub x delay_sos_feedback).
    BT_ITCM void SetSosGains() {
        const float on = SmoothStep(sosOn_.Value());
        sosOut_.Set(on * sosLevel_.Value());
        sosFbIn_.Set(on * m501_.Value());
        sosKeep_.Set(on * mOd_.Value() * sosFb_.Value());
    }

    // Both SOS heads at their target, no fade, no glide.
    BT_ITCM void SnapSosHeads() {
        sosHead_[0] = sosHead_[1] = sosTargetD_;
        sosActive_ = 0;
        sosFade_ = Crossfade{};
        sosGlide_.Snap(sosTargetD_);
        sosStep_ = 0.0f;
        sosWob_[0] = sosWob_[1] = sosMode_ == btctl::SosMode::k501;
        sosJump_ = false;
    }

    // Head 1 alone (the other heads off) in the wet and the loop alike, every gain at its target exactly: Process skips
    // the heads code.
    BT_ITCM bool HeadsIdle() const {
        if (loopSplit_ || !(heads_[0].on == 1.0f && heads_[0].gain.Value() == 1.0f)) return false;
        for (int k = 1; k < kTapeHeads; ++k)
            if (!(heads_[k].on == 0.0f && heads_[k].gain.Value() == 0.0f)) return false;
        return true;
    }

    // Every head feeds the loop at the gain it plays at, its loop gain's ramp exactly on its wet gain's: the loop can
    // take the wet's sum (loopSplit_ false).
    BT_ITCM bool LoopFollowsWet() const {
        for (const TapeHead& h : heads_)
            if (!(h.fbOn == h.on && h.fbGain.Value() == h.gain.Value())) return false;
        return true;
    }

    // The heads MixHeads and ReverseHeads walk: the spacing's, and a head past them still fading out (head 4 after a
    // change from a four-head spacing).
    BT_ITCM void WalkHeads() {
        headsWalk_ = kTapeHeadCount[spacing_];
        for (int k = headsWalk_; k < kTapeHeads; ++k)
            if (!heads_[k].cold) headsWalk_ = k + 1;
    }

    // The forward wet while the heads are live: head 1's read w1 (crossfaded, if a digital fade runs) at its wet gain,
    // plus the other heads at theirs, each read at its glide's place with the main head's wobble (moved, off); and the
    // loop's sum into headsLoop_ (the heads' feedback share): the same reads at the loop gains while loopSplit_, else
    // the wet's sum. A head whose gains have both faded out stops (no read, no glide) and switches back on at head 1's
    // place x its ratio (where head 1 is going, if its crossfade runs); a jumping head (a spacing or type change) holds
    // its place while it fades out, then comes back in at its new place. Steps every walked head's gains once per sample
    // (the loop gains only while loopSplit_: otherwise they wait, and SetTargets restarts them from the wet's).
    [[gnu::noinline]] BT_ITCM float MixHeads(float w1, bool moved, float off) {
        constexpr float kMax = float(kDelaySamples - 3);
        const bool apart = loopSplit_;
        float w = heads_[0].gain.Process(heads_[0].on) * w1;
        float loop = apart ? heads_[0].fbGain.Process(heads_[0].fbOn) * w1 : 0.0f;
        for (int k = 1; k < headsWalk_; ++k) {
            TapeHead& h = heads_[k];
            const float g = h.gain.Process(h.jump ? 0.0f : h.on);
            const float fg = apart ? h.fbGain.Process(h.jump ? 0.0f : h.fbOn) : g;
            if (IsZero(g) && IsZero(fg)) {
                h.cold = true;
                h.jump = false;
                continue;
            }
            if (h.cold) {
                const float h1 = fade_.on ? head_[active_ ^ 1] : head_[active_];
                h.glide.Snap(Min(kTapeHeadRatio[spacing_][k] * h1, kMax));
                h.cold = false;
            }
            const Glide& gl = h.glide;  // at rest or jumping: its place, without the call
            h.d = h.jump || (SameBits(h.target, gl.t) && IsZero(gl.e) && IsZero(gl.v))
                      ? gl.Value()
                      : h.glide.Process(h.target, gc_.a, gc_.b, kTapeGlideMaxRate, 1e-3f);
            const float v = ReadLinear<kFwdAhead>(Clamp(moved ? h.d + off : h.d, 2.0f, kMax));
            w += g * v;
            if (apart) loop += fg * v;
        }
        headsLoop_ = apart ? loop : w;
        return w;
    }

    // The reverse wet while the heads are live, after MixHeads: each heard head reversed in windows of the delay time,
    // read at its distance behind head 1 at the wet gain MixHeads stepped to (a head that only feeds the loop is silent
    // in reverse: the loop takes the forward heads). Head 1 runs the delay's grains; heads 2 to 4 their own, whose
    // launches fall k/n of a window from head 1's (n the spacing's heads: a third, or a quarter at the four-head
    // spacings; a sounding head's first grain starts that far into its window), and a launch waits while another head's
    // grains crossfade, so at most one head reads two grains at a time, except where windows are shorter than n
    // crossfades (a delay time below about 60 ms, 80 ms at the four-head spacings, where the launches wait and the
    // windows stretch) and at a head's first grain (nothing to fade out). A head's grains stop and reset when it falls
    // silent, so a crossfade it left running holds no other head. Heads 2 to 4 read no nearer than head 1's grain and
    // never nearer than 2 (head 1's crossfade landing while they fade out can put head 1 behind them for a sample).
    [[gnu::noinline]] BT_ITCM float ReverseHeads(bool moved, float off) {
        constexpr float kMax = float(kDelaySamples - 3);
        const auto at = [&](float d) { return Clamp(moved ? d + off : d, 2.0f, kMax); };
        // Another head's grains crossfade (skip: heads 2 to 4's index into headGrains_, -1 none).
        const auto othersFading = [&](int skip) {
            bool f = false;
            for (int j = 0; j < headsWalk_ - 1; ++j) f = f || (j != skip && headGrains_[j].Fading());
            return f;
        };
        const float g1 = heads_[0].gain.Value();
        const bool hold1 = othersFading(-1);
        float w = g1 * grains_.Process([&](float d) { return IsPositive(g1) ? Read<kRevAhead>(at(d)) : 0.0f; },
                                       grains_.Idle() || !hold1);
        for (int k = 1; k < headsWalk_; ++k) {
            ReverseGrains& gr = headGrains_[k - 1];
            const float g = heads_[k].gain.Value();
            if (!IsPositive(g)) {
                if (!revCold_[k - 1]) {
                    gr.Reset();
                    revCold_[k - 1] = true;
                }
                continue;
            }
            if (revCold_[k - 1]) {
                const long phase = k * revHop_ / kTapeHeadCount[spacing_];  // samples into the window
                gr.Reset(2.0f + 2.0f * float(phase));
                revCold_[k - 1] = false;
            }
            const bool hold = grains_.Fading() || othersFading(k - 1);
            const float dk = Max(heads_[k].d - head_[active_], 0.0f);
            w += g * gr.Process([&](float d) { return ReadLinear<kRevAhead>(at(d + dk)); }, gr.Idle() || !hold);
        }
        return w;
    }

    // Heads 2 to 4's reverse grains stopped (a direction change back to forward, Snap): the next sound resets them at
    // their phase.
    BT_ITCM void ResetHeadGrains() {
        for (ReverseGrains& gr : headGrains_) gr.Reset();
        for (bool& c : revCold_) c = true;
    }

    // d samples behind the slot about to be written, d >= 2 (so the read never touches that slot). always_inline: every
    // head and grain reads it per sample. kAhead: the line kAhead samples on in the read's direction is preloaded into
    // the cache (a forward head moves to newer samples, +, a reverse grain to older ones, -), so the SDRAM line fill
    // overlaps the arithmetic instead of stalling the read when the stream reaches it.
    template <int kAhead> [[gnu::always_inline]] inline float Read(float d) const {
        const size_t di = size_t(d);
        const float f = d - float(di);
        __builtin_prefetch(&mem_[(wpos_ - di + size_t(kAhead)) & kDelayMask]);
        const float x0 = mem_[(wpos_ - (di - 1)) & kDelayMask];
        const float x1 = mem_[(wpos_ - di) & kDelayMask];
        const float x2 = mem_[(wpos_ - (di + 1)) & kDelayMask];
        const float x3 = mem_[(wpos_ - (di + 2)) & kDelayMask];
        return Hermite(x0, x1, x2, x3, f);
    }

    // Read with linear interpolation (two points, d >= 2): heads 2 and 3 and their grains. At 96 kHz it is within 0.5 dB
    // of Hermite below 10 kHz, at half the loads and a fraction of the arithmetic; at a whole d both give the sample.
    template <int kAhead> [[gnu::always_inline]] inline float ReadLinear(float d) const {
        const size_t di = size_t(d);
        const float f = d - float(di);
        __builtin_prefetch(&mem_[(wpos_ - di + size_t(kAhead)) & kDelayMask]);
        const float x1 = mem_[(wpos_ - di) & kDelayMask];
        const float x2 = mem_[(wpos_ - (di + 1)) & kDelayMask];
        return x1 + f * (x2 - x1);
    }

    // The SOS line d samples behind the slot about to be written, 2 <= d <= sosN_ - 3; exactly a sample at whole d.
    [[gnu::always_inline]] BT_ITCM float ReadSos(float d) const {
        const size_t di = size_t(d);
        const float f = d - float(di);
        const size_t i1 = sosW_ >= di ? sosW_ - di : sosW_ + sosN_ - di;
        if (IsZero(f)) return sos_[i1];  // a whole delay (301, overdub): the sample itself, as Hermite gives it
        const size_t i0 = i1 + 1 == sosN_ ? 0 : i1 + 1;
        const size_t i2 = i1 == 0 ? sosN_ - 1 : i1 - 1;
        const size_t i3 = i2 == 0 ? sosN_ - 1 : i2 - 1;
        return Hermite(sos_[i0], sos_[i1], sos_[i2], sos_[i3], f);
    }

    float fs_ = 0.0f;  // Init
    float* mem_ = nullptr;
    size_t wpos_ = 0;
    float targetD_ = 2.0f, fbT_ = 0.0f, inT_ = 0.0f;
    CrushSettings crushT_;
    float crushScopeT_ = 0.0f, tapeScopeT_ = 0.0f, bbdScopeT_ = 0.0f;  // delay_*_scope: 0 in the loop, 1 on the input
    Ramp tapeScopeR_, bbdScopeR_;  // per sample, over each scope's smoothing
    TapeSettings tapeT_;
    float head_[2] = {2.0f, 2.0f};
    int active_ = 0, fadeLen_ = 1, ctl_ = 1;
    Crossfade fade_;  // digital: from head_[active_] to the other head
    Glide glide_;     // the active head while not fading
    GlideCoefs gc_;
    Smoother fb_;
    Smoother crushS_[std::size(kCrushSmooth)];  // at the control rate
    Smoother crushScopeS_;                      // at the control rate
    Smoother tapeS_[std::size(kTapeSmooth)];
    Ramp in_;
    ReverseGrains grains_;
    ReverseGrains headGrains_[kTapeHeads - 1];  // heads 2 to 4 in reverse (ReverseHeads)
    bool revCold_[kTapeHeads - 1] = {true, true, true};  // their grains stopped: Reset at their phase on the next sound
    long revHop_ = 2;  // the reverse window, samples
    float revT_ = 0.0f;  // 1 reverse, 0 forward
    Ramp rev_;
    DcBlocker dc_;
    Crush crush_;
    Crush crushIn_;  // delay_crush_scope all (ColorInput)
    Glitch glitch_;  // the digital color's glitches (delay_crush_glitch_*)
    Tape tape_;
    Tape tapeIn_;                   // delay_tape_scope all (ColorInput)
    Ducker duck_;                   // the main wet's ducker (duck.h)
    Line tapeLine_;                 // its wow line, in tapeBuf_
    float tapeBuf_[kTapeInputLine];
    // The BBD stage (delay_type BBD).
    Bbd bbd_;
    BbdSettings bbdT_;
    Smoother bbdS_[std::size(kBbdSmooth)];  // at the control rate
    Ramp bbdOn_;                            // the BBD stage's crossfade in and out
    BbdLfo bbdLfo_;
    BbdModSettings bbdModT_;
    Smoother bbdModS_;   // the LFO depth, target bbdOnT_ x depth, at the control rate
    Smoother bbdRateS_;  // the LFO rate, at the control rate (BbdLfo solves for one rate over the delay)
    float bbdOnT_ = 0.0f;
    bool bbdLive_ = false;
    Bbd bbdIn_;  // delay_bbd_scope all (ColorInput)
    bool bbdInLive_ = false;
    bool glideT_ = false;  // time changes glide (tape, BBD) or crossfade (digital)
    // Sound on sound.
    float* sos_ = nullptr;
    size_t sosN_ = 8, sosW_ = 0;  // length, the slot about to be written
    float sosMax_ = 5.0f;         // sosN_ - 3: the deepest SOS read
    btctl::SosMode sosMode_ = btctl::SosMode::kOff;  // the last mode other than off
    float sosOnT_ = 0.0f, m501T_ = 0.0f, mOdT_ = 0.0f, sosLevelT_ = 1.0f, sosFbT_ = 0.9f, sosTargetD_ = 2.0f;
    ReverseGrains sosGrains_;  // the SOS head's reverse read (delay_mode reverse)
    long sosRevMaxHop_ = 1;    // SosRevMaxHop(sosN_)
    bool sosJump_ = false;    // a mode change: the head crossfades even where it would glide
    bool sosGlides_ = false;  // 501 on tape or BBD
    bool sosLive_ = false;    // the head is on or fading: Process runs ProcessSos
    float sosHead_[2] = {2.0f, 2.0f};
    bool sosWob_[2] = {false, false};  // the head takes wow, flutter and the BBD clock LFO (501)
    int sosActive_ = 0;
    Crossfade sosFade_;  // from sosHead_[sosActive_] to the other head
    Glide sosGlide_;     // the active head while gliding, at the control rate
    GlideCoefs sosGc_;   // the glide laws at the control rate
    float sosStep_ = 0.0f;       // the active head's per-sample move over this tick (its glide step / kControlInterval)
    Ramp sosOn_, m501_, mOd_;    // delay_sos on, and the 501 and overdub weights, over kXfadeMs at the control rate
    Smoother sosLevel_, sosFb_;  // over their parameters' smoothing, at the control rate
    TickRamp sosOut_, sosFbIn_, sosKeep_;  // SetSosGains' gains, linear across each tick
    // Tape heads (delay_tape_heads, delay_tape_spacing, delay_tape_repeat_heads, delay_tape_binson_mode): heads_[0] is
    // head 1 (its gains only: head_ and the glide above place it); heads 2 to 4 glide on their own.
    struct TapeHead {
        float on = 0.0f;      // the wet gain's target: 0, 1, or a passive bus share (Multivox, Binson)
        float fbOn = 0.0f;    // the loop gain's target, the same
        float target = 2.0f;  // the place, samples: TapeHeadPlace x delay_time
        float d = 2.0f;       // the glide's place this sample
        Ramp gain;            // the wet's, over kXfadeMs, per sample
        Ramp fbGain;          // the loop's, over kXfadeMs, per sample
        Glide glide;
        bool cold = true;   // both gains faded out: switches on at head 1's place x its ratio
        bool jump = false;  // a spacing or type change: fading out to move
    };
    TapeHead heads_[kTapeHeads];
    int spacing_ = 0;           // delay_tape_spacing
    bool tapeType_ = false;     // the last SetTargets' type was tape (head 1 at TapeHeadPlace x delay_time)
    // Head 1's place changed with the type or the spacing: it crossfades there instead of gliding once no digital
    // crossfade runs.
    bool headJump_ = false;
    bool headsLive_ = false;    // not head 1 alone at gain 1: Process runs MixHeads
    float headsLoop_ = 0.0f;    // MixHeads' loop sum this sample (the heads' feedback share)
    // The loop's gains run apart from the wet's (a Multivox Repeat mask other than the Echo mask, a Binson echo or
    // swell, or fading back to it): MixHeads steps them and sums the loop on its own.
    bool loopSplit_ = false;
    int headsWalk_ = kTapeHeads - 1;  // WalkHeads: the heads MixHeads and ReverseHeads walk
};

}  // namespace btdsp
