#include "ps1_gpu.h"
#include "../irq/ps1_irq.h"
#include "../platform/runtime.h"

u16 PS1GPU::s_vram[VRAM_SIZE] __attribute__((aligned(4)));

static inline s32 sign_ext_11(u32 val)
{
    s32 raw = static_cast<s32>(val & 0x7FFu);
    if (raw & 0x400) raw -= 0x800;
    return raw;
}

PS1GPU::PS1GPU() : m_irq(nullptr)
{
    reset();
}

void PS1GPU::reset()
{
    memset(s_vram, 0, VRAM_SIZE * sizeof(u16));
    soft_reset_gp1();
    m_gpustat = 0x1C002000u;
}

void PS1GPU::soft_reset_gp1()
{
    m_env.vram = s_vram;
    m_env.texpage = 0;
    m_env.clut = 0;
    m_env.tex_win_mask_x = 0;
    m_env.tex_win_mask_y = 0;
    m_env.tex_win_off_x = 0;
    m_env.tex_win_off_y = 0;
    m_env.clip_x1 = 0;
    m_env.clip_y1 = 0;
    m_env.clip_x2 = 1023;
    m_env.clip_y2 = 511;
    m_env.off_x = 0;
    m_env.off_y = 0;
    m_env.mask_set = false;
    m_env.mask_check = false;
    m_env.tex_rect_flip_x = false;
    m_env.tex_rect_flip_y = false;

    // Ready bits 26, 27, 28 + bit 23 (display disabled) + bit 13 (interlace field)
    m_gpustat = 0x1C802000u;
    m_gpuread = 0;
    m_display_start_x = 0;
    m_display_start_y = 0;
    m_display_width = 320;
    m_display_height = 240;
    m_dma_dir = 0;

    m_gp0_mode = GP0Mode::Command;
    m_gp0_cmd_count = 0;
    m_gp0_words_remaining = 0;
    m_gp0_executed = 0;

    m_poly_gouraud = false;
    m_poly_semi = false;
    m_poly_has_prev = false;
    m_poly_waiting_coord = false;
    m_poly_prev = {0, 0, 0, 0, 0, 0, 0};
    m_poly_pending_color = 0;

    m_xfer_x = 0;
    m_xfer_y = 0;
    m_xfer_w = 0;
    m_xfer_h = 0;
    m_xfer_cur_x = 0;
    m_xfer_cur_y = 0;
    m_xfer_words_left = 0;
}

u32 PS1GPU::read_gpustat()
{
    return m_gpustat;
}

u32 PS1GPU::read_gpuread()
{
    if (m_xfer_words_left > 0) {
        auto next_pixel = [&]() -> u16 {
            u16 px = s_vram[((m_xfer_y + m_xfer_cur_y) & 511u) * VRAM_WIDTH +
                            ((m_xfer_x + m_xfer_cur_x) & 1023u)];
            m_xfer_cur_x++;
            if (m_xfer_cur_x >= m_xfer_w) {
                m_xfer_cur_x = 0;
                m_xfer_cur_y++;
            }
            return px;
        };
        u16 lo = next_pixel();
        u16 hi = next_pixel();
        m_xfer_words_left--;
        m_gpuread = static_cast<u32>(lo) | (static_cast<u32>(hi) << 16);
    }
    return m_gpuread;
}

void PS1GPU::on_vblank()
{
    m_gpustat ^= (1u << 31);
}

void PS1GPU::update_gpustat_dma()
{
    m_gpustat = (m_gpustat & ~(3u << 29)) | ((m_dma_dir & 3u) << 29);
    if (m_dma_dir == 0) {
        m_gpustat &= ~(1u << 25);
    } else {
        m_gpustat |= (1u << 25);
    }
}

void PS1GPU::write_gp1(u32 val)
{
    execute_gp1_command(val);
}

void PS1GPU::execute_gp1_command(u32 val)
{
    u8 opcode = (val >> 24) & 0xFFu;
    switch (opcode) {
        case 0x00: // Reset GPU (preserves VRAM)
            soft_reset_gp1();
            break;
        case 0x01: // Reset Command Buffer
            m_gp0_mode = GP0Mode::Command;
            m_gp0_cmd_count = 0;
            m_gp0_words_remaining = 0;
            m_xfer_words_left = 0;
            break;
        case 0x02: // Acknowledge GPU IRQ1
            m_gpustat &= ~(1u << 24);
            break;
        case 0x03: // Display Enable (0 = on, 1 = off)
            if (val & 1u) m_gpustat |= (1u << 23);
            else          m_gpustat &= ~(1u << 23);
            break;
        case 0x04: // DMA Direction
            m_dma_dir = val & 3u;
            update_gpustat_dma();
            break;
        case 0x05: // Display Start in VRAM
            m_display_start_x = val & 0x3FEu;
            m_display_start_y = (val >> 10) & 0x1FFu;
            break;
        case 0x08: { // Display Mode
            if (val & 0x40u) {
                m_display_width = 368;
                m_gpustat |= (1u << 16);
            } else {
                m_gpustat &= ~(1u << 16);
                static const u16 widths[4] = {256, 320, 512, 640};
                m_display_width = widths[val & 3u];
            }
            m_gpustat = (m_gpustat & ~(0x3Fu << 17)) | ((val & 0x3Fu) << 17);
            bool vres = (val & 4u) != 0;
            bool interlace = (val & 0x20u) != 0;
            m_display_height = (vres && interlace) ? 480 : 240;
            break;
        }
        case 0x10: { // GPU Info
            u32 type = val & 7u;
            if (type == 2) {
                m_gpuread = m_env.tex_win_mask_x | (m_env.tex_win_mask_y << 5) |
                            (m_env.tex_win_off_x << 10) | (m_env.tex_win_off_y << 15);
            } else if (type == 3) {
                m_gpuread = static_cast<u32>(m_env.clip_x1) | (static_cast<u32>(m_env.clip_y1) << 10);
            } else if (type == 4) {
                m_gpuread = static_cast<u32>(m_env.clip_x2) | (static_cast<u32>(m_env.clip_y2) << 10);
            } else if (type == 5) {
                m_gpuread = (static_cast<u32>(m_env.off_x) & 0x7FFu) |
                            ((static_cast<u32>(m_env.off_y) & 0x7FFu) << 11);
            } else if (type == 7) {
                m_gpuread = 2; // GPU version 2
            }
            break;
        }
        default:
            break;
    }
}

u32 PS1GPU::get_gp0_extra_words(u8 opcode) const
{
    if (opcode >= 0x20 && opcode <= 0x3F) {
        bool gouraud  = (opcode & 0x10u) != 0;
        bool quad     = (opcode & 0x08u) != 0;
        bool textured = (opcode & 0x04u) != 0;
        u32 nv = quad ? 4u : 3u;
        return nv + (gouraud ? (nv - 1u) : 0u) + (textured ? nv : 0u);
    }
    if (opcode >= 0x40 && opcode <= 0x5F) {
        bool gouraud  = (opcode & 0x10u) != 0;
        bool polyline = (opcode & 0x08u) != 0;
        if (polyline) return 0; // Handled in Polyline streaming mode
        return gouraud ? 3u : 2u;
    }
    if (opcode >= 0x60 && opcode <= 0x7F) {
        u32 size_mode = (opcode >> 3) & 3u;
        bool textured = (opcode & 0x04u) != 0;
        return 1u + (textured ? 1u : 0u) + ((size_mode == 0) ? 1u : 0u);
    }
    if (opcode >= 0x80 && opcode <= 0x9F) return 3u;
    if (opcode >= 0xA0 && opcode <= 0xDF) return 2u;
    if (opcode == 0x02) return 2u;
    return 0;
}

void PS1GPU::write_gp0(u32 val)
{
    if (m_gp0_mode == GP0Mode::CpuToVram) {
        handle_cpu_to_vram_word(val);
        return;
    }
    if (m_gp0_mode == GP0Mode::Polyline) {
        handle_polyline_word(val);
        return;
    }

    if (m_gp0_words_remaining == 0) {
        m_gp0_cmd_words[0] = val;
        m_gp0_cmd_count = 1;
        u8 opcode = (val >> 24) & 0xFFu;

        if (opcode >= 0x40 && opcode <= 0x5F && (opcode & 0x08u)) {
            m_gp0_mode = GP0Mode::Polyline;
            m_poly_gouraud = (opcode & 0x10u) != 0;
            m_poly_semi = (opcode & 0x02u) != 0;
            m_poly_has_prev = false;
            m_poly_waiting_coord = false;
            m_poly_pending_color = val & 0xFFFFFFu;
            m_gp0_executed++;
            return;
        }

        m_gp0_words_remaining = get_gp0_extra_words(opcode);
        if (m_gp0_words_remaining == 0) {
            execute_gp0_command();
        }
    } else {
        if (m_gp0_cmd_count < 16) {
            m_gp0_cmd_words[m_gp0_cmd_count++] = val;
        }
        m_gp0_words_remaining--;
        if (m_gp0_words_remaining == 0) {
            execute_gp0_command();
        }
    }
}

void PS1GPU::handle_cpu_to_vram_word(u32 val)
{
    auto write_pixel16 = [&](u16 px) {
        if (m_xfer_cur_y >= m_xfer_h) return;
        u32 vx = (m_xfer_x + m_xfer_cur_x) & 1023u;
        u32 vy = (m_xfer_y + m_xfer_cur_y) & 511u;
        if (!(m_env.mask_check && (s_vram[vy * VRAM_WIDTH + vx] & 0x8000u))) {
            s_vram[vy * VRAM_WIDTH + vx] = m_env.mask_set ? (px | 0x8000u) : px;
        }
        m_xfer_cur_x++;
        if (m_xfer_cur_x >= m_xfer_w) {
            m_xfer_cur_x = 0;
            m_xfer_cur_y++;
        }
    };

    write_pixel16(static_cast<u16>(val & 0xFFFFu));
    if (m_xfer_words_left > 0) {
        write_pixel16(static_cast<u16>((val >> 16) & 0xFFFFu));
    }

    if (m_xfer_words_left > 0) m_xfer_words_left--;
    if (m_xfer_words_left == 0) {
        m_gp0_mode = GP0Mode::Command;
        m_gp0_cmd_count = 0;
    }
}

void PS1GPU::handle_polyline_word(u32 val)
{
    if ((val & 0xF000F000u) == 0x50005000u && m_poly_has_prev) {
        m_gp0_mode = GP0Mode::Command;
        m_gp0_cmd_count = 0;
        return;
    }

    if (!m_poly_has_prev) {
        m_poly_prev = parse_vertex(m_poly_pending_color, val, 0);
        m_poly_has_prev = true;
        m_poly_waiting_coord = !m_poly_gouraud;
        return;
    }

    if (m_poly_gouraud && !m_poly_waiting_coord) {
        m_poly_pending_color = val & 0xFFFFFFu;
        m_poly_waiting_coord = true;
        return;
    }

    PS1GPU_Raster::Vertex next = parse_vertex(m_poly_pending_color, val, 0);
    PS1GPU_Raster::draw_line(m_env, m_poly_prev, next, m_poly_gouraud, m_poly_semi);
    m_poly_prev = next;
    if (m_poly_gouraud) {
        m_poly_waiting_coord = false;
    }
}

PS1GPU_Raster::Vertex PS1GPU::parse_vertex(u32 color24, u32 xy_word, u32 uv_word) const
{
    PS1GPU_Raster::Vertex v;
    v.x = sign_ext_11(xy_word & 0xFFFFu) + m_env.off_x;
    v.y = sign_ext_11((xy_word >> 16) & 0xFFFFu) + m_env.off_y;
    v.r = static_cast<u8>(color24 & 0xFFu);
    v.g = static_cast<u8>((color24 >> 8) & 0xFFu);
    v.b = static_cast<u8>((color24 >> 16) & 0xFFu);
    v.u = static_cast<u8>(uv_word & 0xFFu);
    v.v = static_cast<u8>((uv_word >> 8) & 0xFFu);
    return v;
}

void PS1GPU::execute_gp0_command()
{
    u8 opcode = (m_gp0_cmd_words[0] >> 24) & 0xFFu;
    m_gp0_executed++;

    if (opcode == 0x02) {
        PS1GPU_Raster::draw_fill_rect(m_env, m_gp0_cmd_words[0], m_gp0_cmd_words[1], m_gp0_cmd_words[2]);
    } else if (opcode == 0x1F) {
        m_gpustat |= (1u << 24);
        if (m_irq) {
            m_irq->trigger(PS1::IRQ_GPU);
        }
    } else if (opcode >= 0x20 && opcode <= 0x3F) {
        execute_gp0_polygon(opcode);
    } else if (opcode >= 0x40 && opcode <= 0x5F) {
        execute_gp0_line(opcode);
    } else if (opcode >= 0x60 && opcode <= 0x7F) {
        execute_gp0_rect(opcode);
    } else if (opcode >= 0x80 && opcode <= 0x9F) {
        PS1GPU_Raster::copy_vram_to_vram(m_env, m_gp0_cmd_words[1], m_gp0_cmd_words[2], m_gp0_cmd_words[3]);
    } else if (opcode >= 0xA0 && opcode <= 0xBF) {
        u32 xy = m_gp0_cmd_words[1];
        u32 wh = m_gp0_cmd_words[2];
        m_xfer_x = xy & 0x3FFu;
        m_xfer_y = (xy >> 16) & 0x1FFu;
        m_xfer_w = ((wh & 0x3FFu) == 0) ? 1024u : (wh & 0x3FFu);
        m_xfer_h = (((wh >> 16) & 0x1FFu) == 0) ? 512u : ((wh >> 16) & 0x1FFu);
        m_xfer_cur_x = 0;
        m_xfer_cur_y = 0;
        m_xfer_words_left = (m_xfer_w * m_xfer_h + 1u) / 2u;
        if (m_xfer_words_left > 0) {
            m_gp0_mode = GP0Mode::CpuToVram;
        }
    } else if (opcode >= 0xC0 && opcode <= 0xDF) {
        u32 xy = m_gp0_cmd_words[1];
        u32 wh = m_gp0_cmd_words[2];
        m_xfer_x = xy & 0x3FFu;
        m_xfer_y = (xy >> 16) & 0x1FFu;
        m_xfer_w = ((wh & 0x3FFu) == 0) ? 1024u : (wh & 0x3FFu);
        m_xfer_h = (((wh >> 16) & 0x1FFu) == 0) ? 512u : ((wh >> 16) & 0x1FFu);
        m_xfer_cur_x = 0;
        m_xfer_cur_y = 0;
        m_xfer_words_left = (m_xfer_w * m_xfer_h + 1u) / 2u;
    } else if (opcode >= 0xE1 && opcode <= 0xE6) {
        execute_gp0_env(opcode, m_gp0_cmd_words[0]);
    }

    m_gp0_cmd_count = 0;
}

void PS1GPU::execute_gp0_polygon(u8 opcode)
{
    bool gouraud  = (opcode & 0x10u) != 0;
    bool quad     = (opcode & 0x08u) != 0;
    bool textured = (opcode & 0x04u) != 0;
    bool semi     = (opcode & 0x02u) != 0;
    bool raw_tex  = (opcode & 0x01u) != 0;
    u32 nv = quad ? 4u : 3u;

    PS1GPU_Raster::Vertex verts[4];
    u32 idx = 0;
    for (u32 i = 0; i < nv; i++) {
        u32 col = (i == 0 || !gouraud) ? m_gp0_cmd_words[0] : m_gp0_cmd_words[idx];
        if (i == 0 || gouraud) idx++;
        u32 xy = m_gp0_cmd_words[idx++];
        u32 uv = 0;
        if (textured) {
            uv = m_gp0_cmd_words[idx++];
            if (i == 0) m_env.clut = static_cast<u16>((uv >> 16) & 0xFFFFu);
            if (i == 1) {
                m_env.texpage = static_cast<u16>((uv >> 16) & 0x9FFu);
                m_gpustat = (m_gpustat & ~0x81FFu) |
                            (m_env.texpage & 0x1FFu) |
                            ((m_env.texpage & 0x800u) << 4);
            }
        }
        verts[i] = parse_vertex(col, xy, uv);
    }

    PS1GPU_Raster::draw_triangle(m_env, verts, textured, gouraud, raw_tex, semi);
    if (quad) {
        PS1GPU_Raster::Vertex tri2[3] = { verts[1], verts[2], verts[3] };
        PS1GPU_Raster::draw_triangle(m_env, tri2, textured, gouraud, raw_tex, semi);
    }
}

void PS1GPU::execute_gp0_line(u8 opcode)
{
    bool gouraud = (opcode & 0x10u) != 0;
    bool semi    = (opcode & 0x02u) != 0;
    PS1GPU_Raster::Vertex v0 = parse_vertex(m_gp0_cmd_words[0], m_gp0_cmd_words[1], 0);
    PS1GPU_Raster::Vertex v1 = gouraud
        ? parse_vertex(m_gp0_cmd_words[2], m_gp0_cmd_words[3], 0)
        : parse_vertex(m_gp0_cmd_words[0], m_gp0_cmd_words[2], 0);
    PS1GPU_Raster::draw_line(m_env, v0, v1, gouraud, semi);
}

void PS1GPU::execute_gp0_rect(u8 opcode)
{
    u32 size_mode = (opcode >> 3) & 3u;
    bool textured = (opcode & 0x04u) != 0;
    bool semi     = (opcode & 0x02u) != 0;
    bool raw_tex  = (opcode & 0x01u) != 0;

    u32 idx = 1;
    u32 xy = m_gp0_cmd_words[idx++];
    u32 uv = 0;
    if (textured) {
        uv = m_gp0_cmd_words[idx++];
        m_env.clut = static_cast<u16>((uv >> 16) & 0xFFFFu);
    }

    s32 w = 1, h = 1;
    if (size_mode == 0) {
        u32 wh = m_gp0_cmd_words[idx++];
        w = static_cast<s32>(wh & 0x3FFu);
        h = static_cast<s32>((wh >> 16) & 0x1FFu);
    } else if (size_mode == 2) {
        w = 8; h = 8;
    } else if (size_mode == 3) {
        w = 16; h = 16;
    }

    PS1GPU_Raster::Vertex tl = parse_vertex(m_gp0_cmd_words[0], xy, uv);
    PS1GPU_Raster::draw_rect(m_env, tl, w, h, textured, raw_tex, semi);
}

void PS1GPU::execute_gp0_env(u8 opcode, u32 word)
{
    switch (opcode) {
        case 0xE1:
            m_env.texpage = static_cast<u16>(word & 0x9FFu);
            m_env.tex_rect_flip_x = (word & (1u << 12)) != 0u;
            m_env.tex_rect_flip_y = (word & (1u << 13)) != 0u;
            m_gpustat = (m_gpustat & ~0x87FFu) | (word & 0x7FFu) | ((word & 0x800u) << 4);
            break;
        case 0xE2:
            m_env.tex_win_mask_x = static_cast<u8>(word & 0x1Fu);
            m_env.tex_win_mask_y = static_cast<u8>((word >> 5) & 0x1Fu);
            m_env.tex_win_off_x  = static_cast<u8>((word >> 10) & 0x1Fu);
            m_env.tex_win_off_y  = static_cast<u8>((word >> 15) & 0x1Fu);
            break;
        case 0xE3:
            m_env.clip_x1 = static_cast<s32>(word & 0x3FFu);
            m_env.clip_y1 = static_cast<s32>((word >> 10) & 0x1FFu);
            break;
        case 0xE4:
            m_env.clip_x2 = static_cast<s32>(word & 0x3FFu);
            m_env.clip_y2 = static_cast<s32>((word >> 10) & 0x1FFu);
            break;
        case 0xE5:
            m_env.off_x = sign_ext_11(word & 0x7FFu);
            m_env.off_y = sign_ext_11((word >> 11) & 0x7FFu);
            break;
        case 0xE6:
            m_env.mask_set   = (word & 1u) != 0;
            m_env.mask_check = (word & 2u) != 0;
            m_gpustat = (m_gpustat & ~(3u << 11)) | ((word & 3u) << 11);
            break;
        default:
            break;
    }
}

const u16* PS1GPU::get_display_buffer() const
{
    return &s_vram[m_display_start_y * VRAM_WIDTH + m_display_start_x];
}
