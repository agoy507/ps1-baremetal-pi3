#include "ps1_pad.h"

namespace PS1 {

PS1Pad::PS1Pad() {
    reset();
}

void PS1Pad::reset() {
    m_buttons = 0xFFFF; // All buttons unpressed (active-low in PS1 protocol)
    m_left_x = 0x80;
    m_left_y = 0x80;
    m_right_x = 0x80;
    m_right_y = 0x80;
    m_state = 0;
    m_is_analog = false;
    m_connected = true;
}

void PS1Pad::reset_transfer() {
    m_state = 0;
}

void PS1Pad::set_button(PadButton btn, bool pressed) {
    if (pressed) {
        m_buttons &= ~static_cast<u16>(btn);
    } else {
        m_buttons |= static_cast<u16>(btn);
    }
}

void PS1Pad::set_raw_buttons(u16 active_low_mask) {
    m_buttons = active_low_mask;
}

void PS1Pad::set_analog_left(u8 x, u8 y) {
    m_left_x = x;
    m_left_y = y;
}

void PS1Pad::set_analog_right(u8 x, u8 y) {
    m_right_x = x;
    m_right_y = y;
}

u8 PS1Pad::exchange_byte(u8 tx_byte) {
    bool ack = false;
    return exchange_byte(tx_byte, ack);
}

u8 PS1Pad::exchange_byte(u8 tx_byte, bool& out_ack) {
    out_ack = false;
    if (!m_connected) {
        m_state = 0;
        return 0xFF;
    }

    // PS1 Serial Controller SPI Protocol:
    // Host sends: 0x01 (Device Select), Pad replies: 0xFF
    // Host sends: 0x42 (Read Command),  Pad replies: ID (0x41 = Digital, 0x73 = DualShock)
    // Host sends: 0x00,                 Pad replies: 0x5A (Ready marker)
    // Host sends: 0x00,                 Pad replies: Button byte 1 (Down, Left, Up, Right, Start, Select)
    // Host sends: 0x00,                 Pad replies: Button byte 2 (Square, Cross, Circle, Triangle, R1, L1, R2, L2)
    // Host sends: 0x00,                 Pad replies: Right X analog
    // Host sends: 0x00,                 Pad replies: Right Y analog
    // Host sends: 0x00,                 Pad replies: Left X analog
    // Host sends: 0x00,                 Pad replies: Left Y analog
    
    switch (m_state) {
        case 0:
            if (tx_byte == 0x01) {
                m_state = 1;
                out_ack = true;
            }
            return 0xFF;
            
        case 1:
            if (tx_byte == 0x42) {
                m_state = 2;
                out_ack = true;
                return m_is_analog ? 0x73 : 0x41;
            }
            m_state = 0;
            return 0xFF;
            
        case 2:
            m_state = 3;
            out_ack = true;
            return 0x5A;
            
        case 3:
            m_state = 4;
            out_ack = true;
            return static_cast<u8>(m_buttons & 0xFF);
            
        case 4:
            if (m_is_analog) {
                m_state = 5;
                out_ack = true;
            } else {
                m_state = 0;
                out_ack = false;
            }
            return static_cast<u8>((m_buttons >> 8) & 0xFF);
            
        case 5:
            m_state = 6;
            out_ack = true;
            return m_right_x;
            
        case 6:
            m_state = 7;
            out_ack = true;
            return m_right_y;
            
        case 7:
            m_state = 8;
            out_ack = true;
            return m_left_x;
            
        case 8:
            m_state = 0;
            out_ack = false;
            return m_left_y;
            
        default:
            m_state = 0;
            return 0xFF;
    }
}

} // namespace PS1
