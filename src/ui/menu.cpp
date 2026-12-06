#include "menu.h"
#include "../cdrom/iso_reader.h"
#include "../platform/runtime.h"

namespace UI {

namespace {

static constexpr u32 MAX_SCAN_ENTRIES = 128u;
static MenuItem                s_items[MAX_MENU_ITEMS];
static Platform::FAT32FileInfo s_scan_buf[MAX_SCAN_ENTRIES];
static char                    s_cue_bins[MAX_MENU_ITEMS][128];
static char                    s_cue_stems[MAX_MENU_ITEMS][64];
static u32                     s_cue_count = 0u;
static u32                     s_item_count = 0u;
static u16                     s_prev_buttons = 0xFFFFu;
static char                    s_menu_cue_buf[2048];

// Standard IBM BIOS 8x8 ASCII bitmap font (0x20..0x7E)
static const u8 k_font8x8[95][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, // '!'
    {0x6C,0x6C,0x6C,0x00,0x00,0x00,0x00,0x00}, // '"'
    {0x6C,0x6C,0xFE,0x6C,0xFE,0x6C,0x6C,0x00}, // '#'
    {0x30,0x7C,0xC0,0x78,0x0C,0xF8,0x30,0x00}, // '$'
    {0x00,0xC6,0xCC,0x18,0x30,0x66,0xC6,0x00}, // '%'
    {0x38,0x6C,0x38,0x76,0xDC,0xCC,0x76,0x00}, // '&'
    {0x60,0x60,0xC0,0x00,0x00,0x00,0x00,0x00}, // '\''
    {0x18,0x30,0x60,0x60,0x60,0x30,0x18,0x00}, // '('
    {0x60,0x30,0x18,0x18,0x18,0x30,0x60,0x00}, // ')'
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, // '*'
    {0x00,0x30,0x30,0xFC,0x30,0x30,0x00,0x00}, // '+'
    {0x00,0x00,0x00,0x00,0x00,0x30,0x30,0x60}, // ','
    {0x00,0x00,0x00,0xFC,0x00,0x00,0x00,0x00}, // '-'
    {0x00,0x00,0x00,0x00,0x00,0x30,0x30,0x00}, // '.'
    {0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0x00}, // '/'
    {0x7C,0xC6,0xCE,0xDE,0xF6,0xE6,0x7C,0x00}, // '0'
    {0x30,0x70,0x30,0x30,0x30,0x30,0xFC,0x00}, // '1'
    {0x78,0xCC,0x0C,0x38,0x60,0xCC,0xFC,0x00}, // '2'
    {0x78,0xCC,0x0C,0x38,0x0C,0xCC,0x78,0x00}, // '3'
    {0x1C,0x3C,0x6C,0xCC,0xFE,0x0C,0x1E,0x00}, // '4'
    {0xFC,0xC0,0xF8,0x0C,0x0C,0xCC,0x78,0x00}, // '5'
    {0x38,0x60,0xC0,0xF8,0xCC,0xCC,0x78,0x00}, // '6'
    {0xFC,0xCC,0x0C,0x18,0x30,0x30,0x30,0x00}, // '7'
    {0x78,0xCC,0xCC,0x78,0xCC,0xCC,0x78,0x00}, // '8'
    {0x78,0xCC,0xCC,0x7C,0x0C,0x18,0x70,0x00}, // '9'
    {0x00,0x30,0x30,0x00,0x00,0x30,0x30,0x00}, // ':'
    {0x00,0x30,0x30,0x00,0x00,0x30,0x30,0x60}, // ';'
    {0x18,0x30,0x60,0xC0,0x60,0x30,0x18,0x00}, // '<'
    {0x00,0x00,0xFC,0x00,0x00,0xFC,0x00,0x00}, // '='
    {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00}, // '>'
    {0x78,0xCC,0x0C,0x18,0x30,0x00,0x30,0x00}, // '?'
    {0x7C,0xC6,0xDE,0xDE,0xDE,0xC0,0x78,0x00}, // '@'
    {0x30,0x78,0xCC,0xCC,0xFC,0xCC,0xCC,0x00}, // 'A'
    {0xFC,0x66,0x66,0x7C,0x66,0x66,0xFC,0x00}, // 'B'
    {0x3C,0x66,0xC0,0xC0,0xC0,0x66,0x3C,0x00}, // 'C'
    {0xF8,0x6C,0x66,0x66,0x66,0x6C,0xF8,0x00}, // 'D'
    {0xFE,0x62,0x68,0x78,0x68,0x62,0xFE,0x00}, // 'E'
    {0xFE,0x62,0x68,0x78,0x68,0x60,0xF0,0x00}, // 'F'
    {0x3C,0x66,0xC0,0xC0,0xCE,0x66,0x3E,0x00}, // 'G'
    {0xCC,0xCC,0xCC,0xFC,0xCC,0xCC,0xCC,0x00}, // 'H'
    {0x78,0x30,0x30,0x30,0x30,0x30,0x78,0x00}, // 'I'
    {0x1E,0x0C,0x0C,0x0C,0xCC,0xCC,0x78,0x00}, // 'J'
    {0xE6,0x66,0x6C,0x78,0x6C,0x66,0xE6,0x00}, // 'K'
    {0xF0,0x60,0x60,0x60,0x62,0x66,0xFE,0x00}, // 'L'
    {0xC6,0xEE,0xFE,0xFE,0xD6,0xC6,0xC6,0x00}, // 'M'
    {0xC6,0xE6,0xF6,0xDE,0xCE,0xC6,0xC6,0x00}, // 'N'
    {0x38,0x6C,0xC6,0xC6,0xC6,0x6C,0x38,0x00}, // 'O'
    {0xFC,0x66,0x66,0x7C,0x60,0x60,0xF0,0x00}, // 'P'
    {0x78,0xCC,0xCC,0xCC,0xDC,0x78,0x1C,0x00}, // 'Q'
    {0xFC,0x66,0x66,0x7C,0x6C,0x66,0xE6,0x00}, // 'R'
    {0x78,0xCC,0xE0,0x70,0x1C,0xCC,0x78,0x00}, // 'S'
    {0xFC,0xB4,0x30,0x30,0x30,0x30,0x78,0x00}, // 'T'
    {0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xFC,0x00}, // 'U'
    {0xCC,0xCC,0xCC,0xCC,0xCC,0x78,0x30,0x00}, // 'V'
    {0xC6,0xC6,0xC6,0xD6,0xFE,0xEE,0xC6,0x00}, // 'W'
    {0xC6,0xC6,0x6C,0x38,0x6C,0xC6,0xC6,0x00}, // 'X'
    {0xCC,0xCC,0xCC,0x78,0x30,0x30,0x78,0x00}, // 'Y'
    {0xFE,0xC6,0x8C,0x18,0x32,0x66,0xFE,0x00}, // 'Z'
    {0x78,0x60,0x60,0x60,0x60,0x60,0x78,0x00}, // '['
    {0xC0,0x60,0x30,0x18,0x0C,0x06,0x02,0x00}, // '\'
    {0x78,0x18,0x18,0x18,0x18,0x18,0x78,0x00}, // ']'
    {0x10,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00}, // '^'
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, // '_'
    {0x30,0x30,0x18,0x00,0x00,0x00,0x00,0x00}, // '`'
    {0x00,0x00,0x78,0x0C,0x7C,0xCC,0x76,0x00}, // 'a'
    {0xE0,0x60,0x60,0x7C,0x66,0x66,0xDC,0x00}, // 'b'
    {0x00,0x00,0x78,0xCC,0xC0,0xCC,0x78,0x00}, // 'c'
    {0x1C,0x0C,0x0C,0x7C,0xCC,0xCC,0x76,0x00}, // 'd'
    {0x00,0x00,0x78,0xCC,0xFC,0xC0,0x78,0x00}, // 'e'
    {0x38,0x6C,0x60,0xF0,0x60,0x60,0xF0,0x00}, // 'f'
    {0x00,0x00,0x76,0xCC,0xCC,0x7C,0x0C,0xF8}, // 'g'
    {0xE0,0x60,0x6C,0x76,0x66,0x66,0xE6,0x00}, // 'h'
    {0x30,0x00,0x70,0x30,0x30,0x30,0x78,0x00}, // 'i'
    {0x0C,0x00,0x0C,0x0C,0x0C,0xCC,0xCC,0x78}, // 'j'
    {0xE0,0x60,0x66,0x6C,0x78,0x6C,0xE6,0x00}, // 'k'
    {0x70,0x30,0x30,0x30,0x30,0x30,0x78,0x00}, // 'l'
    {0x00,0x00,0xCC,0xFE,0xFE,0xD6,0xC6,0x00}, // 'm'
    {0x00,0x00,0xF8,0xCC,0xCC,0xCC,0xCC,0x00}, // 'n'
    {0x00,0x00,0x78,0xCC,0xCC,0xCC,0x78,0x00}, // 'o'
    {0x00,0x00,0xDC,0x66,0x66,0x7C,0x60,0xF0}, // 'p'
    {0x00,0x00,0x76,0xCC,0xCC,0x7C,0x0C,0x1E}, // 'q'
    {0x00,0x00,0xDC,0x76,0x66,0x60,0xF0,0x00}, // 'r'
    {0x00,0x00,0x7C,0xC0,0x78,0x0C,0xF8,0x00}, // 's'
    {0x10,0x30,0x7C,0x30,0x30,0x34,0x18,0x00}, // 't'
    {0x00,0x00,0xCC,0xCC,0xCC,0xCC,0x76,0x00}, // 'u'
    {0x00,0x00,0xCC,0xCC,0xCC,0x78,0x30,0x00}, // 'v'
    {0x00,0x00,0xC6,0xD6,0xFE,0xFE,0x6C,0x00}, // 'w'
    {0x00,0x00,0xC6,0x6C,0x38,0x6C,0xC6,0x00}, // 'x'
    {0x00,0x00,0xCC,0xCC,0xCC,0x7C,0x0C,0xF8}, // 'y'
    {0x00,0x00,0xFC,0x98,0x30,0x64,0xFC,0x00}, // 'z'
    {0x1C,0x30,0x30,0xE0,0x30,0x30,0x1C,0x00}, // '{'
    {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00}, // '|'
    {0xE0,0x30,0x30,0x1C,0x30,0x30,0xE0,0x00}, // '}'
    {0x76,0xDC,0x00,0x00,0x00,0x00,0x00,0x00}  // '~'
};

static char to_lower_ch(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

static u32 str_len(const char* s) {
    u32 n = 0;
    while (s && s[n] != '\0') ++n;
    return n;
}

static void copy_str(char* dst, u32 cap, const char* src) {
    if (!dst || cap == 0u) return;
    u32 i = 0;
    while (src && i + 1u < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

static void concat_path(char* dst, u32 cap, const char* prefix, const char* name) {
    if (!dst || cap == 0u) return;
    u32 pos = 0;
    while (prefix && prefix[pos] != '\0' && pos + 1u < cap) {
        dst[pos] = prefix[pos];
        ++pos;
    }
    u32 j = 0;
    while (name && name[j] != '\0' && pos + 1u < cap) {
        dst[pos++] = name[j++];
    }
    dst[pos] = '\0';
}

static bool ends_with_nocase(const char* str, const char* suffix) {
    u32 slen = str_len(str);
    u32 xlen = str_len(suffix);
    if (slen < xlen) return false;
    const char* tail = str + (slen - xlen);
    for (u32 i = 0; i < xlen; ++i) {
        if (to_lower_ch(tail[i]) != to_lower_ch(suffix[i])) return false;
    }
    return true;
}

static bool str_eq_nocase_menu(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a != '\0' && *b != '\0') {
        if (to_lower_ch(*a) != to_lower_ch(*b)) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static void extract_stem(const char* name, char* out_stem, u32 cap) {
    if (!out_stem || cap == 0u) return;
    u32 len = str_len(name);
    u32 dot = len;
    for (u32 i = len; i > 0u; --i) {
        if (name[i - 1u] == '.') {
            dot = i - 1u;
            break;
        }
    }
    u32 n = (dot < cap - 1u) ? dot : (cap - 1u);
    for (u32 i = 0; i < n; ++i) {
        out_stem[i] = name[i];
    }
    out_stem[n] = '\0';
}

static bool is_supported_game_file(const char* name) {
    return ends_with_nocase(name, ".bin") ||
           ends_with_nocase(name, ".iso") ||
           ends_with_nocase(name, ".img") ||
           ends_with_nocase(name, ".cue");
}

static void fill_rect(u32* buf, u32 pitch_px, s32 x, s32 y, s32 w, s32 h, u32 color) {
    if (w <= 0 || h <= 0) return;
    s32 x0 = (x < 0) ? 0 : x;
    s32 y0 = (y < 0) ? 0 : y;
    s32 x1 = ((x + w) > static_cast<s32>(SCREEN_720P_WIDTH)) ? static_cast<s32>(SCREEN_720P_WIDTH) : (x + w);
    s32 y1 = ((y + h) > static_cast<s32>(SCREEN_720P_HEIGHT)) ? static_cast<s32>(SCREEN_720P_HEIGHT) : (y + h);
    for (s32 py = y0; py < y1; ++py) {
        u32* row = &buf[static_cast<u32>(py) * pitch_px];
        for (s32 px = x0; px < x1; ++px) {
            row[px] = color;
        }
    }
}

static void draw_char_2x(u32* buf, u32 pitch_px, s32 x, s32 y, char ch, u32 color) {
    u8 idx = static_cast<u8>(ch);
    if (idx < 0x20u || idx > 0x7Eu) {
        idx = '?';
    }
    const u8* glyph = k_font8x8[idx - 0x20u];
    for (s32 row = 0; row < 8; ++row) {
        u8 bits = glyph[row];
        for (s32 col = 0; col < 8; ++col) {
            if ((bits & (0x80u >> col)) != 0u) {
                fill_rect(buf, pitch_px, x + col * 2, y + row * 2, 2, 2, color);
            }
        }
    }
}

static void draw_text_2x(u32* buf, u32 pitch_px, s32 x, s32 y, const char* text, u32 color, s32 max_chars = 80) {
    if (!text) return;
    s32 cx = x;
    for (s32 i = 0; i < max_chars && text[i] != '\0'; ++i) {
        if (cx + 16 > static_cast<s32>(SCREEN_720P_WIDTH)) break;
        draw_char_2x(buf, pitch_px, cx, y, text[i], color);
        cx += 16;
    }
}

} // namespace

void GameMenu::init() {
    memset(s_items, 0, sizeof(s_items));
    s_item_count = 0u;
    s_prev_buttons = 0xFFFFu;

    // Entry 0: Boot directly into PS1 BIOS (CD Player / Memory Card manager)
    MenuItem& bios = s_items[s_item_count++];
    copy_str(bios.title, sizeof(bios.title), "Boot PS1 BIOS (CD Player / Memory Card)");
    copy_str(bios.path, sizeof(bios.path), "bios/SCPH7001.BIN");
    bios.is_bios_entry = true;

    if (!Platform::FAT32Reader::is_mounted()) {
        return;
    }

    u32 found = Platform::FAT32Reader::list_directory("games", s_scan_buf, MAX_SCAN_ENTRIES);
    s_cue_count = 0u;
    for (u32 i = 0; i < found && s_cue_count < MAX_MENU_ITEMS; ++i) {
        if (s_scan_buf[i].is_directory || !ends_with_nocase(s_scan_buf[i].name, ".cue")) {
            continue;
        }
        extract_stem(s_scan_buf[i].name, s_cue_stems[s_cue_count], sizeof(s_cue_stems[0]));
        s_cue_bins[s_cue_count][0] = '\0';
        u32 read_len = (s_scan_buf[i].file_size < sizeof(s_menu_cue_buf) - 1u)
            ? s_scan_buf[i].file_size
            : static_cast<u32>(sizeof(s_menu_cue_buf) - 1u);
        if (read_len > 0u &&
            Platform::FAT32Reader::read_file_chunk(s_scan_buf[i], 0u, reinterpret_cast<u8*>(s_menu_cue_buf), read_len)) {
            s_menu_cue_buf[read_len] = '\0';
            PS1::ISOReader::parse_cue_bin_filename(s_menu_cue_buf, read_len, s_cue_bins[s_cue_count], sizeof(s_cue_bins[0]));
        }
        ++s_cue_count;
    }

    for (u32 i = 0; i < found && s_item_count < MAX_MENU_ITEMS; ++i) {
        if (s_scan_buf[i].is_directory || !is_supported_game_file(s_scan_buf[i].name)) {
            continue;
        }
        if (ends_with_nocase(s_scan_buf[i].name, ".bin") || ends_with_nocase(s_scan_buf[i].name, ".img")) {
            char stem[64];
            extract_stem(s_scan_buf[i].name, stem, sizeof(stem));
            bool covered_by_cue = false;
            for (u32 c = 0; c < s_cue_count; ++c) {
                if ((s_cue_bins[c][0] != '\0' && str_eq_nocase_menu(s_scan_buf[i].name, s_cue_bins[c])) ||
                    str_eq_nocase_menu(stem, s_cue_stems[c])) {
                    covered_by_cue = true;
                    break;
                }
            }
            if (covered_by_cue) continue;
        }
        MenuItem& item = s_items[s_item_count++];
        copy_str(item.title, sizeof(item.title), s_scan_buf[i].name);
        concat_path(item.path, sizeof(item.path), "games/", s_scan_buf[i].name);
        item.file_info = s_scan_buf[i];
        item.is_bios_entry = false;
    }
}

void GameMenu::reset_input_state(u16 current_buttons) {
    s_prev_buttons = current_buttons;
}

u32 GameMenu::get_item_count() {
    return s_item_count;
}

const MenuItem* GameMenu::get_item(u32 index) {
    if (index >= s_item_count) return nullptr;
    return &s_items[index];
}

bool GameMenu::has_games() {
    return s_item_count > 1u;
}

void GameMenu::render(Framebuffer720p& fb, int selected_index) {
    u32* buf = fb.get_raw_buffer();
    u32 pitch_bytes = fb.get_pitch();
    if (!buf || pitch_bytes < SCREEN_720P_WIDTH * 4u) return;

    u32 pitch_px = pitch_bytes >> 2;

    // Clear full 720p background
    fill_rect(buf, pitch_px, 0, 0, SCREEN_720P_WIDTH, SCREEN_720P_HEIGHT, 0xFF101420u);

    // Header bar + accent divider
    fill_rect(buf, pitch_px, 0, 0, SCREEN_720P_WIDTH, 84, 0xFF1A2236u);
    fill_rect(buf, pitch_px, 0, 84, SCREEN_720P_WIDTH, 3, 0xFF3B82F6u);
    draw_text_2x(buf, pitch_px, 48, 34, "PS1 BARE-METAL PI3 - GAME SELECTOR", 0xFFF8FAFCu);

    if (Platform::FAT32Reader::is_mounted()) {
        draw_text_2x(buf, pitch_px, 1120, 34, "SD: OK", 0xFF4ADE80u);
    } else {
        draw_text_2x(buf, pitch_px, 1056, 34, "SD: NO CARD", 0xFFFBBF24u);
    }

    // Clamp selection & scroll window (max 14 visible rows)
    u32 count = s_item_count;
    if (count > 0u) {
        if (selected_index < 0) selected_index = 0;
        if (static_cast<u32>(selected_index) >= count) {
            selected_index = static_cast<int>(count - 1u);
        }
    }

    constexpr u32 kVisibleRows = 14u;
    u32 sel_u = (count > 0u) ? static_cast<u32>(selected_index) : 0u;
    u32 first_visible = 0u;
    if (sel_u >= kVisibleRows) {
        first_visible = sel_u - kVisibleRows + 1u;
    }

    for (u32 row = 0; row < kVisibleRows && (first_visible + row) < count; ++row) {
        u32 idx = first_visible + row;
        s32 y = 108 + static_cast<s32>(row) * 36;
        bool active = (idx == sel_u);

        u32 bg = active ? 0xFF2563EBu : ((row & 1u) ? 0xFF181E2Eu : 0xFF141926u);
        u32 fg = active ? 0xFFFFFFFFu : 0xFFCBD5E1u;
        fill_rect(buf, pitch_px, 48, y, SCREEN_720P_WIDTH - 96, 32, bg);

        if (active) {
            draw_text_2x(buf, pitch_px, 60, y + 8, ">", 0xFFFACC15u, 1);
        }
        draw_text_2x(buf, pitch_px, 84, y + 8, s_items[idx].title, fg, 60);

        const char* tag = s_items[idx].is_bios_entry ? "[BIOS]" : "[GAME]";
        u32 tag_col = active ? 0xFFDBEAFEu : 0xFF64748Bu;
        draw_text_2x(buf, pitch_px, 1120, y + 8, tag, tag_col, 6);
    }

    // Footer bar + controls legend
    fill_rect(buf, pitch_px, 0, 644, SCREEN_720P_WIDTH, 76, 0xFF1A2236u);
    fill_rect(buf, pitch_px, 0, 641, SCREEN_720P_WIDTH, 3, 0xFF334155u);
    draw_text_2x(buf, pitch_px, 48, 672,
                 "[UP/DOWN] SELECT  [X/START] LAUNCH  [SELECT+START] MENU", 0xFF94A3B8u);

    memory_barrier();
}

void GameMenu::handle_input(const PS1::PS1Pad& pad, int& selected_index, bool& game_launched) {
    u16 cur = pad.get_buttons();
    u16 newly_pressed = static_cast<u16>((~cur) & s_prev_buttons);
    s_prev_buttons = cur;

    if (s_item_count == 0u) return;

    if (selected_index < 0) selected_index = 0;
    if (static_cast<u32>(selected_index) >= s_item_count) {
        selected_index = static_cast<int>(s_item_count - 1u);
    }

    if ((newly_pressed & PS1::BTN_UP) != 0u) {
        selected_index = (selected_index == 0)
            ? static_cast<int>(s_item_count - 1u)
            : (selected_index - 1);
    } else if ((newly_pressed & PS1::BTN_DOWN) != 0u) {
        selected_index = (static_cast<u32>(selected_index + 1) >= s_item_count)
            ? 0
            : (selected_index + 1);
    }

    if ((newly_pressed & (PS1::BTN_CROSS | PS1::BTN_START)) != 0u) {
        game_launched = true;
    }
}

} // namespace UI
