// The reverb_algo switch through btdsp::Engine: the old tail is cut and the new algorithm starts on a clean pool and
// state, a return during the fade-out keeps the tail, and the switch does not depend on how the caller splits its
// blocks.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "dsp/engine.h"
#include "test_util.h"

namespace {

using namespace bttest;
using btdsp::Engine;

constexpr size_t kF = size_t(Engine::kAlgoFadeSamples), kC = size_t(Engine::kAlgoClearSamples);

// An engine with only the reverb's wet at the output.
struct Rig : EngineRig {
    Rig() {
        Set(btparam::kDelayMix, 0.0f);
        Set(btparam::kReverbMix, 100.0f);
    }
};

// From reverb_algo `algo` (1, the middle: the Hall at the factory settings) after 0.3 s of noise, id set to v: silent
// through the clear, then the new algorithm answers an impulse exactly as one set to v before the first Process (no
// fade, no clear).
void ExpectOldTailCutNewStartsClean(uint8_t id, float v, float algo = 1.0f) {
    const size_t s = Samples(0.3), at = s + kF + kC + kF;
    std::vector<float> inA = Noise(at + Samples(1.0), 0.5f, 12), yA(inA.size());
    std::fill(inA.begin() + Samples(0.3), inA.end(), 0.0f);
    inA[at] = 0.5f;
    Rig a;
    a.e.SetParam(btparam::kReverbAlgo, algo);
    a.Feed(inA, yA, 0, s);
    a.e.SetParam(id, v);
    a.Feed(inA, yA, s, inA.size());

    std::vector<float> inB(kF + Samples(1.0), 0.0f), yB(inB.size());
    inB[kF] = 0.5f;
    Rig b;
    b.e.SetParam(btparam::kReverbAlgo, algo);
    b.e.SetParam(id, v);
    b.Feed(inB, yB, 0, inB.size());

    float silent = 0.0f, diff = 0.0f;
    for (size_t i = s + kF; i < s + kF + kC; ++i) silent = std::max(silent, std::fabs(yA[i]));
    EXPECT_EQ(silent, 0.0f);
    for (size_t i = 0; i < Samples(1.0); ++i) diff = std::max(diff, std::fabs(yA[at + i] - yB[kF + i]));
    EXPECT_LE(diff, 1e-6f);
    EXPECT_GT(Rms(yB, kF, yB.size()), 1e-4);  // the new algorithm did answer
}

}  // namespace

TEST(Switch, OldTailCutNewAlgorithmStartsClean) { ExpectOldTailCutNewStartsClean(btparam::kReverbAlgo, 2.0f); }

// reverb_mid while the middle runs: the Hall's tail is cut and the RMX takes over like a reverb_algo change.
TEST(Switch, MidChangeSwitchesTheMiddle) { ExpectOldTailCutNewStartsClean(btparam::kReverbMid, 0.0f); }
// The same to Massive.
TEST(Switch, MidChangeToMassiveSwitchesTheMiddle) { ExpectOldTailCutNewStartsClean(btparam::kReverbMid, 2.0f); }
// The same to Bloom.
TEST(Switch, MidChangeToBloomSwitchesTheMiddle) { ExpectOldTailCutNewStartsClean(btparam::kReverbMid, 6.0f); }
// The same to Abyss.
TEST(Switch, MidChangeToAbyssSwitchesTheMiddle) { ExpectOldTailCutNewStartsClean(btparam::kReverbMid, 7.0f); }

// The ITCM slot holds the running algorithm's code: the new one is loaded halfway through the clear, and a switch
// to a third after that reloads at the clear's end.
TEST(Switch, CodeInSlotFollowsTheSwitch) {
    const std::vector<float> in = Noise(Samples(0.1) + 3 * (kF + kC), 0.5f, 15);
    std::vector<float> y(in.size());
    Rig r;
    size_t at = Samples(0.1);
    r.Feed(in, y, 0, at);
    EXPECT_EQ(btmem::gLoadedReverb, btctl::Verb::kHall);
    r.e.SetParam(btparam::kReverbAlgo, 2.0f);  // the Canyon
    r.Feed(in, y, at, at + kF + 3 * kC / 4);
    at += kF + 3 * kC / 4;
    EXPECT_EQ(btmem::gLoadedReverb, btctl::Verb::kCanyon);
    r.e.SetParam(btparam::kReverbAlgo, 0.0f);  // the Plate, mid-clear
    r.Feed(in, y, at, in.size());
    EXPECT_EQ(btmem::gLoadedReverb, btctl::Verb::kPlate);
}

// reverb_mid while the Plate runs: no fade, no clear, the output unchanged.
TEST(Switch, MidChangeOffTheMiddleChangesNothing) {
    const std::vector<float> in = Noise(Samples(0.6), 0.5f, 14);
    std::vector<float> ref(in.size()), y(in.size());
    Rig r0, r;
    r0.e.SetParam(btparam::kReverbAlgo, 0.0f);
    r.e.SetParam(btparam::kReverbAlgo, 0.0f);
    r0.Feed(in, ref, 0, in.size());
    r.Feed(in, y, 0, Samples(0.2));
    r.e.SetParam(btparam::kReverbMid, 1.0f);
    r.Feed(in, y, Samples(0.2), Samples(0.4));
    r.e.SetParam(btparam::kReverbMid, 2.0f);
    r.Feed(in, y, Samples(0.4), in.size());
    EXPECT_EQ(std::memcmp(ref.data(), y.data(), ref.size() * sizeof(float)), 0);
}

// reverb_up while the up runs: the Canyon's tail is cut and the Space Flange takes over like a reverb_algo change.
TEST(Switch, UpChangeSwitchesTheUp) { ExpectOldTailCutNewStartsClean(btparam::kReverbUp, 1.0f, 2.0f); }

// reverb_down while the down runs: the Plate's tail is cut and the RMX takes over like a reverb_algo change.
TEST(Switch, DownChangeSwitchesTheDown) { ExpectOldTailCutNewStartsClean(btparam::kReverbDown, 1.0f, 0.0f); }
// reverb_mid to an algorithm outside its earlier three (3: the Plate) switches the same way.
TEST(Switch, MidChangeToPlateSwitchesTheMiddle) { ExpectOldTailCutNewStartsClean(btparam::kReverbMid, 3.0f); }

// Two positions on one algorithm (reverb_up 4, the Hall, as the middle's): moving reverb_algo between them changes
// nothing, the tail included.
TEST(Switch, PositionsOnOneAlgorithmShareTheTail) {
    const std::vector<float> in = Noise(Samples(0.6), 0.5f, 16);
    std::vector<float> ref(in.size()), y(in.size());
    Rig r0, r;
    r0.e.SetParam(btparam::kReverbUp, 4.0f);
    r.e.SetParam(btparam::kReverbUp, 4.0f);
    r0.Feed(in, ref, 0, in.size());
    r.Feed(in, y, 0, Samples(0.2));
    r.e.SetParam(btparam::kReverbAlgo, 2.0f);
    r.Feed(in, y, Samples(0.2), Samples(0.4));
    r.e.SetParam(btparam::kReverbAlgo, 1.0f);
    r.Feed(in, y, Samples(0.4), in.size());
    EXPECT_EQ(std::memcmp(ref.data(), y.data(), ref.size() * sizeof(float)), 0);
}

// reverb_up while the Hall runs: no fade, no clear, the output unchanged.
TEST(Switch, UpChangeOffTheUpChangesNothing) {
    const std::vector<float> in = Noise(Samples(0.6), 0.5f, 15);
    std::vector<float> ref(in.size()), y(in.size());
    Rig r0, r;
    r0.Feed(in, ref, 0, in.size());
    r.Feed(in, y, 0, Samples(0.2));
    r.e.SetParam(btparam::kReverbUp, 1.0f);
    r.Feed(in, y, Samples(0.2), in.size());
    EXPECT_EQ(std::memcmp(ref.data(), y.data(), ref.size() * sizeof(float)), 0);
}

TEST(Switch, ReturnDuringFadeKeepsTheTail) {
    const size_t s = Samples(0.2);
    const std::vector<float> in = Impulse(Samples(1.0), 0.5f);
    std::vector<float> ref(in.size()), y(in.size());
    Rig r0;
    r0.Feed(in, ref, 0, in.size());
    Rig r;
    r.Feed(in, y, 0, s);
    r.e.SetParam(btparam::kReverbAlgo, 0.0f);
    r.Feed(in, y, s, s + kF / 2);
    r.e.SetParam(btparam::kReverbAlgo, 1.0f);
    r.Feed(in, y, s + kF / 2, in.size());
    EXPECT_LT(std::fabs(y[s + kF / 2 - 1]), std::fabs(ref[s + kF / 2 - 1]) * 0.51f + 1e-9f);  // it did fade
    for (size_t i = s + kF; i < in.size(); ++i) ASSERT_EQ(y[i], ref[i]) << i;
}

TEST(Switch, BlockSizeIndependentAcrossSwitches) {
    const std::vector<float> in = Noise(Samples(1.0), 0.5f, 13);
    const auto render = [&](size_t block) {
        Rig r;
        std::vector<float> y(in.size());
        r.Feed(in, y, 0, Samples(0.2), block);
        r.e.SetParam(btparam::kReverbAlgo, 0.0f);
        r.Feed(in, y, Samples(0.2), Samples(0.4), block);
        r.e.SetParam(btparam::kReverbAlgo, 2.0f);
        r.Feed(in, y, Samples(0.4), in.size(), block);
        return y;
    };
    const std::vector<float> ref = render(1);
    for (size_t block : {48u, 64u}) {
        const std::vector<float> y = render(block);
        EXPECT_EQ(std::memcmp(ref.data(), y.data(), ref.size() * sizeof(float)), 0) << "block " << block;
    }
}
