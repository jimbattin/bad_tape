// daisy/src/controls.h: the toggle position mapping and hysteresis, the FS2 shift debounce, the FS1-under-FS2 preset
// gestures and the LED cues.
#include "controls.h"

#include <gtest/gtest.h>

using namespace btctl;

TEST(Positions, MapToSwitchMeanings) {
    EXPECT_EQ(ToDelayMode(2), DelayMode::kForward);
    EXPECT_EQ(ToDelayMode(1), DelayMode::kOff);
    EXPECT_EQ(ToDelayMode(0), DelayMode::kReverse);
    EXPECT_EQ(ToDelayType(0), DelayType::kBbd);
    EXPECT_EQ(ToDelayType(1), DelayType::kTape);
    EXPECT_EQ(ToDelayType(2), DelayType::kDigital);
    EXPECT_EQ(ToAlgo(0), Algo::kPlate);
    EXPECT_EQ(ToAlgo(1), Algo::kHall);
    EXPECT_EQ(ToAlgo(2), Algo::kCanyon);
}

TEST(Positions, OutOfRangeIsMiddle) {
    EXPECT_EQ(ToDelayMode(3), DelayMode::kOff);
    EXPECT_EQ(ToDelayType(3), DelayType::kTape);
    EXPECT_EQ(ToAlgo(3), Algo::kHall);
}

TEST(ToggleFilter, UpToDownNeverReportsMiddle) {
    ToggleFilter f;
    f.Init(2);
    for (int i = 0; i < 10; ++i) EXPECT_EQ(f.Process(1), 2);
    for (int i = 0; i < kToggleStableBlocks - 1; ++i) EXPECT_EQ(f.Process(0), 2);
    EXPECT_EQ(f.Process(0), 0);
}

TEST(ToggleFilter, AcceptsExactlyAtStableCount) {
    ToggleFilter f;
    f.Init(0);
    for (int i = 0; i < kToggleStableBlocks - 1; ++i) EXPECT_EQ(f.Process(1), 0);
    EXPECT_EQ(f.Process(1), 1);
}

TEST(ToggleFilter, ReturnToCurrentRestartsCount) {
    ToggleFilter f;
    f.Init(2);
    for (int i = 0; i < kToggleStableBlocks - 1; ++i) f.Process(0);
    EXPECT_EQ(f.Process(2), 2);
    for (int i = 0; i < kToggleStableBlocks - 1; ++i) EXPECT_EQ(f.Process(0), 2);
}

TEST(ShiftFilter, PressAcceptedAfterPressBlocks) {
    ShiftFilter f;
    for (int i = 0; i < kShiftPressBlocks - 1; ++i) EXPECT_FALSE(f.Process(true));
    EXPECT_TRUE(f.Process(true));
}

TEST(ShiftFilter, ReleaseAcceptedAfterReleaseBlocks) {
    ShiftFilter f;
    for (int i = 0; i < kShiftPressBlocks; ++i) f.Process(true);
    for (int i = 0; i < kShiftReleaseBlocks - 1; ++i) EXPECT_TRUE(f.Process(false));
    EXPECT_FALSE(f.Process(false));
}

TEST(ShiftFilter, BounceRestartsCount) {
    ShiftFilter f;
    for (int b = 0; b < 500;) {  // before a press is accepted: 5 pressed reads, 1 released
        for (int i = 0; i < 5; ++i, ++b) EXPECT_FALSE(f.Process(true));
        EXPECT_FALSE(f.Process(false));
        ++b;
    }
    for (int i = 0; i < kShiftPressBlocks; ++i) f.Process(true);
    for (int b = 0; b < 500;) {  // held: 10 released reads, 1 pressed
        for (int i = 0; i < 10; ++i, ++b) EXPECT_TRUE(f.Process(false));
        EXPECT_TRUE(f.Process(true));
        ++b;
    }
}

TEST(PedalTravel, DeadZonesAtHeelAndToe) {
    EXPECT_EQ(PedalTravel(0.0f), 0.0f);
    EXPECT_EQ(PedalTravel(kPedalHeel), 0.0f);
    EXPECT_NEAR(PedalTravel(kPedalToe), 1.0f, 1e-6f);
    EXPECT_EQ(PedalTravel(1.0f), 1.0f);
    EXPECT_NEAR(PedalTravel(0.475f), 0.5f, 1e-6f);
}

TEST(Fs1Gesture, PressWithoutShiftIsBypass) {
    Fs1Gesture g;
    EXPECT_EQ(g.Process(true, true, false), Fs1Event::kBypass);
    EXPECT_EQ(g.Process(false, true, false), Fs1Event::kNone);
    EXPECT_EQ(g.Process(false, false, false), Fs1Event::kNone);
}

TEST(Fs1Gesture, ShiftedTapIsNext) {
    Fs1Gesture g;
    EXPECT_EQ(g.Process(true, true, true), Fs1Event::kShiftPress);
    for (int b = 1; b < 10; ++b) EXPECT_EQ(g.Process(false, true, true), Fs1Event::kNone);
    EXPECT_EQ(g.Process(false, false, true), Fs1Event::kNext);
    EXPECT_EQ(g.Process(false, false, true), Fs1Event::kNone);
}

TEST(Fs1Gesture, ShiftedHoldSavesOnceWhileHeld) {
    Fs1Gesture g;
    EXPECT_EQ(g.Process(true, true, true), Fs1Event::kShiftPress);
    for (int b = 1; b < kPresetSaveBlocks; ++b) ASSERT_EQ(g.Process(false, true, true), Fs1Event::kNone) << b;
    EXPECT_EQ(g.Process(false, true, true), Fs1Event::kSave);
    for (int b = 0; b < 100; ++b) EXPECT_EQ(g.Process(false, true, true), Fs1Event::kNone);
    EXPECT_EQ(g.Process(false, false, true), Fs1Event::kNone);
}

TEST(Fs1Gesture, Fs2ReleasedMidHoldKeepsGesture) {
    Fs1Gesture g;
    EXPECT_EQ(g.Process(true, true, true), Fs1Event::kShiftPress);
    for (int b = 0; b < 10; ++b) EXPECT_EQ(g.Process(false, true, false), Fs1Event::kNone);
    EXPECT_EQ(g.Process(false, false, false), Fs1Event::kNext);
}

TEST(LedCue, RecallBlinksLed2CountTimes) {
    LedCue c;
    EXPECT_FALSE(c.Step().active);
    c.Start(Cue::kRecall, 3);
    for (int t = 0; t < 6 * kCueBlinkBlocks; ++t) {
        const CueLeds l = c.Step();
        ASSERT_TRUE(l.active) << t;
        EXPECT_EQ(l.led1, -1);
        EXPECT_EQ(l.led2, (t / kCueBlinkBlocks) % 2 == 0 ? 1 : 0) << t;
    }
    const CueLeds after = c.Step();
    EXPECT_FALSE(after.active);
    EXPECT_EQ(after.led1, -1);
    EXPECT_EQ(after.led2, -1);
}

TEST(LedCue, RecallOfTenLastsItsTenBlinks) {
    LedCue c;
    c.Start(Cue::kRecall, 10);
    for (int t = 0; t < 20 * kCueBlinkBlocks; ++t) ASSERT_TRUE(c.Step().active) << t;
    EXPECT_FALSE(c.Step().active);
}

TEST(LedCue, SavedFlashesBothLeds) {
    LedCue c;
    c.Start(Cue::kSaved, 0);
    for (int t = 0; t < 6 * kCueFlashBlocks; ++t) {
        const CueLeds l = c.Step();
        ASSERT_TRUE(l.active) << t;
        const int on = (t / kCueFlashBlocks) % 2 == 0 ? 1 : 0;
        EXPECT_EQ(l.led1, on) << t;
        EXPECT_EQ(l.led2, on) << t;
    }
    EXPECT_FALSE(c.Step().active);
}

TEST(LedCue, FailedLightsLed2ForOneSecond) {
    LedCue c;
    c.Start(Cue::kFailed, 0);
    for (int t = 0; t < kCueFailBlocks; ++t) {
        const CueLeds l = c.Step();
        ASSERT_TRUE(l.active) << t;
        EXPECT_EQ(l.led1, -1);
        EXPECT_EQ(l.led2, 1);
    }
    EXPECT_FALSE(c.Step().active);
}
