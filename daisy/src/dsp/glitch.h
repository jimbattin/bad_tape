// The digital color's glitches (delay_crush_glitch_*): bursts in which another amount replaces the crush amount knob 6
// sets. Delay (delay.h) applies them on every control tick, before delay_crush_scope splits the amount, so they land
// wherever the crush sits. A glitch starts at random, perMin a minute on average (a fixed probability per control tick,
// like the tape's dropouts), or (beats) on every everyBeats-th beat of the MIDI clock (Beat; midi_clock.h counts the
// beats from Start). The amount crossfades from knob 6's to one drawn uniformly between minAmount and maxAmount, holds
// for a time drawn uniformly between minMs and maxMs, or lengthBeats x the clock's beat, and crossfades back; each
// crossfade is linear over rampMs (0: a jump at the tick). A beat glitch starts at the next tick and replaces a running
// one; a glitch starting while the last one runs or fades glides to its new amount. A beats-long glitch that starts
// before the clock's beat is measured holds the drawn time until Set brings the beat, then lasts the beats from its
// start. Idle, the amount passes bit-exactly, and with perMin 0 and no beat glitch no random number is drawn. No
// libDaisy, no allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "../memory.h"
#include "blocks.h"

namespace btdsp {

constexpr uint32_t kGlitchSeed = 0x3C6EF372u;  // the start and draw sequence is the same on every boot

// delay_crush_glitch_* in engine units (amounts 0..1, the beats as counts). Delay::SetTargets zeroes perMin and
// everyBeats off the digital type.
struct GlitchSettings {
    float perMin = 0.0f;                       // time: average starts a minute; 0 off
    float minMs = 50.0f, maxMs = 1000.0f;      // duration, drawn uniformly between (either order)
    float minAmount = 0.6f, maxAmount = 1.0f;  // the replacing amount, drawn uniformly between (either order)
    float rampMs = 5.0f;                       // each crossfade, linear; 0 a jump at the tick
    bool beats = false;                        // the clock's beats start the glitches instead of perMin
    int everyBeats = 0;                        // beats: a glitch on every beat whose number is a multiple; 0 off
    int lengthBeats = 0;                       // > 0: every glitch lengthBeats x beatMs instead of the ms draw
    float beatMs = 0.0f;                       // the MIDI clock's beat (ms); 0 none measured yet
};

class Glitch {
public:
    void Init(float tickRate) {
        tickRate_ = tickRate;
        rng_ = XorShift32{kGlitchSeed};
        s_ = GlitchSettings{};
        p_ = w_ = level_ = levelT_ = 0.0f;
        step_ = 1.0f;
        left_ = startLeft_ = 0;
        beat_ = pendingLength_ = false;
    }

    // Once per engine block (Delay::SetTargets). With nothing left to start glitches (time at rate 0, beats at 0) a
    // running glitch ends; its crossfade back still runs. A beats-long glitch that started before the clock's beat was
    // measured gets its length from the first one.
    BT_ITCM void Set(const GlitchSettings& s) {
        s_ = s;
        p_ = s.beats ? 0.0f : std::max(0.0f, s.perMin) / 60.0f / tickRate_;
        step_ = s.rampMs > 0.0f ? std::min(1.0f, 1000.0f / (s.rampMs * tickRate_)) : 1.0f;
        if (!(p_ > 0.0f) && !(s.beats && s.everyBeats > 0)) {
            left_ = 0;
            beat_ = false;
        }
        if (pendingLength_ && s.lengthBeats > 0 && s.beatMs > 0.0f) {
            pendingLength_ = false;
            if (left_ > 0) left_ = std::max(1L, Ticks(float(s.lengthBeats) * s.beatMs) - (startLeft_ - left_));
        }
    }

    // The MIDI clock played beat n of the song (0 its first): with beats on, a multiple of everyBeats starts a glitch
    // at the next tick. After Set, at most once per engine block.
    BT_ITCM void Beat(uint32_t n) {
        if (s_.beats && s_.everyBeats > 0 && n % uint32_t(s_.everyBeats) == 0) beat_ = true;
    }

    // Once per control tick: knob 6's (smoothed) amount, glitched.
    BT_ITCM float Apply(float amount) {
        if (beat_) {
            beat_ = false;
            Start();
        } else if (left_ > 0) {
            --left_;
        } else if (p_ > 0.0f && rng_.Uniform() < p_) {
            Start();
        }
        w_ = Toward(w_, left_ > 0 ? 1.0f : 0.0f);
        level_ = Toward(level_, levelT_);
        if (IsZero(w_)) return amount;
        return amount + w_ * (level_ - amount);
    }

private:
    // A glitch from this tick on. Duration first, then amount: a fixed draw order (the duration is drawn even when the
    // beats set it, so the amounts are the same either way). Beats with no beat measured yet: the drawn duration until
    // Set has one.
    BT_ITCM void Start() {
        left_ = Ticks(Draw(s_.minMs, s_.maxMs));
        pendingLength_ = false;
        if (s_.lengthBeats > 0) {
            if (s_.beatMs > 0.0f) left_ = Ticks(float(s_.lengthBeats) * s_.beatMs);
            else pendingLength_ = true;
        }
        startLeft_ = left_;
        levelT_ = std::clamp(Draw(s_.minAmount, s_.maxAmount), 0.0f, 1.0f);
        if (IsZero(w_)) level_ = levelT_;  // idle: no glide needed
    }
    BT_ITCM long Ticks(float ms) const { return std::max(1L, std::lround(ms * 1e-3f * tickRate_)); }
    BT_ITCM float Draw(float a, float b) { return a + (b - a) * rng_.Uniform(); }
    // x moved toward t by step_, not past it.
    BT_ITCM float Toward(float x, float t) const { return x < t ? std::min(t, x + step_) : std::max(t, x - step_); }

    float tickRate_ = 3000.0f;
    GlitchSettings s_;
    float p_ = 0.0f;                      // start probability per tick
    float step_ = 1.0f;                   // ramp step per tick, in weight (0..1) and in amount
    float w_ = 0.0f;                      // the glitch's weight against knob 6's amount
    float level_ = 0.0f, levelT_ = 0.0f;  // the glitch amount now and drawn
    long left_ = 0;                       // ticks left in the running glitch; 0 none
    long startLeft_ = 0;                  // left_ when it started
    bool beat_ = false;                   // a beat glitch starts at the next tick
    bool pendingLength_ = false;          // beats long, started before the beat was measured: Set sets left_
    XorShift32 rng_{kGlitchSeed};
};

}  // namespace btdsp
