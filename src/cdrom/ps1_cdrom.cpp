#include "ps1_cdrom.h"
#include "../platform/runtime.h"

namespace PS1 {

namespace {

// Keep 2.3 KB sector staging buffers in .bss so sizeof(PS1CDROM) stays small on stack
static u8 s_cd_sector_buf[2340] __attribute__((aligned(4)));
static u8 s_cd_data_buf[2340] __attribute__((aligned(4)));

} // namespace

PS1CDROM::PS1CDROM() : m_disc(nullptr) {
    m_region[0] = 'S'; m_region[1] = 'C'; m_region[2] = 'E'; m_region[3] = 'A';
    reset();
}

void PS1CDROM::set_region(const char* region_4char) {
    if (!region_4char) return;
    for (u32 i = 0; i < 4u && region_4char[i] != '\0'; ++i) {
        m_region[i] = region_4char[i];
    }
}

void PS1CDROM::reset() {
    m_index = 0;
    m_status = STATUS_MOTOR_ON;
    m_mode = 0;
    m_param_count = 0;
    m_resp_count = 0;
    m_resp_index = 0;
    m_delayed_count = 0;
    m_delayed_if = 0;
    m_delay_cycles = 0;
    m_ie = 0;
    m_if = 0;
    m_seek_m = 0;
    m_seek_s = 2;
    m_seek_f = 0;
    m_target_lba = 0;
    m_cur_lba = 0;
    m_last_read_lba = 0;
    m_seek_pending = false;
    m_reading = false;
    m_read_cycles = 0;
    m_filter_file = 0;
    m_filter_channel = 0;
    memset(m_last_header, 0, sizeof(m_last_header));
    m_sector_len = 0;
    m_sector_valid = false;
    m_data_len = 0;
    m_data_pos = 0;
    m_data_ready = false;
    m_bfrd = false;
    memset(s_cd_sector_buf, 0, sizeof(s_cd_sector_buf));
    memset(s_cd_data_buf, 0, sizeof(s_cd_data_buf));
}

void PS1CDROM::push_response(u8 val) {
    if (m_resp_count < 16) {
        m_resp_fifo[m_resp_count++] = val;
    }
}

void PS1CDROM::push_delayed(u8 val) {
    if (m_delayed_count < 16) {
        m_delayed_resp[m_delayed_count++] = val;
    }
}

u8 PS1CDROM::read_data_byte() {
    if (!m_data_ready || m_data_pos >= m_data_len) {
        return 0u;
    }
    u8 b = s_cd_data_buf[m_data_pos++];
    if (m_data_pos >= m_data_len) {
        m_data_ready = false;
    }
    return b;
}

u32 PS1CDROM::read_data_word() {
    u32 b0 = read_data_byte();
    u32 b1 = read_data_byte();
    u32 b2 = read_data_byte();
    u32 b3 = read_data_byte();
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

u8 PS1CDROM::read(u32 offset) {
    u32 reg = offset & 0x03u;

    if (reg == 0x00u) {
        u8 stat = m_index & 0x03u;
        if (m_param_count == 0) stat |= (1u << 3); // Parameter FIFO empty
        if (m_param_count < 16) stat |= (1u << 4); // Parameter FIFO write ready
        if (m_resp_count > 0)   stat |= (1u << 5); // Response FIFO ready
        if (m_data_ready && m_data_pos < m_data_len) stat |= (1u << 6); // DRQSTS Data FIFO ready
        return stat;
    } else if (reg == 0x01u) {
        if (m_resp_count > 0) {
            u8 val = m_resp_fifo[m_resp_index++];
            if (m_resp_index >= m_resp_count) {
                m_resp_count = 0;
                m_resp_index = 0;
            }
            return val;
        }
        return 0;
    } else if (reg == 0x02u) {
        return read_data_byte();
    } else if (reg == 0x03u) {
        if (m_index == 0 || m_index == 2) {
            return m_ie | 0xE0u;
        } else {
            return m_if | 0xE0u;
        }
    }
    return 0;
}

void PS1CDROM::write(u32 offset, u8 val, PS1IRQ& irq) {
    u32 reg = offset & 0x03u;

    if (reg == 0x00u) {
        m_index = val & 0x03u;
    } else if (reg == 0x01u) {
        if (m_index == 0) {
            execute_command(val, irq);
        }
    } else if (reg == 0x02u) {
        if (m_index == 0) {
            if (m_param_count < 16) {
                m_param_fifo[m_param_count++] = val;
            }
        } else if (m_index == 1) {
            m_ie = val & 0x1Fu;
            if ((m_if & m_ie) != 0) {
                irq.trigger(IRQ_CDROM);
            }
        }
    } else if (reg == 0x03u) {
        if (m_index == 0) {
            bool want_data = (val & 0x80u) != 0u;
            if (want_data && !m_bfrd && m_sector_valid && m_sector_len <= sizeof(s_cd_data_buf)) {
                memcpy(s_cd_data_buf, s_cd_sector_buf, m_sector_len);
                m_data_len = m_sector_len;
                m_data_pos = 0;
                m_data_ready = true;
            } else if (!want_data) {
                m_data_ready = false;
                m_data_pos = 0;
                m_data_len = 0;
            }
            m_bfrd = want_data;
        } else if (m_index == 1) {
            m_if &= ~(val & 0x1Fu);
            if (val & 0x40u) {
                m_param_count = 0;
            }
        }
    }
}

void PS1CDROM::execute_command(u8 cmd, PS1IRQ& irq) {
    m_resp_count = 0;
    m_resp_index = 0;
    m_delayed_count = 0;
    m_delayed_if = 0;
    m_delay_cycles = 0;

    switch (cmd) {
        case 0x01: // Getstat
            push_response(m_status);
            m_if = 0x03;
            break;

        case 0x02: // Setloc (BCD Min, Sec, Sector)
            if (m_param_count >= 3) {
                m_seek_m = m_param_fifo[0];
                m_seek_s = m_param_fifo[1];
                m_seek_f = m_param_fifo[2];
                m_target_lba = ISOReader::msf_to_lba(
                    ISOReader::bcd_to_dec(m_seek_m),
                    ISOReader::bcd_to_dec(m_seek_s),
                    ISOReader::bcd_to_dec(m_seek_f));
                m_seek_pending = true;
            }
            push_response(m_status);
            m_if = 0x03;
            break;

        case 0x06: // ReadN
        case 0x1B: // ReadS
            if (!has_disc()) {
                m_reading = false;
                push_response(STATUS_ID_ERR | STATUS_ERROR);
                m_if = 0x05;
            } else {
                if (m_seek_pending) {
                    m_cur_lba = m_target_lba;
                    m_seek_pending = false;
                }
                m_reading = true;
                m_status = STATUS_MOTOR_ON | STATUS_READING;
                m_read_cycles = (m_mode & 0x80u) ? 20000u : 40000u;
                push_response(m_status);
                m_if = 0x03;
            }
            break;

        case 0x07: // MotorOn
            m_reading = false;
            push_response(m_status);
            m_if = 0x03;
            m_status |= STATUS_MOTOR_ON;
            push_delayed(m_status);
            m_delayed_if = 0x02;
            m_delay_cycles = 12000u;
            break;

        case 0x08: // Stop
            m_reading = false;
            push_response(m_status);
            m_if = 0x03;
            m_status = 0u;
            push_delayed(m_status);
            m_delayed_if = 0x02;
            m_delay_cycles = 12000u;
            break;

        case 0x09: // Pause
            m_reading = false;
            push_response(m_status);
            m_if = 0x03;
            m_status = STATUS_MOTOR_ON;
            push_delayed(m_status);
            m_delayed_if = 0x02;
            m_delay_cycles = 12000u;
            break;

        case 0x0A: // Init
            m_reading = false;
            push_response(m_status);
            m_if = 0x03;
            m_status = STATUS_MOTOR_ON;
            m_mode = 0;
            m_cur_lba = 0;
            m_target_lba = 0;
            m_seek_pending = false;
            push_delayed(m_status);
            m_delayed_if = 0x02;
            m_delay_cycles = 15000u;
            break;

        case 0x0B: // Mute
        case 0x0C: // Demute
            push_response(m_status);
            m_if = 0x03;
            break;

        case 0x0D: // Setfilter
            if (m_param_count >= 2) {
                m_filter_file = m_param_fifo[0];
                m_filter_channel = m_param_fifo[1];
            }
            push_response(m_status);
            m_if = 0x03;
            break;

        case 0x0E: // Setmode
            if (m_param_count >= 1) {
                m_mode = m_param_fifo[0];
            }
            push_response(m_status);
            m_if = 0x03;
            break;

        case 0x0F: // Getparam
            push_response(m_status);
            push_response(m_mode);
            push_response(0x00u);
            push_response(m_filter_file);
            push_response(m_filter_channel);
            m_if = 0x03;
            break;

        case 0x10: { // GetlocL
            if (!has_disc()) {
                push_response(STATUS_ERROR | STATUS_ID_ERR);
                m_if = 0x05;
                break;
            }
            if (m_sector_valid) {
                for (u32 i = 0; i < 8u; ++i) {
                    push_response(m_last_header[i]);
                }
            } else {
                u8 m = 0, s = 0, f = 0;
                ISOReader::lba_to_msf(m_cur_lba, m, s, f);
                push_response(ISOReader::dec_to_bcd(m));
                push_response(ISOReader::dec_to_bcd(s));
                push_response(ISOReader::dec_to_bcd(f));
                push_response(0x02u);
                push_response(0x00u);
                push_response(0x00u);
                push_response(0x08u);
                push_response(0x00u);
            }
            m_if = 0x03;
            break;
        }

        case 0x11: { // GetlocP
            if (!has_disc()) {
                push_response(STATUS_ERROR | STATUS_ID_ERR);
                m_if = 0x05;
                break;
            }
            u32 loc_lba = m_sector_valid ? m_last_read_lba : m_cur_lba;
            u8 am = 0, as = 0, af = 0;
            ISOReader::lba_to_msf(loc_lba, am, as, af);
            u32 rf_total = loc_lba;
            u8 rf = static_cast<u8>(rf_total % 75u);
            rf_total /= 75u;
            u8 rs = static_cast<u8>(rf_total % 60u);
            u8 rm = static_cast<u8>(rf_total / 60u);

            push_response(0x01u); // Track 1
            push_response(0x01u); // Index 1
            push_response(ISOReader::dec_to_bcd(rm));
            push_response(ISOReader::dec_to_bcd(rs));
            push_response(ISOReader::dec_to_bcd(rf));
            push_response(ISOReader::dec_to_bcd(am));
            push_response(ISOReader::dec_to_bcd(as));
            push_response(ISOReader::dec_to_bcd(af));
            m_if = 0x03;
            break;
        }

        case 0x13: // GetTN
            push_response(m_status);
            push_response(0x01u);
            push_response(0x01u);
            m_if = 0x03;
            break;

        case 0x14: { // GetTD
            u8 track = (m_param_count >= 1) ? ISOReader::bcd_to_dec(m_param_fifo[0]) : 0u;
            push_response(m_status);
            if (track == 0u && has_disc()) {
                u8 m = 0, s = 0, f = 0;
                ISOReader::lba_to_msf(m_disc->get_sector_count(), m, s, f);
                push_response(ISOReader::dec_to_bcd(m));
                push_response(ISOReader::dec_to_bcd(s));
            } else {
                push_response(0x00u);
                push_response(0x02u);
            }
            m_if = 0x03;
            break;
        }

        case 0x15: // SeekL
        case 0x16: // SeekP
            m_reading = false;
            m_cur_lba = m_target_lba;
            m_seek_pending = false;
            push_response(m_status);
            m_if = 0x03;
            m_status = STATUS_MOTOR_ON;
            push_delayed(m_status);
            m_delayed_if = 0x02;
            m_delay_cycles = 12000u;
            break;

        case 0x19: // Test
            if (m_param_count >= 1 && m_param_fifo[0] == 0x20) {
                push_response(0x94);
                push_response(0x09);
                push_response(0x19);
                push_response(0xC0);
            } else {
                push_response(m_status);
            }
            m_if = 0x03;
            break;

        case 0x1A: // GetID
            push_response(m_status);
            m_if = 0x03;
            if (has_disc()) {
                push_delayed(0x02u);
                push_delayed(0x00u);
                push_delayed(0x20u);
                push_delayed(0x00u);
                push_delayed(static_cast<u8>(m_region[0]));
                push_delayed(static_cast<u8>(m_region[1]));
                push_delayed(static_cast<u8>(m_region[2]));
                push_delayed(static_cast<u8>(m_region[3]));
                m_delayed_if = 0x02;
            } else {
                push_delayed(STATUS_ID_ERR);
                push_delayed(0x40);
                push_delayed(0x00);
                push_delayed(0x00);
                push_delayed(0x00);
                push_delayed(0x00);
                push_delayed(0x00);
                push_delayed(0x00);
                m_delayed_if = 0x05;
            }
            m_delay_cycles = 15000u;
            break;

        case 0x1E: // ReadTOC
            push_response(m_status);
            m_if = 0x03;
            push_delayed(m_status);
            m_delayed_if = 0x02;
            m_delay_cycles = 15000u;
            break;

        default:
            push_response(m_status);
            m_if = 0x03;
            break;
    }

    m_param_count = 0;
    if (m_if & m_ie) {
        irq.trigger(IRQ_CDROM);
    }
}

void PS1CDROM::step(u32 cycles, PS1IRQ& irq) {
    if (m_delayed_if != 0) {
        if (m_delay_cycles > cycles) {
            m_delay_cycles -= cycles;
        } else {
            m_delay_cycles = 0;
            if ((m_if & 0x1Fu) == 0) {
                m_resp_count = m_delayed_count;
                m_resp_index = 0;
                for (u8 i = 0; i < m_delayed_count; i++) {
                    m_resp_fifo[i] = m_delayed_resp[i];
                }
                m_if = m_delayed_if;
                m_delayed_if = 0;
                m_delayed_count = 0;
                if (m_if & m_ie) {
                    irq.trigger(IRQ_CDROM);
                }
            }
        }
        return;
    }

    if (m_reading && has_disc()) {
        if (m_read_cycles > cycles) {
            m_read_cycles -= cycles;
        } else {
            m_read_cycles = 0;
            if ((m_if & 0x1Fu) == 0) {
                if (m_cur_lba >= m_disc->get_sector_count()) {
                    m_reading = false;
                    m_status = STATUS_MOTOR_ON;
                    return;
                }

                bool raw_2340 = (m_mode & 0x20u) != 0u;
                bool ok = raw_2340
                    ? m_disc->read_sector_2340(m_cur_lba, s_cd_sector_buf)
                    : m_disc->read_sector_2048(m_cur_lba, s_cd_sector_buf);
                if (ok) {
                    m_last_read_lba = m_cur_lba;
                    m_sector_len = raw_2340 ? 2340u : 2048u;
                    m_sector_valid = true;
                    if (raw_2340) {
                        for (u32 i = 0; i < 8u; ++i) {
                            m_last_header[i] = s_cd_sector_buf[i];
                        }
                    } else {
                        u8 hm = 0, hs = 0, hf = 0;
                        ISOReader::lba_to_msf(m_last_read_lba, hm, hs, hf);
                        m_last_header[0] = ISOReader::dec_to_bcd(hm);
                        m_last_header[1] = ISOReader::dec_to_bcd(hs);
                        m_last_header[2] = ISOReader::dec_to_bcd(hf);
                        m_last_header[3] = 0x02u;
                        m_last_header[4] = 0x00u;
                        m_last_header[5] = 0x00u;
                        m_last_header[6] = 0x08u;
                        m_last_header[7] = 0x00u;
                    }
                    if (m_bfrd && m_sector_len <= sizeof(s_cd_data_buf)) {
                        memcpy(s_cd_data_buf, s_cd_sector_buf, m_sector_len);
                        m_data_len = m_sector_len;
                        m_data_pos = 0;
                        m_data_ready = true;
                    }
                    ++m_cur_lba;
                    m_read_cycles = (m_mode & 0x80u) ? 20000u : 40000u;

                    m_resp_count = 0;
                    m_resp_index = 0;
                    push_response(m_status);
                    m_if = 0x01; // INT1: Sector data ready
                    if (m_if & m_ie) {
                        irq.trigger(IRQ_CDROM);
                    }
                } else {
                    m_reading = false;
                    m_status = STATUS_MOTOR_ON | STATUS_ERROR;
                    m_resp_count = 0;
                    m_resp_index = 0;
                    push_response(m_status);
                    m_if = 0x05;
                    if (m_if & m_ie) {
                        irq.trigger(IRQ_CDROM);
                    }
                }
            }
        }
    }
}

} // namespace PS1
