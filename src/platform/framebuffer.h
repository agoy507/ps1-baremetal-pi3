#ifndef FRAMEBUFFER_H
#define FRAMEBUFFER_H

#include "../types.h"

#define SCREEN_720P_WIDTH    1280
#define SCREEN_720P_HEIGHT   720

#define PS1_NATIVE_WIDTH     320
#define PS1_NATIVE_HEIGHT    240
#define PS1_VRAM_STRIDE      1024

// 3x Integer Scale Width (320 * 3 = 960)
#define PS1_SCALED_WIDTH     (PS1_NATIVE_WIDTH * 3)
// 3x Integer Scale Height (240 * 3 = 720)
#define PS1_SCALED_HEIGHT    (PS1_NATIVE_HEIGHT * 3)

// Pillarbox horizontal offset to center 4:3 image: (1280 - 960) / 2 = 160 pixels
#define PILLARBOX_OFFSET_X   ((SCREEN_720P_WIDTH - PS1_SCALED_WIDTH) / 2)

class Framebuffer720p
{
public:
    Framebuffer720p();
    bool initialize();
    void init_for_buffer(u32* buf, u32 pitch);

    // Blits PS1 display area (any PS1 resolution up to 640x480) to 720p 32-bit ARGB centered 4:3
    void blit_ps1_frame(
        const u16* ps1_vram,
        u32 start_x,
        u32 start_y,
        u32 src_w,
        u32 src_h,
        bool enable_scanlines,
        bool display_disabled = false,
        bool is_24bit = false);

    // Clears the full 720p screen to black (used on startup)
    void clear(u32 argb_color = 0xFF000000);

    u32* get_raw_buffer() const { return m_framebuffer; }
    u32  get_pitch() const      { return m_pitch; }

private:
    static u32  s_color_lut[32768] __attribute__((aligned(64)));
    static u32  s_scanline_lut[32768] __attribute__((aligned(64)));
    static bool s_luts_ready;

    u32* m_framebuffer;
    u32  m_pitch;
    u32  m_size;

    void init_color_luts();
};

#endif // FRAMEBUFFER_H
