#pragma once

#include "../types.h"

namespace PS1 {

struct SPUVoice {
    u16  vol_l;
    u16  vol_r;
    u16  pitch;
    u16  start_addr;
    u16  adsr_low;
    u16  adsr_high;
    u16  current_vol;
    u16  repeat_addr;

    u32  cur_addr;
    u32  pitch_counter;
    s16  block_samples[28];
    u8   sample_idx;
    s16  adpcm_old1;
    s16  adpcm_old2;
    s32  env_level;
    bool active;
    bool releasing;
    bool end_flag;
    bool stop_on_wrap;
    bool repeat_addr_written;
};

class PS1SPU {
public:
    static constexpr u32 SPU_RAM_SIZE = 512u * 1024u;

    PS1SPU();
    void reset();

    u16  read(u32 offset);
    void write(u32 offset, u16 val);

    void write_dma_word(u32 word);
    u32  read_dma_word();

    void generate_samples(s16* buffer, u32 sample_count);

    const u8* get_ram() const { return s_spu_ram; }

private:
    static u8 s_spu_ram[SPU_RAM_SIZE] __attribute__((aligned(4)));

    SPUVoice m_voices[24];
    u16      m_regs[0x200]; // Registers covering 0x1F801C00..0x1F801FFE
    u16      m_spu_stat;
    u16      m_spu_ctrl;
    u32      m_key_on;
    u32      m_key_off;
    u16      m_main_vol_l;
    u16      m_main_vol_r;
    u16      m_xfer_addr_reg;
    u32      m_xfer_addr;

    void trigger_voices(u32 mask);
    void release_voices(u32 mask);
    void decode_brr_block(SPUVoice& v);
};

} // namespace PS1
