#pragma once

#include "../types.h"
#include "../irq/ps1_irq.h"
#include "iso_reader.h"

namespace PS1 {

enum CDROMStatus : u8 {
    STATUS_ERROR      = 1 << 0,
    STATUS_MOTOR_ON   = 1 << 1,
    STATUS_SEEK_ERR   = 1 << 2,
    STATUS_ID_ERR     = 1 << 3,
    STATUS_SHELL_OPEN = 1 << 4,
    STATUS_READING    = 1 << 5,
    STATUS_SEEKING    = 1 << 6,
    STATUS_PLAYING    = 1 << 7
};

class PS1CDROM {
public:
    PS1CDROM();
    void reset();

    void connect_disc(CDDiscImage* disc) { m_disc = disc; }
    void set_region(const char* region_4char);
    bool has_disc() const { return m_disc != nullptr && m_disc->is_mounted(); }

    u8   read(u32 offset);
    void write(u32 offset, u8 val, PS1IRQ& irq);
    u8   read_data_byte();
    u32  read_data_word();

    void step(u32 cycles, PS1IRQ& irq);

private:
    CDDiscImage* m_disc;

    u8  m_index; // 0..3
    u8  m_status;
    u8  m_mode;

    u8  m_param_fifo[16];
    u8  m_param_count;

    u8  m_resp_fifo[16];
    u8  m_resp_count;
    u8  m_resp_index;

    u8  m_delayed_resp[16];
    u8  m_delayed_count;
    u8  m_delayed_if;
    u32 m_delay_cycles;

    u8  m_ie; // Interrupt enable
    u8  m_if; // Interrupt flag

    // Seek & Streaming state
    u8   m_seek_m, m_seek_s, m_seek_f;
    u32  m_target_lba;
    u32  m_cur_lba;
    u32  m_last_read_lba;
    bool m_seek_pending;
    bool m_reading;
    u32  m_read_cycles;
    u8   m_filter_file;
    u8   m_filter_channel;
    u8   m_last_header[8];
    char m_region[4];

    // Sector staging & Data FIFO metadata (actual 2340B buffers in .bss)
    u32  m_sector_len;
    bool m_sector_valid;
    u32  m_data_len;
    u32  m_data_pos;
    bool m_data_ready;
    bool m_bfrd;

    void execute_command(u8 cmd, PS1IRQ& irq);
    void push_response(u8 val);
    void push_delayed(u8 val);
};

} // namespace PS1
