#pragma once

#include "../types.h"
#include "../storage/fat32.h"

namespace PS1 {

static constexpr u32 MEMCARD_SIZE = 131072u; // 128 KB (1024 frames x 128 bytes)

class PS1MemCard {
public:
    PS1MemCard();

    void attach_buffer(u8* buf_128k);
    void reset();
    void reset_transfer();
    void format_empty();

    bool load_from_fat32(const char* path);
    bool flush_to_fat32();

    bool is_attached() const { return m_data != nullptr; }
    bool is_dirty() const    { return m_dirty; }

    u8 exchange_byte(u8 tx_byte, bool& out_ack);

private:
    enum class Mode {
        Idle,
        Read,
        Write,
        GetId
    };

    u8*                     m_data;
    Platform::FAT32FileInfo m_file_info;
    bool                    m_has_file;
    bool                    m_dirty;
    u32                     m_dirty_sectors[8]; // 256 bits covering 512B SD sectors

    Mode m_mode;
    u32  m_state;
    u8   m_flag;
    u16  m_sector;
    u8   m_addr_msb;
    u8   m_addr_lsb;
    u8   m_checksum;
    bool m_write_ok;
    u8   m_write_buf[128];

    void mark_frame_dirty(u16 frame);
};

} // namespace PS1
