// The enums' meanings, toggle hysteresis, the FS2 shift debounce, the FS1-under-FS2 preset gestures, the LED cues and
// the expression pedal's travel. Host-portable (no libDaisy, no allocation), covered by tests/controls_test.cpp. Knob
// laws to engineering units live in params.h (FromNorm); parameter smoothing in dsp/blocks.h.
// Toggle positions (board.h): 0 down, 1 middle, 2 up. A switch maps its position to its parameter's value (params.h
// SwitchValue).
#pragma once

#include <cmath>
#include <cstdint>

namespace btctl {

// delay_mode (factory SW1): Up forward, Middle off, Down reverse.
enum class DelayMode : uint8_t { kReverse = 0, kOff = 1, kForward = 2 };
// delay_type (factory SW2): the delay's character, Down bucket brigade, Middle tape, Up digital. Knob 6 (delay_color)
// colors the one selected, from none fully counter-clockwise to full fully clockwise; the BBD keeps its character at 0.
enum class DelayType : uint8_t { kBbd = 0, kTape = 1, kDigital = 2 };
// routing (no factory control), what feeds the reverb: the delay's 100 % wet, the delay mix (default), or the dry
// input (through the EQ when it is placed pre).
enum class Routing : uint8_t { kWet = 0, kMix = 1, kDry = 2 };
// out_r (no factory control): what OUT R carries: a copy of OUT L (default), the reverb's 100 % wet, the delay's 100 %
// wet, or the raw input.
enum class OutR : uint8_t { kLeft = 0, kReverbWet = 1, kDelayWet = 2, kDry = 3 };
// delay_sos_mode (no factory control): what the sound-on-sound head is (dsp/delay.h).
enum class SosMode : uint8_t { kOff = 0, k301 = 1, k501 = 2, kOverdub = 3 };
// reverb_algo (factory SW3): the position, Down, Middle or Up, whose algorithm runs (reverb_down's, reverb_mid's or
// reverb_up's).
enum class Algo : uint8_t { kDown = 0, kMid = 1, kUp = 2 };
// A reverb algorithm: the Plate (dsp/plate.h), the RMX (dsp/rmx.h), the Hall (dsp/hall.h), the Canyon
// (dsp/canyon.h), the Space Flange (dsp/flange.h), Massive (dsp/massive.h), Bloom (dsp/bloom.h) or Abyss
// (dsp/abyss.h). Also the index of its code in the ITCM reverb slot (memory.h LoadReverbCode).
enum class Verb : uint8_t {
    kPlate = 0, kRmx = 1, kHall = 2, kCanyon = 3, kFlange = 4, kMassive = 5, kBloom = 6, kAbyss = 7
};
constexpr int kVerbs = 8;
// reverb_down, reverb_mid and reverb_up (no factory control): the algorithm each reverb_algo position runs, any of the
// eight, in value order (params.h's units name them). The defaults are the Plate (reverb_down 0), the Hall (reverb_mid
// 1) and the Canyon (reverb_up 0); reverb_mid's 0-2 and reverb_up's 0-1 keep the meanings they had when the middle
// offered only the RMX, the Hall and Massive and the up only the Canyon and the Space Flange, so older saved values and
// presets recall the same reverb.
inline constexpr Verb kDownVerbs[kVerbs] = {Verb::kPlate, Verb::kRmx, Verb::kHall, Verb::kMassive, Verb::kCanyon,
                                            Verb::kFlange, Verb::kBloom, Verb::kAbyss};
inline constexpr Verb kMidVerbs[kVerbs] = {Verb::kRmx, Verb::kHall, Verb::kMassive, Verb::kPlate, Verb::kCanyon,
                                           Verb::kFlange, Verb::kBloom, Verb::kAbyss};
inline constexpr Verb kUpVerbs[kVerbs] = {Verb::kCanyon, Verb::kFlange, Verb::kPlate, Verb::kRmx, Verb::kHall,
                                          Verb::kMassive, Verb::kBloom, Verb::kAbyss};
// The pedal host's switches (board.h kSwitchLayout): three on/off/on toggles SW1-SW3 (HotHouse, BurningBungalow, FunBox)
// or four on/on switches SW1-SW4 (Terrarium; a switch reads 2 up or 0 down, never 1).
enum class SwitchLayout : uint8_t { kThreeWay = 0, kTwoWay = 1 };
constexpr int SwitchCount(SwitchLayout l) { return l == SwitchLayout::kTwoWay ? 4 : 3; }
// swN_positions (Terrarium): the two values (down/up) a two-way switch gives a 3-value enum.
enum class SwitchPositions : uint8_t { kFirstLast = 0, kMiddleLast = 1, kFirstMiddle = 2 };
inline SwitchPositions ToSwitchPositions(uint8_t v) { return v <= 2 ? SwitchPositions(v) : SwitchPositions::kFirstLast; }

// A parameter value as the enum; an out-of-range value (never stored: the store Clamp()s) maps to the default.
inline DelayMode ToDelayMode(uint8_t v) { return v <= 2 ? DelayMode(v) : DelayMode::kOff; }
inline DelayType ToDelayType(uint8_t v) { return v <= 2 ? DelayType(v) : DelayType::kTape; }
inline Routing ToRouting(uint8_t v) { return v <= 2 ? Routing(v) : Routing::kMix; }
inline OutR ToOutR(uint8_t v) { return v <= 3 ? OutR(v) : OutR::kLeft; }
inline SosMode ToSosMode(uint8_t v) { return v <= 3 ? SosMode(v) : SosMode::kOff; }
inline Algo ToAlgo(uint8_t v) { return v <= 2 ? Algo(v) : Algo::kMid; }
// The algorithm position a runs while its parameter (reverb_down, reverb_mid or reverb_up) is v; an out-of-range v
// runs the position's default (the Plate, the Hall, the Canyon).
inline Verb PositionVerb(Algo a, uint8_t v) {
    if (v >= kVerbs) return a == Algo::kDown ? Verb::kPlate : a == Algo::kUp ? Verb::kCanyon : Verb::kHall;
    return (a == Algo::kDown ? kDownVerbs : a == Algo::kUp ? kUpVerbs : kMidVerbs)[v];
}
// The running reverb for reverb_algo, reverb_down, reverb_mid and reverb_up values.
inline Verb ToVerb(uint8_t algo, uint8_t down, uint8_t mid, uint8_t up) {
    const Algo a = ToAlgo(algo);
    return PositionVerb(a, a == Algo::kDown ? down : a == Algo::kUp ? up : mid);
}

// Log names.
inline const char* Name(DelayMode m) {
    return m == DelayMode::kReverse ? "rev" : m == DelayMode::kForward ? "fwd" : "off";
}
inline const char* Name(DelayType t) {
    return t == DelayType::kBbd ? "bbd" : t == DelayType::kDigital ? "digital" : "tape";
}
inline const char* Name(Routing r) { return r == Routing::kWet ? "wet" : r == Routing::kDry ? "dry" : "mix"; }
inline const char* Name(SosMode m) {
    return m == SosMode::k301 ? "301" : m == SosMode::k501 ? "501" : m == SosMode::kOverdub ? "overdub" : "off";
}
inline const char* Name(Verb v) {
    return v == Verb::kPlate    ? "plate"
           : v == Verb::kCanyon ? "canyon"
           : v == Verb::kFlange  ? "flange"
           : v == Verb::kHall   ? "hall"
           : v == Verb::kMassive ? "massive"
           : v == Verb::kBloom   ? "bloom"
           : v == Verb::kAbyss   ? "abyss"
                                : "rmx";
}

// A toggle accepts a new position only after it has read that position for kToggleStableBlocks consecutive blocks,
// so a lever moving up <-> down never reports the middle it passes through.
constexpr int kToggleStableBlocks = 90;  // 30 ms at the 3 kHz block rate
class ToggleFilter {
public:
    void Init(uint8_t pos) {
        pos_ = candidate_ = pos;
        count_ = 0;
    }
    // Once per block with the raw position; returns the accepted position.
    uint8_t Process(uint8_t raw) {
        if (raw == pos_) {
            count_ = 0;
            return pos_;
        }
        if (raw != candidate_) {
            candidate_ = raw;
            count_ = 1;
        } else {
            ++count_;
        }
        if (count_ >= kToggleStableBlocks) {
            pos_ = raw;
            count_ = 0;
        }
        return pos_;
    }

private:
    uint8_t pos_ = 1, candidate_ = 1;
    int count_ = 0;
};

// FS2 as the knobs' shift (param_store.h). The raw contact, read once per block, counts as pressed after
// kShiftPressBlocks consecutive pressed reads and as released after kShiftReleaseBlocks consecutive released reads.
// Contact bounce on either edge never flips it. A press registers before a hand can turn a knob far. A release
// waits until the knob that was being turned has settled.
constexpr int kShiftPressBlocks = 15;    // 5 ms at the 3 kHz block rate
constexpr int kShiftReleaseBlocks = 90;  // 30 ms
class ShiftFilter {
public:
    // Once per block with the raw contact; returns the accepted state.
    bool Process(bool raw) {
        if (raw == held_) {
            count_ = 0;
            return held_;
        }
        if (++count_ >= (held_ ? kShiftReleaseBlocks : kShiftPressBlocks)) {
            held_ = raw;
            count_ = 0;
        }
        return held_;
    }

private:
    bool held_ = false;
    int count_ = 0;
};

// FS1 under FS2 (presets): an FS1 press while FS2 is held is no bypass; released before kPresetSaveBlocks it steps to
// the next stored preset, held kPresetSaveBlocks it saves (fired while still held).
constexpr int kPresetSaveBlocks = 4500;  // 1.5 s at the 3 kHz block rate
enum class Fs1Event : uint8_t { kNone, kBypass, kShiftPress, kNext, kSave };
class Fs1Gesture {
public:
    // Once per block: rising = FS1's debounced press edge, pressed = FS1 held (debounced), shift = FS2 held
    // (ShiftFilter). A shifted press keeps its gesture until FS1 is released, whatever FS2 does meanwhile.
    Fs1Event Process(bool rising, bool pressed, bool shift) {
        if (rising) {
            if (!shift) return Fs1Event::kBypass;
            shifted_ = true;
            count_ = 0;
            return Fs1Event::kShiftPress;
        }
        if (!shifted_) return Fs1Event::kNone;
        if (!pressed) {
            shifted_ = false;
            return count_ < kPresetSaveBlocks ? Fs1Event::kNext : Fs1Event::kNone;
        }
        if (count_ < kPresetSaveBlocks && ++count_ == kPresetSaveBlocks) return Fs1Event::kSave;
        return Fs1Event::kNone;
    }

private:
    bool shifted_ = false;
    int count_ = 0;
};

// LED cues (presets): a recall of preset N blinks LED2 N times; a save flashes both LEDs 3 times; a failed or refused
// save, or a next with nothing stored, lights LED2 for 1 s. Then the LEDs go back to their own functions.
enum class Cue : uint8_t { kNone = 0, kRecall = 1, kSaved = 2, kFailed = 3 };
constexpr int kCueBlinkBlocks = 360;  // 120 ms: a recall blink's on (and off) time
constexpr int kCueFlashBlocks = 240;  // 80 ms: a save flash's on (and off) time
constexpr int kCueFailBlocks = 3000;  // 1 s: LED2 lit after a failed or refused save, or nothing to step to
struct CueLeds {
    bool active;
    int8_t led1, led2;  // 0 off, 1 on, -1: the LED keeps its own function
};
class LedCue {
public:
    // count: the recall's preset number (1-10).
    void Start(Cue c, int count) {
        cue_ = c;
        count_ = count;
        t_ = 0;
    }
    // Once per block.
    CueLeds Step() {
        const int t = t_;
        if (t_ < kEndBlocks) ++t_;  // past every cue's end: stop counting
        switch (cue_) {
            case Cue::kRecall:
                if (t >= count_ * 2 * kCueBlinkBlocks) break;
                return {true, -1, int8_t(t % (2 * kCueBlinkBlocks) < kCueBlinkBlocks)};
            case Cue::kSaved: {
                if (t >= 6 * kCueFlashBlocks) break;
                const int8_t on = int8_t(t % (2 * kCueFlashBlocks) < kCueFlashBlocks);
                return {true, on, on};
            }
            case Cue::kFailed:
                if (t >= kCueFailBlocks) break;
                return {true, -1, 1};
            case Cue::kNone: break;
        }
        return {false, -1, -1};
    }

private:
    static constexpr int kEndBlocks = 15 * 2 * kCueBlinkBlocks;  // past the longest cue, a recall count of 15
    Cue cue_ = Cue::kNone;
    int count_ = 0;
    int t_ = 0;
};

// The expression pedal (BurningBungalow, FunBox v3; board.h Pedal(): the wiper 0..1) as travel 0..1: a dead zone at each
// end so heel reaches 0 and toe 1 for a 10K-50K pedal (BurningBungalow DEVELOPING.md "Scaling The Pedal"; R19 220R caps
// toe at about 0.978 with 10K). An empty jack reads about 0.04 (1 % travel); there is no plug detection. A FunBox v3
// buffers the wiper (0..1, an empty jack pulled to heel), so the same dead zones cover it; v1 and v2 have no jack.
constexpr float kPedalHeel = 0.03f, kPedalToe = 0.92f;
inline float PedalTravel(float raw) {
    const float x = (raw - kPedalHeel) * (1.0f / (kPedalToe - kPedalHeel));
    return std::fmin(std::fmax(x, 0.0f), 1.0f);
}

}  // namespace btctl
