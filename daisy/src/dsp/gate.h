// The reverb's gate (engine.h): silences the reverb's wet between phrases. A peak of the key (the raw input, what LED2
// meters) over each control tick is compared with the threshold: above it the hold restarts, and once open the gate
// stays open while the key is no more than kGateHystDb below the threshold. When the hold runs out the gain falls
// linearly to 0 over the release time; it rises back to 1 in kGateAttackS. The gain ramps linearly across each tick
// and is exactly 1 off or open and exactly 0 closed, so a gate that is off or open leaves the wet bit-exact. The key is
// tracked and the hold counted while the gate is off, so switching one on mid-phrase finds it open. No libDaisy, no
// allocation.
#pragma once

#include <algorithm>
#include <cmath>

#include "../memory.h"
#include "blocks.h"

namespace btdsp {

constexpr float kGateAttackS = 0.001f;  // closed to open
constexpr float kGateHystDb = 3.0f;     // open, the gate holds until the key is this far below the threshold

// reverb_gate_threshold (dBFS), the hold (ms: reverb_gate_hold, or reverb_gate_sync's sixteenths of the clock's beat),
// reverb_gate_release (ms); on: SW3's algorithm's *_gate. Engine::UpdateTargets resolves on and holdMs.
struct GateSettings {
    bool on = false;
    float thresholdDb = -40.0f, holdMs = 300.0f, releaseMs = 20.0f;
};

class ReverbGate {
public:
    void Init(float sampleRate) {
        ctlRate_ = sampleRate / float(kControlInterval);
        ctl_ = 0;
        peak_ = 0.0f;
        holdLeft_ = 0;
        Set(GateSettings{});
        Snap();
    }
    // Once per engine Process call.
    BT_ITCM void Set(const GateSettings& s) {
        on_ = s.on;
        thrOn_ = DbToGain(s.thresholdDb);
        thrOff_ = DbToGain(s.thresholdDb - kGateHystDb);
        holdTicks_ = int(std::lround(s.holdMs * 1e-3f * ctlRate_));
        upStep_ = 1.0f / (kGateAttackS * ctlRate_);
        downStep_ = 1.0f / (s.releaseMs * 1e-3f * ctlRate_);
    }
    // The gain at its target now: 1 off or holding, else 0.
    void Snap() {
        g_ = !on_ || holdLeft_ > 0 ? 1.0f : 0.0f;
        ramp_.t = ramp_.v = g_;
        ramp_.d = 0.0f;
    }
    // Every sample: the key (the raw input) in, the wet's gain out.
    [[gnu::always_inline]] inline float Process(float key) {
        peak_ = Max(peak_, std::fabs(key));
        if (++ctl_ == kControlInterval) {
            ctl_ = 0;
            Tick();
        }
        return ramp_.Step();
    }

private:
    BT_ITCM void Tick() {
        const bool above = Above(peak_, holdLeft_ > 0 ? thrOff_ : thrOn_);
        peak_ = 0.0f;
        if (above) holdLeft_ = holdTicks_;
        else if (holdLeft_ > 0) --holdLeft_;
        const float t = !on_ || holdLeft_ > 0 ? 1.0f : 0.0f;
        if (g_ < t) g_ = std::min(g_ + upStep_, t);
        else if (g_ > t) g_ = std::max(g_ - downStep_, t);
        ramp_.Snap();  // lands exactly on the last target
        ramp_.Set(g_);
    }

    float ctlRate_ = 1.0f, peak_ = 0.0f, thrOn_ = 1.0f, thrOff_ = 1.0f, upStep_ = 0.0f, downStep_ = 0.0f, g_ = 1.0f;
    int ctl_ = 0, holdTicks_ = 0, holdLeft_ = 0;
    bool on_ = false;
    TickRamp ramp_;
};

}  // namespace btdsp
