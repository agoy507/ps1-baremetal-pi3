#pragma once

#include "../types.h"
#include "ps1_pad.h"

namespace Platform {

// Raspberry Pi 3 40-Pin GPIO Header Wiring for Dual PlayStation 1 Controllers:
// Shared Bus:
//   PS1 Pin 1 (DATA)  -> RPi GPIO 10 (Pin 19, input w/ pull-up)
//   PS1 Pin 2 (CMD)   -> RPi GPIO 9  (Pin 21, output)
//   PS1 Pin 7 (CLK)   -> RPi GPIO 11 (Pin 23, output, idle HIGH)
// Player 1:
//   PS1 Pin 6 (ATT)   -> RPi GPIO 8  (Pin 24, output, idle HIGH)
//   PS1 Pin 9 (ACK)   -> RPi GPIO 25 (Pin 22, input w/ pull-up)
// Player 2:
//   PS1 Pin 6 (ATT)   -> RPi GPIO 7  (Pin 26, output, idle HIGH)
//   PS1 Pin 9 (ACK)   -> RPi GPIO 24 (Pin 18, input w/ pull-up)

class GPIOPadDriver {
public:
    static void init();
    static void poll(PS1::PS1Pad& pad1);
    static void poll_port(u32 port, PS1::PS1Pad& pad);
    static void poll_dual(PS1::PS1Pad& pad1, PS1::PS1Pad& pad2);
    static bool decode_ps1_packet(const u8* rx, u32 len, PS1::PS1Pad& pad);
};

} // namespace Platform
