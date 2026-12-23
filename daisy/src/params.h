// The parameter table: the single source of truth for every parameter of the pedal. The
// firmware, the MIDI CC/NRPN/SysEx protocol (midi.h, link.h), the host render (host/render.cpp), docs/MIDI.md
// (host/gen_midi_doc.cpp, `make midi-doc`) and daisy/tools/usb_log.py (via SysEx DUMP) all read it. Host-portable
// (no libDaisy, no allocation), covered by tests/params_test.cpp.
//
// Ids are append-only: MIDI (NRPN numbers, SysEx ids), the docs and the tools depend on them. Ranges and defaults are
// our own values and may be retuned without renumbering.
//
// Values travel as 14-bit codes (0..16383) along the parameter's taper (ToCode/FromCode) and arrive as 7-bit CC values
// (FromCc). Enums are integers min..max; a code is the value's position on the 0..1 scale (ToNorm) x kCodeMax,
// and FromCode rounds back to the integer.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "controls.h"

namespace btparam {

// kAudio: an offset exponential like an A-taper pot, min + (max - min) * (32^n - 1) / 31; 15 % of the range at n = 0.5.
enum class Taper : uint8_t { kLinear = 0, kLog = 1, kEnum = 2, kAudio = 3 };
// The factory control: the control that drives a parameter out of the box (SW1-SW3 and the FS2 tap through the
// defaults of sw1_assign-sw3_assign and fs2_assign; FS1 is always bypass). It feeds the PARAM record, the docs and
// IsAssignable; nothing reads it to wire a control.
enum class Control : uint8_t { kNone = 0, kSw1 = 1, kSw2 = 2, kSw3 = 3, kFs1 = 4, kFs2 = 5 };
enum class Group : uint8_t {
    kGlobal = 0, kDelay = 1, kHall = 2, kPlate = 3, kCanyon = 4, kEq = 5, kKnobs = 6, kMidi = 7, kRmx = 8, kFlange = 9,
    kMassive = 10, kBloom = 11, kAbyss = 12
};

struct ParamDef {
    uint8_t id;        // == index in kParams
    const char* name;  // snake_case, unique: render --set and usb_log.py use it
    const char* unit;  // engineering unit; an enum lists its values, e.g. "0 off, 1 on"
    float min, max, def;
    Taper taper;
    float smoothMs;  // one-pole time constant DSP stages apply (btdsp::Smoother); 0 = the stage handles changes itself
    Control control;  // the factory control (Control)
    uint8_t cc;  // 0 = no CC
    Group group;
};

enum ParamId : uint8_t {
    kBypass, kDelayMode, kRouting, kReverbAlgo, kDelayMix, kReverbMix, kDelayTime, kDelayFeedback, kDelayColor,
    kHallRtMid, kHallBassMult, kHallCrossover, kHallRtHfCut, kHallHfCutoff, kHallSize, kHallShape, kHallSpread,
    kHallDiffusion, kHallPredelay, kHallEchoLevel1, kHallEchoLevel2, kHallEchoLevel3, kHallEchoLevel4,
    kHallEchoDelay1, kHallEchoDelay2, kHallEchoDelay3, kHallEchoDelay4, kHallSpin, kHallWander, kHallOutputShelf,
    kPlateMidDecay, kPlateLfDecay, kPlateCrossover, kPlateTrebleDecay, kPlateHfBandwidth, kPlatePredelay,
    kPlateDiffusion, kPlateDefinition, kPlateDepth, kPlateChorus, kPlateSize, kPlateDecayOpt, kPlateStopDecay,
    kPlateLfStopDecay, kPlateMidStopDecay, kPlateStopDelay,
    kCanyonFeedback, kCanyonFeedbackInvert, kCanyonMasterDelay, kCanyonMasterRate, kCanyonMasterDepth,
    kCanyonGlideRate, kCanyonDelayGliding, kCanyonMix, kCanyonInTrim, kCanyonOutTrim,
    kCanyonDelay1, kCanyonDelay2, kCanyonDelay3, kCanyonDelay4, kCanyonDelay5, kCanyonDelay6,
    kCanyonRate1, kCanyonRate2, kCanyonRate3, kCanyonRate4, kCanyonRate5, kCanyonRate6,
    kCanyonDepth1, kCanyonDepth2, kCanyonDepth3, kCanyonDepth4, kCanyonDepth5, kCanyonDepth6,
    kEqEnable, kEqPosition, kEqLowGain, kEqLowFreq, kEqMidGain1, kEqMidFreq1, kEqMidQ1, kEqHighGain, kEqHighFreq,
    kEqMidFreq2, kEqMidQ2, kEqMidGain2,
    kDelayCrushDrive, kDelayCrushRate, kDelayCrushAa, kDelayCrushTone,
    kDelayTapeWow, kDelayTapeFlutter, kDelayTapeDrive, kDelayTapeTone, kDelayTapeBump, kDelayTapeHiss,
    kDelayTapeDropouts,
    kHallSpace, kPlateSpace, kCanyonSpace,
    kDelayType, kDelayBbdStages, kDelayBbdTone, kDelayBbdDrive, kDelayBbdNoise, kDelayBbdClock,
    kDelayBbdModRate, kDelayBbdModDepth,
    kKnob1Primary, kKnob2Primary, kKnob3Primary, kKnob4Primary, kKnob5Primary, kKnob6Primary,
    kKnob1Secondary, kKnob2Secondary, kKnob3Secondary, kKnob4Secondary, kKnob5Secondary, kKnob6Secondary,
    kDelayCrushOpen, kDelayCrushClock, kDelayCrushWrap, kDelayCrushBits, kDelayCrushMask, kDelayCrushScope,
    kDelayTapeScope, kDelayBbdScope,
    kEqMidGain3, kEqMidFreq3, kEqMidQ3,
    kDelaySosMode, kDelaySos, kDelaySosLength, kDelaySosRatio, kDelaySosFeedback, kDelaySosLevel,
    kPedalAssign, kMidiInChannel, kOutR,
    kDelayBbdDuck, kDelayTapeDuck, kDelayCrushDuck, kDelayDuckThreshold, kDelayDuckDepth, kDelayDuckRelease,
    kPlateGate, kHallGate, kCanyonGate, kReverbGateThreshold, kReverbGateHold, kReverbGateRelease, kReverbGateSync,
    kSw1Assign, kSw2Assign, kSw3Assign, kFs2Assign,
    kSw4Assign, kSw1Positions, kSw2Positions, kSw3Positions, kSw4Positions,
    kPreset, kPresetGlide,
    kDelayCrushGlitchRate, kDelayCrushGlitchMinTime, kDelayCrushGlitchMaxTime, kDelayCrushGlitchMinColor,
    kDelayCrushGlitchMaxColor, kDelayCrushGlitchRamp, kDelayCrushGlitchSync, kDelayCrushGlitchBeats,
    kDelayCrushGlitchLength,
    kDelayTapeHeads, kDelayTapeSpacing, kDelayTapeRepeatHeads, kDelayTapeBinsonMode,
    kRmxDecay, kRmxPredelay, kRmxHi, kRmxLo, kRmxSize, kRmxGrit, kRmxSpace, kRmxGate,
    kReverbMid,
    kFlangeFeedback, kFlangeMasterDelay, kFlangeMasterRate, kFlangeMasterDepth, kFlangeGlideRate, kFlangeDelayGliding,
    kFlangeMix, kFlangeInTrim, kFlangeOutTrim,
    kFlangeDelay1, kFlangeDelay2, kFlangeDelay3, kFlangeDelay4, kFlangeDelay5, kFlangeDelay6,
    kFlangeRate1, kFlangeRate2, kFlangeRate3, kFlangeRate4, kFlangeRate5, kFlangeRate6,
    kFlangeDepth1, kFlangeDepth2, kFlangeDepth3, kFlangeDepth4, kFlangeDepth5, kFlangeDepth6,
    kFlangeSpace, kFlangeGate, kReverbUp,
    kMassiveDecay, kMassivePredelay, kMassiveHfDamping, kMassiveHfBandwidth, kMassiveDetune,
    kMassiveLevelA, kMassiveLevelB, kMassiveLevelC, kMassiveLevelD, kMassiveSpace, kMassiveGate,
    kReverbDown,
    kBloomDecay, kBloomPredelay, kBloomSize, kBloomDamping, kBloomBandwidth, kBloomSpace, kBloomGate,
    kAbyssSizeA, kAbyssSizeB, kAbyssDiffA, kAbyssDiffB, kAbyssDepthA, kAbyssDepthB,
    kAbyssRate, kAbyssSpread, kAbyssGlide, kAbyssHicut, kAbyssSpace, kAbyssGate,
    kParamCount
};
constexpr uint8_t kNoParam = 255;  // an assignment's "none"
static_assert(kParamCount <= kNoParam, "kNoParam is never a parameter id, and uint8_t id loops end");

// The table's short names (taper, control, group); detail only.
namespace detail {
constexpr Taper L = Taper::kLinear, G = Taper::kLog, E = Taper::kEnum, A = Taper::kAudio;
constexpr Control N_ = Control::kNone, S1 = Control::kSw1, S2 = Control::kSw2, S3 = Control::kSw3, F1 = Control::kFs1,
                  F2 = Control::kFs2;
constexpr Group Gl = Group::kGlobal, De = Group::kDelay, Ha = Group::kHall, Pl = Group::kPlate, Ca = Group::kCanyon,
                Eq = Group::kEq, Kn = Group::kKnobs, Mi = Group::kMidi, Rx = Group::kRmx, Fl = Group::kFlange,
                Ms = Group::kMassive, Bl = Group::kBloom, Ab = Group::kAbyss;

// clang-format off
inline constexpr ParamDef kParams[] = {
    //id                     name                      unit             min   max    def     taper ms control cc group
    {kBypass,               "bypass",                 "0 off, 1 on",   0,    1,     0,      E, 0,  F1, 25, Gl},
    {kDelayMode,            "delay_mode",             "0 reverse, 1 off, 2 forward", 0, 2, 2, E, 0, S1, 22, De},
    // The reverb's input (btctl::Routing), no factory control; the default is the delay mix.
    {kRouting,              "routing",                "0 wet, 1 mix, 2 dry", 0, 2,  1,      E, 0,  N_, 0,  Gl},
    // The running reverb (btctl::Algo): the position whose algorithm runs, reverb_down's, reverb_mid's or reverb_up's
    // (later in the table).
    {kReverbAlgo,           "reverb_algo",            "0 down, 1 middle, 2 up", 0, 2, 1, E, 0, S3, 24, Gl},
    {kDelayMix,             "delay_mix",              "%",             0,    100,   50,     L, 20, N_, 14, De},
    {kReverbMix,            "reverb_mix",             "%",             0,    100,   65,     L, 20, N_, 15, Gl},
    {kDelayTime,            "delay_time",             "ms",            10,   2000,  350,    A, 0,  N_, 17, De},
    {kDelayFeedback,        "delay_feedback",         "%",             0,    110,   35,     L, 20, N_, 18, De},
    {kDelayColor,           "delay_color",            "%",             0,    100,   0,      L, 20, N_, 19, De},

    {kHallRtMid,            "hall_rt_mid",            "s",             0.2f, 20,    2.0f,   G, 20, N_, 0,  Ha},
    {kHallBassMult,         "hall_bass_mult",         "x",             0.2f, 4,     1.2f,   G, 20, N_, 0,  Ha},
    {kHallCrossover,        "hall_crossover",         "Hz",            50,   4000,  600,    G, 20, N_, 0,  Ha},
    {kHallRtHfCut,          "hall_rt_hf_cut",         "Hz",            500,  20000, 5000,   G, 20, N_, 0,  Ha},
    {kHallHfCutoff,         "hall_hf_cutoff",         "Hz",            120,  20000, 8000,   G, 20, N_, 0,  Ha},
    {kHallSize,             "hall_size",              "m",             1,    39,    30,     L, 0,  N_, 0,  Ha},
    {kHallShape,            "hall_shape",             "%",             0,    100,   50,     L, 20, N_, 0,  Ha},
    {kHallSpread,           "hall_spread",            "%",             0,    100,   50,     L, 20, N_, 0,  Ha},
    {kHallDiffusion,        "hall_diffusion",         "%",             0,    100,   70,     L, 20, N_, 0,  Ha},
    {kHallPredelay,         "hall_predelay",          "ms",            0,    500,   20,     L, 0,  N_, 0,  Ha},
    {kHallEchoLevel1,       "hall_echo_level_1",      "dB (-60 = off)", -60, 0,     -60,    L, 20, N_, 0,  Ha},
    {kHallEchoLevel2,       "hall_echo_level_2",      "dB (-60 = off)", -60, 0,     -60,    L, 20, N_, 0,  Ha},
    {kHallEchoLevel3,       "hall_echo_level_3",      "dB (-60 = off)", -60, 0,     -60,    L, 20, N_, 0,  Ha},
    {kHallEchoLevel4,       "hall_echo_level_4",      "dB (-60 = off)", -60, 0,     -60,    L, 20, N_, 0,  Ha},
    {kHallEchoDelay1,       "hall_echo_delay_1",      "ms",            0,    400,   15,     L, 0,  N_, 0,  Ha},
    {kHallEchoDelay2,       "hall_echo_delay_2",      "ms",            0,    400,   30,     L, 0,  N_, 0,  Ha},
    {kHallEchoDelay3,       "hall_echo_delay_3",      "ms",            0,    400,   45,     L, 0,  N_, 0,  Ha},
    {kHallEchoDelay4,       "hall_echo_delay_4",      "ms",            0,    400,   60,     L, 0,  N_, 0,  Ha},
    {kHallSpin,             "hall_spin",              "%",             0,    100,   50,     L, 20, N_, 0,  Ha},
    {kHallWander,           "hall_wander",            "%",             0,    100,   40,     L, 20, N_, 0,  Ha},
    {kHallOutputShelf,      "hall_output_shelf",      "dB",            -12,  12,    0,      L, 20, N_, 0,  Ha},

    // The Plate (dsp/plate.h): the defaults are the reference unit's factory settings (MID and LF DECAY as its
    // measured RT60, HF BANDWIDTH fitted to its wet spectrum, the rest as its slider positions; STOP aside).
    {kPlateMidDecay,        "plate_mid_decay",        "s",             0.2f, 20,    2.4f,   G, 20, N_, 0,  Pl},
    {kPlateLfDecay,         "plate_lf_decay",         "s",             0.2f, 20,    2.4f,   G, 20, N_, 0,  Pl},
    {kPlateCrossover,       "plate_crossover",        "Hz",            100,  2000,  1430,   G, 20, N_, 0,  Pl},
    {kPlateTrebleDecay,     "plate_treble_decay",     "Hz",            1000, 16000, 16000,  G, 20, N_, 0,  Pl},
    {kPlateHfBandwidth,     "plate_hf_bandwidth",     "Hz",            2000, 16000, 12000,  G, 20, N_, 0,  Pl},
    {kPlatePredelay,        "plate_predelay",         "ms",            0,    200,   0,      L, 0,  N_, 0,  Pl},
    {kPlateDiffusion,       "plate_diffusion",        "%",             0,    100,   50,     L, 20, N_, 0,  Pl},
    {kPlateDefinition,      "plate_definition",       "%",             0,    100,   0,      L, 20, N_, 0,  Pl},
    {kPlateDepth,           "plate_depth",            "%",             0,    100,   40,     L, 20, N_, 0,  Pl},
    {kPlateChorus,          "plate_chorus",           "%",             0,    100,   0,      L, 20, N_, 0,  Pl},
    {kPlateSize,            "plate_size",             "%",             0,    100,   70,     L, 0,  N_, 0,  Pl},
    {kPlateDecayOpt,        "plate_decay_opt",        "0 off, 1 on",   0,    1,     1,      E, 0,  N_, 0,  Pl},
    {kPlateStopDecay,       "plate_stop_decay",       "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Pl},
    {kPlateLfStopDecay,     "plate_lf_stop_decay",    "s",             0.1f, 10,    0.5f,   G, 20, N_, 0,  Pl},
    {kPlateMidStopDecay,    "plate_mid_stop_decay",   "s",             0.1f, 10,    0.5f,   G, 20, N_, 0,  Pl},
    {kPlateStopDelay,       "plate_stop_delay",       "ms",            0,    1000,  200,    L, 0,  N_, 0,  Pl},

    // The Canyon (dsp/canyon.h): the defaults are the reference preset's front-panel values (but MIX, the trims and
    // the glide).
    {kCanyonFeedback,       "canyon_feedback",        "%",             0,    100,   94,     L, 20, N_, 0,  Ca},
    {kCanyonFeedbackInvert, "canyon_feedback_invert", "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Ca},
    {kCanyonMasterDelay,    "canyon_master_delay",    "%",             0,    100,   72,     L, 0,  N_, 0,  Ca},
    {kCanyonMasterRate,     "canyon_master_rate",     "%",             0,    100,   8,      L, 20, N_, 0,  Ca},
    {kCanyonMasterDepth,    "canyon_master_depth",    "%",             0,    100,   2,      L, 20, N_, 0,  Ca},
    {kCanyonGlideRate,      "canyon_glide_rate",      "%",             0,    100,   20,     L, 0,  N_, 0,  Ca},
    {kCanyonDelayGliding,   "canyon_delay_gliding",   "0 off, 1 on",   0,    1,     1,      E, 0,  N_, 0,  Ca},
    {kCanyonMix,            "canyon_mix",             "%",             0,    100,   100,    L, 20, N_, 0,  Ca},
    {kCanyonInTrim,         "canyon_in_trim",         "dB",            -24,  24,    0,      L, 20, N_, 0,  Ca},
    {kCanyonOutTrim,        "canyon_out_trim",        "dB",            -24,  24,    0,      L, 20, N_, 0,  Ca},
    {kCanyonDelay1,         "canyon_delay_1",         "ms",            0,    200,   56,     L, 0,  N_, 0,  Ca},
    {kCanyonDelay2,         "canyon_delay_2",         "ms",            0,    200,   37,     L, 0,  N_, 0,  Ca},
    {kCanyonDelay3,         "canyon_delay_3",         "ms",            0,    200,   17,     L, 0,  N_, 0,  Ca},
    {kCanyonDelay4,         "canyon_delay_4",         "ms",            0,    200,   63,     L, 0,  N_, 0,  Ca},
    {kCanyonDelay5,         "canyon_delay_5",         "ms",            0,    200,   173,    L, 0,  N_, 0,  Ca},
    {kCanyonDelay6,         "canyon_delay_6",         "ms",            0,    200,   191,    L, 0,  N_, 0,  Ca},
    {kCanyonRate1,          "canyon_rate_1",          "",              0,    100,   6,      L, 20, N_, 0,  Ca},
    {kCanyonRate2,          "canyon_rate_2",          "",              0,    100,   8,      L, 20, N_, 0,  Ca},
    {kCanyonRate3,          "canyon_rate_3",          "",              0,    100,   18,     L, 20, N_, 0,  Ca},
    {kCanyonRate4,          "canyon_rate_4",          "",              0,    100,   7,      L, 20, N_, 0,  Ca},
    {kCanyonRate5,          "canyon_rate_5",          "",              0,    100,   6,      L, 20, N_, 0,  Ca},
    {kCanyonRate6,          "canyon_rate_6",          "",              0,    100,   10,     L, 20, N_, 0,  Ca},
    {kCanyonDepth1,         "canyon_depth_1",         "ms",            0,    40,    19,     L, 20, N_, 0,  Ca},
    {kCanyonDepth2,         "canyon_depth_2",         "ms",            0,    40,    21,     L, 20, N_, 0,  Ca},
    {kCanyonDepth3,         "canyon_depth_3",         "ms",            0,    40,    22,     L, 20, N_, 0,  Ca},
    {kCanyonDepth4,         "canyon_depth_4",         "ms",            0,    40,    20,     L, 20, N_, 0,  Ca},
    {kCanyonDepth5,         "canyon_depth_5",         "ms",            0,    40,    8,      L, 20, N_, 0,  Ca},
    {kCanyonDepth6,         "canyon_depth_6",         "ms",            0,    40,    10,     L, 20, N_, 0,  Ca},

    // The EQ (dsp/eq.h, docs/EQ.md): a five-band parametric (low shelf, three bells, high shelf), MIDI and editor only,
    // off by default. eq_position puts it before the delay (pre: it feeds the delay, both dry paths and the reverb) or
    // after the reverb mix (post). Frequencies are each section's centre (bells) or half-gain frequency (shelves).
    // The third bell's rows (eq_mid_gain_3 ...) come later: their ids were appended.
    {kEqEnable,             "eq_enable",              "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Eq},
    {kEqPosition,           "eq_position",            "0 pre, 1 post", 0,    1,     0,      E, 0,  N_, 0,  Eq},
    {kEqLowGain,            "eq_low_gain",            "dB",            -12,  12,    0,      L, 20, N_, 0,  Eq},
    {kEqLowFreq,            "eq_low_freq",            "Hz",            40,   600,   100,    G, 20, N_, 0,  Eq},
    {kEqMidGain1,           "eq_mid_gain_1",          "dB",            -12,  12,    0,      L, 20, N_, 0,  Eq},
    {kEqMidFreq1,           "eq_mid_freq_1",          "Hz",            40,   800,   250,    G, 20, N_, 0,  Eq},
    {kEqMidQ1,              "eq_mid_q_1",             "Q",             0.4f, 8,     1,      G, 20, N_, 0,  Eq},
    {kEqHighGain,           "eq_high_gain",           "dB",            -12,  12,    0,      L, 20, N_, 0,  Eq},
    {kEqHighFreq,           "eq_high_freq",           "Hz",            1500, 16000, 6000,   G, 20, N_, 0,  Eq},
    {kEqMidFreq2,           "eq_mid_freq_2",          "Hz",            200,  5000,  1000,   G, 20, N_, 0,  Eq},
    {kEqMidQ2,              "eq_mid_q_2",             "Q",             0.4f, 8,     1,      G, 20, N_, 0,  Eq},
    {kEqMidGain2,           "eq_mid_gain_2",          "dB",            -12,  12,    0,      L, 20, N_, 0,  Eq},

    // The bitcrush color (delay_type digital, knob 6, dsp/crush.h): drive and hold rate at knob 6 fully clockwise
    // (drive scales in from fully counter-clockwise); the anti-alias and anti-imaging cutoffs as fractions of the
    // current hold rate.
    {kDelayCrushDrive,      "delay_crush_drive",      "dB",            0,    24,    12,     L, 20, N_, 0,  De},
    {kDelayCrushRate,       "delay_crush_rate",       "Hz",            1000, 16000, 1000,   G, 20, N_, 0,  De},
    {kDelayCrushAa,         "delay_crush_aa",         "x hold rate",   0.25f, 1,    0.4f,   L, 20, N_, 0,  De},
    {kDelayCrushTone,       "delay_crush_tone",       "x hold rate",   0.1f, 0.5f,  0.4f,   L, 20, N_, 0,  De},

    // The tape color (delay_type tape, knob 6, dsp/tape.h): each value is the effect at full tape age (knob 6 fully
    // clockwise); age scales them all in from nothing fully counter-clockwise.
    {kDelayTapeWow,         "delay_tape_wow",         "ms",            0,    5,     2,      L, 20, N_, 0,  De},
    {kDelayTapeFlutter,     "delay_tape_flutter",     "ms",            0,    0.5f,  0.1f,   L, 20, N_, 0,  De},
    {kDelayTapeDrive,       "delay_tape_drive",       "dB",            0,    18,    12,     L, 20, N_, 0,  De},
    {kDelayTapeTone,        "delay_tape_tone",        "Hz",            1000, 12000, 2500,   G, 20, N_, 0,  De},
    {kDelayTapeBump,        "delay_tape_bump",        "dB",            0,    6,     3,      L, 20, N_, 0,  De},
    {kDelayTapeHiss,        "delay_tape_hiss",        "dBFS RMS",      -90,  -40,   -60,    L, 20, N_, 0,  De},
    {kDelayTapeDropouts,    "delay_tape_dropouts",    "per minute",    0,    30,    6,      L, 0,  N_, 0,  De},

    // Space on the Hall: a macro (a linked reverb mode) that writes hall_rt_mid, hall_size, hall_shape and
    // hall_spread along LinkValue() (Links, below); the DSP itself ignores it. CC 16 is the middle algorithm's Space
    // (FindByCc): this one while reverb_mid is the Hall.
    {kHallSpace,            "hall_space",             "%",             0,    100,   50,     L, 0,  N_, 16, Ha},
    // Space on the Plate and the Canyon (and rmx_space, flange_space, massive_space, bloom_space and abyss_space,
    // with their algorithms' rows): macros like hall_space, writing their algorithm's size, decay and spread along
    // LinkValue() (Links, below); the DSP ignores them too. Each position's Space CC is its default algorithm's: CC 20
    // drives the down algorithm's Space, CC 16 (hall_space's) the middle's, CC 21 the up's (FindByCc).
    {kPlateSpace,           "plate_space",            "%",             0,    100,   50,     L, 0,  N_, 20, Pl},
    {kCanyonSpace,          "canyon_space",           "%",             0,    100,   50,     L, 0,  N_, 21, Ca},

    // delay_type: the delay's character (btctl::DelayType; factory SW2).
    {kDelayType,            "delay_type",             "0 bbd, 1 tape, 2 digital", 0, 2, 1,  E, 0,  S2, 23, De},
    // The bucket brigade (delay_type BBD, knob 6, dsp/bbd.h), after the Deluxe Memory Man: its clock is
    // delay_bbd_stages / (2 x the delay time) and at least 8 kHz (a longer delay adds stages: 8192 reach it at
    // 512 ms); knob 6 fully clockwise multiplies the clock by delay_bbd_clock, raises the drive by delay_bbd_drive and
    // the noise to delay_bbd_noise (a tenth of it fully counter-clockwise). delay_bbd_tone sets the filters, and the
    // emphasis and feedback corners in proportion (the Memory Man's at 4 kHz).
    {kDelayBbdStages,       "delay_bbd_stages",       "stages",        1024, 32768, 8192,   G, 20, N_, 0,  De},
    {kDelayBbdTone,         "delay_bbd_tone",         "Hz",            1000, 12000, 4000,   G, 20, N_, 0,  De},
    {kDelayBbdDrive,        "delay_bbd_drive",        "dB",            0,    24,    12,     L, 20, N_, 0,  De},
    {kDelayBbdNoise,        "delay_bbd_noise",        "dBFS RMS",      -90,  -40,   -60,    L, 20, N_, 0,  De},
    {kDelayBbdClock,        "delay_bbd_clock",        "x clock",       0.05f, 1,    0.25f,  G, 20, N_, 0,  De},
    // The BBD's clock LFO (delay_type BBD, dsp/bbd.h BbdLfo), after the Deluxe Memory Man: a triangle at
    // delay_bbd_mod_rate swings the clock by +-delay_bbd_mod_depth, so the repeats bend sharp and flat by the clock now
    // over the clock when they went in. It doesn't depend on knob 6; the depth's 150 ms smoothing also fades it in and
    // out on a delay_type change.
    {kDelayBbdModRate,      "delay_bbd_mod_rate",     "Hz",            0.1f, 10,    0.2f,   G, 150, N_, 0,  De},
    {kDelayBbdModDepth,     "delay_bbd_mod_depth",    "% clock",       0,    25,    0.5f,   L, 150, N_, 0,  De},

    // The knob slots (param_store.h): what knob N drives without FS2 (primary) and with FS2 held (secondary). An
    // assignment holds a parameter id; kNoParam (255) or any id that is not assignable (IsAssignable) means none, and
    // any of the six *_space ids means the active algorithm's Space. Factory secondaries: knob 4 (delay time) drives
    // the sound-on-sound length with FS2 held; the others none.
    {kKnob1Primary,         "knob_1_primary",         "param id (255 = none)", 0, kNoParam, kDelayMix,      E, 0, N_, 0, Kn},
    {kKnob2Primary,         "knob_2_primary",         "param id (255 = none)", 0, kNoParam, kReverbMix,     E, 0, N_, 0, Kn},
    {kKnob3Primary,         "knob_3_primary",         "param id (255 = none)", 0, kNoParam, kHallSpace,     E, 0, N_, 0, Kn},
    {kKnob4Primary,         "knob_4_primary",         "param id (255 = none)", 0, kNoParam, kDelayTime,     E, 0, N_, 0, Kn},
    {kKnob5Primary,         "knob_5_primary",         "param id (255 = none)", 0, kNoParam, kDelayFeedback, E, 0, N_, 0, Kn},
    {kKnob6Primary,         "knob_6_primary",         "param id (255 = none)", 0, kNoParam, kDelayColor,    E, 0, N_, 0, Kn},
    {kKnob1Secondary,       "knob_1_secondary",       "param id (255 = none)", 0, kNoParam, kNoParam,       E, 0, N_, 0, Kn},
    {kKnob2Secondary,       "knob_2_secondary",       "param id (255 = none)", 0, kNoParam, kNoParam,       E, 0, N_, 0, Kn},
    {kKnob3Secondary,       "knob_3_secondary",       "param id (255 = none)", 0, kNoParam, kNoParam,       E, 0, N_, 0, Kn},
    {kKnob4Secondary,       "knob_4_secondary",       "param id (255 = none)", 0, kNoParam, kDelaySosLength, E, 0, N_, 0, Kn},
    {kKnob5Secondary,       "knob_5_secondary",       "param id (255 = none)", 0, kNoParam, kNoParam,       E, 0, N_, 0, Kn},
    {kKnob6Secondary,       "knob_6_secondary",       "param id (255 = none)", 0, kNoParam, kNoParam,       E, 0, N_, 0, Kn},

    // The digital color's options (delay_type digital, knob 6, dsp/crush.h): what knob 6 does besides the hold rate,
    // bit depth and drive. open: the anti-alias and anti-imaging filters open as knob 6 turns, to a bare
    // sample-and-hold fully clockwise. clock: delay_crush_rate is the hold rate at a 1 s delay, scaled by
    // 1 s / delay_time. wrap: overload wraps to the opposite rail instead of clipping. bits: bit inversion after the
    // crush, never fed back (on the wet output with delay_crush_scope repeats, on the crushed input with all): the bits
    // of delay_crush_mask (bit 7 = the MSB) inverted in an 8-bit word, mixed in with knob 6.
    {kDelayCrushOpen,       "delay_crush_open",       "0 off, 1 on",   0,    1,     1,      E, 20, N_, 0,  De},
    {kDelayCrushClock,      "delay_crush_clock",      "0 off, 1 on",   0,    1,     0,      E, 20, N_, 0,  De},
    {kDelayCrushWrap,       "delay_crush_wrap",       "0 off, 1 on",   0,    1,     1,      E, 20, N_, 0,  De},
    {kDelayCrushBits,       "delay_crush_bits",       "0 off, 1 on",   0,    1,     0,      E, 20, N_, 0,  De},
    {kDelayCrushMask,       "delay_crush_mask",       "bit mask (bit 7 = MSB)", 0, 255, 12, E, 0, N_, 0, De},
    // Where the digital color (delay_type digital, knob 6) sits: repeats, in the feedback loop, so each repeat is
    // crushed again; all, on the chain's input (after a pre EQ), so the dry, the repeats (once: the loop stays clean)
    // and every reverb input are crushed. Bypass passes the raw input either way.
    {kDelayCrushScope,      "delay_crush_scope",      "0 repeats, 1 all", 0, 1,     0,      E, 20, N_, 0,  De},
    // Where the tape color (delay_type tape, knob 6) sits: repeats, in the feedback loop (bump and hiss on the wet
    // output), so each repeat is colored again; all, on the chain's input (after a pre EQ), so the dry, the repeats
    // (once: the loop stays clean) and every reverb input are colored. Wow and flutter stay on the repeats either way
    // and also wobble the input in all. Bypass passes the raw input either way.
    {kDelayTapeScope,       "delay_tape_scope",       "0 repeats, 1 all", 0, 1,     0,      E, 20, N_, 0,  De},
    // The same for the bucket brigade (delay_type BBD, knob 6); its clock LFO stays on the repeats.
    {kDelayBbdScope,        "delay_bbd_scope",        "0 repeats, 1 all", 0, 1,     0,      E, 20, N_, 0,  De},

    // The EQ's third bell (see the EQ block above).
    {kEqMidGain3,           "eq_mid_gain_3",          "dB",            -12,  12,    0,      L, 20, N_, 0,  Eq},
    {kEqMidFreq3,           "eq_mid_freq_3",          "Hz",            800,  12000, 3000,   G, 20, N_, 0,  Eq},
    {kEqMidQ3,              "eq_mid_q_3",             "Q",             0.4f, 8,     1,      G, 20, N_, 0,  Eq},

    // Sound on sound (dsp/delay.h): a second, long line beside the delay's, read by one more head into the delay's
    // wet. delay_sos_mode picks what that head is (btctl::SosMode); delay_sos switches it on and off (the factory FS2
    // tap, CC 26). 301: a head delay_sos_length back, played once. 501: a head at delay_sos_ratio x the delay time, fed
    // back into the delay loop at the delay feedback. overdub: the line keeps delay_sos_feedback of what it played
    // delay_sos_length ago under the new input. delay_sos_level is the head's output level.
    {kDelaySosMode,         "delay_sos_mode",         "0 off, 1 301, 2 501, 3 overdub", 0, 3, 1, E, 0, N_, 0, De},
    {kDelaySos,             "delay_sos",              "0 off, 1 on",   0,    1,     0,      E, 0,  F2, 26, De},
    {kDelaySosLength,       "delay_sos_length",       "s",             10,   120,   15,     G, 0,  N_, 0,  De},
    {kDelaySosRatio,        "delay_sos_ratio",        "x delay time",  1.25f, 4,    2.5f,   L, 0,  N_, 0,  De},
    {kDelaySosFeedback,     "delay_sos_feedback",     "%",             0,    100,   90,     L, 20, N_, 0,  De},
    {kDelaySosLevel,        "delay_sos_level",        "%",             0,    100,   100,    L, 20, N_, 0,  De},

    // The expression pedal jack (BurningBungalow, board.h kHasPedal): the parameter it drives like a primary knob
    // (param_store.h kPedalSlot), none by default; ignored on a HotHouse or Terrarium. Same values as the knob slots.
    {kPedalAssign,          "pedal_assign",           "param id (255 = none)", 0, kNoParam, kNoParam,       E, 0, N_, 0, Kn},
    // MIDI IN (BurningBungalow's TRS jack): the channel its CC and NRPN are taken on, 0 = every channel (omni). USB
    // MIDI is always omni. Ignored on a HotHouse or Terrarium.
    {kMidiInChannel,        "midi_in_channel",        "0 omni, 1-16 channel", 0, 16, 0,       E, 0,  N_, 0,  Mi},
    // OUT R, the right output jack (btctl::OutR; no factory control): left, a copy of OUT L (the default); reverb wet,
    // the reverb's 100 % wet (its input still follows routing), after neither knob 2 nor a post EQ; delay wet, the delay's
    // 100 % wet, before the mixes and a post EQ; dry, the raw input (no EQ, no input colors). A change crossfades.
    {kOutR,                 "out_r",                  "0 left, 1 reverb wet, 2 delay wet, 3 dry", 0, 3, 0, E, 0, N_, 0, Gl},
    // Ducking (dsp/duck.h): the delay's wet (the repeats; never the loop or the SOS head) turned down by
    // delay_duck_depth while the raw input is above delay_duck_threshold, recovering over delay_duck_release once it
    // falls 3 dB below. One switch per delay type (the one delay_type selects applies); threshold, depth and release
    // are shared.
    {kDelayBbdDuck,         "delay_bbd_duck",         "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  De},
    {kDelayTapeDuck,        "delay_tape_duck",        "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  De},
    {kDelayCrushDuck,       "delay_crush_duck",       "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  De},
    {kDelayDuckThreshold,   "delay_duck_threshold",   "dBFS",          -60,  0,     -30,    L, 0,  N_, 0,  De},
    {kDelayDuckDepth,       "delay_duck_depth",       "dB",            -40,  0,     -18,    L, 0,  N_, 0,  De},
    {kDelayDuckRelease,     "delay_duck_release",     "ms",            50,   2000,  100,    G, 0,  N_, 0,  De},
    // Gated reverb (dsp/gate.h): the reverb's wet (knob 2's wet, OUT R's reverb wet, the bypass tail; never its input,
    // so the tank rings on underneath) opens in 1 ms once the raw input (what LED2 meters) rises above
    // reverb_gate_threshold, stays open reverb_gate_hold after the input last did (until it falls 3 dB below the
    // threshold), then closes to silence over reverb_gate_release. reverb_gate_sync 1-32 replaces the hold with that
    // many sixteenths of the MIDI clock's beat (USB or MIDI IN; the last measured tempo is kept when the clock stops;
    // the ms hold until a clock has been measured). One switch per algorithm (reverb_algo's applies; rmx_gate,
    // flange_gate and massive_gate sit with their algorithms' rows); the rest is shared.
    {kPlateGate,            "plate_gate",             "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Pl},
    {kHallGate,             "hall_gate",              "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Ha},
    {kCanyonGate,           "canyon_gate",            "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Ca},
    {kReverbGateThreshold,  "reverb_gate_threshold",  "dBFS",          -60,  0,     -40,    L, 0,  N_, 0,  Gl},
    {kReverbGateHold,       "reverb_gate_hold",       "ms",            10,   2000,  300,    G, 0,  N_, 0,  Gl},
    {kReverbGateRelease,    "reverb_gate_release",    "ms",            5,    500,   20,     G, 0,  N_, 0,  Gl},
    {kReverbGateSync,       "reverb_gate_sync",       "0 off, 1-32 sixteenths", 0, 32, 0,   E, 0,  N_, 0,  Gl},
    // The switch and footswitch assignments (param_store.h): the parameter SW1-SW3 set from their position (an enum
    // with 2 or 3 values) and the one an FS2 tap steps (an enum with 2-5 values); 255 or anything else = none.
    // Factory: delay_mode, delay_type, reverb_algo and delay_sos (FactoryAssignmentsMatch ties them to
    // ParamDef::control).
    {kSw1Assign,            "sw1_assign",             "param id (255 = none)", 0, kNoParam, kDelayMode,     E, 0, N_, 0, Kn},
    {kSw2Assign,            "sw2_assign",             "param id (255 = none)", 0, kNoParam, kDelayType,     E, 0, N_, 0, Kn},
    {kSw3Assign,            "sw3_assign",             "param id (255 = none)", 0, kNoParam, kReverbAlgo,    E, 0, N_, 0, Kn},
    {kFs2Assign,            "fs2_assign",             "param id (255 = none)", 0, kNoParam, kDelaySos,      E, 0, N_, 0, Kn},
    // A Terrarium's fourth switch (SW4; a HotHouse or BurningBungalow ignores it): the parameter it sets, factory
    // reverb_algo, shared with SW3 (Store: switches on one parameter combine).
    {kSw4Assign,            "sw4_assign",             "param id (255 = none)", 0, kNoParam, kReverbAlgo,    E, 0, N_, 0, Kn},
    // A Terrarium's on/on switches (a HotHouse or BurningBungalow ignores these): the two values (down/up) switch N
    // gives a 3-value enum (btctl::SwitchPositions). Factory: SW1 reverse/forward, SW2 tape/digital, SW3 down/up,
    // SW4 down/middle (SW4 down leaves reverb_algo to SW3).
    {kSw1Positions,         "sw1_positions",          "0 first/last, 1 middle/last, 2 first/middle", 0, 2, 0, E, 0, N_, 0, Kn},
    {kSw2Positions,         "sw2_positions",          "0 first/last, 1 middle/last, 2 first/middle", 0, 2, 1, E, 0, N_, 0, Kn},
    {kSw3Positions,         "sw3_positions",          "0 first/last, 1 middle/last, 2 first/middle", 0, 2, 0, E, 0, N_, 0, Kn},
    {kSw4Positions,         "sw4_positions",          "0 first/last, 1 middle/last, 2 first/middle", 0, 2, 2, E, 0, N_, 0, Kn},
    // The selected preset (preset_store.h, host_session.cpp): 1-10 a slot, 0 none (power-up). Selecting a stored preset
    // recalls it (a MIDI write of each of its parameters); an empty slot is only selected (the on-pedal save writes
    // there). Program Change 0-9 selects 1-10. Not saveable; on no knob or switch; FS2's tap steps to the next stored
    // preset.
    {kPreset,               "preset",                 "0 none, 1-10 preset", 0, 10, 0,     E, 0,  N_, 0,  Gl},
    // How long a recall's continuous parameters glide to the preset's values; enums switch at once. Global: no preset
    // holds it.
    {kPresetGlide,          "preset_glide",           "ms",            0,    1000,  50,     L, 0,  N_, 0,  Gl},
    // Glitches on the digital color (delay_type digital; dsp/glitch.h): bursts in which the crush amount crossfades
    // from knob 6's to one drawn uniformly between delay_crush_glitch_min_color and _max_color, holds, and crossfades
    // back, each crossfade linear over delay_crush_glitch_ramp (0: a jump). delay_crush_glitch_sync picks what starts
    // them: time, at random, delay_crush_glitch_rate a minute on average (0 off); beats, on every
    // delay_crush_glitch_beats-th beat of the MIDI clock (USB or MIDI IN, 24 ticks a beat; 0 off), counted from its
    // Start (beat 0, the first tick after it; with no Start, the first tick), paused by Stop and resumed by Continue,
    // none with no clock running, the rate ignored. delay_crush_glitch_length sets how long each lasts: 0, a time drawn
    // uniformly between delay_crush_glitch_min_time and _max_time; 1-8 beats of the clock's last measured tempo (with
    // none measured since power-up, the ms range; a glitch on a fresh clock's first beat, before its 25th tick measures
    // the tempo, is stretched to the beats once it is). A glitch still running when the next one starts is replaced.
    // A bound pair may be given in either order.
    {kDelayCrushGlitchRate,     "delay_crush_glitch_rate",      "per minute", 0,  120,  0,    L, 0, N_, 0, De},
    {kDelayCrushGlitchMinTime,  "delay_crush_glitch_min_time",  "ms",         10, 2000, 50,   G, 0, N_, 0, De},
    {kDelayCrushGlitchMaxTime,  "delay_crush_glitch_max_time",  "ms",         10, 2000, 1000, G, 0, N_, 0, De},
    {kDelayCrushGlitchMinColor, "delay_crush_glitch_min_color", "%",          0,  100,  60,   L, 0, N_, 0, De},
    {kDelayCrushGlitchMaxColor, "delay_crush_glitch_max_color", "%",          0,  100,  100,  L, 0, N_, 0, De},
    {kDelayCrushGlitchRamp,     "delay_crush_glitch_ramp",      "ms",         0,  50,   5,    L, 0, N_, 0, De},
    {kDelayCrushGlitchSync,     "delay_crush_glitch_sync",      "0 time, 1 beats",       0, 1,  0, E, 0, N_, 0, De},
    {kDelayCrushGlitchBeats,    "delay_crush_glitch_beats",     "0 off, 1-64 beats",     0, 64, 4, E, 0, N_, 0, De},
    {kDelayCrushGlitchLength,   "delay_crush_glitch_length",    "0 ms range, 1-8 beats", 0, 8,  0, E, 0, N_, 0, De},
    // Tape heads (delay_type tape; dsp/delay.h), after a Roland Space Echo's three playback heads, a Multivox
    // MX-201/312's four and a Binson Echorec's four drum heads: which heads play (bit 0 head 1 .. bit 3 head 4; any
    // combination, 0 none: no repeats heard; head 4 exists at Multivox and Binson spacings only, the RE spacings ignore
    // bit 3) and where they sit. delay_time is the farthest head's delay (head 3 at the RE spacings, head 4 at Multivox
    // and Binson); the tape speed puts head 1 at delay_time / the farthest ratio and the others at the hardware's ratios
    // to head 1, so the heads sit at these fractions of delay_time: RE-201 0.36 : 0.69 : 1 (1 : 1.90 : 2.75), RE-301
    // 0.19 : 0.38 : 1 (1 : 2 : 5.33), Multivox 0.25 : 0.5 : 0.75 : 1 (1 : 2 : 3 : 4, the MX-201/312's evenly spaced
    // heads), Binson 0.25 : 0.5 : 0.75 : 1 (the Echorec's evenly spaced drum heads). Factory: head 3 alone at RE-201, an
    // echo at delay_time. At the RE spacings the active heads sum into the wet and into the feedback, so more heads
    // self-oscillate at a lower delay_feedback, as on the hardware. At Multivox spacing
    // delay_tape_repeat_heads picks the heads that feed the loop, independently of the heads heard (the MX-312's Repeat
    // buttons; Repeat heads with no Echo head run the loop unheard). At Binson spacing delay_tape_binson_mode (the
    // Echorec's selector) sets what feeds the loop: echo nothing (the heads heard play once; delay_feedback does
    // nothing), repeat the heads heard, swell all four heads, whichever are heard. At both four-head spacings each bus
    // mixes its heads passively: with n heads selected each plays at 1.5 / (n + 0.5). The Binson's drum has no wow,
    // flutter or dropouts. delay_tape_repeat_heads is ignored off Multivox spacing, delay_tape_binson_mode off Binson
    // spacing. A head fades in and out over 20 ms; a type change or a spacing change crossfades head 1 to its new place,
    // and the other heads that move fade out and back in at their new places. The other delay types play head 1 alone,
    // at delay_time.
    {kDelayTapeHeads,           "delay_tape_heads",             "bit mask (bit 0 = head 1)", 0, 15, 4, E, 0, N_, 0, De},
    {kDelayTapeSpacing,         "delay_tape_spacing",           "0 RE-201, 1 RE-301, 2 Multivox, 3 Binson", 0, 3, 0, E, 0, N_, 0, De},
    {kDelayTapeRepeatHeads,     "delay_tape_repeat_heads",      "bit mask (bit 0 = head 1)", 0, 15, 1, E, 0, N_, 0, De},
    {kDelayTapeBinsonMode,      "delay_tape_binson_mode",       "0 echo, 1 repeat, 2 swell", 0, 2, 1, E, 0, N_, 0, De},
    // The RMX (dsp/rmx.h; reverb_mid 0). rmx_decay is the measured RT60 (1 kHz) the coefficients are
    // interpolated to between the reference's own DECAY rows (its default is the factory 4.0's); rmx_size scales every
    // delay (100 % = the reference's); rmx_hi and rmx_lo are the reference's HI and LO filters (continuous between its
    // steps); rmx_grit adds its 16-bit floor arithmetic and 12-bit gain-ranging A/D.
    {kRmxDecay,             "rmx_decay",              "s",             0.5f, 30,    3.28f,  G, 20, N_, 0,  Rx},
    {kRmxPredelay,          "rmx_predelay",           "ms",            0,    200,   0,      L, 0,  N_, 0,  Rx},
    {kRmxHi,                "rmx_hi",                 "",              -9,   0,     -4,     L, 20, N_, 0,  Rx},
    {kRmxLo,                "rmx_lo",                 "",              -9,   9,     0,      L, 20, N_, 0,  Rx},
    {kRmxSize,              "rmx_size",               "%",             50,   200,   100,    G, 0,  N_, 0,  Rx},
    {kRmxGrit,              "rmx_grit",               "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Rx},
    // Space on the RMX: writes rmx_decay and rmx_size (Links); the DSP ignores it. CC 16 drives it while reverb_mid
    // is the RMX (FindByCc).
    {kRmxSpace,             "rmx_space",              "%",             0,    100,   50,     L, 0,  N_, 0,  Rx},
    // The RMX's gate switch (see the gate block above).
    {kRmxGate,              "rmx_gate",               "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Rx},
    // The middle algorithm (btctl::kMidVerbs; reverb_algo 1, factory SW3 middle): any of the eight, the Hall by default.
    // A change while the middle runs switches like a reverb_algo change (fade, pool clear, swap); otherwise it only
    // picks what the middle will run. reverb_down and reverb_up are the same for their positions.
    {kReverbMid,            "reverb_mid",             "0 rmx, 1 hall, 2 massive, 3 plate, 4 canyon, 5 flange, 6 bloom, 7 abyss", 0, 7, 1, E, 0, N_, 0, Gl},
    // The Space Flange (dsp/flange.h): six randomly swept delay lines in an orthogonal feedback matrix; the defaults are
    // the reference preset's stored values. 100 % feedback is lossless, as on the reference unit.
    {kFlangeFeedback,        "flange_feedback",         "%",             -100, 100,   -84,    L, 20, N_, 0,  Fl},
    {kFlangeMasterDelay,     "flange_master_delay",     "%",             0,    100,   100,    L, 0,  N_, 0,  Fl},
    {kFlangeMasterRate,      "flange_master_rate",      "%",             0,    100,   3,      L, 20, N_, 0,  Fl},
    {kFlangeMasterDepth,     "flange_master_depth",     "%",             0,    100,   100,    L, 20, N_, 0,  Fl},
    {kFlangeGlideRate,       "flange_glide_rate",       "%",             0,    100,   25,     L, 0,  N_, 0,  Fl},
    {kFlangeDelayGliding,    "flange_delay_gliding",    "0 off, 1 on",   0,    1,     1,      E, 0,  N_, 0,  Fl},
    {kFlangeMix,             "flange_mix",              "%",             0,    100,   100,    L, 20, N_, 0,  Fl},
    {kFlangeInTrim,          "flange_in_trim",          "dB",            -24,  24,    0,      L, 20, N_, 0,  Fl},
    {kFlangeOutTrim,         "flange_out_trim",         "dB",            -24,  24,    0,      L, 20, N_, 0,  Fl},
    {kFlangeDelay1,          "flange_delay_1",          "ms",            0,    200,   0,      L, 0,  N_, 0,  Fl},
    {kFlangeDelay2,          "flange_delay_2",          "ms",            0,    200,   0,      L, 0,  N_, 0,  Fl},
    {kFlangeDelay3,          "flange_delay_3",          "ms",            0,    200,   0,      L, 0,  N_, 0,  Fl},
    {kFlangeDelay4,          "flange_delay_4",          "ms",            0,    200,   0,      L, 0,  N_, 0,  Fl},
    {kFlangeDelay5,          "flange_delay_5",          "ms",            0,    200,   0,      L, 0,  N_, 0,  Fl},
    {kFlangeDelay6,          "flange_delay_6",          "ms",            0,    200,   200,    L, 0,  N_, 0,  Fl},
    {kFlangeRate1,           "flange_rate_1",           "",              0,    100,   9,      L, 20, N_, 0,  Fl},
    {kFlangeRate2,           "flange_rate_2",           "",              0,    100,   8,      L, 20, N_, 0,  Fl},
    {kFlangeRate3,           "flange_rate_3",           "",              0,    100,   7,      L, 20, N_, 0,  Fl},
    {kFlangeRate4,           "flange_rate_4",           "",              0,    100,   10,     L, 20, N_, 0,  Fl},
    {kFlangeRate5,           "flange_rate_5",           "",              0,    100,   9,      L, 20, N_, 0,  Fl},
    {kFlangeRate6,           "flange_rate_6",           "",              0,    100,   9,      L, 20, N_, 0,  Fl},
    {kFlangeDepth1,          "flange_depth_1",          "ms",            0,    40,    6,      L, 20, N_, 0,  Fl},
    {kFlangeDepth2,          "flange_depth_2",          "ms",            0,    40,    6,      L, 20, N_, 0,  Fl},
    {kFlangeDepth3,          "flange_depth_3",          "ms",            0,    40,    6,      L, 20, N_, 0,  Fl},
    {kFlangeDepth4,          "flange_depth_4",          "ms",            0,    40,    6,      L, 20, N_, 0,  Fl},
    {kFlangeDepth5,          "flange_depth_5",          "ms",            0,    40,    6,      L, 20, N_, 0,  Fl},
    {kFlangeDepth6,          "flange_depth_6",          "ms",            0,    40,    40,     L, 20, N_, 0,  Fl},
    // Space on the Space Flange: writes flange_feedback, flange_master_depth, flange_delay_5 and flange_out_trim
    // (Links); the DSP ignores it.
    {kFlangeSpace,           "flange_space",            "%",             0,    100,   50,     L, 0,  N_, 0,  Fl},
    // The Space Flange's gate switch (see the gate block above).
    {kFlangeGate,            "flange_gate",             "0 off, 1 on",   0,    1,     0,      E, 0,  N_, 0,  Fl},
    // The up algorithm (btctl::kUpVerbs; reverb_algo 2, factory SW3 up): any of the eight, the Canyon by default.
    {kReverbUp,             "reverb_up",              "0 canyon, 1 flange, 2 plate, 3 rmx, 4 hall, 5 massive, 6 bloom, 7 abyss", 0, 7, 0, E, 0, N_, 0, Gl},
    // Massive (dsp/massive.h): four reverb networks (A hall, B large plate, C large room, D small room) in parallel,
    // each at its stored settings. The macros offset every network's own value, in front-panel steps (ms for
    // predelay), each clamped to the network's range; the levels set each network's share of the sum.
    {kMassiveDecay,         "massive_decay",          "steps",          -64,  64,    0,      L, 20, N_, 0,  Ms},
    {kMassivePredelay,      "massive_predelay",       "ms",             -150, 300,   0,      L, 0,  N_, 0,  Ms},
    {kMassiveHfDamping,     "massive_hf_damping",     "steps",          -64,  64,    0,      L, 20, N_, 0,  Ms},
    {kMassiveHfBandwidth,   "massive_hf_bandwidth",   "steps",          -64,  64,    0,      L, 20, N_, 0,  Ms},
    {kMassiveDetune,        "massive_detune",         "steps",          -64,  64,    0,      L, 0,  N_, 0,  Ms},
    {kMassiveLevelA,        "massive_level_a",        "dB (-40 = off)", -40,  12,    0,      L, 20, N_, 0,  Ms},
    {kMassiveLevelB,        "massive_level_b",        "dB (-40 = off)", -40,  12,    0,      L, 20, N_, 0,  Ms},
    {kMassiveLevelC,        "massive_level_c",        "dB (-40 = off)", -40,  12,    0,      L, 20, N_, 0,  Ms},
    {kMassiveLevelD,        "massive_level_d",        "dB (-40 = off)", -40,  12,    0,      L, 20, N_, 0,  Ms},
    // Space on Massive: writes massive_decay (Links); the DSP ignores it.
    {kMassiveSpace,         "massive_space",          "%",              0,    100,   50,     L, 0,  N_, 0,  Ms},
    // Massive's gate switch (see the gate block).
    {kMassiveGate,          "massive_gate",           "0 off, 1 on",    0,    1,     0,      E, 0,  N_, 0,  Ms},
    // The down algorithm (btctl::kDownVerbs; reverb_algo 0, factory SW3 down): any of the eight, the Plate by default.
    {kReverbDown,           "reverb_down",            "0 plate, 1 rmx, 2 hall, 3 massive, 4 canyon, 5 flange, 6 bloom, 7 abyss", 0, 7, 0, E, 0, N_, 0, Gl},
    // Bloom (dsp/bloom.h): a long swelling reverb, 15 series allpasses in a damped negative-feedback loop.
    // bloom_decay is the RT60 at DC, bloom_damping the loop's lowpass, bloom_bandwidth the input's.
    {kBloomDecay,           "bloom_decay",            "s",              0.5f, 60,    10.4f,  G, 20, N_, 0,  Bl},
    {kBloomPredelay,        "bloom_predelay",         "ms",             0,    200,   0,      L, 0,  N_, 0,  Bl},
    {kBloomSize,            "bloom_size",             "%",              50,   200,   100,    G, 0,  N_, 0,  Bl},
    {kBloomDamping,         "bloom_damping",          "Hz",             500,  16000, 3447,   G, 20, N_, 0,  Bl},
    {kBloomBandwidth,       "bloom_bandwidth",        "Hz",             500,  16000, 3447,   G, 20, N_, 0,  Bl},
    // Space on Bloom: writes bloom_decay and bloom_size (Links); the DSP ignores it.
    {kBloomSpace,           "bloom_space",            "%",              0,    100,   50,     L, 0,  N_, 0,  Bl},
    // Bloom's gate switch (see the gate block).
    {kBloomGate,            "bloom_gate",             "0 off, 1 on",    0,    1,     0,      E, 0,  N_, 0,  Bl},
    // Abyss (dsp/abyss.h): two diffusors in series (A into B), each eight randomly swept allpasses per side.
    // size scales a diffusor's delays, diff its allpass gain (0.9 at 100 %), depth is the sweep's range, rate its speed
    // (spread: from the last section's speed down through the others'), glide how fast the delays follow size.
    {kAbyssSizeA,           "abyss_size_a",           "%",              10,   150,   91,     L, 0,  N_, 0,  Ab},
    {kAbyssSizeB,           "abyss_size_b",           "%",              10,   150,   100,    L, 0,  N_, 0,  Ab},
    {kAbyssDiffA,           "abyss_diff_a",           "%",              0,    108,   91,     L, 20, N_, 0,  Ab},
    {kAbyssDiffB,           "abyss_diff_b",           "%",              0,    108,   100,    L, 20, N_, 0,  Ab},
    {kAbyssDepthA,          "abyss_depth_a",          "ms",             0,    10,    0.6f,   L, 0,  N_, 0,  Ab},
    {kAbyssDepthB,          "abyss_depth_b",          "ms",             0,    10,    0.8f,   L, 0,  N_, 0,  Ab},
    {kAbyssRate,            "abyss_rate",             "%",              0,    100,   15,     L, 0,  N_, 0,  Ab},
    {kAbyssSpread,          "abyss_spread",           "%",              0,    100,   100,    L, 0,  N_, 0,  Ab},
    {kAbyssGlide,           "abyss_glide",            "%",              1,    100,   100,    L, 0,  N_, 0,  Ab},
    {kAbyssHicut,           "abyss_hicut",            "Hz",             200,  20000, 18000,  G, 20, N_, 0,  Ab},
    // Space on Abyss: writes its sizes, diffs, depths and rate (Links); the DSP ignores it.
    {kAbyssSpace,           "abyss_space",            "%",              0,    100,   50,     L, 0,  N_, 0,  Ab},
    // Abyss's gate switch (see the gate block).
    {kAbyssGate,            "abyss_gate",             "0 off, 1 on",    0,    1,     0,      E, 0,  N_, 0,  Ab},
};
// clang-format on
}  // namespace detail
using detail::kParams;

constexpr bool IdsMatch() {
    for (size_t i = 0; i < std::size(kParams); ++i)
        if (kParams[i].id != i) return false;
    return true;
}
static_assert(std::size(kParams) == kParamCount, "kParams and ParamId disagree");
static_assert(IdsMatch(), "kParams[i].id must equal i");

constexpr uint16_t kCodeMax = 16383;  // 14-bit NRPN / SysEx code

// v limited to [min, max]; enums rounded to the nearest integer.
inline float Clamp(const ParamDef& d, float v) {
    v = v < d.min ? d.min : v > d.max ? d.max : v;
    return d.taper == Taper::kEnum ? std::round(v) : v;
}

// The parameter's DSP smoothing time constant (smoothMs) in seconds.
constexpr float SmoothSeconds(uint8_t id) { return kParams[id].smoothMs * 1e-3f; }

// v (clamped first) as 0..1 along the taper.
inline float ToNorm(const ParamDef& d, float v) {
    v = Clamp(d, v);
    if (d.taper == Taper::kLog) return std::log(v / d.min) / std::log(d.max / d.min);
    if (d.taper == Taper::kAudio) return std::log2(1.0f + 31.0f * (v - d.min) / (d.max - d.min)) / 5.0f;
    return (v - d.min) / (d.max - d.min);
}

// 0..1 (clamped) along the taper; exactly min at 0 and max at 1.
inline float FromNorm(const ParamDef& d, float n) {
    if (!(n > 0.0f)) return d.min;
    if (n >= 1.0f) return d.max;
    switch (d.taper) {
        case Taper::kLog: return d.min * std::pow(d.max / d.min, n);
        case Taper::kAudio: return d.min + (d.max - d.min) * (std::exp2(5.0f * n) - 1.0f) / 31.0f;
        case Taper::kEnum: return d.min + std::round(n * (d.max - d.min));
        default: return d.min + n * (d.max - d.min);
    }
}

inline uint16_t ToCode(const ParamDef& d, float v) { return uint16_t(std::lround(ToNorm(d, v) * kCodeMax)); }
inline float FromCode(const ParamDef& d, uint16_t c) {
    return FromNorm(d, float(c < kCodeMax ? c : kCodeMax) / float(kCodeMax));
}
// 7-bit CC; for a two-value enum 0-63 / 64-127 give 0 / 1.
inline float FromCc(const ParamDef& d, uint8_t c) { return FromNorm(d, float(c < 127 ? c : 127) / 127.0f); }

inline int FindByName(const char* name) {
    for (const ParamDef& d : kParams)
        if (std::strcmp(d.name, name) == 0) return d.id;
    return -1;
}
// The parameter that has CC cc in the table, or -1.
inline int FindByCc(uint8_t cc) {
    if (cc == 0) return -1;
    for (const ParamDef& d : kParams)
        if (d.cc == cc) return d.id;
    return -1;
}

constexpr int kSwitches = 4;  // SW1-SW4; a three-way host (HotHouse, BurningBungalow) uses SW1-SW3
constexpr int kSwitchMaxValues = 3, kFs2MaxValues = 5;
// The assignment parameter of switch t (0-3: SW1-SW4).
constexpr uint8_t SwitchAssignId(int t) { return t < 3 ? uint8_t(kSw1Assign + t) : uint8_t(kSw4Assign); }
// The positions parameter of switch t (0-3: SW1-SW4; a two-way host only).
constexpr uint8_t SwitchPositionsId(int t) { return uint8_t(kSw1Positions + t); }
// An enum's number of values (max - min + 1); 0 for other tapers.
constexpr int EnumValues(const ParamDef& d) { return d.taper == Taper::kEnum ? int(d.max - d.min) + 1 : 0; }
// A switch can drive an enum with 2-3 values (kSwitchMaxValues), FS2's tap one with 2-5 (kFs2MaxValues); never an
// assignment or positions parameter (Group::kKnobs). preset (11 values) is FS2's alone: its tap steps to the next stored
// preset instead of cycling the value.
constexpr bool IsEnumAssignable(uint8_t id, int maxValues) {
    if (id == kPreset) return maxValues == kFs2MaxValues;  // FS2 only: a tap steps to the next stored preset
    return id < kParamCount && kParams[id].group != Group::kKnobs && EnumValues(kParams[id]) >= 2 &&
           EnumValues(kParams[id]) <= maxValues;
}
// The parameter a switch / FS2 assignment value drives, or kNoParam.
inline uint8_t ResolveEnum(float assignment, int maxValues) {
    const long v = std::lround(assignment);
    return v >= 0 && v < kParamCount && IsEnumAssignable(uint8_t(v), maxValues) ? uint8_t(v) : kNoParam;
}
// The assignments' defaults are the parameters whose factory control is that switch or FS2; SW4 (Terrarium) shares
// SW3's.
constexpr bool FactoryAssignmentsMatch() {
    for (int t = 0; t < 3; ++t)
        if (kParams[int(kParams[SwitchAssignId(t)].def)].control != Control(int(Control::kSw1) + t)) return false;
    if (kParams[kSw4Assign].def != kParams[kSw3Assign].def) return false;
    return kParams[int(kParams[kFs2Assign].def)].control == Control::kFs2;
}
static_assert(FactoryAssignmentsMatch(), "sw*_assign / fs2_assign defaults and ParamDef::control disagree");
// The value switch position pos (0 down, 1 middle, 2 up) gives d: 3 values down/middle/up = min/min+1/max;
// 2 values up = max, middle and down = min.
inline float SwitchValue(const ParamDef& d, uint8_t pos) {
    return EnumValues(d) == 3 ? Clamp(d, d.min + float(pos)) : pos == 2 ? d.max : d.min;
}
// The value a two-way switch (Terrarium) gives d: a 3-value enum per positions (btctl::SwitchPositions, down/up:
// first/last, middle/last, first/middle); any other enum up max, down min.
inline float TwoWayValue(const ParamDef& d, uint8_t positions, bool up) {
    if (EnumValues(d) != 3) return up ? d.max : d.min;
    const btctl::SwitchPositions p = btctl::ToSwitchPositions(positions);
    if (up) return p == btctl::SwitchPositions::kFirstMiddle ? d.min + 1.0f : d.max;
    return p == btctl::SwitchPositions::kMiddleLast ? d.min + 1.0f : d.min;
}
// An FS2 tap's next value of d after v: v + 1, from max back to min.
inline float CycleValue(const ParamDef& d, float v) { return v + 1.0f > d.max ? d.min : v + 1.0f; }

// Slot s: 0-5 primary of knob s+1, 6-11 FS2 secondary of knob s-5, 12 the expression pedal.
constexpr int kKnobs = 6, kKnobSlots = 12, kPedalSlot = 12, kSlots = 13;
// The control positions Store::Update reads: knobs 1-6 (0..1), then the pedal's travel (0..1; kNoPedal without a jack).
constexpr int kPedalControl = kKnobs, kControls = kKnobs + 1;
constexpr float kNoPedal = -1.0f;
static_assert(kKnob1Secondary == kKnob1Primary + kKnobs && kKnob6Secondary == kKnob1Primary + kKnobSlots - 1,
              "knob slots are contiguous");
// The assignment parameter of slot s.
constexpr uint8_t SlotAssignId(int slot) {
    return slot == kPedalSlot ? uint8_t(kPedalAssign) : uint8_t(kKnob1Primary + slot);
}
// The control position (index into Store::Update's controls) slot s reads.
constexpr int SlotControl(int slot) { return slot == kPedalSlot ? kPedalControl : slot % kKnobs; }
// Each reverb's parameter group, Space macro and gate switch, in btctl::Verb order.
struct VerbParams {
    Group group;
    uint8_t space, gate;
};
inline constexpr VerbParams kVerbParams[btctl::kVerbs] = {
    {Group::kPlate, kPlateSpace, kPlateGate},    {Group::kRmx, kRmxSpace, kRmxGate},
    {Group::kHall, kHallSpace, kHallGate},       {Group::kCanyon, kCanyonSpace, kCanyonGate},
    {Group::kFlange, kFlangeSpace, kFlangeGate}, {Group::kMassive, kMassiveSpace, kMassiveGate},
    {Group::kBloom, kBloomSpace, kBloomGate},    {Group::kAbyss, kAbyssSpace, kAbyssGate}};
// One of the algorithms' Space macros.
inline bool IsSpace(uint8_t id) {
    for (const VerbParams& v : kVerbParams)
        if (id == v.space) return true;
    return false;
}
// The Space macro of reverb v.
inline uint8_t SpaceParam(btctl::Verb v) { return kVerbParams[int(v)].space; }
// The gate switch of reverb v.
inline uint8_t GateParam(btctl::Verb v) { return kVerbParams[int(v)].gate; }
// The running reverb for a full set of parameter values (reverb_algo with reverb_down, reverb_mid and reverb_up).
inline btctl::Verb RunningVerb(const float* values) {
    return btctl::ToVerb(uint8_t(values[kReverbAlgo]), uint8_t(values[kReverbDown]), uint8_t(values[kReverbMid]),
                         uint8_t(values[kReverbUp]));
}
// The parameter that picks the algorithm of reverb_algo position a.
constexpr uint8_t PositionParam(btctl::Algo a) {
    return a == btctl::Algo::kDown ? uint8_t(kReverbDown) : a == btctl::Algo::kUp ? uint8_t(kReverbUp) : uint8_t(kReverbMid);
}
// The Space CC of reverb_algo position a: the table's CC of its default algorithm's Space (plate_space's for the
// down, hall_space's for the middle, canyon_space's for the up).
constexpr uint8_t PositionSpaceCc(btctl::Algo a) {
    return kParams[a == btctl::Algo::kDown ? kPlateSpace : a == btctl::Algo::kUp ? kCanyonSpace : kHallSpace].cc;
}
// The parameter CC cc drives while the positions run down, mid and up, or -1: the table's (FindByCc), a position's
// Space CC (PositionSpaceCc) driving the Space of the algorithm that position runs.
inline int FindByCc(uint8_t cc, btctl::Verb down, btctl::Verb mid, btctl::Verb up) {
    if (cc != 0 && cc == PositionSpaceCc(btctl::Algo::kDown)) return SpaceParam(down);
    if (cc != 0 && cc == PositionSpaceCc(btctl::Algo::kMid)) return SpaceParam(mid);
    if (cc != 0 && cc == PositionSpaceCc(btctl::Algo::kUp)) return SpaceParam(up);
    return FindByCc(cc);
}
// Saveable (saved_store.h): every parameter but bypass and delay_sos, live on/off states that must power up off, and
// preset, which powers up as none. A switch's parameter is saveable; the switch replaces its value at power-up.
constexpr bool IsSaveable(uint8_t id) {
    return id < kParamCount && id != kBypass && id != kDelaySos && id != kPreset;
}
// A preset holds it (preset_store.h): every saveable parameter, the control layout included, but preset_glide (global).
constexpr bool IsPresetParam(uint8_t id) { return IsSaveable(id) && id != kPresetGlide; }
// The number of saveable parameters (SAVED END's count; the longest SAVE).
constexpr int kSaveableCount = [] {
    int n = 0;
    for (uint8_t id = 0; id < kParamCount; ++id) n += IsSaveable(id);
    return n;
}();
// A knob or pedal slot can drive it: no factory control (a knob sweeping delay_mode, delay_type, reverb_algo, bypass or
// delay_sos would step through modes; those belong on the switches and the FS2 tap), not an assignment, not MIDI setup.
constexpr bool IsAssignable(uint8_t id) {
    return id < kParamCount && kParams[id].control == Control::kNone && kParams[id].group != Group::kKnobs &&
           kParams[id].group != Group::kMidi && id != kPreset;
}
// The parameter an assignment value drives while `active` is the running reverb, or kNoParam.
inline uint8_t ResolveSlot(float assignment, btctl::Verb active) {
    const long v = std::lround(assignment);
    if (v < 0 || v >= kParamCount || !IsAssignable(uint8_t(v))) return kNoParam;
    return IsSpace(uint8_t(v)) ? SpaceParam(active) : uint8_t(v);
}

// Links: a macro parameter (source) whose change writes other parameters (targets) along a law. The store applies
// them (param_store.h): a target written over MIDI is held until its source moves more than kPickup of its travel.
// The laws are LinkValue(), documented by each entry's law, with n = source / 100.
// Predelay, the Canyon's master rate and its per-line settings are left out: a predelay glide bends the pitch, the rate
// is the breathing character, and the masters already scale the lines. The Space Flange's Space keeps the flange: below
// noon it scales the flange (the sweep depth and the comb's resonance), above noon it adds a tail (more feedback, and
// line 5 lengthening into a second long line), leaving lines 1-4 (the comb and both outputs) alone; flange_out_trim
// holds the wet level relative to noon: 0.65 x 10 log10(1 - g^2), with g the feedback's magnitude (the static
// matrix's energy law, scaled 0.65 by a least-squares fit to the measured levels; tests/flange_test.cpp
// SpaceHoldsWetLevel). Abyss's Space is its defaults at noon. Below, sizes and diffs fall together to a room of under
// a second; above, the sizes and diff B make the decay while diff A stays: more of it only lets more of the input
// through undelayed (dsp/abyss.h). The depths and the rate add drift. No trim: allpasses hold the level.
struct Link {
    uint8_t source, target;
    const char* law;  // the target as a function of n, with its unit (docs/MIDI.md prints it)
};
// The Hall's four first, in this order (tests/param_store_test.cpp indexes them).
inline constexpr Link kLinks[] = {
    {kHallSpace, kHallRtMid, "0.4 * 25^n s"},
    {kHallSpace, kHallSize, "39 - 36 (1 - n)^2 m"},
    {kHallSpace, kHallShape, "35 + 30 n %"},
    {kHallSpace, kHallSpread, "20 + 60 n %"},
    {kPlateSpace, kPlateSize, "180 n - 80 n^2 %"},
    {kPlateSpace, kPlateMidDecay, "0.48 * 25^n s"},
    {kPlateSpace, kPlateLfDecay, "0.48 * 25^n s"},
    {kPlateSpace, kPlateDepth, "10 + 60 n %"},
    {kCanyonSpace, kCanyonMasterDelay, "27 + 110 n - 40 n^2 %"},
    {kCanyonSpace, kCanyonFeedback, "100 - 48 (1 - n)^3 %"},
    {kCanyonSpace, kCanyonMasterDepth, "1 + 2 n %"},
    {kRmxSpace, kRmxDecay, "3.28 * 25^(n - 0.5) s"},
    {kRmxSpace, kRmxSize, "50 * 4^n %"},
    {kFlangeSpace, kFlangeFeedback, "-95 + 45 (1 - n)^2.0324 %"},
    {kFlangeSpace, kFlangeMasterDepth, "100 min(1, 0.25 + 1.5 n) %"},
    {kFlangeSpace, kFlangeDelay5, "120 max(0, 2 n - 1) ms"},
    {kFlangeSpace, kFlangeOutTrim, "6.5 log10((1 - f^2) / (1 - 0.84^2)) dB, f = 0.95 - 0.45 (1 - n)^2.0324"},
    {kMassiveSpace, kMassiveDecay, "-40 + 80 n steps"},
    {kBloomSpace, kBloomDecay, "10.4 * 16^(n - 0.5) s"},
    {kBloomSpace, kBloomSize, "50 * 4^n %"},
    {kAbyssSpace, kAbyssSizeA, "22.75 * 16^n % to noon, then 32 + 118 n %"},
    {kAbyssSpace, kAbyssSizeB, "25 * 16^n % to noon, then 50 + 100 n %"},
    {kAbyssSpace, kAbyssDiffA, "78 + 26 n % to noon, then 91 %"},
    {kAbyssSpace, kAbyssDiffB, "86 + 28 n % to noon, then 97 + 6 n %"},
    {kAbyssSpace, kAbyssDepthA, "0.15 * 16^n ms"},
    {kAbyssSpace, kAbyssDepthB, "0.2 * 16^n ms"},
    {kAbyssSpace, kAbyssRate, "8 + 12 n + 4 n^2 %"}};

// The source id parameter is a target of, or -1.
inline int LinkSource(uint8_t id) {
    for (const Link& l : kLinks)
        if (l.target == id) return l.source;
    return -1;
}
inline bool IsLinkSource(uint8_t id) {
    for (const Link& l : kLinks)
        if (l.source == id) return true;
    return false;
}

// The value link l gives its target when its source is at sourceValue (Clamp()ed to the target's range).
inline float LinkValue(const Link& l, float sourceValue) {
    const float n = ToNorm(kParams[l.source], sourceValue);
    float v = kParams[l.target].def;
    switch (l.target) {
        case kHallSize: v = 39.0f - 36.0f * (1.0f - n) * (1.0f - n); break;
        case kHallRtMid: v = 0.4f * std::pow(25.0f, n); break;
        case kHallSpread: v = 20.0f + 60.0f * n; break;
        case kHallShape: v = 35.0f + 30.0f * n; break;
        case kPlateSize: v = 180.0f * n - 80.0f * n * n; break;
        case kPlateMidDecay:
        case kPlateLfDecay: v = 0.48f * std::pow(25.0f, n); break;
        case kPlateDepth: v = 10.0f + 60.0f * n; break;
        case kCanyonMasterDelay: v = 27.0f + 110.0f * n - 40.0f * n * n; break;
        case kCanyonFeedback: v = 100.0f - 48.0f * (1.0f - n) * (1.0f - n) * (1.0f - n); break;
        case kCanyonMasterDepth: v = 1.0f + 2.0f * n; break;
        case kRmxDecay: v = 3.28f * std::pow(25.0f, n - 0.5f); break;
        case kRmxSize: v = 50.0f * std::pow(4.0f, n); break;
        case kFlangeFeedback: v = -95.0f + 45.0f * std::pow(1.0f - n, 2.0324f); break;
        case kFlangeMasterDepth: v = 100.0f * std::min(1.0f, 0.25f + 1.5f * n); break;
        case kFlangeDelay5: v = 120.0f * std::max(0.0f, 2.0f * n - 1.0f); break;
        case kMassiveDecay: v = -40.0f + 80.0f * n; break;
        case kBloomDecay: v = 10.4f * std::pow(16.0f, n - 0.5f); break;
        case kBloomSize: v = 50.0f * std::pow(4.0f, n); break;
        case kAbyssSizeA: v = n < 0.5f ? 22.75f * std::pow(16.0f, n) : 32.0f + 118.0f * n; break;
        case kAbyssSizeB: v = n < 0.5f ? 25.0f * std::pow(16.0f, n) : 50.0f + 100.0f * n; break;
        case kAbyssDiffA: v = n < 0.5f ? 78.0f + 26.0f * n : 91.0f; break;
        case kAbyssDiffB: v = n < 0.5f ? 86.0f + 28.0f * n : 97.0f + 6.0f * n; break;
        case kAbyssDepthA: v = 0.15f * std::pow(16.0f, n); break;
        case kAbyssDepthB: v = 0.2f * std::pow(16.0f, n); break;
        case kAbyssRate: v = 8.0f + (12.0f + 4.0f * n) * n; break;
        case kFlangeOutTrim: {
            const float f = 0.95f - 0.45f * std::pow(1.0f - n, 2.0324f);
            v = 6.5f * std::log10((1.0f - f * f) / (1.0f - 0.84f * 0.84f));
            break;
        }
        default: break;
    }
    return Clamp(kParams[l.target], v);
}

}  // namespace btparam
