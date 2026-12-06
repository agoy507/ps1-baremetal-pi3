#pragma once

#include "../types.h"

namespace PS1GPU_Raster {

struct GPUEnv {
    u16* vram;
    u16 texpage;
    u16 clut;
    u8  tex_win_mask_x;
    u8  tex_win_mask_y;
    u8  tex_win_off_x;
    u8  tex_win_off_y;
    s32 clip_x1;
    s32 clip_y1;
    s32 clip_x2;
    s32 clip_y2;
    s32 off_x;
    s32 off_y;
    bool mask_set;
    bool mask_check;
    bool tex_rect_flip_x;
    bool tex_rect_flip_y;
};

struct Vertex {
    s32 x, y;
    u8 r, g, b;
    u8 u, v;
};

void draw_fill_rect(GPUEnv& env, u32 color24, u32 xy_word, u32 wh_word);
void copy_vram_to_vram(GPUEnv& env, u32 src_xy, u32 dst_xy, u32 wh);
void draw_triangle(GPUEnv& env, const Vertex v[3], bool textured, bool gouraud, bool raw_tex, bool semi_trans);
void draw_rect(GPUEnv& env, const Vertex& top_left, s32 w, s32 h, bool textured, bool raw_tex, bool semi_trans);
void draw_line(GPUEnv& env, const Vertex& v0, const Vertex& v1, bool gouraud, bool semi_trans);

} // namespace PS1GPU_Raster
