// btmidi::ClockTracker: the beat from 24 clock intervals, across the microsecond counter's wrap; the first port owns
// the clock until it falls silent, and the last tempo is kept after it stops; the beats counted from the first tick or
// from Start, paused by Stop and resumed by Continue, and the other port's transport ignored.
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

// Every 24th tick from the first is a beat; Start makes the next tick beat 0 (Beats() - 1 - Origin() == 0).
TEST(ClockTracker, CountsBeatsFromTheFirstTickAndFromStart) {
    ClockTracker c;
    uint32_t t = Ticks(c, 0, 1000, 20833, 1);
    EXPECT_EQ(c.Beats(), 1u);
    EXPECT_EQ(c.Origin(), 0u);
    t = Ticks(c, 0, t, 20833, 23);
    EXPECT_EQ(c.Beats(), 1u);
    t = Ticks(c, 0, t, 20833, 1);
    EXPECT_EQ(c.Beats(), 2u);
    t = Ticks(c, 0, t, 20833, 5);  // mid-beat
    c.Byte(0, btmidi::kStartByte, t);
    EXPECT_EQ(c.Origin(), 2u);
    c.Byte(0, btmidi::kClockByte, t);
    EXPECT_EQ(c.Beats() - 1 - c.Origin(), 0u);
    t = Ticks(c, 0, t + 20833, 20833, 23);
    EXPECT_EQ(c.Beats(), 3u);
    Ticks(c, 0, t, 20833, 1);
    EXPECT_EQ(c.Beats() - 1 - c.Origin(), 1u);
}

// Stop holds the count where it is in the beat; Continue resumes from there. A port taking the clock over after
// silence starts the count again, running, whatever the last transport byte was.
TEST(ClockTracker, StopPausesContinueResumesTakeoverRestarts) {
    ClockTracker c;
    uint32_t t = Ticks(c, 0, 1000, 20833, 30);  // beats at ticks 0 and 24; 6 into the third
    EXPECT_EQ(c.Beats(), 2u);
    c.Byte(0, btmidi::kStopByte, t);
    EXPECT_FALSE(c.Running());
    t = Ticks(c, 0, t, 20833, 50);
    EXPECT_EQ(c.Beats(), 2u);
    c.Byte(0, btmidi::kContinueByte, t);
    EXPECT_TRUE(c.Running());
    t = Ticks(c, 0, t, 20833, 18);
    EXPECT_EQ(c.Beats(), 2u);
    t = Ticks(c, 0, t, 20833, 1);
    EXPECT_EQ(c.Beats(), 3u);
    c.Byte(0, btmidi::kStopByte, t);
    c.Poll(t + 500001);
    EXPECT_EQ(c.Owner(), -1);
    Ticks(c, 1, t + 500001, 25000, 1);
    EXPECT_EQ(c.Owner(), 1);
    EXPECT_TRUE(c.Running());
    EXPECT_EQ(c.Beats(), 4u);
    EXPECT_EQ(c.Beats() - 1 - c.Origin(), 0u);
}

// While port 0 owns the clock, port 1's Start, Stop and Continue do nothing.
TEST(ClockTracker, OtherPortTransportIgnored) {
    ClockTracker c;
    const uint32_t t = Ticks(c, 0, 1000, 20833, 30);
    c.Byte(1, btmidi::kStopByte, t);
    EXPECT_TRUE(c.Running());
    c.Byte(1, btmidi::kStartByte, t);
    EXPECT_EQ(c.Origin(), 0u);
    Ticks(c, 0, t, 20833, 18);
    EXPECT_EQ(c.Beats(), 2u);
    c.Byte(0, btmidi::kClockByte, t + 18 * 20833);
    EXPECT_EQ(c.Beats(), 3u);
}
