#include "ps1_spu.h"
#include "../platform/runtime.h"

namespace PS1 {

u8 PS1SPU::s_spu_ram[SPU_RAM_SIZE] __attribute__((aligned(4)));

namespace {

static s32 clamp_s16(s32 v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return v;
}

static s32 decode_voice_vol(u16 reg) {
    if ((reg & 0x8000u) != 0u) {
        // Sweep mode: clamp to safe positive level instead of treating control bits as signed volume
        return ((reg & 0x4000u) != 0u) ? 0x3FFFu : 0x7FFEu;
    }
    // Fixed volume mode: bit 15 = 0 -> signed 15-bit in bits 0..14 (double on hardware)
    s16 signed_15 = static_cast<s16>(static_cast<u16>(reg << 1));
    return static_cast<s32>(signed_15);
}

} // namespace

PS1SPU::PS1SPU() {
    reset();
}

void PS1SPU::reset() {
    memset(s_spu_ram, 0, SPU_RAM_SIZE);
    for (int i = 0; i < 24; i++) {
        m_voices[i].vol_l = 0;
        m_voices[i].vol_r = 0;
        m_voices[i].pitch = 0x1000;
        m_voices[i].start_addr = 0;
        m_voices[i].adsr_low = 0;
        m_voices[i].adsr_high = 0;
        m_voices[i].current_vol = 0;
        m_voices[i].repeat_addr = 0;

        m_voices[i].cur_addr = 0;
        m_voices[i].pitch_counter = 0;
        memset(m_voices[i].block_samples, 0, sizeof(m_voices[i].block_samples));
        m_voices[i].sample_idx = 28;
        m_voices[i].adpcm_old1 = 0;
        m_voices[i].adpcm_old2 = 0;
        m_voices[i].env_level = 0;
        m_voices[i].active = false;
        m_voices[i].releasing = false;
        m_voices[i].end_flag = false;
        m_voices[i].stop_on_wrap = false;
        m_voices[i].repeat_addr_written = false;
    }
    memset(m_regs, 0, sizeof(m_regs));
    m_spu_stat = 0;
    m_spu_ctrl = 0;
    m_key_on = 0;
    m_key_off = 0;
    m_main_vol_l = 0x3FFF;
    m_main_vol_r = 0x3FFF;
    m_xfer_addr_reg = 0;
    m_xfer_addr = 0;
}

void PS1SPU::trigger_voices(u32 mask) {
    for (u32 i = 0; i < 24u; ++i) {
        if ((mask & (1u << i)) == 0u) continue;
        SPUVoice& v = m_voices[i];
        v.cur_addr = (static_cast<u32>(v.start_addr) << 3) & 0x7FFF8u;
        if (!v.repeat_addr_written) {
            v.repeat_addr = v.start_addr;
        }
        v.pitch_counter = 0;
        v.sample_idx = 28u;
        v.adpcm_old1 = 0;
        v.adpcm_old2 = 0;
        v.env_level = 0x7FFF;
        v.current_vol = 0x7FFF;
        v.active = true;
        v.releasing = false;
        v.end_flag = false;
        v.stop_on_wrap = false;
    }
}

void PS1SPU::release_voices(u32 mask) {
    for (u32 i = 0; i < 24u; ++i) {
        if ((mask & (1u << i)) != 0u && m_voices[i].active) {
            m_voices[i].releasing = true;
        }
    }
}

void PS1SPU::decode_brr_block(SPUVoice& v) {
    static const s32 k_f0[5] = { 0, 60, 115, 98, 122 };
    static const s32 k_f1[5] = { 0,  0, -52, -55, -60 };

    u32 base = v.cur_addr & 0x7FFF8u;
    u8 hdr = s_spu_ram[base];
    u8 flags = s_spu_ram[(base + 1u) & 0x7FFFFu];

    u8 shift = hdr & 0x0Fu;
    if (shift > 12u) shift = 9u;
    u8 filter = (hdr >> 4) & 0x07u;
    if (filter > 4u) filter = 4u;

    for (u32 i = 0; i < 14u; ++i) {
        u8 packed = s_spu_ram[(base + 2u + i) & 0x7FFFFu];
        u8 nibbles[2] = {
            static_cast<u8>(packed & 0x0Fu),
            static_cast<u8>((packed >> 4) & 0x0Fu)
        };
        for (u32 n = 0; n < 2u; ++n) {
            s16 raw16 = static_cast<s16>(static_cast<u16>(nibbles[n]) << 12);
            s32 scaled = static_cast<s32>(raw16) >> shift;
            s32 pred = (k_f0[filter] * static_cast<s32>(v.adpcm_old1) +
                        k_f1[filter] * static_cast<s32>(v.adpcm_old2) + 32) >> 6;
            s32 out = clamp_s16(scaled + pred);

            v.adpcm_old2 = v.adpcm_old1;
            v.adpcm_old1 = static_cast<s16>(out);
            v.block_samples[i * 2u + n] = static_cast<s16>(out);
        }
    }

    if ((flags & 0x04u) != 0u) {
        v.repeat_addr = static_cast<u16>(base >> 3);
        v.repeat_addr_written = true;
    }
    v.sample_idx = 0u;

    if ((flags & 0x01u) != 0u) {
        v.end_flag = true;
        if ((flags & 0x02u) != 0u) {
            v.cur_addr = (static_cast<u32>(v.repeat_addr) << 3) & 0x7FFF8u;
            v.stop_on_wrap = false;
        } else {
            v.stop_on_wrap = true;
        }
    } else {
        v.cur_addr = (base + 16u) & 0x7FFF8u;
        v.stop_on_wrap = false;
    }
}

u16 PS1SPU::read(u32 offset) {
    if (offset < 0x180u) {
        u32 voice = offset / 0x10u;
        u32 reg = offset % 0x10u;
        if (voice < 24u) {
            if (reg == 0x00u) return m_voices[voice].vol_l;
            if (reg == 0x02u) return m_voices[voice].vol_r;
            if (reg == 0x04u) return m_voices[voice].pitch;
            if (reg == 0x06u) return m_voices[voice].start_addr;
            if (reg == 0x08u) return m_voices[voice].adsr_low;
            if (reg == 0x0Au) return m_voices[voice].adsr_high;
            if (reg == 0x0Cu) return m_voices[voice].current_vol;
            if (reg == 0x0Eu) return m_voices[voice].repeat_addr;
        }
    } else if (offset == 0x180u) {
        return m_main_vol_l;
    } else if (offset == 0x182u) {
        return m_main_vol_r;
    } else if (offset == 0x188u) {
        return static_cast<u16>(m_key_on & 0xFFFFu);
    } else if (offset == 0x18Au) {
        return static_cast<u16>((m_key_on >> 16) & 0xFFu);
    } else if (offset == 0x18Cu) {
        return static_cast<u16>(m_key_off & 0xFFFFu);
    } else if (offset == 0x18Eu) {
        return static_cast<u16>((m_key_off >> 16) & 0xFFu);
    } else if (offset == 0x19Cu || offset == 0x19Eu) {
        u32 endx = 0;
        for (u32 i = 0; i < 24u; ++i) {
            if (m_voices[i].end_flag) endx |= (1u << i);
        }
        return (offset == 0x19Cu)
            ? static_cast<u16>(endx & 0xFFFFu)
            : static_cast<u16>((endx >> 16) & 0xFFu);
    } else if (offset == 0x1A6u) {
        return m_xfer_addr_reg;
    } else if (offset == 0x1AAu) {
        return m_spu_ctrl;
    } else if (offset == 0x1AEu) {
        return m_spu_stat;
    } else if ((offset >> 1) < 0x200u) {
        return m_regs[offset >> 1];
    }
    return 0;
}

void PS1SPU::write(u32 offset, u16 val) {
    if ((offset >> 1) < 0x200u) {
        m_regs[offset >> 1] = val;
    }
    if (offset < 0x180u) {
        u32 voice = offset / 0x10u;
        u32 reg = offset % 0x10u;
        if (voice < 24u) {
            if (reg == 0x00u) m_voices[voice].vol_l = val;
            else if (reg == 0x02u) m_voices[voice].vol_r = val;
            else if (reg == 0x04u) m_voices[voice].pitch = val;
            else if (reg == 0x06u) m_voices[voice].start_addr = val;
            else if (reg == 0x08u) m_voices[voice].adsr_low = val;
            else if (reg == 0x0Au) m_voices[voice].adsr_high = val;
            else if (reg == 0x0Cu) {
                m_voices[voice].current_vol = val;
                m_voices[voice].env_level = static_cast<s16>(val);
            }
            else if (reg == 0x0Eu) {
                m_voices[voice].repeat_addr = val;
                m_voices[voice].repeat_addr_written = true;
            }
        }
    } else if (offset == 0x180u) {
        m_main_vol_l = val;
    } else if (offset == 0x182u) {
        m_main_vol_r = val;
    } else if (offset == 0x188u) {
        m_key_on = (m_key_on & 0x00FF0000u) | val;
        trigger_voices(val);
    } else if (offset == 0x18Au) {
        u32 hi = static_cast<u32>(val & 0xFFu) << 16;
        m_key_on = (m_key_on & 0x0000FFFFu) | hi;
        trigger_voices(hi);
    } else if (offset == 0x18Cu) {
        m_key_off = (m_key_off & 0x00FF0000u) | val;
        release_voices(val);
    } else if (offset == 0x18Eu) {
        u32 hi = static_cast<u32>(val & 0xFFu) << 16;
        m_key_off = (m_key_off & 0x0000FFFFu) | hi;
        release_voices(hi);
    } else if (offset == 0x1A6u) {
        m_xfer_addr_reg = val;
        m_xfer_addr = (static_cast<u32>(val) << 3) & 0x7FFFFu;
    } else if (offset == 0x1A8u) {
        s_spu_ram[m_xfer_addr] = static_cast<u8>(val & 0xFFu);
        s_spu_ram[(m_xfer_addr + 1u) & 0x7FFFFu] = static_cast<u8>((val >> 8) & 0xFFu);
        m_xfer_addr = (m_xfer_addr + 2u) & 0x7FFFFu;
    } else if (offset == 0x1AAu) {
        m_spu_ctrl = val;
        m_spu_stat = (m_spu_stat & ~0x003Fu) | (val & 0x003Fu);
    }
}

void PS1SPU::write_dma_word(u32 word) {
    s_spu_ram[m_xfer_addr]                 = static_cast<u8>(word & 0xFFu);
    s_spu_ram[(m_xfer_addr + 1u) & 0x7FFFFu] = static_cast<u8>((word >> 8) & 0xFFu);
    s_spu_ram[(m_xfer_addr + 2u) & 0x7FFFFu] = static_cast<u8>((word >> 16) & 0xFFu);
    s_spu_ram[(m_xfer_addr + 3u) & 0x7FFFFu] = static_cast<u8>((word >> 24) & 0xFFu);
    m_xfer_addr = (m_xfer_addr + 4u) & 0x7FFFFu;
}

u32 PS1SPU::read_dma_word() {
    u32 b0 = s_spu_ram[m_xfer_addr];
    u32 b1 = s_spu_ram[(m_xfer_addr + 1u) & 0x7FFFFu];
    u32 b2 = s_spu_ram[(m_xfer_addr + 2u) & 0x7FFFFu];
    u32 b3 = s_spu_ram[(m_xfer_addr + 3u) & 0x7FFFFu];
    m_xfer_addr = (m_xfer_addr + 4u) & 0x7FFFFu;
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

void PS1SPU::generate_samples(s16* buffer, u32 sample_count) {
    if (!buffer || sample_count == 0u) return;

    // Require SPU Enable (bit 15) and Unmute (bit 14)
    if ((m_spu_ctrl & 0xC000u) != 0xC000u) {
        memset(buffer, 0, sample_count * 2u * sizeof(s16));
        return;
    }

    s32 main_l = decode_voice_vol(m_main_vol_l);
    s32 main_r = decode_voice_vol(m_main_vol_r);

    for (u32 s = 0; s < sample_count; ++s) {
        s32 mix_l = 0;
        s32 mix_r = 0;

        for (u32 vi = 0; vi < 24u; ++vi) {
            SPUVoice& v = m_voices[vi];
            if (!v.active) continue;

            if (v.sample_idx >= 28u) {
                if (v.stop_on_wrap) {
                    v.active = false;
                    v.env_level = 0;
                    v.current_vol = 0;
                    continue;
                }
                decode_brr_block(v);
            }

            s32 sample = v.block_samples[v.sample_idx];
            s32 amp = (sample * v.env_level) >> 15;

            s32 vl = decode_voice_vol(v.vol_l);
            s32 vr = decode_voice_vol(v.vol_r);
            mix_l += (amp * vl) >> 15;
            mix_r += (amp * vr) >> 15;

            if (v.releasing) {
                v.env_level -= 256;
                if (v.env_level <= 0) {
                    v.env_level = 0;
                    v.current_vol = 0;
                    v.active = false;
                    continue;
                }
            }
            v.current_vol = static_cast<u16>(v.env_level & 0x7FFF);

            u32 step = v.pitch;
            if (step > 0x4000u) step = 0x4000u;
            v.pitch_counter += step;
            while (v.pitch_counter >= 0x1000u) {
                v.pitch_counter -= 0x1000u;
                ++v.sample_idx;
                if (v.sample_idx >= 28u) {
                    if (v.stop_on_wrap) {
                        v.active = false;
                        v.env_level = 0;
                        v.current_vol = 0;
                        break;
                    }
                    decode_brr_block(v);
                }
            }
        }

        s32 out_l = clamp_s16(static_cast<s32>((static_cast<s64>(mix_l) * main_l) >> 15));
        s32 out_r = clamp_s16(static_cast<s32>((static_cast<s64>(mix_r) * main_r) >> 15));
        buffer[s * 2u + 0u] = static_cast<s16>(out_l);
        buffer[s * 2u + 1u] = static_cast<s16>(out_r);
    }
}

} // namespace PS1
