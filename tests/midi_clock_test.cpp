// btmidi::ClockTracker: the beat from 24 clock intervals, across the microsecond counter's wrap; the first port owns
// the clock until it falls silent, and the last tempo is kept after it stops.
#include <gtest/gtest.h>

#include <cstdint>

#include "midi_clock.h"

using btmidi::ClockTracker;

namespace {

// n ticks from port, period us apart, the first at t; returns the time of the next.
uint32_t Ticks(ClockTracker& c, uint8_t port, uint32_t t, uint32_t period, int n) {
    for (int i = 0; i < n; ++i, t += period) c.Tick(port, t);
    return t;
}

}  // namespace

TEST(ClockTracker, BeatAfter25Ticks) {
    for (uint32_t start : {1000u, 0xFFFF0000u}) {
        SCOPED_TRACE(start);
        ClockTracker c;
        const uint32_t t = Ticks(c, 0, start, 20833, 24);
        EXPECT_EQ(c.BeatMs(), 0.0f);
        Ticks(c, 0, t, 20833, 1);
        EXPECT_NEAR(c.BeatMs(), 499.992, 0.01);
        EXPECT_EQ(c.Owner(), 0);
    }
}

TEST(ClockTracker, OwnerIgnoresOtherPortAndHandsOverAfterSilence) {
    ClockTracker c;
    uint32_t t0 = 1000, t1 = 1500;
    for (int i = 0; i < 50; ++i) {  // port 0 at 120 bpm, port 1 interleaved at 100 bpm
        c.Tick(0, t0);
        c.Tick(1, t1);
        t0 += 20833;
        t1 += 25000;
    }
    EXPECT_EQ(c.Owner(), 0);
    EXPECT_NEAR(c.BeatMs(), 499.992, 0.01);
    const uint32_t last = t0 - 20833;
    c.Poll(last + 500001);
    EXPECT_EQ(c.Owner(), -1);
    EXPECT_NEAR(c.BeatMs(), 499.992, 0.01);  // kept
    uint32_t t = Ticks(c, 1, last + 500001, 25000, 24);
    EXPECT_NEAR(c.BeatMs(), 499.992, 0.01);  // not yet measured anew
    EXPECT_EQ(c.Owner(), 1);
    Ticks(c, 1, t, 25000, 1);
    EXPECT_NEAR(c.BeatMs(), 600.0, 0.01);
    EXPECT_EQ(c.Owner(), 1);
}
