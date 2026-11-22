#pragma once

#include "../types.h"

namespace Platform {

class AudioDriver {
public:
    static constexpr u32 PWM_AUDIO_RANGE = 435u;  // 19.2 MHz / 435 ~= 44,138 Hz
    static constexpr u32 RING_FRAMES     = 4096u; // Power-of-2 stereo ring buffer

    static bool init();
    static bool is_ready();
    static u32  pcm16_to_pwm(s16 sample, u32 range = PWM_AUDIO_RANGE);
    static void output_samples(const s16* samples, u32 frame_count);
    static void service();
    static u32  get_buffered_frames();
};

} // namespace Platform
