#pragma once

#include "../types.h"
#include "../platform/framebuffer.h"
#include "../pad/ps1_pad.h"
#include "../storage/fat32.h"

namespace UI {

static constexpr u32 MAX_MENU_ITEMS = 64u;

struct MenuItem {
    char                    title[64];
    char                    path[128];
    Platform::FAT32FileInfo file_info;
    bool                    is_bios_entry;
};

class GameMenu {
public:
    static void init();
    static void reset_input_state(u16 current_buttons = 0u);

    static u32             get_item_count();
    static const MenuItem* get_item(u32 index);
    static bool            has_games();

    static void render(Framebuffer720p& fb, int selected_index);
    static void handle_input(const PS1::PS1Pad& pad, int& selected_index, bool& game_launched);
};

} // namespace UI
