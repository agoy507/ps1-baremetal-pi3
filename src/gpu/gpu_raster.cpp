#include "gpu_raster.h"

namespace PS1GPU_Raster {

static inline u16 rgb888_to_bgr555(u8 r, u8 g, u8 b)
{
    return static_cast<u16>((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}

static inline u8 clamp5(s32 v)
{
    if (v < 0) return 0;
    if (v > 31) return 31;
    return static_cast<u8>(v);
}

static u16 blend_semi(u16 bg, u16 fg, u16 mode)
{
    s32 br = bg & 0x1F;
    s32 bg_c = (bg >> 5) & 0x1F;
    s32 bb = (bg >> 10) & 0x1F;

    s32 fr = fg & 0x1F;
    s32 fg_c = (fg >> 5) & 0x1F;
    s32 fb = (fg >> 10) & 0x1F;

    s32 r = 0, g = 0, b = 0;
    switch (mode & 3) {
        case 0: // 0.5*B + 0.5*F
            r = (br + fr) >> 1;
            g = (bg_c + fg_c) >> 1;
            b = (bb + fb) >> 1;
            break;
        case 1: // B + F
            r = br + fr;
            g = bg_c + fg_c;
            b = bb + fb;
            break;
        case 2: // B - F
            r = br - fr;
            g = bg_c - fg_c;
            b = bb - fb;
            break;
        case 3: // B + 0.25*F
            r = br + (fr >> 2);
            g = bg_c + (fg_c >> 2);
            b = bb + (fb >> 2);
            break;
    }

    return static_cast<u16>(clamp5(r) | (clamp5(g) << 5) | (clamp5(b) << 10) | (fg & 0x8000u));
}

static void write_pixel(GPUEnv& env, s32 x, s32 y, u16 color16, bool semi_trans, bool is_textured)
{
    if (x < env.clip_x1 || x > env.clip_x2 || y < env.clip_y1 || y > env.clip_y2) {
        return;
    }
    if (x < 0 || x >= 1024 || y < 0 || y >= 512) {
        return;
    }

    u32 idx = static_cast<u32>(y) * 1024u + static_cast<u32>(x);
    u16 dst = env.vram[idx];
    if (env.mask_check && (dst & 0x8000u)) {
        return;
    }

    if (semi_trans && (!is_textured || (color16 & 0x8000u))) {
        color16 = blend_semi(dst, color16, (env.texpage >> 5) & 3u);
    }

    if (env.mask_set) {
        color16 |= 0x8000u;
    }

    env.vram[idx] = color16;
}

static u16 sample_texture(const GPUEnv& env, s32 u_in, s32 v_in)
{
    u32 u = static_cast<u32>(u_in) & 0xFFu;
    u32 v = static_cast<u32>(v_in) & 0xFFu;

    u = (u & ~static_cast<u32>(env.tex_win_mask_x * 8u)) |
        (static_cast<u32>(env.tex_win_off_x & env.tex_win_mask_x) * 8u);
    v = (v & ~static_cast<u32>(env.tex_win_mask_y * 8u)) |
        (static_cast<u32>(env.tex_win_off_y & env.tex_win_mask_y) * 8u);

    u32 tx_base = static_cast<u32>(env.texpage & 0x0Fu) * 64u;
    u32 ty_base = static_cast<u32>((env.texpage >> 4) & 0x01u) * 256u;
    u32 depth   = (env.texpage >> 7) & 0x03u;

    u32 clut_x = static_cast<u32>(env.clut & 0x3Fu) * 16u;
    u32 clut_y = static_cast<u32>((env.clut >> 6) & 0x1FFu);

    if (depth == 0) {
        // 4-bit CLUT (4 pixels per 16-bit VRAM halfword)
        u32 vx = (tx_base + (u >> 2)) & 1023u;
        u32 vy = (ty_base + v) & 511u;
        u16 word = env.vram[vy * 1024u + vx];
        u32 index = (word >> ((u & 3u) * 4u)) & 0x0Fu;
        return env.vram[clut_y * 1024u + ((clut_x + index) & 1023u)];
    } else if (depth == 1) {
        // 8-bit CLUT (2 pixels per 16-bit VRAM halfword)
        u32 vx = (tx_base + (u >> 1)) & 1023u;
        u32 vy = (ty_base + v) & 511u;
        u16 word = env.vram[vy * 1024u + vx];
        u32 index = (word >> ((u & 1u) * 8u)) & 0xFFu;
        return env.vram[clut_y * 1024u + ((clut_x + index) & 1023u)];
    } else {
        // 15-bit direct color
        u32 vx = (tx_base + u) & 1023u;
        u32 vy = (ty_base + v) & 511u;
        return env.vram[vy * 1024u + vx];
    }
}

static u16 modulate_texel(u16 texel, u8 vr, u8 vg, u8 vb, bool raw_tex)
{
    if (raw_tex) {
        return texel;
    }
    s32 tr = texel & 0x1F;
    s32 tg = (texel >> 5) & 0x1F;
    s32 tb = (texel >> 10) & 0x1F;
    u16 r = clamp5((tr * vr) >> 7);
    u16 g = clamp5((tg * vg) >> 7);
    u16 b = clamp5((tb * vb) >> 7);
    return static_cast<u16>(r | (g << 5) | (b << 10) | (texel & 0x8000u));
}

void draw_fill_rect(GPUEnv& env, u32 color24, u32 xy_word, u32 wh_word)
{
    u16 color15 = rgb888_to_bgr555(
        static_cast<u8>(color24),
        static_cast<u8>(color24 >> 8),
        static_cast<u8>(color24 >> 16));

    u32 x = xy_word & 0x3F0u; // Rounded to multiple of 16
    u32 y = (xy_word >> 16) & 0x1FFu;
    u32 w = ((wh_word & 0x3FFu) + 0x0Fu) & ~0x0Fu;
    u32 h = (wh_word >> 16) & 0x1FFu;

    for (u32 cy = 0; cy < h; cy++) {
        u32 vy = (y + cy) & 511u;
        for (u32 cx = 0; cx < w; cx++) {
            u32 vx = (x + cx) & 1023u;
            env.vram[vy * 1024u + vx] = color15;
        }
    }
}

void copy_vram_to_vram(GPUEnv& env, u32 src_xy, u32 dst_xy, u32 wh)
{
    static u16 row_buf[1024];

    u32 sx = src_xy & 0x3FFu;
    u32 sy = (src_xy >> 16) & 0x1FFu;
    u32 dx = dst_xy & 0x3FFu;
    u32 dy = (dst_xy >> 16) & 0x1FFu;
    u32 w  = ((wh & 0x3FFu) == 0) ? 1024u : (wh & 0x3FFu);
    u32 h  = (((wh >> 16) & 0x1FFu) == 0) ? 512u : ((wh >> 16) & 0x1FFu);

    u32 dy_dist = (dy - sy) & 511u;
    bool reverse_y = (dy_dist > 0u && dy_dist < h);

    for (u32 step_y = 0; step_y < h; step_y++) {
        u32 cy = reverse_y ? (h - 1u - step_y) : step_y;
        u32 vsy = (sy + cy) & 511u;
        u32 vdy = (dy + cy) & 511u;

        for (u32 cx = 0; cx < w; cx++) {
            row_buf[cx] = env.vram[vsy * 1024u + ((sx + cx) & 1023u)];
        }
        for (u32 cx = 0; cx < w; cx++) {
            u16 px = row_buf[cx];
            u32 didx = vdy * 1024u + ((dx + cx) & 1023u);
            if (env.mask_check && (env.vram[didx] & 0x8000u)) continue;
            if (env.mask_set) px |= 0x8000u;
            env.vram[didx] = px;
        }
    }
}

static inline bool is_top_left(const Vertex& a, const Vertex& b)
{
    return (a.y > b.y) || (a.y == b.y && b.x > a.x);
}

static inline s32 edge_fn(const Vertex& a, const Vertex& b, s32 px, s32 py)
{
    return (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x);
}

static inline s32 min3(s32 a, s32 b, s32 c)
{
    s32 m = (a < b) ? a : b;
    return (m < c) ? m : c;
}

static inline s32 max3(s32 a, s32 b, s32 c)
{
    s32 m = (a > b) ? a : b;
    return (m > c) ? m : c;
}

static inline s32 abs_s32(s32 v) { return (v < 0) ? -v : v; }

void draw_triangle(GPUEnv& env, const Vertex v[3], bool textured, bool gouraud, bool raw_tex, bool semi_trans)
{
    // PS1 hardware ignores primitives larger than 1023x511
    if (abs_s32(v[0].x - v[1].x) > 1023 || abs_s32(v[1].x - v[2].x) > 1023 || abs_s32(v[0].x - v[2].x) > 1023) return;
    if (abs_s32(v[0].y - v[1].y) > 511  || abs_s32(v[1].y - v[2].y) > 511  || abs_s32(v[0].y - v[2].y) > 511)  return;

    s32 area = edge_fn(v[0], v[1], v[2].x, v[2].y);
    if (area == 0) return;

    Vertex tri[3] = { v[0], v[1], v[2] };
    if (area < 0) {
        tri[1] = v[2];
        tri[2] = v[1];
        area = -area;
    }

    s32 min_x = min3(tri[0].x, tri[1].x, tri[2].x);
    s32 max_x = max3(tri[0].x, tri[1].x, tri[2].x);
    s32 min_y = min3(tri[0].y, tri[1].y, tri[2].y);
    s32 max_y = max3(tri[0].y, tri[1].y, tri[2].y);

    if (min_x < env.clip_x1) min_x = env.clip_x1;
    if (min_y < env.clip_y1) min_y = env.clip_y1;
    if (max_x > env.clip_x2) max_x = env.clip_x2;
    if (max_y > env.clip_y2) max_y = env.clip_y2;

    u16 flat_color = rgb888_to_bgr555(tri[0].r, tri[0].g, tri[0].b);
    s32 bias0 = is_top_left(tri[1], tri[2]) ? 0 : -1;
    s32 bias1 = is_top_left(tri[2], tri[0]) ? 0 : -1;
    s32 bias2 = is_top_left(tri[0], tri[1]) ? 0 : -1;

    for (s32 y = min_y; y <= max_y; y++) {
        for (s32 x = min_x; x <= max_x; x++) {
            s32 w0 = edge_fn(tri[1], tri[2], x, y);
            s32 w1 = edge_fn(tri[2], tri[0], x, y);
            s32 w2 = edge_fn(tri[0], tri[1], x, y);
            if (w0 + bias0 < 0 || w1 + bias1 < 0 || w2 + bias2 < 0) continue;

            u8 vr = tri[0].r, vg = tri[0].g, vb = tri[0].b;
            if (gouraud) {
                vr = static_cast<u8>((w0 * tri[0].r + w1 * tri[1].r + w2 * tri[2].r) / area);
                vg = static_cast<u8>((w0 * tri[0].g + w1 * tri[1].g + w2 * tri[2].g) / area);
                vb = static_cast<u8>((w0 * tri[0].b + w1 * tri[1].b + w2 * tri[2].b) / area);
            }

            if (textured) {
                s32 tu = (w0 * tri[0].u + w1 * tri[1].u + w2 * tri[2].u) / area;
                s32 tv = (w0 * tri[0].v + w1 * tri[1].v + w2 * tri[2].v) / area;
                u16 texel = sample_texture(env, tu, tv);
                if (texel == 0x0000u) continue;
                u16 col = modulate_texel(texel, vr, vg, vb, raw_tex);
                write_pixel(env, x, y, col, semi_trans, true);
            } else {
                u16 col = gouraud ? rgb888_to_bgr555(vr, vg, vb) : flat_color;
                write_pixel(env, x, y, col, semi_trans, false);
            }
        }
    }
}

void draw_rect(GPUEnv& env, const Vertex& tl, s32 w, s32 h, bool textured, bool raw_tex, bool semi_trans)
{
    if (w <= 0 || h <= 0 || w > 1023 || h > 511) return;

    s32 x0 = tl.x;
    s32 y0 = tl.y;
    s32 x1 = x0 + w - 1;
    s32 y1 = y0 + h - 1;

    s32 cx0 = (x0 < env.clip_x1) ? env.clip_x1 : x0;
    s32 cy0 = (y0 < env.clip_y1) ? env.clip_y1 : y0;
    s32 cx1 = (x1 > env.clip_x2) ? env.clip_x2 : x1;
    s32 cy1 = (y1 > env.clip_y2) ? env.clip_y2 : y1;

    u16 flat_color = rgb888_to_bgr555(tl.r, tl.g, tl.b);

    for (s32 y = cy0; y <= cy1; y++) {
        s32 ry = y - y0;
        s32 tv = env.tex_rect_flip_y ? (tl.v - ry) : (tl.v + ry);
        for (s32 x = cx0; x <= cx1; x++) {
            if (textured) {
                s32 rx = x - x0;
                s32 tu = env.tex_rect_flip_x ? (tl.u - rx) : (tl.u + rx);
                u16 texel = sample_texture(env, tu, tv);
                if (texel == 0x0000u) continue;
                u16 col = modulate_texel(texel, tl.r, tl.g, tl.b, raw_tex);
                write_pixel(env, x, y, col, semi_trans, true);
            } else {
                write_pixel(env, x, y, flat_color, semi_trans, false);
            }
        }
    }
}

void draw_line(GPUEnv& env, const Vertex& v0, const Vertex& v1, bool gouraud, bool semi_trans)
{
    s32 dx = abs_s32(v1.x - v0.x);
    s32 dy = abs_s32(v1.y - v0.y);
    if (dx > 1023 || dy > 511) return;

    s32 sx = (v0.x < v1.x) ? 1 : -1;
    s32 sy = (v0.y < v1.y) ? 1 : -1;
    s32 err = dx - dy;
    s32 steps = (dx > dy) ? dx : dy;
    s32 x = v0.x, y = v0.y;

    for (s32 i = 0; i <= steps; i++) {
        u16 col;
        if (gouraud && steps > 0) {
            u8 r = static_cast<u8>(v0.r + ((static_cast<s32>(v1.r) - v0.r) * i) / steps);
            u8 g = static_cast<u8>(v0.g + ((static_cast<s32>(v1.g) - v0.g) * i) / steps);
            u8 b = static_cast<u8>(v0.b + ((static_cast<s32>(v1.b) - v0.b) * i) / steps);
            col = rgb888_to_bgr555(r, g, b);
        } else {
            col = rgb888_to_bgr555(v0.r, v0.g, v0.b);
        }
        write_pixel(env, x, y, col, semi_trans, false);

        if (x == v1.x && y == v1.y) break;
        s32 e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x += sx; }
        if (e2 < dx)  { err += dx; y += sy; }
    }
}

} // namespace PS1GPU_Raster
