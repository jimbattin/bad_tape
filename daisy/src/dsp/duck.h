// The delay's ducker (delay.h): turns the repeats down while the player plays. A peak follower on the key (the raw
// input, what LED2 meters; instant attack, kDuckEnvReleaseS release) is compared with the threshold on every control
// tick: above it the reduction's target is the depth, and it stays there until the follower falls kDuckHystDb below the
// threshold; otherwise 0 dB. The reduction moves linearly in dB toward its target: down by the depth in kDuckAttackS,
// back up by the depth in the release time (rates as for at least kDuckMinSpanDb, so a 0 dB depth still recovers). The
// gain 10^(dB/20) ramps linearly across each tick and is exactly 1 at 0 dB, so a ducker that is off or has recovered
// leaves the wet bit-exact. No libDaisy, no allocation.
#pragma once

#include <algorithm>
#include <cmath>

#include "../memory.h"
#include "blocks.h"

namespace btdsp {

constexpr float kDuckAttackS = 0.01f;     // the full depth down
constexpr float kDuckEnvReleaseS = 0.1f;  // the key follower's release time constant
constexpr float kDuckHystDb = 3.0f;       // ducking holds until the key is this far below the threshold
constexpr float kDuckMinSpanDb = 1.0f;    // the ramps' rates are those of a depth of at least this

// delay_duck_threshold (dBFS), delay_duck_depth (dB, <= 0), delay_duck_release (ms); on: the delay type's delay_*_duck
// (Engine::UpdateTargets resolves it).
struct DuckSettings {
    bool on = false;
    float thresholdDb = -30.0f, depthDb = -18.0f, releaseMs = 100.0f;
};

class Ducker {
public:
    void Init(float sampleRate) {
        rel_ = std::exp(-1.0f / (kDuckEnvReleaseS * sampleRate));
        ctlRate_ = sampleRate / float(kControlInterval);
        env_ = 0.0f;
        Set(DuckSettings{});
        Snap();
    }
    // Once per engine Process call (Delay::SetTargets).
    BT_ITCM void Set(const DuckSettings& s) {
        on_ = s.on;
        thrOn_ = DbToGain(s.thresholdDb);
        thrOff_ = DbToGain(s.thresholdDb - kDuckHystDb);
        depthDb_ = s.depthDb;
        const float span = std::max(-s.depthDb, kDuckMinSpanDb);
        downStep_ = span / (kDuckAttackS * ctlRate_);
        upStep_ = span / (s.releaseMs * 1e-3f * ctlRate_);
    }
    // No reduction, gain exactly 1; the follower keeps its level.
    void Snap() {
        db_ = 0.0f;
        ducking_ = false;
        gain_.t = gain_.v = 1.0f;
        gain_.d = 0.0f;
    }
    // Every sample.
    BT_ITCM void Follow(float key) { env_ = Max(std::fabs(key), Flush(env_ * rel_)); }
    // Every control tick (Delay::Process's), before that sample's Step.
    BT_ITCM void Tick() {
        ducking_ = on_ && Above(env_, ducking_ ? thrOff_ : thrOn_);
        const float t = ducking_ ? depthDb_ : 0.0f;
        if (db_ > t) db_ = std::max(db_ - downStep_, t);
        else if (db_ < t) db_ = std::min(db_ + upStep_, t);
        gain_.Snap();  // lands exactly on the last target
        gain_.Set(IsZero(db_) ? 1.0f : DbToGain(db_));
    }
    // Every sample: the gain.
    [[gnu::always_inline]] inline float Step() { return gain_.Step(); }

private:
    float rel_ = 0.0f, ctlRate_ = 1.0f, env_ = 0.0f;
    float thrOn_ = 1.0f, thrOff_ = 1.0f, depthDb_ = 0.0f, downStep_ = 0.0f, upStep_ = 0.0f, db_ = 0.0f;
    bool on_ = false, ducking_ = false;
    TickRamp gain_;
};

}  // namespace btdsp
