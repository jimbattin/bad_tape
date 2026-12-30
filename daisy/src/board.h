// The pedal host the firmware is built for, chosen at compile time (daisy/Makefile BOARD=):
//   BADTAPE_BOARD_HOTHOUSE: Cleveland Music Co. HotHouse. Knobs 1-6, three on/off/on toggles SW1-SW3, FS1/FS2,
//   LED1/LED2; stereo I/O, used MIMO (left in, both outputs).
//   BADTAPE_BOARD_BURNINGBUNGALOW: BurningBungalow, a HotHouse fork: the same pins for all of the above, plus an
//   expression pedal jack and a TRS MIDI IN (and OUT, unused).
//   BADTAPE_BOARD_TERRARIUM: PedalPCB Terrarium. Knobs 1-6, four on/on switches SW1-SW4, FS1/FS2, LED1/LED2; mono in
//   on the left input, one output jack: both Seed outputs carry OUT L (kMonoOutput).
//   BADTAPE_BOARD_FUNBOX: GuitarML FunBox v1, v2 and v3, one image. EXPERIMENTAL: written from the published design
//   files, never run on the hardware. Knobs 1-6, three on/off/on toggles SW1-SW3 (sideways: right is up, left is
//   down), FS1/FS2, LED1/LED2, stereo I/O; MIDI IN on v2 and v3, an expression jack on v3.
// HotHouse and BurningBungalow pins on the Daisy Seed (Cleveland Music Co.'s published pinout:
// github.com/clevelandmusicco/HothouseExamples):
//   knobs 1-6 = D16-D21, FS1 = D25, FS2 = D26, LED1 = D22, LED2 = D23;
//   SW1 up/down = D9/D10, SW2 = D7/D8, SW3 = D5/D6.
// A BurningBungalow's extra pins: the expression jack D15 (seed::A0, the ADC channel after the six knobs), MIDI IN
// D14 (USART1 RX, midi_in.h), MIDI OUT D13 (USART1 TX: idle, nothing is sent).
// A Terrarium's pins come from libDaisy's daisy_petal.cpp (MIT, Electrosmith; the Petal's switch pins SW_1-SW_7 = D8,
// D9, D10, D13, D25, D26, D7, its knob ADC order D16, D19, D17, D20, D18, D21) indexed by the order PedalPCB's
// Terrarium header (github.com/PedalPCB/Terrarium, not vendored) publishes: SWITCH_1-4 = 2, 1, 0, 6, FOOTSWITCH_1/2 =
// 4, 5, KNOB_1-6 = 0, 2, 4, 1, 3, 5. So knobs 1-6 = D16-D21, FS1 = D25, FS2 = D26, LED1 = D22, LED2 = D23 (as the
// HotHouse), SW1 = D10, SW2 = D9, SW3 = D8, SW4 = D7.
// A FunBox's pins are the Seed pad nets of its KiCad boards (github.com/GuitarML/FunBox hardware/, every committed
// revision of v1, v2 and v3; the same as its mod/daisy_petal.cpp): knobs, FS1/FS2 and LEDs as the HotHouse;
// SW1 right/left = D13/D14, SW2 = D10/D7, SW3 = D4/D2; MIDI IN D30 (USART1 RX; not connected on v1), MIDI OUT D29 (v2
// only, unused); expression D15 (v3 only, floating on v1 and v2); DIP switches D1, D3, D5, D6 (not read).
// Every switch pin is a libDaisy Switch (momentary, inverted, pull-up): a pin is Pressed() when grounded. A toggle is
// up when its up pin is pressed, down when its down pin is, middle otherwise (an unwired toggle reads middle). A
// Terrarium switch is up (lever up, pin grounded) or down, never middle.
#pragma once

#include <cstddef>
#include <cstdint>

#include "controls.h"
#include "daisy_seed.h"
#include "hid/ctrl.h"
#include "hid/switch.h"

#if defined(BADTAPE_BOARD_HOTHOUSE) + defined(BADTAPE_BOARD_BURNINGBUNGALOW) + defined(BADTAPE_BOARD_TERRARIUM) + \
        defined(BADTAPE_BOARD_FUNBOX) != 1
#error "define one of BADTAPE_BOARD_HOTHOUSE, _BURNINGBUNGALOW, _TERRARIUM, _FUNBOX (daisy/Makefile BOARD=)"
#endif

namespace btboard {

// kBoardId: the Identity Reply's board byte (link.h): 1 = HotHouse, 2 = BurningBungalow, 3 = Terrarium, 4 = FunBox.
// kMonoOutput: one output jack, so the engine always gets out_r = left (both Seed outputs carry OUT L).
// kSwitchLayout: three on/off/on toggles or four on/on switches (btctl::SwitchLayout).
#if defined(BADTAPE_BOARD_BURNINGBUNGALOW)
constexpr uint8_t kBoardId = 2;
constexpr const char* kName = "burningbungalow";
constexpr bool kHasPedal = true;   // expression jack: D15 / ADC0 (seed::A0)
constexpr bool kHasMidiIn = true;  // TRS MIDI IN: USART1 RX D14 (PB7) (midi_in.h)
constexpr bool kMonoOutput = false;
constexpr btctl::SwitchLayout kSwitchLayout = btctl::SwitchLayout::kThreeWay;
#elif defined(BADTAPE_BOARD_TERRARIUM)
constexpr uint8_t kBoardId = 3;
constexpr const char* kName = "terrarium";
constexpr bool kHasPedal = false;
constexpr bool kHasMidiIn = false;
constexpr bool kMonoOutput = true;
constexpr btctl::SwitchLayout kSwitchLayout = btctl::SwitchLayout::kTwoWay;
#elif defined(BADTAPE_BOARD_FUNBOX)
constexpr uint8_t kBoardId = 4;
constexpr const char* kName = "funbox";
constexpr bool kHasPedal = true;   // expression jack (v3): D15 / ADC0 (seed::A0)
constexpr bool kHasMidiIn = true;  // TRS MIDI IN (v2, v3): USART1 RX D30 (PB15) (midi_in.h)
constexpr bool kMonoOutput = false;
constexpr btctl::SwitchLayout kSwitchLayout = btctl::SwitchLayout::kThreeWay;
#else
constexpr uint8_t kBoardId = 1;
constexpr const char* kName = "hothouse";
constexpr bool kHasPedal = false;
constexpr bool kHasMidiIn = false;
constexpr bool kMonoOutput = false;
constexpr btctl::SwitchLayout kSwitchLayout = btctl::SwitchLayout::kThreeWay;
#endif
constexpr int kSwitches = btctl::SwitchCount(kSwitchLayout);  // SW1-SW3 or SW1-SW4

class Board {
public:
    static constexpr daisy::Pin kLed1 = daisy::seed::D22, kLed2 = daisy::seed::D23;

    daisy::DaisySeed seed;

    // Seed at 480 MHz, audio rate and block size, knob (and pedal) ADC and switches; the knobs and the pedal filter
    // at the audio callback rate.
    void Init(size_t blockSize, daisy::SaiHandle::Config::SampleRate rate) {
        seed.Configure();
        seed.Init(true);
        seed.SetAudioSampleRate(rate);
        seed.SetAudioBlockSize(blockSize);
        static constexpr daisy::Pin kKnobPins[kKnobs] = {daisy::seed::D16, daisy::seed::D17, daisy::seed::D18,
                                                         daisy::seed::D19, daisy::seed::D20, daisy::seed::D21};
        constexpr int kAdcChannels = kKnobs + (kHasPedal ? 1 : 0);  // the knobs, then the expression jack
        daisy::AdcChannelConfig cfg[kAdcChannels];
        for (int i = 0; i < kKnobs; ++i) cfg[i].InitSingle(kKnobPins[i]);
        if constexpr (kHasPedal) cfg[kAdcChannels - 1].InitSingle(daisy::seed::A0);
        seed.adc.Init(cfg, kAdcChannels);
        for (int i = 0; i < kKnobs; ++i) knobs_[i].Init(seed.adc.GetPtr(i), seed.AudioCallbackRate());
        if constexpr (kHasPedal) pedal_.Init(seed.adc.GetPtr(kAdcChannels - 1), seed.AudioCallbackRate());
        footswitch_[0].Init(daisy::seed::D25);
        footswitch_[1].Init(daisy::seed::D26);
        for (int i = 0; i < kSwitchPins; ++i) switches_[i].Init(kSwitchPinList[i]);
    }

    // Once per audio block.
    void Process() {
        for (daisy::AnalogControl& k : knobs_) k.Process();
        if constexpr (kHasPedal) pedal_.Process();
        for (daisy::Switch& s : footswitch_) s.Debounce();
        for (daisy::Switch& s : switches_) s.Debounce();
    }

    float Knob(int k) const { return knobs_[k].Value(); }                        // k 0-5: knob 1-6, 0..1
    float Pedal() const { return pedal_.Value(); }                               // the wiper 0..1 (kHasPedal only)
    bool FootswitchRising(int f) const { return footswitch_[f].RisingEdge(); }  // f 0/1: FS1/FS2
    bool FootswitchPressed(int f) const { return footswitch_[f].Pressed(); }
    // The pin without libDaisy's debounce (non-const: libDaisy's RawState() is).
    bool FootswitchRaw(int f) { return footswitch_[f].RawState(); }
#if defined(BADTAPE_BOARD_TERRARIUM)
    // Switch t (0-3: SW1-SW4), unfiltered: 2 up (lever up, pin grounded), 0 down.
    uint8_t Toggle(int t) const { return switches_[t].Pressed() ? 2 : 0; }
#else
    // Toggle t (0-2: SW1-SW3), unfiltered: 2 up, 0 down, 1 middle.
    uint8_t Toggle(int t) const {
        return switches_[2 * t].Pressed() ? 2 : switches_[2 * t + 1].Pressed() ? 0 : 1;
    }
#endif

private:
    static constexpr int kKnobs = 6;
#if defined(BADTAPE_BOARD_TERRARIUM)
    // SW1-SW4, one pin each.
    static constexpr int kSwitchPins = 4;
    static constexpr daisy::Pin kSwitchPinList[kSwitchPins] = {daisy::seed::D10, daisy::seed::D9, daisy::seed::D8,
                                                               daisy::seed::D7};
#elif defined(BADTAPE_BOARD_FUNBOX)
    // SW1-SW3, right pin (up) then left pin (down).
    static constexpr int kSwitchPins = 6;
    static constexpr daisy::Pin kSwitchPinList[kSwitchPins] = {daisy::seed::D13, daisy::seed::D14, daisy::seed::D10,
                                                               daisy::seed::D7,  daisy::seed::D4,  daisy::seed::D2};
#else
    // SW1-SW3, up pin then down pin.
    static constexpr int kSwitchPins = 6;
    static constexpr daisy::Pin kSwitchPinList[kSwitchPins] = {daisy::seed::D9, daisy::seed::D10, daisy::seed::D7,
                                                               daisy::seed::D8, daisy::seed::D5,  daisy::seed::D6};
#endif

    daisy::AnalogControl knobs_[kKnobs];
    daisy::AnalogControl pedal_;  // the expression jack, initialised only on a board with one (kHasPedal)
    daisy::Switch footswitch_[2];
    daisy::Switch switches_[kSwitchPins];
};

}  // namespace btboard
