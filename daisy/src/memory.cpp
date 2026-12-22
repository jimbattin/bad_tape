// Copies the .itcm_text and .dtcm_data sections (memory.h) from their SRAM load image into ITCM/DTCM. Registered in
// .preinit_array: libDaisy's Reset_Handler calls newlib's __libc_init_array after the .data/.bss init, and that runs
// .preinit_array before .init_array, so the TCM contents exist before any constructor or main(). LoadReverbCode
// copies one reverb algorithm's code into the ITCM reverb slot (the linker script's OVERLAY).
#include <cstdint>

#include "memory.h"

extern "C" uint32_t _itcm_text_start[], _itcm_text_end[], _itcm_text_load[];
extern "C" uint32_t _dtcm_data_start[], _dtcm_data_end[], _dtcm_data_load[];
extern "C" uint32_t _itcm_reverb_start[];
extern "C" uint32_t __load_start_itcm_plate[], __load_stop_itcm_plate[], __load_start_itcm_rmx[],
    __load_stop_itcm_rmx[], __load_start_itcm_hall[], __load_stop_itcm_hall[], __load_start_itcm_canyon[],
    __load_stop_itcm_canyon[], __load_start_itcm_flange[], __load_stop_itcm_flange[], __load_start_itcm_massive[],
    __load_stop_itcm_massive[], __load_start_itcm_bloom[], __load_stop_itcm_bloom[],
    __load_start_itcm_abyss[], __load_stop_itcm_abyss[];

namespace {

void copyWords(uint32_t* dst, uint32_t* end, const uint32_t* src) {
    while (dst < end) *dst++ = *src++;
}

// Each algorithm's load image in SRAM, in btctl::Verb order.
struct Image {
    const uint32_t* begin;
    const uint32_t* end;
};
const Image kReverbImages[btctl::kVerbs] = {
    {__load_start_itcm_plate, __load_stop_itcm_plate},
    {__load_start_itcm_rmx, __load_stop_itcm_rmx},
    {__load_start_itcm_hall, __load_stop_itcm_hall},
    {__load_start_itcm_canyon, __load_stop_itcm_canyon},
    {__load_start_itcm_flange, __load_stop_itcm_flange},
    {__load_start_itcm_massive, __load_stop_itcm_massive},
    {__load_start_itcm_bloom, __load_stop_itcm_bloom},
    {__load_start_itcm_abyss, __load_stop_itcm_abyss},
};
static_assert(int(btctl::Verb::kPlate) == 0 && int(btctl::Verb::kRmx) == 1 && int(btctl::Verb::kHall) == 2 &&
                  int(btctl::Verb::kCanyon) == 3 && int(btctl::Verb::kFlange) == 4 &&
                  int(btctl::Verb::kMassive) == 5 && int(btctl::Verb::kBloom) == 6 &&
                  int(btctl::Verb::kAbyss) == 7,
              "kReverbImages is in Verb order");

void InitTcm() {
    copyWords(_itcm_text_start, _itcm_text_end, _itcm_text_load);
    copyWords(_dtcm_data_start, _dtcm_data_end, _dtcm_data_load);
}

}  // namespace

__attribute__((section(".preinit_array"), used)) static void (*gInitTcm)() = InitTcm;

namespace btmem {

void LoadReverbCode(btctl::Verb v) {
    const Image& im = kReverbImages[int(v)];
    copyWords(_itcm_reverb_start, _itcm_reverb_start + (im.end - im.begin), im.begin);
    // The stores complete before the next instruction fetch, which then reads the new code (ITCM is not cached).
    __asm__ volatile("dsb 0xF\n\tisb 0xF" ::: "memory");
}

}  // namespace btmem
