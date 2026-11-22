#pragma once

#include "../types.h"

namespace Platform {

struct FAT32FileInfo {
    char name[128];
    u32  first_cluster;
    u32  file_size;
    bool is_directory;
};

class FAT32Reader {
public:
    static bool mount();
    static void unmount();
    static bool is_mounted();

    static bool find_file(const char* path, FAT32FileInfo& info);
    static u32  list_directory(const char* dir_path, FAT32FileInfo* out_entries, u32 max_entries);

    static bool read_file_chunk(const FAT32FileInfo& info, u32 offset, u8* buffer, u32 length);
    static bool write_file_chunk(const FAT32FileInfo& info, u32 offset, const u8* buffer, u32 length);
};

} // namespace Platform
