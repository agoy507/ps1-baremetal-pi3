#include "framebuffer.h"
#include "mailbox.h"
#include "mmu.h"

u32  Framebuffer720p::s_color_lut[32768] __attribute__((aligned(64)));
u32  Framebuffer720p::s_scanline_lut[32768] __attribute__((aligned(64)));
bool Framebuffer720p::s_luts_ready = false;

Framebuffer720p::Framebuffer720p()
    : m_framebuffer(nullptr), m_pitch(0), m_size(0)
{
}

void Framebuffer720p::init_color_luts()
{
    if (s_luts_ready) return;
    for (u32 c = 0; c < 32768u; ++c) {
        u32 r = (c & 0x1Fu) << 3;
        u32 g = ((c >> 5) & 0x1Fu) << 3;
        u32 b = ((c >> 10) & 0x1Fu) << 3;
        s_color_lut[c] = 0xFF000000u | (r << 16) | (g << 8) | b;

        u32 sr = (r * 3u) >> 2;
        u32 sg = (g * 3u) >> 2;
        u32 sb = (b * 3u) >> 2;
        s_scanline_lut[c] = 0xFF000000u | (sr << 16) | (sg << 8) | sb;
    }
    s_luts_ready = true;
}

void Framebuffer720p::init_for_buffer(u32* buf, u32 pitch)
{
    m_framebuffer = buf;
    m_pitch = pitch;
    m_size = (pitch >= SCREEN_720P_WIDTH * 4 ? pitch : SCREEN_720P_WIDTH * 4) * SCREEN_720P_HEIGHT;
    init_color_luts();
    clear(0xFF000000u);
}

#ifndef HOST_TEST
bool Framebuffer720p::initialize()
{
    // Mailbox tags sequence to allocate 1280x720 32bpp framebuffer
    mailbox_buffer[0]  = 30 * 4;       // Total buffer length (120 bytes)
    mailbox_buffer[1]  = 0;            // Request code

    mailbox_buffer[2]  = 0x48003;      // Tag: Set physical width & height
    mailbox_buffer[3]  = 8;
    mailbox_buffer[4]  = 8;
    mailbox_buffer[5]  = SCREEN_720P_WIDTH;
    mailbox_buffer[6]  = SCREEN_720P_HEIGHT;

    mailbox_buffer[7]  = 0x48004;      // Tag: Set virtual width & height
    mailbox_buffer[8]  = 8;
    mailbox_buffer[9]  = 8;
    mailbox_buffer[10] = SCREEN_720P_WIDTH;
    mailbox_buffer[11] = SCREEN_720P_HEIGHT;

    mailbox_buffer[12] = 0x48005;      // Tag: Set depth (32-bit ARGB)
    mailbox_buffer[13] = 4;
    mailbox_buffer[14] = 4;
    mailbox_buffer[15] = 32;

    mailbox_buffer[16] = 0x48006;      // Tag: Set pixel order (0 = BGR little-endian ARGB8888)
    mailbox_buffer[17] = 4;
    mailbox_buffer[18] = 4;
    mailbox_buffer[19] = 0;

    mailbox_buffer[20] = 0x40001;      // Tag: Allocate buffer
    mailbox_buffer[21] = 8;
    mailbox_buffer[22] = 8;
    mailbox_buffer[23] = 4096;         // In: Alignment (4KB) | Out: Base Address
    mailbox_buffer[24] = 0;            // In: 0               | Out: Buffer Size

    mailbox_buffer[25] = 0x40008;      // Tag: Get pitch
    mailbox_buffer[26] = 4;
    mailbox_buffer[27] = 4;
    mailbox_buffer[28] = 0;            // Out: Pitch

    mailbox_buffer[29] = 0;            // End tag

    if (mailbox_call(MAILBOX_CHANNEL_PROP) &&
        (mailbox_buffer[22] & 0x80000000u) &&
        mailbox_buffer[23] != 0) {
        // VideoCore returns bus address (0xC0000000 | addr). Convert to ARM physical address
        u32 bus_address = mailbox_buffer[23];
        u32 phys_fb = bus_address & 0x3FFFFFFFu;
        m_size = mailbox_buffer[24];
        m_pitch = mailbox_buffer[28];

        // Guarantee framebuffer MMU sections are Non-Cacheable write-combining (even if gpu_mem=256)
        mmu_mark_region_uncached(phys_fb, m_size);
        m_framebuffer = reinterpret_cast<u32*>(static_cast<uintptr_t>(phys_fb));

        init_color_luts();
        clear(0xFF000000u);
        return true;
    }

    return false;
}
#else
bool Framebuffer720p::initialize()
{
    init_color_luts();
    return false;
}
#endif

void Framebuffer720p::clear(u32 argb_color)
{
    if (!m_framebuffer) return;
    u32 pitch_pixels = (m_pitch >= SCREEN_720P_WIDTH * 4) ? (m_pitch >> 2) : SCREEN_720P_WIDTH;
    for (u32 y = 0; y < SCREEN_720P_HEIGHT; ++y) {
        u32* row = &m_framebuffer[y * pitch_pixels];
        for (u32 x = 0; x < SCREEN_720P_WIDTH; ++x) {
            row[x] = argb_color;
        }
    }
    memory_barrier();
}

void Framebuffer720p::blit_ps1_frame(
    const u16* ps1_vram,
    u32 start_x,
    u32 start_y,
    u32 src_w,
    u32 src_h,
    bool enable_scanlines,
    bool display_disabled,
    bool is_24bit)
{
    if (!m_framebuffer || !ps1_vram || src_w == 0 || src_h == 0) return;
    if (!s_luts_ready) init_color_luts();

    u32 pitch_pixels = (m_pitch >= SCREEN_720P_WIDTH * 4) ? (m_pitch >> 2) : SCREEN_720P_WIDTH;

    if (display_disabled) {
        for (u32 oy = 0; oy < PS1_SCALED_HEIGHT; ++oy) {
            u32* dst_row = &m_framebuffer[oy * pitch_pixels + PILLARBOX_OFFSET_X];
            for (u32 ox = 0; ox < PS1_SCALED_WIDTH; ++ox) {
                dst_row[ox] = 0xFF000000u;
            }
        }
        memory_barrier();
        return;
    }

    if (is_24bit) {
        const u8* vram_bytes = reinterpret_cast<const u8*>(ps1_vram);
        u32 base_byte_x = (start_x & 0x3FFu) * 2u;
        for (u32 oy = 0; oy < PS1_SCALED_HEIGHT; ++oy) {
            u32 sy = (oy * src_h) / PS1_SCALED_HEIGHT;
            u32 vy = (start_y + sy) & 511u;
            const u8* src_row = &vram_bytes[vy * PS1_VRAM_STRIDE * 2u];
            u32* dst_row = &m_framebuffer[oy * pitch_pixels + PILLARBOX_OFFSET_X];
            bool scanline = enable_scanlines && ((oy % 3u) == 2u);

            for (u32 ox = 0; ox < PS1_SCALED_WIDTH; ++ox) {
                u32 sx = (ox * src_w) / PS1_SCALED_WIDTH;
                u32 byte_off = (base_byte_x + sx * 3u) & 2047u;
                u32 r = src_row[byte_off];
                u32 g = src_row[(byte_off + 1u) & 2047u];
                u32 b = src_row[(byte_off + 2u) & 2047u];
                if (scanline) {
                    r = (r * 3u) >> 2;
                    g = (g * 3u) >> 2;
                    b = (b * 3u) >> 2;
                }
                dst_row[ox] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
        memory_barrier();
        return;
    }

    bool no_x_wrap = ((start_x + src_w) <= PS1_VRAM_STRIDE);

    if (src_w == PS1_NATIVE_WIDTH && src_h == PS1_NATIVE_HEIGHT && no_x_wrap) {
        // Fast exact 3x integer scale path (320x240 -> 960x720) with vertical VRAM wrap
        for (u32 y = 0; y < PS1_NATIVE_HEIGHT; ++y) {
            u32 out_y_base = y * 3;
            u32 vy = (start_y + y) & 511u;
            const u16* src_row = &ps1_vram[vy * PS1_VRAM_STRIDE + start_x];
            u32* dst0 = &m_framebuffer[(out_y_base + 0) * pitch_pixels + PILLARBOX_OFFSET_X];
            u32* dst1 = &m_framebuffer[(out_y_base + 1) * pitch_pixels + PILLARBOX_OFFSET_X];
            u32* dst2 = &m_framebuffer[(out_y_base + 2) * pitch_pixels + PILLARBOX_OFFSET_X];

            for (u32 x = 0; x < PS1_NATIVE_WIDTH; ++x) {
                u32 c_idx = src_row[x] & 0x7FFFu;
                u32 pixel32 = s_color_lut[c_idx];
                u32 scanline_pixel = enable_scanlines ? s_scanline_lut[c_idx] : pixel32;
                u32 ox = x * 3;

                dst0[ox + 0] = pixel32; dst0[ox + 1] = pixel32; dst0[ox + 2] = pixel32;
                dst1[ox + 0] = pixel32; dst1[ox + 1] = pixel32; dst1[ox + 2] = pixel32;
                dst2[ox + 0] = scanline_pixel; dst2[ox + 1] = scanline_pixel; dst2[ox + 2] = scanline_pixel;
            }
        }
        memory_barrier();
        return;
    }

    // Generic integer DDA scaler for 640x480 (PS1 BIOS), 512x240, 256x240, etc. -> 960x720
    static u16 vx_lut[PS1_SCALED_WIDTH];
    static u32 cached_w = 0;
    static u32 cached_start_x = 0xFFFFFFFFu;
    if (cached_w != src_w || cached_start_x != start_x) {
        for (u32 ox = 0; ox < PS1_SCALED_WIDTH; ++ox) {
            u32 sx = (ox * src_w) / PS1_SCALED_WIDTH;
            vx_lut[ox] = static_cast<u16>((start_x + sx) & (PS1_VRAM_STRIDE - 1u));
        }
        cached_w = src_w;
        cached_start_x = start_x;
    }

    for (u32 oy = 0; oy < PS1_SCALED_HEIGHT; ++oy) {
        u32 sy = (oy * src_h) / PS1_SCALED_HEIGHT;
        u32 vy = (start_y + sy) & 511u;
        const u16* src_row = &ps1_vram[vy * PS1_VRAM_STRIDE];
        u32* dst_row = &m_framebuffer[oy * pitch_pixels + PILLARBOX_OFFSET_X];
        const u32* active_lut = (enable_scanlines && ((oy % 3u) == 2u)) ? s_scanline_lut : s_color_lut;

        for (u32 ox = 0; ox < PS1_SCALED_WIDTH; ++ox) {
            dst_row[ox] = active_lut[src_row[vx_lut[ox]] & 0x7FFFu];
        }
    }
    memory_barrier();
}
