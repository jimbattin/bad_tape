// Memory placement (STM32H750IB_sram_badtape.lds; the map is in daisy/README.md "Memory map").
//   BT_ITCM: a function in ITCM (zero-wait instruction fetch). An inlined copy runs from its caller's section, so every
//   caller of a BT_ITCM function is itself BT_ITCM or cold (Init, Snap, SetParam: never per sample). Each use gets its
//   own input section (.itcm_text.N): GCC rejects a named section that holds both inline (COMDAT) functions, such as
//   the DSP's header functions, and ordinary ones, such as AudioCallback, in one translation unit. GCC 13 drops the
//   section attribute from template instantiations (function templates and class-template members): a BT_ITCM
//   template runs from ITCM only when inlined into its caller, so the hot ones are [[gnu::always_inline]] (DbToGain,
//   StepSmoothers, AlgoParams::Tick, ReverseGrains::Process); `arm-none-eabi-nm` on the image shows what
//   landed where.
//   BT_ITCM_REVERB(name): BT_ITCM for one reverb algorithm's code (plate, rmx, hall, canyon, flange, massive, bloom,
//   abyss): its own input section (.itcm_<name>.N), collected into the output section .itcm_<name>. The eight
//   share one ITCM slot (an overlay, after .itcm_text): only one algorithm runs at a time, so only its code is there.
//   Each is loaded in SRAM, and LoadReverbCode copies one into the slot. A call into an algorithm that is not loaded
//   runs another's bytes, so the engine loads an algorithm before its Init (which calls Snap) and before it switches
//   to it (Activate), and nothing else calls its BT_ITCM_REVERB functions: Process through the reverb's pointer, the
//   rest from Process and Snap.
//   NOCROSSREFS in the linker script rejects a reference from one algorithm's section to another's.
//   BT_DTCM: a variable in DTCM (zero-wait data, not cached). Any initialiser works.
//   BT_SDRAM: a variable in the external SDRAM (.sdram_bss). NOLOAD: startup neither initialises nor zeroes it, so
//   its owner clears it (the delay line: btdsp::Delay::Init). No initialiser.
//   BT_SDRAM_BANK: BT_SDRAM at the start of one of the SDRAM's four internal banks (16 MB each: the FMC maps the top
//   address bits to the bank, and each bank keeps one row open). The delay line takes the last one, above the SOS
//   line: its read and write streams no longer share a bank with the SOS line's (and no longer sit on the same D-cache
//   sets: the two lines' write positions move in step), which took 25-35 permille off the reverse fades on the bench.
//   BT_D2: a variable in D2 SRAM (.d2_bss), NOLOAD, cleared by its owner (btdsp::Engine::Init, and in slices on every
//   reverb_algo switch).
// ITCM and DTCM are linked to run in the TCMs and loaded in SRAM; memory.cpp copies them from their SRAM load image
// in .preinit_array, after startup's .data/.bss init and before any C++ constructor or main(). Calls between ITCM
// (0x00000000) and SRAM (0x24000000) are out of BL range; GNU ld inserts long-branch veneers for them.
// On the host (tests, render) the macros are empty and LoadReverbCode only records its argument (gLoadedReverb).
#pragma once

#include "controls.h"

#if defined(__arm__)
#define BT_ITCM_STR(x) #x
#define BT_ITCM_SECTION(n) ".itcm_text." BT_ITCM_STR(n)
#define BT_ITCM __attribute__((section(BT_ITCM_SECTION(__COUNTER__))))
#define BT_ITCM_REVERB_IN(name, n) __attribute__((section(".itcm_" #name "." BT_ITCM_STR(n))))
#define BT_ITCM_REVERB(name) BT_ITCM_REVERB_IN(name, __COUNTER__)
#define BT_DTCM __attribute__((section(".dtcm_data")))
#define BT_SDRAM __attribute__((section(".sdram_bss")))
#define BT_SDRAM_BANK __attribute__((section(".sdram_bss"), aligned(1 << 24)))
#define BT_D2 __attribute__((section(".d2_bss")))
#else
#define BT_ITCM
#define BT_ITCM_REVERB(name)
#define BT_DTCM
#define BT_SDRAM
#define BT_SDRAM_BANK
#define BT_D2
#endif

namespace btmem {

// Copies reverb v's code (its BT_ITCM_REVERB functions) into the ITCM reverb slot (memory.cpp). Never while any
// algorithm's code may run: the audio callback calls it between algorithms (btdsp::Engine::Activate, the pool clear
// running no reverb), main before the audio starts.
#if defined(__arm__)
void LoadReverbCode(btctl::Verb v);
#else
inline btctl::Verb gLoadedReverb = btctl::Verb::kHall;  // the tests' view of the slot
inline void LoadReverbCode(btctl::Verb v) { gLoadedReverb = v; }
#endif

}  // namespace btmem
