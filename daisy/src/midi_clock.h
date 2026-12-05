// MIDI clock tempo for reverb_gate_sync (dsp/gate.h). The main loop timestamps every clock byte from USB and MIDI IN
// (bad_tape.cpp) and hands the beat to the engine. Host-portable: no libDaisy, no allocation.
#pragma once

#include <cstdint>

namespace btmidi {

constexpr uint8_t kClockByte = 0xF8;
constexpr uint8_t kClockUsb = 0, kClockMidiIn = 1;  // ports

// MIDI clock tempo: 24 ticks per quarter note. The first port to tick owns the clock until kClockTimeoutUs passes with
// no tick from it; the other port's ticks are ignored meanwhile. The beat is the time of the last 24 intervals of the
// owner's ticks, measured once 25 have arrived since it took over, and kept after the clock stops.
class ClockTracker {
public:
    static constexpr int kPpq = 24;
    static constexpr uint32_t kClockTimeoutUs = 500000;

    // A clock byte from port at nowUs (a wrapping microsecond count).
    void Tick(uint8_t port, uint32_t nowUs) {
        Poll(nowUs);
        if (owner_ < 0) {
            owner_ = port;
            count_ = 0;
        } else if (port != owner_) {
            return;
        }
        head_ = (head_ + 1) % (kPpq + 1);
        t_[head_] = nowUs;
        last_ = nowUs;
        if (count_ < kPpq + 1) ++count_;
        if (count_ == kPpq + 1) beatMs_ = float(nowUs - t_[(head_ + 1) % (kPpq + 1)]) * 1e-3f;
    }
    // Every main-loop pass: the owner lets go after kClockTimeoutUs without a tick.
    void Poll(uint32_t nowUs) {
        if (owner_ >= 0 && nowUs - last_ > kClockTimeoutUs) owner_ = -1;
    }
    int Owner() const { return owner_; }      // the running clock's port, -1 none
    float BeatMs() const { return beatMs_; }  // 0 until one has been measured since boot

private:
    uint32_t t_[kPpq + 1] = {};
    uint32_t last_ = 0;
    int head_ = 0, count_ = 0, owner_ = -1;
    float beatMs_ = 0.0f;
};

}  // namespace btmidi
