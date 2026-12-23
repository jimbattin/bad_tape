// The DSP benchmark (daisy/Makefile APP=bench, build/<BOARD>-bench/bad_tape_bench.bin). No audio: the board, USB and
// SDRAM come up with the pedal's startup (firmware.h: FZ, the MPU), then every stage of the pedal's per-block work is
// timed with the DWT cycle counter on kBlockSize blocks of uniform noise (+-0.5): 200 ms of warm-up blocks, then 2 s of
// measured ones (the launch stage after an untimed 3 s pre-roll), interrupts masked inside each measured block (USB is
// serviced between blocks and between stages). The memory placement matches the pedal's (DSP objects in DTCM, the
// delay line in its own SDRAM bank and the SOS line and the pool's slow region in SDRAM, the fast region in D2, the
// timed block functions in ITCM like AudioCallback), plus a fast region in SDRAM for the pool placement comparison.
// Log lines (usb_log.py; daisy/README.md "Performance"):
//   at power-on and on HELLO "bad_tape_bench <board> sysclk N MHz <build id>";
//   "bench pass N budget B cycles" (B: cycles in one block), then per stage
//   "bench NAME cycles avg A max M permille avg P.p max Q.q" (permille of B), then "bench pass N done".
// Passes repeat forever, 2 s apart. The link's DFU message restarts into the bootloader (checked between stages).
#include <cstdint>
#include <cstdio>

#include "board.h"
#include "controls.h"
#include "dsp/engine.h"
#include "firmware.h"
#include "memory.h"
#include "params.h"
#include "usb_link.h"

using namespace daisy;
using btdsp::kBlockSize;
static_assert(btdsp::kSampleRate == 96000.0f, "the codec runs at SAI_96KHZ");

namespace {

// Block counts for a duration, so a stage covers the same audio time whatever kBlockSize is.
constexpr int MsBlocks(int ms) { return int(size_t(ms) * size_t(btdsp::kSampleRate) / 1000 / kBlockSize); }
constexpr int kWarmBlocks = MsBlocks(200), kRunBlocks = MsBlocks(2000), kNoiseBlocks = 64;
constexpr int kSweepBlocks = MsBlocks(20);        // the sweeps' half period
constexpr int kLaunchPreBlocks = MsBlocks(3000);  // the launch stage's untimed pre-roll
constexpr uint32_t kPassGapMs = 2000;
constexpr btctl::DelayType kDelayTypes[] = {btctl::DelayType::kBbd, btctl::DelayType::kTape,
                                            btctl::DelayType::kDigital};  // the bench order

// The worst-case settings (daisy/README.md "Performance"; the device runs use the same list).
constexpr struct {
    uint8_t id;
    float v;
} kWorst[] = {
    {btparam::kDelayTime, 2000},        {btparam::kDelayFeedback, 110},    {btparam::kDelayColor, 100},
    {btparam::kDelayMix, 100},          {btparam::kReverbMix, 100},        {btparam::kPlateSize, 100},
    {btparam::kPlateChorus, 100},       {btparam::kPlateMidDecay, 20},     {btparam::kHallSize, 39},
    {btparam::kHallRtMid, 20},          {btparam::kHallWander, 100},       {btparam::kHallSpin, 100},
    {btparam::kHallSpread, 100},        {btparam::kHallEchoLevel1, 0},     {btparam::kHallEchoLevel2, 0},
    {btparam::kHallEchoLevel3, 0},      {btparam::kHallEchoLevel4, 0},     {btparam::kCanyonMasterDelay, 100},
    {btparam::kCanyonMasterDepth, 100}, {btparam::kCanyonFeedback, 100},  {btparam::kDelayType, 0},
    {btparam::kDelayBbdScope, 1},
    {btparam::kEqEnable, 1},            {btparam::kEqPosition, 1},         {btparam::kEqLowGain, 12},
    {btparam::kEqMidGain1, 12},         {btparam::kEqMidGain2, 12},        {btparam::kEqMidGain3, 12},
    {btparam::kEqHighGain, 12},         {btparam::kDelaySosMode, 2},       {btparam::kDelaySos, 1},
    {btparam::kDelaySosRatio, 4},       {btparam::kDelayBbdDuck, 1},       {btparam::kPlateGate, 1},
    {btparam::kHallGate, 1},            {btparam::kCanyonGate, 1},         {btparam::kFlangeMasterDelay, 100},
    {btparam::kFlangeMasterDepth, 100}, {btparam::kFlangeFeedback, 100},   {btparam::kFlangeGate, 1},
    {btparam::kRmxSize, 200},           {btparam::kRmxDecay, 30},          {btparam::kRmxGrit, 1},
    {btparam::kRmxGate, 1},             {btparam::kMassiveDecay, 64},      {btparam::kMassiveDetune, 64},
    {btparam::kMassivePredelay, 300},   {btparam::kMassiveGate, 1},        {btparam::kBloomSize, 200},
    {btparam::kBloomDecay, 60},         {btparam::kBloomPredelay, 200},    {btparam::kBloomGate, 1},
    {btparam::kAbyssSizeA, 150},        {btparam::kAbyssSizeB, 150},       {btparam::kAbyssDiffA, 108},
    {btparam::kAbyssDiffB, 108},        {btparam::kAbyssDepthA, 10},       {btparam::kAbyssDepthB, 10},
    {btparam::kAbyssRate, 100},         {btparam::kAbyssSpread, 0},        {btparam::kAbyssGate, 1},
};

btboard::Board hw;
BT_DTCM btdsp::Engine gEngine;
BT_DTCM btdsp::Delay gDelay;
BT_DTCM btdsp::Plate gPlate;
BT_DTCM btdsp::Rmx gRmx;
BT_DTCM btdsp::Hall gHall;
BT_DTCM btdsp::Canyon gCanyon;
BT_DTCM btdsp::Flange gFlange;
BT_DTCM btdsp::Massive gMassive;
BT_DTCM btdsp::Bloom gBloom;
BT_DTCM btdsp::Abyss gAbyss;
BT_DTCM btdsp::Eq gEq;
// The resample stage's reverb: its folded wet is its input (L = R = in / (2 kReverbFold)).
struct PassReverb final : btdsp::Reverb {
    void Init(float, const btdsp::ReverbPool&) override {}
    void Reset() override {}
    void SetParam(uint8_t, float) override {}
    void Snap() override {}
    BT_ITCM void Process(const float* in, float* outL, float* outR, size_t n) override {
        for (size_t i = 0; i < n; ++i) outL[i] = outR[i] = in[i] * btdsp::kReverbDry;
    }
};
BT_DTCM PassReverb gPassReverb;
BT_DTCM btdsp::HalfRateReverb gResample;
BT_DTCM btctl::ToggleFilter gToggleFilter[3];
BT_DTCM float gNoise[kBlockSize * kNoiseBlocks];
BT_DTCM float gL[kBlockSize], gR[kBlockSize], gOut[kBlockSize], gOutR[kBlockSize];
BT_SDRAM_BANK float gDelayMem[btdsp::kDelaySamples];
BT_SDRAM float gSosMem[btdsp::kSosSamples];
BT_SDRAM float gReverbSlow[btdsp::kReverbSlowFloats];
BT_D2 float gReverbFast[btdsp::kReverbFastFloats];
BT_SDRAM float gFastInSdram[btdsp::kReverbFastFloats];  // the alternative fast region
btdsp::Reverb* gStageReverb = nullptr;                 // the algorithm blockReverb runs (stageReverb)
uint32_t gBudget = 1;                                  // cycles in one block period

void logBoot() {
    btusb::Log("bad_tape_bench %s sysclk %u MHz %s", btboard::kName, unsigned(System::GetSysClkFreq() / 1000000),
               btfw::kBuildId);
}

// The timed blocks: k is the block (-kWarmBlocks .. kRunBlocks - 1, measured from 0), in its noise.

// The controls the callback reads: the board, the toggle filters, the knobs.
BT_ITCM void blockControls(int, const float*) {
    volatile float sink = 0.0f;
    hw.Process();
    for (int t = 0; t < 3; ++t) gToggleFilter[t].Process(hw.Toggle(t));
    float s = 0.0f;
    for (int k = 0; k < 6; ++k) s += hw.Knob(k);
    sink = s;
    (void)sink;
}
// gDelay alone.
BT_ITCM void blockDelay(int, const float* in) {
    for (size_t i = 0; i < kBlockSize; ++i) gOut[i] = gDelay.Process(in[i], in[i]);
}
// gDelay with its input colors (every scope all).
BT_ITCM void blockDelayAll(int, const float* in) {
    for (size_t i = 0; i < kBlockSize; ++i) gOut[i] = gDelay.Process(gDelay.ColorInput(in[i]), in[i]);
}
// gStageReverb alone, at kReverbRate: half a block's samples, the block period's worth.
BT_ITCM void blockReverb(int, const float* in) { gStageReverb->Process(in, gL, gR, kBlockSize / 2); }
// A reverb switch's code load: the RMX's code (the largest) into the ITCM reverb slot, then the Plate's, alternately.
BT_ITCM void blockReverbLoad(int k, const float*) {
    btmem::LoadReverbCode(k & 1 ? btctl::Verb::kPlate : btctl::Verb::kRmx);
}
// The half-band resampler around a reverb that costs nothing.
BT_ITCM void blockResample(int, const float* in) { gResample.Process(gPassReverb, in, gOut, kBlockSize); }
// gEq alone.
BT_ITCM void blockEq(int, const float* in) {
    for (size_t i = 0; i < kBlockSize; ++i) gOut[i] = gEq.Process(in[i]);
}
// gEq alone, every gain flipped between +-12 dB and every frequency between its range's ends every kSweepBlocks, so
// every section recomputes its coefficients on every control tick.
BT_ITCM void blockEqSweep(int k, const float* in) {
    if (k % kSweepBlocks == 0) {
        using namespace btparam;
        const bool up = (k / kSweepBlocks) & 1;
        for (int b = 0; b < btdsp::eq::kBands; ++b) {
            const ParamDef& f = kParams[btdsp::eq::kFreqId[b]];
            gEq.SetParam(btdsp::eq::kGainId[b], up ? 12.0f : -12.0f);
            gEq.SetParam(f.id, up ? f.max : f.min);
        }
    }
    blockEq(k, in);
}
// The whole chain.
BT_ITCM void blockEngine(int, const float* in) { gEngine.Process(in, gOut, gOutR, kBlockSize); }
// The whole chain, reverb_algo moved to the down position (reverb_down's default, the Plate) at measured block 0 (the
// switch loads the Plate's code).
BT_ITCM void blockEngineSw3(int k, const float* in) {
    if (k == 0) gEngine.SetParam(btparam::kReverbAlgo, 0.0f);
    gEngine.Process(in, gOut, gOutR, kBlockSize);
}
// The whole chain, knob 4 swept 10 <-> 2000 ms every kSweepBlocks.
BT_ITCM void blockEngineTimeSweep(int k, const float* in) {
    if (k % kSweepBlocks == 0) gEngine.SetParam(btparam::kDelayTime, (k / kSweepBlocks) & 1 ? 10.0f : 2000.0f);
    gEngine.Process(in, gOut, gOutR, kBlockSize);
}
// The whole chain, the running reverb's SIZE (gSizeId) flipped between its range's ends every kSweepBlocks: it glides
// throughout, its reads interpolated and its coefficients recomputed on every tick.
uint8_t gSizeId = btparam::kRmxSize;
BT_ITCM void blockEngineSizeSweep(int k, const float* in) {
    if (k % kSweepBlocks == 0) {
        const btparam::ParamDef& p = btparam::kParams[gSizeId];
        gEngine.SetParam(gSizeId, (k / kSweepBlocks) & 1 ? p.min : p.max);
    }
    gEngine.Process(in, gOut, gOutR, kBlockSize);
}

// Abyss's dearest state: both sizes gliding and both diffs ramping, flipped as knob 3's Space moves them.
BT_ITCM void blockEngineAbyssSweep(int k, const float* in) {
    if (k % kSweepBlocks == 0) {
        for (uint8_t id : {btparam::kAbyssSizeA, btparam::kAbyssSizeB, btparam::kAbyssDiffA,
                           btparam::kAbyssDiffB}) {
            const btparam::ParamDef& p = btparam::kParams[id];
            gEngine.SetParam(id, (k / kSweepBlocks) & 1 ? p.min : p.max);
        }
    }
    gEngine.Process(in, gOut, gOutR, kBlockSize);
}
// The whole chain, the EQ's five gains flipped between +-12 dB every kSweepBlocks.
BT_ITCM void blockEngineEqSweep(int k, const float* in) {
    if (k % kSweepBlocks == 0) {
        const float g = (k / kSweepBlocks) & 1 ? -12.0f : 12.0f;
        for (uint8_t id : btdsp::eq::kGainId) gEngine.SetParam(id, g);
    }
    gEngine.Process(in, gOut, gOutR, kBlockSize);
}

// block(k, in) once per block, k from -kWarmBlocks. Logs the average and maximum cycles of the measured blocks. noipa:
// block stays an indirect call, so GCC cannot clone this (SRAM) function and inline an ITCM block into it.
[[gnu::noipa]] void timeStage(const char* name, void (*block)(int k, const float* in)) {
    uint64_t sum = 0;
    uint32_t max = 0;
    for (int k = -kWarmBlocks; k < kRunBlocks; ++k) {
        const float* in = gNoise + size_t((k + kWarmBlocks) % kNoiseBlocks) * kBlockSize;
        __disable_irq();
        __asm__ volatile("" ::: "memory");
        const uint32_t t0 = DWT->CYCCNT;
        block(k, in);
        __asm__ volatile("" ::: "memory");
        const uint32_t c = DWT->CYCCNT - t0;
        __enable_irq();
        if (k < 0) continue;
        sum += c;
        if (c > max) max = c;
    }
    const uint32_t avg = uint32_t(sum / kRunBlocks);
    const uint32_t pa = uint32_t(uint64_t(avg) * 10000 / gBudget), pm = uint32_t(uint64_t(max) * 10000 / gBudget);
    btusb::Log("bench %s cycles avg %lu max %lu permille avg %lu.%lu max %lu.%lu", name, (unsigned long)avg,
               (unsigned long)max, (unsigned long)(pa / 10), (unsigned long)(pa % 10), (unsigned long)(pm / 10),
               (unsigned long)(pm % 10));
    btusb::ServeHelloDfu(logBoot);
}

// The delay alone at 2000 ms, 110 % feedback, type at full color (knob 6 fully clockwise; digital: every crush
// option on). all: every scope all, the input colors timed too (forward only). spacing: -1 the factory heads (the tape:
// head 3 alone at RE-201, at 2 s; digital and BBD: head 1 at 2 s); otherwise every head playing and feeding the loop
// at that delay_tape_spacing (RE-301: three heads, head 3 at 2 s, head 1 at 375 ms; Multivox: four, head 4 at 2 s,
// head 1 at 500 ms).
void stageDelay(const char* name, bool reverse, btctl::DelayType type, bool all = false, int spacing = -1) {
    using btparam::kParams;
    btdsp::DelayTargets t;
    t.timeMs = 2000.0f;
    t.feedback = 1.1f;
    t.type = type;
    t.color = 1.0f;
    t.crush.driveDb = kParams[btparam::kDelayCrushDrive].def;
    t.crush.rateHz = kParams[btparam::kDelayCrushRate].def;
    t.crush.aaRatio = kParams[btparam::kDelayCrushAa].def;
    t.crush.toneRatio = kParams[btparam::kDelayCrushTone].def;
    t.crush.open = t.crush.clock = t.crush.wrap = t.crush.bits = 1.0f;
    t.crush.mask = int(kParams[btparam::kDelayCrushMask].def);
    t.reverse = reverse;
    if (all) t.crushScope = t.tapeScope = t.bbdScope = 1.0f;
    if (spacing >= 0) {
        t.tapeHeads = 15;
        t.tapeRepeatHeads = 15;
        t.tapeSpacing = spacing;
    }
    // 501 at ratio 4 behind the 2 s head: one more far SDRAM read stream, fed back.
    t.sosMode = btctl::SosMode::k501;
    t.sosOn = true;
    t.sosRatio = 4.0f;
    t.duck.on = true;  // the ducker live
    gDelay.Init(btdsp::kSampleRate, gDelayMem, btdsp::SosLine{gSosMem, btdsp::kSosSamples});
    gDelay.SetTargets(t);
    gDelay.Snap();
    timeStage(name, all ? blockDelayAll : blockDelay);
}

// Reverb v (r) alone, its code loaded into the ITCM reverb slot; worst: at kWorst.
void stageReverb(const char* name, btctl::Verb v, btdsp::Reverb& r, bool worst, float* fast) {
    const btdsp::ReverbPool pool{fast, gReverbSlow};
    btdsp::ClearPool(pool, 0, btdsp::kReverbPoolFloats);
    btmem::LoadReverbCode(v);
    r.Init(btdsp::kReverbRate, pool);
    if (worst)  // the other groups' ids are ignored
        for (const auto& s : kWorst) r.SetParam(s.id, btparam::Clamp(btparam::kParams[s.id], s.v));
    r.Snap();
    gStageReverb = &r;
    timeStage(name, blockReverb);
}

// The EQ alone at kWorst (every section on); sweep: every gain and frequency flips between its extremes every 20 ms
// (blockEqSweep), so every section recomputes its coefficients on every control tick.
void stageEq(const char* name, bool sweep) {
    gEq.Init(btdsp::kSampleRate);
    for (const auto& s : kWorst) gEq.SetParam(s.id, btparam::Clamp(btparam::kParams[s.id], s.v));  // others ignored
    gEq.Snap();
    timeStage(name, sweep ? blockEqSweep : blockEq);
}

// The engine at the worst settings (the BBD, the heaviest delay type, at full color), delay_mode = mode, running
// reverb v (reverb_algo at its factory middle, reverb_mid picking v).
void initEngine(int mode, btctl::Verb v) {
    gEngine.Init(btdsp::kSampleRate, gDelayMem, btdsp::SosLine{gSosMem, btdsp::kSosSamples},
                 btdsp::ReverbPool{gReverbFast, gReverbSlow});
    for (const auto& s : kWorst) gEngine.SetParam(s.id, s.v);
    gEngine.SetParam(btparam::kDelayMode, float(mode));
    gEngine.SetParam(btparam::kReverbAlgo, float(btctl::Algo::kMid));
    int mid = 0;
    while (btctl::kMidVerbs[mid] != v) ++mid;
    gEngine.SetParam(btparam::kReverbMid, float(mid));
}

// initEngine with the tape at full color, every head playing and feeding the loop at delay_tape_spacing spacing (RE-301:
// three heads, head 3 at 2 s, head 1 at 375 ms; Multivox: four, head 4 at 2 s, head 1 at 500 ms), ducking on.
void initEngineHeads(int mode, btctl::Verb v, int spacing) {
    initEngine(mode, v);
    gEngine.SetParam(btparam::kDelayType, 1.0f);
    gEngine.SetParam(btparam::kDelayTapeDuck, 1.0f);
    gEngine.SetParam(btparam::kDelayTapeHeads, 15.0f);
    gEngine.SetParam(btparam::kDelayTapeRepeatHeads, 15.0f);
    gEngine.SetParam(btparam::kDelayTapeSpacing, float(spacing));
}

// The whole chain, untimed, for blocks.
void preRoll(int blocks) {
    for (int k = 0; k < blocks; ++k)
        gEngine.Process(gNoise + size_t(k % kNoiseBlocks) * kBlockSize, gOut, gOutR, kBlockSize);
}

void runPass(unsigned pass) {
    btusb::Log("bench pass %u budget %lu cycles", pass, (unsigned long)gBudget);
    btusb::ServeHelloDfu(logBoot);
    timeStage("controls", blockControls);

    for (bool reverse : {false, true}) {
        for (btctl::DelayType type : kDelayTypes) {
            char name[32];
            snprintf(name, sizeof name, "delay %s %s", reverse ? "rev" : "fwd", btctl::Name(type));
            stageDelay(name, reverse, type);
        }
    }
    for (btctl::DelayType type : kDelayTypes) {
        char name[32];
        snprintf(name, sizeof name, "delay fwd %s all", btctl::Name(type));
        stageDelay(name, false, type, true);
    }
    stageDelay("delay fwd tape heads", false, btctl::DelayType::kTape, false, 1);
    stageDelay("delay rev tape heads", true, btctl::DelayType::kTape, false, 1);
    stageDelay("delay fwd tape mvx", false, btctl::DelayType::kTape, false, 2);
    stageDelay("delay rev tape mvx", true, btctl::DelayType::kTape, false, 2);

    using btctl::Verb;
    const struct {
        Verb v;
        btdsp::Reverb& r;
    } reverbs[] = {{Verb::kPlate, gPlate}, {Verb::kRmx, gRmx}, {Verb::kHall, gHall}, {Verb::kCanyon, gCanyon},
                   {Verb::kFlange, gFlange}, {Verb::kMassive, gMassive}, {Verb::kBloom, gBloom},
                   {Verb::kAbyss, gAbyss}};
    for (const auto& rv : reverbs) {
        for (int k = 0; k < 3; ++k) {
            static const char* const kSuffix[3] = {"default", "worst", "worst sdram"};
            char name[32];
            snprintf(name, sizeof name, "%s %s", btctl::Name(rv.v), kSuffix[k]);
            stageReverb(name, rv.v, rv.r, k > 0, k == 2 ? gFastInSdram : gReverbFast);
        }
    }
    timeStage("reverb code load", blockReverbLoad);
    gResample.Reset();
    timeStage("resample", blockResample);
    stageEq("eq worst", false);
    stageEq("eq sweep", true);

    for (int mode = 2; mode >= 0; --mode) {
        for (const auto& rv : reverbs) {
            char name[32];
            snprintf(name, sizeof name, "engine %s %s", btctl::Name(btctl::DelayMode(mode)), btctl::Name(rv.v));
            initEngine(mode, rv.v);
            timeStage(name, blockEngine);
        }
    }

    // reverb_algo middle -> Plate at measured block 0: the fade-out, the pool clear, the code load and the fade-in are
    // inside the run.
    initEngine(0, Verb::kRmx);
    timeStage("engine sw3 switch", blockEngineSw3);
    // Knob 4 swept 10 <-> 2000 ms every 20 ms: tape and BBD glide, digital crossfades.
    for (btctl::DelayType type : kDelayTypes) {
        char name[40];
        snprintf(name, sizeof name, "engine time sweep %s", btctl::Name(type));
        initEngine(2, Verb::kRmx);
        gEngine.SetParam(btparam::kDelayType, float(uint8_t(type)));
        timeStage(name, blockEngineTimeSweep);
    }
    // SIZE (knob 3's Space moves it) gliding throughout, reverse: the RMX and the Plate off their exact reads.
    for (const auto& sz : {std::pair{Verb::kRmx, btparam::kRmxSize}, std::pair{Verb::kPlate, btparam::kPlateSize},
                           std::pair{Verb::kBloom, btparam::kBloomSize}}) {
        char name[40];
        snprintf(name, sizeof name, "engine size sweep rev %s", btctl::Name(sz.first));
        initEngine(0, sz.first);
        gSizeId = sz.second;
        timeStage(name, blockEngineSizeSweep);
    }
    initEngine(0, Verb::kAbyss);
    timeStage("engine size sweep rev abyss", blockEngineAbyssSweep);
    // The EQ's gains flipped every 20 ms inside the whole chain (reverse, Plate: the pedal's worst row).
    initEngine(0, Verb::kPlate);
    timeStage("engine eq sweep rev plate", blockEngineEqSweep);
    // The same from 3 s after the flip (an untimed pre-roll): the measured run holds the 20 ms in which the main head's
    // and the SOS head's grains (its 4 s turnaround grain, 8 s back, ends with a 2 s main window) both crossfade.
    initEngine(0, Verb::kPlate);
    preRoll(kLaunchPreBlocks);
    timeStage("engine eq sweep rev plate launch", blockEngineEqSweep);
    // The tape's three heads at RE-301 spacing in the worst rows (kWorst but the tape type, its ducker on).
    initEngineHeads(0, Verb::kPlate, 1);
    timeStage("engine rev plate tape heads", blockEngine);
    initEngineHeads(0, Verb::kPlate, 1);
    timeStage("engine eq sweep rev plate tape heads", blockEngineEqSweep);
    initEngineHeads(0, Verb::kPlate, 1);
    preRoll(kLaunchPreBlocks);
    timeStage("engine eq sweep rev plate tape heads launch", blockEngineEqSweep);
    // The same with four heads at Multivox spacing (head 4 at 8 s), all four feeding the loop.
    initEngineHeads(0, Verb::kPlate, 2);
    timeStage("engine rev plate tape mvx", blockEngine);
    initEngineHeads(0, Verb::kPlate, 2);
    timeStage("engine eq sweep rev plate tape mvx", blockEngineEqSweep);
    initEngineHeads(0, Verb::kPlate, 2);
    preRoll(kLaunchPreBlocks);
    timeStage("engine eq sweep rev plate tape mvx launch", blockEngineEqSweep);
    // The same with Massive (its four networks) instead of the Plate.
    initEngineHeads(0, Verb::kMassive, 2);
    timeStage("engine rev massive tape mvx", blockEngine);
    initEngineHeads(0, Verb::kMassive, 2);
    preRoll(kLaunchPreBlocks);
    timeStage("engine eq sweep rev massive tape mvx launch", blockEngineEqSweep);
    // And with Abyss.
    initEngineHeads(0, Verb::kAbyss, 2);
    timeStage("engine rev abyss tape mvx", blockEngine);
    initEngineHeads(0, Verb::kAbyss, 2);
    preRoll(kLaunchPreBlocks);
    timeStage("engine eq sweep rev abyss tape mvx launch", blockEngineEqSweep);

    btusb::Log("bench pass %u done", pass);
    btusb::ServeHelloDfuFor(kPassGapMs, logBoot);
}

}  // namespace

int main() {
    btfw::Start(hw, kBlockSize, SaiHandle::Config::SampleRate::SAI_96KHZ);
    btusb::Init(hw.seed);
    hw.seed.adc.Start();

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    gBudget = uint32_t(uint64_t(System::GetSysClkFreq()) * kBlockSize / uint32_t(btdsp::kSampleRate));

    btdsp::XorShift32 rng{0x12345678u};
    for (float& v : gNoise) v = rng.Uniform() - 0.5f;
    for (btctl::ToggleFilter& f : gToggleFilter) f.Init(1);

    logBoot();
    for (unsigned pass = 1;; ++pass) runPass(pass);
}
