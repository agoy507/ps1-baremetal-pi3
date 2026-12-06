#pragma once

#include "../types.h"

namespace PS1 {

class PS1GTE {
public:
    PS1GTE();
    void reset();

    u32 read_data(u32 reg);
    void write_data(u32 reg, u32 val);

    u32 read_control(u32 reg);
    void write_control(u32 reg, u32 val);

    void execute_command(u32 cmd);

private:
    // Data registers
    s16 m_vxy[3][2];
    s16 m_vz[3];
    u32 m_rgbc;
    u16 m_otz;
    s16 m_ir[4];
    s16 m_sxy[4][2]; // 0,1,2 + mirror 3
    u16 m_sz[4];
    u32 m_rgb[3];
    u32 m_res1;
    s32 m_mac[4];
    s32 m_lzcs;
    s32 m_lzcr;

    // Control registers
    s16 m_rot_matrix[3][3];
    s32 m_trans_vector[3];
    s16 m_light_matrix[3][3];
    s32 m_bg_color[3];
    s16 m_color_matrix[3][3];
    s32 m_far_color[3];
    s32 m_ofx, m_ofy;
    u16 m_h;
    s16 m_dqa;
    s32 m_dqb;
    s16 m_zsf3;
    s16 m_zsf4;
    u32 m_flag;

    // Helpers
    s32 check_mac(int idx, s64 val);
    s64 check_mac0(s64 val);
    s16 sat_ir(int idx, s32 val, bool lm);
    u8  sat_color(int idx, s32 val);
    void push_sxy(s32 sx, s32 sy);
    void push_sz(s32 sz);
    void push_rgb(u8 r, u8 g, u8 b, u8 code);
    u32 divide_unr(u16 h, u16 sz3);
    void update_flag_msb();

    void cmd_rtps(int v_idx, bool sf, bool lm, bool set_mac0);
    void cmd_mvmva(u32 cmd);
    void cmd_nclip();
    void cmd_op(bool sf, bool lm);
    void cmd_dpcs(bool sf, bool lm, bool use_rgb0);
    void cmd_intpl(bool sf, bool lm);
    void cmd_ncs(int v_idx, bool sf, bool lm);
    void cmd_nccs(int v_idx, bool sf, bool lm);
    void cmd_ncds(int v_idx, bool sf, bool lm);
    void cmd_cc(bool sf, bool lm);
    void cmd_cdp(bool sf, bool lm);
    void cmd_sqr(bool sf, bool lm);
    void cmd_dcpl(bool sf, bool lm);
    void cmd_dpct(bool sf, bool lm);
    void cmd_avsz(bool four);
    void cmd_gpf(bool sf, bool lm, bool accumulate);
    void multiply_vec_matrix(const s16 matrix[3][3], const s32 tx[3], s16 vx, s16 vy, s16 vz, int shift, bool lm);
};

} // namespace PS1
