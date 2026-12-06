#include "ps1_gte.h"

namespace PS1 {

static const u8 k_unr_table[257] = {
    0xFF, 0xFD, 0xFB, 0xF9, 0xF7, 0xF5, 0xF3, 0xF1, 0xEF, 0xEE, 0xEC, 0xEA, 0xE8, 0xE6, 0xE4, 0xE3,
    0xE1, 0xDF, 0xDD, 0xDC, 0xDA, 0xD8, 0xD6, 0xD5, 0xD3, 0xD1, 0xD0, 0xCE, 0xCD, 0xCB, 0xC9, 0xC8,
    0xC6, 0xC5, 0xC3, 0xC1, 0xC0, 0xBE, 0xBD, 0xBB, 0xBA, 0xB8, 0xB7, 0xB5, 0xB4, 0xB2, 0xB1, 0xB0,
    0xAE, 0xAD, 0xAB, 0xAA, 0xA9, 0xA7, 0xA6, 0xA4, 0xA3, 0xA2, 0xA0, 0x9F, 0x9E, 0x9C, 0x9B, 0x9A,
    0x99, 0x97, 0x96, 0x95, 0x94, 0x92, 0x91, 0x90, 0x8F, 0x8D, 0x8C, 0x8B, 0x8A, 0x89, 0x87, 0x86,
    0x85, 0x84, 0x83, 0x82, 0x81, 0x7F, 0x7E, 0x7D, 0x7C, 0x7B, 0x7A, 0x79, 0x78, 0x77, 0x75, 0x74,
    0x73, 0x72, 0x71, 0x70, 0x6F, 0x6E, 0x6D, 0x6C, 0x6B, 0x6A, 0x69, 0x68, 0x67, 0x66, 0x65, 0x64,
    0x63, 0x62, 0x61, 0x60, 0x5F, 0x5E, 0x5D, 0x5D, 0x5C, 0x5B, 0x5A, 0x59, 0x58, 0x57, 0x56, 0x55,
    0x54, 0x53, 0x53, 0x52, 0x51, 0x50, 0x4F, 0x4E, 0x4D, 0x4D, 0x4C, 0x4B, 0x4A, 0x49, 0x48, 0x48,
    0x47, 0x46, 0x45, 0x44, 0x43, 0x43, 0x42, 0x41, 0x40, 0x3F, 0x3F, 0x3E, 0x3D, 0x3C, 0x3C, 0x3B,
    0x3A, 0x39, 0x39, 0x38, 0x37, 0x36, 0x36, 0x35, 0x34, 0x33, 0x33, 0x32, 0x31, 0x31, 0x30, 0x2F,
    0x2E, 0x2E, 0x2D, 0x2C, 0x2C, 0x2B, 0x2A, 0x2A, 0x29, 0x28, 0x28, 0x27, 0x26, 0x26, 0x25, 0x24,
    0x24, 0x23, 0x22, 0x22, 0x21, 0x20, 0x20, 0x1F, 0x1E, 0x1E, 0x1D, 0x1D, 0x1C, 0x1B, 0x1B, 0x1A,
    0x19, 0x19, 0x18, 0x18, 0x17, 0x16, 0x16, 0x15, 0x15, 0x14, 0x14, 0x13, 0x12, 0x12, 0x11, 0x11,
    0x10, 0x0F, 0x0F, 0x0E, 0x0E, 0x0D, 0x0D, 0x0C, 0x0C, 0x0B, 0x0A, 0x0A, 0x09, 0x09, 0x08, 0x08,
    0x07, 0x07, 0x06, 0x06, 0x05, 0x05, 0x04, 0x04, 0x03, 0x03, 0x02, 0x02, 0x01, 0x01, 0x00, 0x00,
    0x00
};

static inline u32 pack_pair(s16 lo, s16 hi) {
    return (static_cast<u32>(static_cast<u16>(hi)) << 16) | static_cast<u16>(lo);
}

static inline void unpack_pair(u32 val, s16& lo, s16& hi) {
    lo = static_cast<s16>(val & 0xFFFF);
    hi = static_cast<s16>((val >> 16) & 0xFFFF);
}

PS1GTE::PS1GTE() {
    reset();
}

void PS1GTE::reset() {
    for (int i = 0; i < 3; i++) {
        m_vxy[i][0] = 0; m_vxy[i][1] = 0;
        m_vz[i] = 0;
        m_rgb[i] = 0;
        m_trans_vector[i] = 0;
        m_bg_color[i] = 0;
        m_far_color[i] = 0;
        for (int j = 0; j < 3; j++) {
            m_rot_matrix[i][j] = (i == j) ? 0x1000 : 0;
            m_light_matrix[i][j] = 0;
            m_color_matrix[i][j] = 0;
        }
    }
    for (int i = 0; i < 4; i++) {
        m_ir[i] = 0;
        m_sxy[i][0] = 0; m_sxy[i][1] = 0;
        m_sz[i] = 0;
        m_mac[i] = 0;
    }
    m_rgbc = 0;
    m_otz = 0;
    m_res1 = 0;
    m_lzcs = 0;
    m_lzcr = 32;
    m_ofx = 0;
    m_ofy = 0;
    m_h = 0;
    m_dqa = 0;
    m_dqb = 0;
    m_zsf3 = 0;
    m_zsf4 = 0;
    m_flag = 0;
}

u32 PS1GTE::read_data(u32 reg) {
    reg &= 31;
    switch (reg) {
        case 0: case 2: case 4:
            return pack_pair(m_vxy[reg >> 1][0], m_vxy[reg >> 1][1]);
        case 1: case 3: case 5:
            return static_cast<u32>(static_cast<s32>(m_vz[reg >> 1]));
        case 6:  return m_rgbc;
        case 7:  return static_cast<u32>(m_otz);
        case 8: case 9: case 10: case 11:
            return static_cast<u32>(static_cast<s32>(m_ir[reg - 8]));
        case 12: case 13: case 14:
            return pack_pair(m_sxy[reg - 12][0], m_sxy[reg - 12][1]);
        case 15:
            return pack_pair(m_sxy[2][0], m_sxy[2][1]);
        case 16: case 17: case 18: case 19:
            return static_cast<u32>(m_sz[reg - 16]);
        case 20: case 21: case 22:
            return m_rgb[reg - 20];
        case 23: return m_res1;
        case 24: case 25: case 26: case 27:
            return static_cast<u32>(m_mac[reg - 24]);
        case 28: case 29: {
            auto clamp5 = [](s16 v) -> u32 {
                s32 s = v >> 7;
                if (s < 0) s = 0;
                if (s > 31) s = 31;
                return static_cast<u32>(s);
            };
            return clamp5(m_ir[1]) | (clamp5(m_ir[2]) << 5) | (clamp5(m_ir[3]) << 10);
        }
        case 30: return static_cast<u32>(m_lzcs);
        case 31: return static_cast<u32>(m_lzcr);
        default: return 0;
    }
}

void PS1GTE::write_data(u32 reg, u32 val) {
    reg &= 31;
    switch (reg) {
        case 0: case 2: case 4:
            unpack_pair(val, m_vxy[reg >> 1][0], m_vxy[reg >> 1][1]);
            break;
        case 1: case 3: case 5:
            m_vz[reg >> 1] = static_cast<s16>(val);
            break;
        case 6:  m_rgbc = val; break;
        case 7:  m_otz = static_cast<u16>(val); break;
        case 8: case 9: case 10: case 11:
            m_ir[reg - 8] = static_cast<s16>(val);
            break;
        case 12: case 13: case 14:
            unpack_pair(val, m_sxy[reg - 12][0], m_sxy[reg - 12][1]);
            break;
        case 15:
            push_sxy(static_cast<s16>(val & 0xFFFF), static_cast<s16>((val >> 16) & 0xFFFF));
            break;
        case 16: case 17: case 18: case 19:
            m_sz[reg - 16] = static_cast<u16>(val);
            break;
        case 20: case 21: case 22:
            m_rgb[reg - 20] = val;
            break;
        case 23: m_res1 = val; break;
        case 24: case 25: case 26: case 27:
            m_mac[reg - 24] = static_cast<s32>(val);
            break;
        case 28:
            m_ir[1] = static_cast<s16>((val & 0x1F) << 7);
            m_ir[2] = static_cast<s16>(((val >> 5) & 0x1F) << 7);
            m_ir[3] = static_cast<s16>(((val >> 10) & 0x1F) << 7);
            break;
        case 30: {
            m_lzcs = static_cast<s32>(val);
            u32 target = (m_lzcs < 0) ? ~val : val;
            s32 count = 0;
            for (int b = 31; b >= 0; b--) {
                if ((target >> b) & 1) break;
                count++;
            }
            m_lzcr = count;
            break;
        }
        default:
            break;
    }
}

static u32 read_matrix_reg(const s16 m[3][3], u32 idx) {
    switch (idx) {
        case 0: return pack_pair(m[0][0], m[0][1]);
        case 1: return pack_pair(m[0][2], m[1][0]);
        case 2: return pack_pair(m[1][1], m[1][2]);
        case 3: return pack_pair(m[2][0], m[2][1]);
        case 4: return static_cast<u32>(static_cast<s32>(m[2][2]));
        default: return 0;
    }
}

static void write_matrix_reg(s16 m[3][3], u32 idx, u32 val) {
    switch (idx) {
        case 0: unpack_pair(val, m[0][0], m[0][1]); break;
        case 1: unpack_pair(val, m[0][2], m[1][0]); break;
        case 2: unpack_pair(val, m[1][1], m[1][2]); break;
        case 3: unpack_pair(val, m[2][0], m[2][1]); break;
        case 4: m[2][2] = static_cast<s16>(val); break;
        default: break;
    }
}

u32 PS1GTE::read_control(u32 reg) {
    reg &= 31;
    if (reg <= 4)  return read_matrix_reg(m_rot_matrix, reg);
    if (reg <= 7)  return static_cast<u32>(m_trans_vector[reg - 5]);
    if (reg <= 12) return read_matrix_reg(m_light_matrix, reg - 8);
    if (reg <= 15) return static_cast<u32>(m_bg_color[reg - 13]);
    if (reg <= 20) return read_matrix_reg(m_color_matrix, reg - 16);
    if (reg <= 23) return static_cast<u32>(m_far_color[reg - 21]);
    switch (reg) {
        case 24: return static_cast<u32>(m_ofx);
        case 25: return static_cast<u32>(m_ofy);
        case 26: return static_cast<u32>(static_cast<s32>(static_cast<s16>(m_h)));
        case 27: return static_cast<u32>(static_cast<s32>(m_dqa));
        case 28: return static_cast<u32>(m_dqb);
        case 29: return static_cast<u32>(static_cast<s32>(m_zsf3));
        case 30: return static_cast<u32>(static_cast<s32>(m_zsf4));
        case 31: return m_flag;
        default: return 0;
    }
}

void PS1GTE::write_control(u32 reg, u32 val) {
    reg &= 31;
    if (reg <= 4)       write_matrix_reg(m_rot_matrix, reg, val);
    else if (reg <= 7)  m_trans_vector[reg - 5] = static_cast<s32>(val);
    else if (reg <= 12) write_matrix_reg(m_light_matrix, reg - 8, val);
    else if (reg <= 15) m_bg_color[reg - 13] = static_cast<s32>(val);
    else if (reg <= 20) write_matrix_reg(m_color_matrix, reg - 16, val);
    else if (reg <= 23) m_far_color[reg - 21] = static_cast<s32>(val);
    else if (reg == 24) m_ofx = static_cast<s32>(val);
    else if (reg == 25) m_ofy = static_cast<s32>(val);
    else if (reg == 26) m_h = static_cast<u16>(val);
    else if (reg == 27) m_dqa = static_cast<s16>(val);
    else if (reg == 28) m_dqb = static_cast<s32>(val);
    else if (reg == 29) m_zsf3 = static_cast<s16>(val);
    else if (reg == 30) m_zsf4 = static_cast<s16>(val);
    else if (reg == 31) {
        m_flag = val & 0x7FFFF000u;
        update_flag_msb();
    }
}

void PS1GTE::update_flag_msb() {
    if (m_flag & 0x7F87E000u) m_flag |= (1u << 31);
    else                      m_flag &= ~(1u << 31);
}

s32 PS1GTE::check_mac(int idx, s64 val) {
    // Sign-check bits 43..63 overflow in 44-bit MAC1..3
    if (val > 0x7FFFFFFFFFFLL)      m_flag |= (1u << (31 - idx));
    else if (val < -0x80000000000LL) m_flag |= (1u << (28 - idx));
    return static_cast<s32>(val);
}

s64 PS1GTE::check_mac0(s64 val) {
    if (val > 0x7FFFFFFFLL)       m_flag |= (1u << 16);
    else if (val < -0x80000000LL) m_flag |= (1u << 15);
    return val;
}

s16 PS1GTE::sat_ir(int idx, s32 val, bool lm) {
    s32 min_v = lm ? 0 : -0x8000;
    s32 max_v = 0x7FFF;
    if (val < min_v) {
        if (idx >= 1 && idx <= 3) m_flag |= (1u << (25 - idx));
        else if (idx == 0)        m_flag |= (1u << 12);
        return static_cast<s16>(min_v);
    }
    if (val > max_v) {
        if (idx >= 1 && idx <= 3) m_flag |= (1u << (25 - idx));
        else if (idx == 0)        m_flag |= (1u << 12);
        return static_cast<s16>(max_v);
    }
    return static_cast<s16>(val);
}

u8 PS1GTE::sat_color(int idx, s32 val) {
    if (val < 0)   { m_flag |= (1u << (21 - idx)); return 0; }
    if (val > 255) { m_flag |= (1u << (21 - idx)); return 255; }
    return static_cast<u8>(val);
}

void PS1GTE::push_sxy(s32 sx, s32 sy) {
    if (sx < -0x400) { m_flag |= (1u << 14); sx = -0x400; }
    if (sx >  0x3FF) { m_flag |= (1u << 14); sx =  0x3FF; }
    if (sy < -0x400) { m_flag |= (1u << 13); sy = -0x400; }
    if (sy >  0x3FF) { m_flag |= (1u << 13); sy =  0x3FF; }
    m_sxy[0][0] = m_sxy[1][0]; m_sxy[0][1] = m_sxy[1][1];
    m_sxy[1][0] = m_sxy[2][0]; m_sxy[1][1] = m_sxy[2][1];
    m_sxy[2][0] = static_cast<s16>(sx);
    m_sxy[2][1] = static_cast<s16>(sy);
}

void PS1GTE::push_sz(s32 sz) {
    if (sz < 0)      { m_flag |= (1u << 18); sz = 0; }
    if (sz > 0xFFFF) { m_flag |= (1u << 18); sz = 0xFFFF; }
    m_sz[0] = m_sz[1];
    m_sz[1] = m_sz[2];
    m_sz[2] = m_sz[3];
    m_sz[3] = static_cast<u16>(sz);
}

void PS1GTE::push_rgb(u8 r, u8 g, u8 b, u8 code) {
    m_rgb[0] = m_rgb[1];
    m_rgb[1] = m_rgb[2];
    m_rgb[2] = static_cast<u32>(r) | (static_cast<u32>(g) << 8) |
               (static_cast<u32>(b) << 16) | (static_cast<u32>(code) << 24);
}

u32 PS1GTE::divide_unr(u16 h, u16 sz3) {
    if (h >= static_cast<u32>(sz3) * 2u) {
        m_flag |= (1u << 17);
        return 0x1FFFFu;
    }
    u32 z = 0;
    u16 tmp = sz3;
    while ((tmp & 0x8000u) == 0 && z < 16) {
        tmp <<= 1;
        z++;
    }
    u32 n = static_cast<u32>(h) << z;
    u32 d = static_cast<u32>(sz3) << z;
    u32 u = k_unr_table[(d - 0x7FC0u) >> 7] + 0x101u;
    d = (0x2000080u - (d * u)) >> 8;
    d = (0x0000080u + (d * u)) >> 8;
    u64 res64 = (static_cast<u64>(n) * d + 0x8000ull) >> 16;
    u32 res = (res64 > 0x1FFFFu) ? 0x1FFFFu : static_cast<u32>(res64);
    return res;
}

void PS1GTE::multiply_vec_matrix(const s16 matrix[3][3], const s32 tx[3], s16 vx, s16 vy, s16 vz, int shift, bool lm) {
    for (int row = 0; row < 3; row++) {
        s64 acc = (static_cast<s64>(tx[row]) << 12) +
                  static_cast<s64>(matrix[row][0]) * vx +
                  static_cast<s64>(matrix[row][1]) * vy +
                  static_cast<s64>(matrix[row][2]) * vz;
        check_mac(row + 1, acc);
        m_mac[row + 1] = static_cast<s32>(acc >> shift);
        m_ir[row + 1] = sat_ir(row + 1, m_mac[row + 1], lm);
    }
}

void PS1GTE::cmd_rtps(int v_idx, bool sf, bool lm, bool set_mac0) {
    int shift = sf ? 12 : 0;
    s16 vx = m_vxy[v_idx][0], vy = m_vxy[v_idx][1], vz = m_vz[v_idx];
    s64 mac3 = 0;
    for (int row = 0; row < 3; row++) {
        s64 acc = (static_cast<s64>(m_trans_vector[row]) << 12) +
                  static_cast<s64>(m_rot_matrix[row][0]) * vx +
                  static_cast<s64>(m_rot_matrix[row][1]) * vy +
                  static_cast<s64>(m_rot_matrix[row][2]) * vz;
        check_mac(row + 1, acc);
        m_mac[row + 1] = static_cast<s32>(acc >> shift);
        if (row < 2) m_ir[row + 1] = sat_ir(row + 1, m_mac[row + 1], lm);
        else         mac3 = acc;
    }
    // IR3 checks unshifted mac3 >> 12, saturated with lm only on result
    sat_ir(3, static_cast<s32>(mac3 >> 12), false);
    m_ir[3] = sat_ir(3, m_mac[3], lm);
    push_sz(static_cast<s32>(mac3 >> 12));

    u32 div = divide_unr(m_h, m_sz[3]);
    s64 sx = check_mac0(static_cast<s64>(m_ir[1]) * div + m_ofx) >> 16;
    s64 sy = check_mac0(static_cast<s64>(m_ir[2]) * div + m_ofy) >> 16;
    push_sxy(static_cast<s32>(sx), static_cast<s32>(sy));

    if (set_mac0) {
        s64 p = static_cast<s64>(m_dqa) * div + m_dqb;
        m_mac[0] = static_cast<s32>(check_mac0(p));
        s32 ir0 = static_cast<s32>(p >> 12);
        if (ir0 < 0)      { m_flag |= (1u << 12); ir0 = 0; }
        if (ir0 > 0x1000) { m_flag |= (1u << 12); ir0 = 0x1000; }
        m_ir[0] = static_cast<s16>(ir0);
    }
}

void PS1GTE::cmd_mvmva(u32 cmd) {
    int shift = (cmd & (1u << 19)) ? 12 : 0;
    bool lm = (cmd & (1u << 10)) != 0;
    u32 mx = (cmd >> 17) & 3;
    u32 vx_sel = (cmd >> 15) & 3;
    u32 tx_sel = (cmd >> 13) & 3;

    const s16 (*mat)[3] = (mx == 0) ? m_rot_matrix :
                          (mx == 1) ? m_light_matrix :
                          (mx == 2) ? m_color_matrix : nullptr;
    const s32 zero_tx[3] = {0, 0, 0};
    const s32* tx = (tx_sel == 0) ? m_trans_vector :
                    (tx_sel == 1) ? m_bg_color :
                    (tx_sel == 2) ? m_far_color : zero_tx;

    s16 vx = 0, vy = 0, vz = 0;
    if (vx_sel < 3) {
        vx = m_vxy[vx_sel][0]; vy = m_vxy[vx_sel][1]; vz = m_vz[vx_sel];
    } else {
        vx = m_ir[1]; vy = m_ir[2]; vz = m_ir[3];
    }

    if (mat) {
        multiply_vec_matrix(mat, tx, vx, vy, vz, shift, lm);
    } else {
        for (int row = 0; row < 3; row++) {
            s64 acc = (static_cast<s64>(tx[row]) << 12);
            check_mac(row + 1, acc);
            m_mac[row + 1] = static_cast<s32>(acc >> shift);
            m_ir[row + 1] = sat_ir(row + 1, m_mac[row + 1], lm);
        }
    }
}

void PS1GTE::cmd_nclip() {
    s64 cross = static_cast<s64>(m_sxy[0][0]) * (m_sxy[1][1] - m_sxy[2][1]) +
                static_cast<s64>(m_sxy[1][0]) * (m_sxy[2][1] - m_sxy[0][1]) +
                static_cast<s64>(m_sxy[2][0]) * (m_sxy[0][1] - m_sxy[1][1]);
    m_mac[0] = static_cast<s32>(check_mac0(cross));
}

void PS1GTE::cmd_op(bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    s64 m1 = static_cast<s64>(m_rot_matrix[1][1]) * m_ir[3] - static_cast<s64>(m_rot_matrix[2][2]) * m_ir[2];
    s64 m2 = static_cast<s64>(m_rot_matrix[2][2]) * m_ir[1] - static_cast<s64>(m_rot_matrix[0][0]) * m_ir[3];
    s64 m3 = static_cast<s64>(m_rot_matrix[0][0]) * m_ir[2] - static_cast<s64>(m_rot_matrix[1][1]) * m_ir[1];
    check_mac(1, m1); check_mac(2, m2); check_mac(3, m3);
    m_mac[1] = static_cast<s32>(m1 >> shift); m_mac[2] = static_cast<s32>(m2 >> shift); m_mac[3] = static_cast<s32>(m3 >> shift);
    m_ir[1] = sat_ir(1, m_mac[1], lm); m_ir[2] = sat_ir(2, m_mac[2], lm); m_ir[3] = sat_ir(3, m_mac[3], lm);
}

void PS1GTE::cmd_dpcs(bool sf, bool lm, bool use_rgb0) {
    int shift = sf ? 12 : 0;
    u32 src = use_rgb0 ? m_rgb[0] : m_rgbc;
    u8 c[3] = { static_cast<u8>(src), static_cast<u8>(src >> 8), static_cast<u8>(src >> 16) };
    for (int i = 0; i < 3; i++) {
        s64 col = static_cast<s64>(c[i]) << 4;
        s64 fc_diff = check_mac(i + 1, (static_cast<s64>(m_far_color[i]) << 12) - (col << 12));
        s32 ir_tmp = sat_ir(i + 1, static_cast<s32>(fc_diff >> 12), false);
        s64 acc = (col << 12) + static_cast<s64>(m_ir[0]) * ir_tmp;
        check_mac(i + 1, acc);
        m_mac[i + 1] = static_cast<s32>(acc >> shift);
        m_ir[i + 1] = sat_ir(i + 1, m_mac[i + 1], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_intpl(bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    for (int i = 0; i < 3; i++) {
        s64 ir_v = m_ir[i + 1];
        s64 fc_diff = check_mac(i + 1, (static_cast<s64>(m_far_color[i]) << 12) - (ir_v << 12));
        s32 tmp = sat_ir(i + 1, static_cast<s32>(fc_diff >> 12), false);
        s64 acc = (ir_v << 12) + static_cast<s64>(m_ir[0]) * tmp;
        check_mac(i + 1, acc);
        m_mac[i + 1] = static_cast<s32>(acc >> shift);
        m_ir[i + 1] = sat_ir(i + 1, m_mac[i + 1], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_ncs(int v_idx, bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    const s32 zero_tx[3] = {0, 0, 0};
    multiply_vec_matrix(m_light_matrix, zero_tx, m_vxy[v_idx][0], m_vxy[v_idx][1], m_vz[v_idx], shift, true);
    multiply_vec_matrix(m_color_matrix, m_bg_color, m_ir[1], m_ir[2], m_ir[3], shift, lm);
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_nccs(int v_idx, bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    const s32 zero_tx[3] = {0, 0, 0};
    multiply_vec_matrix(m_light_matrix, zero_tx, m_vxy[v_idx][0], m_vxy[v_idx][1], m_vz[v_idx], shift, true);
    multiply_vec_matrix(m_color_matrix, m_bg_color, m_ir[1], m_ir[2], m_ir[3], shift, true);
    for (int i = 0; i < 3; i++) {
        u8 c = static_cast<u8>((m_rgbc >> (i * 8)) & 0xFF);
        s64 acc = (static_cast<s64>(c) * m_ir[i + 1]) << 4;
        check_mac(i + 1, acc);
        m_mac[i + 1] = static_cast<s32>(acc >> shift);
        m_ir[i + 1] = sat_ir(i + 1, m_mac[i + 1], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_ncds(int v_idx, bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    const s32 zero_tx[3] = {0, 0, 0};
    multiply_vec_matrix(m_light_matrix, zero_tx, m_vxy[v_idx][0], m_vxy[v_idx][1], m_vz[v_idx], shift, true);
    multiply_vec_matrix(m_color_matrix, m_bg_color, m_ir[1], m_ir[2], m_ir[3], shift, true);
    for (int i = 0; i < 3; i++) {
        u8 c = static_cast<u8>((m_rgbc >> (i * 8)) & 0xFF);
        s64 r_ir = static_cast<s64>(c) << 4;
        s64 base = (r_ir * m_ir[i + 1]);
        s64 fc_diff = check_mac(i + 1, (static_cast<s64>(m_far_color[i]) << 12) - base);
        s32 tmp = sat_ir(i + 1, static_cast<s32>(fc_diff >> 12), false);
        s64 acc = base + static_cast<s64>(m_ir[0]) * tmp;
        check_mac(i + 1, acc);
        m_mac[i + 1] = static_cast<s32>(acc >> shift);
        m_ir[i + 1] = sat_ir(i + 1, m_mac[i + 1], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_cc(bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    multiply_vec_matrix(m_color_matrix, m_bg_color, m_ir[1], m_ir[2], m_ir[3], shift, true);
    for (int i = 0; i < 3; i++) {
        u8 c = static_cast<u8>((m_rgbc >> (i * 8)) & 0xFF);
        s64 acc = (static_cast<s64>(c) * m_ir[i + 1]) << 4;
        check_mac(i + 1, acc);
        m_mac[i + 1] = static_cast<s32>(acc >> shift);
        m_ir[i + 1] = sat_ir(i + 1, m_mac[i + 1], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_cdp(bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    multiply_vec_matrix(m_color_matrix, m_bg_color, m_ir[1], m_ir[2], m_ir[3], shift, true);
    for (int i = 0; i < 3; i++) {
        u8 c = static_cast<u8>((m_rgbc >> (i * 8)) & 0xFF);
        s64 base = (static_cast<s64>(c) << 4) * m_ir[i + 1];
        s64 fc_diff = check_mac(i + 1, (static_cast<s64>(m_far_color[i]) << 12) - base);
        s32 tmp = sat_ir(i + 1, static_cast<s32>(fc_diff >> 12), false);
        s64 acc = base + static_cast<s64>(m_ir[0]) * tmp;
        check_mac(i + 1, acc);
        m_mac[i + 1] = static_cast<s32>(acc >> shift);
        m_ir[i + 1] = sat_ir(i + 1, m_mac[i + 1], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_sqr(bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    for (int i = 1; i <= 3; i++) {
        s64 acc = static_cast<s64>(m_ir[i]) * m_ir[i];
        check_mac(i, acc);
        m_mac[i] = static_cast<s32>(acc >> shift);
        m_ir[i] = sat_ir(i, m_mac[i], lm);
    }
}

void PS1GTE::cmd_dcpl(bool sf, bool lm) {
    int shift = sf ? 12 : 0;
    for (int i = 0; i < 3; i++) {
        u8 c = static_cast<u8>((m_rgbc >> (i * 8)) & 0xFF);
        s64 base = (static_cast<s64>(c) << 4) * m_ir[i + 1];
        s64 fc_diff = check_mac(i + 1, (static_cast<s64>(m_far_color[i]) << 12) - base);
        s32 tmp = sat_ir(i + 1, static_cast<s32>(fc_diff >> 12), false);
        s64 acc = base + static_cast<s64>(m_ir[0]) * tmp;
        check_mac(i + 1, acc);
        m_mac[i + 1] = static_cast<s32>(acc >> shift);
        m_ir[i + 1] = sat_ir(i + 1, m_mac[i + 1], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::cmd_dpct(bool sf, bool lm) {
    for (int k = 0; k < 3; k++) {
        cmd_dpcs(sf, lm, true);
    }
}

void PS1GTE::cmd_avsz(bool four) {
    s64 acc = four
        ? static_cast<s64>(m_zsf4) * (m_sz[0] + m_sz[1] + m_sz[2] + m_sz[3])
        : static_cast<s64>(m_zsf3) * (m_sz[1] + m_sz[2] + m_sz[3]);
    m_mac[0] = static_cast<s32>(check_mac0(acc));
    s32 otz = static_cast<s32>(acc >> 12);
    if (otz < 0)      { m_flag |= (1u << 18); otz = 0; }
    if (otz > 0xFFFF) { m_flag |= (1u << 18); otz = 0xFFFF; }
    m_otz = static_cast<u16>(otz);
}

void PS1GTE::cmd_gpf(bool sf, bool lm, bool accumulate) {
    int shift = sf ? 12 : 0;
    for (int i = 1; i <= 3; i++) {
        s64 base = accumulate ? (static_cast<s64>(m_mac[i]) << shift) : 0;
        s64 acc = base + static_cast<s64>(m_ir[0]) * m_ir[i];
        check_mac(i, acc);
        m_mac[i] = static_cast<s32>(acc >> shift);
        m_ir[i] = sat_ir(i, m_mac[i], lm);
    }
    push_rgb(sat_color(0, m_mac[1] >> 4), sat_color(1, m_mac[2] >> 4),
             sat_color(2, m_mac[3] >> 4), static_cast<u8>(m_rgbc >> 24));
}

void PS1GTE::execute_command(u32 cmd) {
    m_flag = 0;
    u32 opcode = cmd & 0x3Fu;
    bool sf = (cmd & (1u << 19)) != 0;
    bool lm = (cmd & (1u << 10)) != 0;

    switch (opcode) {
        case 0x01: cmd_rtps(0, sf, lm, true); break;
        case 0x06: cmd_nclip(); break;
        case 0x0C: cmd_op(sf, lm); break;
        case 0x10: cmd_dpcs(sf, lm, false); break;
        case 0x11: cmd_intpl(sf, lm); break;
        case 0x12: cmd_mvmva(cmd); break;
        case 0x13: cmd_ncds(0, sf, lm); break;
        case 0x14: cmd_cdp(sf, lm); break;
        case 0x16: cmd_ncds(0, sf, lm); cmd_ncds(1, sf, lm); cmd_ncds(2, sf, lm); break;
        case 0x1B: cmd_nccs(0, sf, lm); break;
        case 0x1C: cmd_cc(sf, lm); break;
        case 0x1E: cmd_ncs(0, sf, lm); break;
        case 0x20: cmd_ncs(0, sf, lm); cmd_ncs(1, sf, lm); cmd_ncs(2, sf, lm); break;
        case 0x28: cmd_sqr(sf, lm); break;
        case 0x29: cmd_dcpl(sf, lm); break;
        case 0x2A: cmd_dpct(sf, lm); break;
        case 0x2D: cmd_avsz(false); break;
        case 0x2E: cmd_avsz(true); break;
        case 0x30:
            cmd_rtps(0, sf, lm, false);
            cmd_rtps(1, sf, lm, false);
            cmd_rtps(2, sf, lm, true);
            break;
        case 0x3D: cmd_gpf(sf, lm, false); break;
        case 0x3E: cmd_gpf(sf, lm, true); break;
        case 0x3F: cmd_nccs(0, sf, lm); cmd_nccs(1, sf, lm); cmd_nccs(2, sf, lm); break;
        default: break;
    }

    update_flag_msb();
}

} // namespace PS1
