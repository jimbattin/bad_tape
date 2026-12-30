// The MIDI IN jack (TRS type A) of a BurningBungalow or FunBox: libDaisy's MidiUartTransport on USART1 at 31250 baud
// (BurningBungalow: RX D14 / PB7, TX D13 / PB6; FunBox: RX D30 / PB15 with a pull-up, TX D29 / PB14; TX idles high,
// nothing is sent), bytes from the UART's DMA IRQ through a ring to the main loop
// (host_session.h FeedMidiIn takes CC and NRPN; SysEx is not taken here: the link is USB only). Only bad_tape.cpp on a
// board with btboard::kHasMidiIn calls it, and only that image builds midi_in.cpp (daisy/Makefile). libDaisy's default
// 256-byte RX DMA buffer is in .sram1_bss (DMA_BUFFER_MEM_SECTION: RAM_D2_DMA at 0x30000000, uncached by firmware.h's
// MPU region 1). libDaisy-dependent; main loop only, except the receive IRQ.
#pragma once

#include <cstdint>

namespace btmidiin {

void Init();                // the UART on the board's pins, reception started; before the main loop
void Poll();                // once per main-loop pass: restarts reception after a UART error (framing, overrun)
bool ReadByte(uint8_t& b);  // the next received byte, false when none (main loop)

}  // namespace btmidiin
