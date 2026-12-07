// MIDI clock for reverb_gate_sync (dsp/gate.h) and delay_crush_glitch_sync beats (dsp/glitch.h). The main loop
// timestamps every clock byte from USB and MIDI IN (bad_tape.cpp) and hands the beat and the beat count to the engine.
// Host-portable: no libDaisy, no allocation.
#pragma once

#include <cstdint>

namespace btmidi {

constexpr uint8_t kClockByte = 0xF8, kStartByte = 0xFA, kContinueByte = 0xFB, kStopByte = 0xFC;
constexpr uint8_t kClockUsb = 0, kClockMidiIn = 1;  // ports

// MIDI clock tempo and beats: 24 ticks per quarter note. The first port to tick owns the clock until kClockTimeoutUs
// passes with no tick from it; the other port's ticks and transport bytes are ignored meanwhile. The beat is the time
// of the last 24 intervals of the owner's ticks, measured once 25 have arrived since it took over, and kept after the
// clock stops. While the transport runs, every 24th tick from a start plays a beat (Beats counts them since boot): a
// Start, or a port taking the clock over, makes the next tick beat 0 (Origin is then Beats, so a beat's number in the
// song is Beats - 1 - Origin); Stop pauses the count with its place in the beat kept, and Continue resumes it (Song
// Position Pointer is not read). The transport runs from boot, so a clock without Start counts from its first tick.
class ClockTracker {
public:
    static constexpr int kPpq = 24;
    static constexpr uint32_t kClockTimeoutUs = 500000;

    // Any realtime byte (0xF8 and up) from port at nowUs; the ones not handled here are ignored.
    void Byte(uint8_t port, uint8_t b, uint32_t nowUs) {
        if (b == kClockByte) {
            Tick(port, nowUs);
            return;
        }
        Poll(nowUs);
        if (owner_ >= 0 && port != owner_) return;
        if (b == kStartByte) {
            running_ = true;
            Restart();
        } else if (b == kContinueByte) {
            running_ = true;
        } else if (b == kStopByte) {
            running_ = false;
        }
    }
    // A clock byte from port at nowUs (a wrapping microsecond count).
    void Tick(uint8_t port, uint32_t nowUs) {
        Poll(nowUs);
        if (owner_ < 0) {
            owner_ = port;
            count_ = 0;
            running_ = true;
            Restart();
        } else if (port != owner_) {
            return;
        }
        head_ = (head_ + 1) % (kPpq + 1);
        t_[head_] = nowUs;
        last_ = nowUs;
        if (count_ < kPpq + 1) ++count_;
        if (count_ == kPpq + 1) beatMs_ = float(nowUs - t_[(head_ + 1) % (kPpq + 1)]) * 1e-3f;
        if (running_) {
            if (phase_ == 0) ++beats_;
            phase_ = (phase_ + 1) % kPpq;
        }
    }
    // Every main-loop pass: the owner lets go after kClockTimeoutUs without a tick.
    void Poll(uint32_t nowUs) {
        if (owner_ >= 0 && nowUs - last_ > kClockTimeoutUs) owner_ = -1;
    }
    int Owner() const { return owner_; }         // the running clock's port, -1 none
    float BeatMs() const { return beatMs_; }     // 0 until one has been measured since boot
    uint32_t Beats() const { return beats_; }    // beats played since boot (wrapping)
    uint32_t Origin() const { return origin_; }  // Beats() at the last start: the next beat is beat 0
    bool Running() const { return running_; }    // the transport: false between Stop and Start or Continue

private:
    // The next tick is beat 0.
    void Restart() {
        phase_ = 0;
        origin_ = beats_;
    }

    uint32_t t_[kPpq + 1] = {};
    uint32_t last_ = 0;
    int head_ = 0, count_ = 0, owner_ = -1;
    float beatMs_ = 0.0f;
    bool running_ = true;
    int phase_ = 0;  // ticks into the beat
    uint32_t beats_ = 0, origin_ = 0;
};

}  // namespace btmidi
