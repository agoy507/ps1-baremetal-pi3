#pragma once

#include "../types.h"

namespace PS1 {

enum PadButton : u16 {
    BTN_SELECT   = 1 << 0,
    BTN_L3       = 1 << 1,
    BTN_R3       = 1 << 2,
    BTN_START    = 1 << 3,
    BTN_UP       = 1 << 4,
    BTN_RIGHT    = 1 << 5,
    BTN_DOWN     = 1 << 6,
    BTN_LEFT     = 1 << 7,
    BTN_L2       = 1 << 8,
    BTN_R2       = 1 << 9,
    BTN_L1       = 1 << 10,
    BTN_R1       = 1 << 11,
    BTN_TRIANGLE = 1 << 12,
    BTN_CIRCLE   = 1 << 13,
    BTN_CROSS    = 1 << 14,
    BTN_SQUARE   = 1 << 15
};

class PS1Pad {
public:
    PS1Pad();
    void reset();
    void reset_transfer();

    void set_button(PadButton btn, bool pressed);
    void set_raw_buttons(u16 active_low_mask);
    u16  get_buttons() const { return m_buttons; }
    bool is_pressed(PadButton btn) const { return (m_buttons & static_cast<u16>(btn)) == 0; }

    void set_analog_left(u8 x, u8 y);
    void set_analog_right(u8 x, u8 y);
    void set_analog_mode(bool analog) { m_is_analog = analog; }
    bool is_analog() const { return m_is_analog; }

    void set_connected(bool connected) { m_connected = connected; }
    bool is_connected() const { return m_connected; }

    u8 exchange_byte(u8 tx_byte);
    u8 exchange_byte(u8 tx_byte, bool& out_ack);

private:
    u16 m_buttons;
    u8 m_left_x, m_left_y;
    u8 m_right_x, m_right_y;
    u8 m_state;
    bool m_is_analog;
    bool m_connected;
};

} // namespace PS1
