#include "ps1_memcard.h"
#include "../platform/runtime.h"

namespace PS1 {

PS1MemCard::PS1MemCard()
    : m_data(nullptr),
      m_file_info{},
      m_has_file(false),
      m_dirty(false),
      m_dirty_sectors{},
      m_mode(Mode::Idle),
      m_state(0u),
      m_flag(0x08u),
      m_sector(0u),
      m_addr_msb(0u),
      m_addr_lsb(0u),
      m_checksum(0u),
      m_write_ok(false),
      m_write_buf{}
{
}

void PS1MemCard::attach_buffer(u8* buf_128k) {
    m_data = buf_128k;
    reset();
}

void PS1MemCard::reset() {
    m_dirty = false;
    memset(m_dirty_sectors, 0, sizeof(m_dirty_sectors));
    m_flag = 0x08u; // Bit 3 set = Fresh card directory not read yet
    reset_transfer();
}

void PS1MemCard::reset_transfer() {
    m_mode = Mode::Idle;
    m_state = 0u;
    m_sector = 0u;
    m_addr_msb = 0u;
    m_addr_lsb = 0u;
    m_checksum = 0u;
    m_write_ok = false;
}

void PS1MemCard::format_empty() {
    if (!m_data) return;
    memset(m_data, 0, MEMCARD_SIZE);

    // Frame 0: Header 'MC' + XOR checksum
    m_data[0] = 0x4Du;
    m_data[1] = 0x43u;
    u8 hdr_chk = 0u;
    for (u32 i = 0; i < 127u; ++i) {
        hdr_chk ^= m_data[i];
    }
    m_data[127] = hdr_chk;

    // Frames 1..15: Free directory blocks (0xA0) + Next Block = 0xFFFF + XOR checksum
    for (u32 block = 1u; block < 16u; ++block) {
        u8* f = &m_data[block * 128u];
        f[0] = 0xA0u;
        f[8] = 0xFFu;
        f[9] = 0xFFu;
        u8 dchk = 0u;
        for (u32 i = 0; i < 127u; ++i) {
            dchk ^= f[i];
        }
        f[127] = dchk;
    }

    // Frames 16..35: Empty broken sector list entries (0xFFFFFFFF + zero checksum)
    for (u32 slot = 16u; slot < 36u; ++slot) {
        u8* f = &m_data[slot * 128u];
        f[0] = 0xFFu;
        f[1] = 0xFFu;
        f[2] = 0xFFu;
        f[3] = 0xFFu;
        f[127] = 0x00u;
    }

    m_dirty = false;
    memset(m_dirty_sectors, 0, sizeof(m_dirty_sectors));
    m_flag = 0x08u;
}

bool PS1MemCard::load_from_fat32(const char* path) {
    m_has_file = false;
    m_dirty = false;
    memset(m_dirty_sectors, 0, sizeof(m_dirty_sectors));
    m_flag = 0x08u;
    reset_transfer();

    if (!m_data || !path) return false;

    Platform::FAT32FileInfo info = {};
    if (Platform::FAT32Reader::is_mounted() &&
        Platform::FAT32Reader::find_file(path, info) &&
        !info.is_directory &&
        info.file_size == MEMCARD_SIZE &&
        Platform::FAT32Reader::read_file_chunk(info, 0u, m_data, MEMCARD_SIZE)) {
        m_file_info = info;
        m_has_file = true;
        return true;
    }

    format_empty();
    return false;
}

void PS1MemCard::mark_frame_dirty(u16 frame) {
    if (frame >= 1024u) return;
    u32 sd_sec = static_cast<u32>(frame) >> 2; // 4 frames per 512B SD sector
    m_dirty_sectors[sd_sec >> 5] |= (1u << (sd_sec & 31u));
    m_dirty = true;
}

bool PS1MemCard::flush_to_fat32() {
    if (!m_dirty) return true;
    if (!m_has_file || !m_data || !Platform::FAT32Reader::is_mounted()) {
        return false;
    }

    for (u32 sd_sec = 0; sd_sec < 256u; ++sd_sec) {
        u32 word_idx = sd_sec >> 5;
        u32 bit_mask = 1u << (sd_sec & 31u);
        if ((m_dirty_sectors[word_idx] & bit_mask) == 0u) continue;

        if (!Platform::FAT32Reader::write_file_chunk(
                m_file_info, sd_sec * 512u, &m_data[sd_sec * 512u], 512u)) {
            return false;
        }
        m_dirty_sectors[word_idx] &= ~bit_mask;
    }

    m_dirty = false;
    return true;
}

u8 PS1MemCard::exchange_byte(u8 tx_byte, bool& out_ack) {
    out_ack = false;
    if (!m_data) {
        reset_transfer();
        return 0xFFu;
    }

    if (m_state == 0u) {
        if (tx_byte == 0x81u) {
            m_state = 1u;
            m_mode = Mode::Idle;
            out_ack = true;
        }
        return 0xFFu;
    }

    if (m_state == 1u) {
        u8 reply = m_flag;
        if (tx_byte == 0x52u) {
            m_mode = Mode::Read;
            m_state = 2u;
            out_ack = true;
            return reply;
        }
        if (tx_byte == 0x57u) {
            m_mode = Mode::Write;
            m_state = 2u;
            out_ack = true;
            return reply;
        }
        if (tx_byte == 0x53u) {
            m_mode = Mode::GetId;
            m_state = 2u;
            out_ack = true;
            return reply;
        }
        reset_transfer();
        return 0xFFu;
    }

    if (m_state == 2u) {
        m_state = 3u;
        out_ack = true;
        return 0x5Au;
    }

    if (m_state == 3u) {
        m_state = 4u;
        out_ack = true;
        return 0x5Du;
    }

    if (m_mode == Mode::GetId) {
        out_ack = (m_state < 9u);
        u8 ret = 0xFFu;
        if (m_state == 4u)      ret = 0x5Cu;
        else if (m_state == 5u) ret = 0x5Du;
        else if (m_state == 6u) ret = 0x04u;
        else if (m_state == 7u) ret = 0x00u;
        else if (m_state == 8u) ret = 0x00u;
        else if (m_state == 9u) { ret = 0x80u; reset_transfer(); return ret; }
        ++m_state;
        return ret;
    }

    if (m_mode == Mode::Read) {
        if (m_state == 4u) {
            m_addr_msb = tx_byte;
            m_state = 5u;
            out_ack = true;
            return 0x00u;
        }
        if (m_state == 5u) {
            m_addr_lsb = tx_byte;
            m_sector = static_cast<u16>((static_cast<u16>(m_addr_msb) << 8) | m_addr_lsb);
            m_checksum = static_cast<u8>(m_addr_msb ^ m_addr_lsb);
            m_state = 6u;
            out_ack = true;
            return 0x00u;
        }
        if (m_state == 6u) {
            m_state = 7u;
            out_ack = true;
            return 0x5Cu;
        }
        if (m_state == 7u) {
            m_state = 8u;
            out_ack = true;
            return 0x5Du;
        }
        if (m_state == 8u) {
            if (m_sector >= 1024u) {
                reset_transfer();
                out_ack = false;
                return 0xFFu;
            }
            m_state = 9u;
            out_ack = true;
            return m_addr_msb;
        }
        if (m_state == 9u) {
            m_state = 10u;
            out_ack = true;
            return m_addr_lsb;
        }
        if (m_state >= 10u && m_state < 138u) {
            u32 idx = m_state - 10u;
            u8 b = m_data[static_cast<u32>(m_sector) * 128u + idx];
            m_checksum ^= b;
            ++m_state;
            out_ack = true;
            return b;
        }
        if (m_state == 138u) {
            m_state = 139u;
            out_ack = true;
            return m_checksum;
        }
        if (m_state == 139u) {
            reset_transfer();
            out_ack = false;
            return 0x47u; // 'G' Good
        }
    }

    if (m_mode == Mode::Write) {
        if (m_state == 4u) {
            m_addr_msb = tx_byte;
            m_state = 5u;
            out_ack = true;
            return 0x00u;
        }
        if (m_state == 5u) {
            m_addr_lsb = tx_byte;
            m_sector = static_cast<u16>((static_cast<u16>(m_addr_msb) << 8) | m_addr_lsb);
            m_checksum = static_cast<u8>(m_addr_msb ^ m_addr_lsb);
            m_state = 6u;
            out_ack = true;
            return 0x00u;
        }
        if (m_state >= 6u && m_state < 134u) {
            u32 idx = m_state - 6u;
            m_write_buf[idx] = tx_byte;
            m_checksum ^= tx_byte;
            ++m_state;
            out_ack = true;
            return 0x00u;
        }
        if (m_state == 134u) {
            m_write_ok = (tx_byte == m_checksum);
            m_state = 135u;
            out_ack = true;
            return 0x00u;
        }
        if (m_state == 135u) {
            m_state = 136u;
            out_ack = true;
            return 0x5Cu;
        }
        if (m_state == 136u) {
            m_state = 137u;
            out_ack = true;
            return 0x5Du;
        }
        if (m_state == 137u) {
            u16 target_sector = m_sector;
            bool ok = m_write_ok;
            reset_transfer();
            out_ack = false;

            if (target_sector >= 1024u) {
                return 0xFFu; // Bad sector
            }
            if (!ok) {
                return 0x4Eu; // 'N' Bad checksum
            }

            memcpy(&m_data[static_cast<u32>(target_sector) * 128u], m_write_buf, 128u);
            mark_frame_dirty(target_sector);
            m_flag &= ~0x08u; // Clear fresh-card flag after valid write
            return 0x47u;     // 'G' Good
        }
    }

    reset_transfer();
    return 0xFFu;
}

} // namespace PS1
