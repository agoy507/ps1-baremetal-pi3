#pragma once

#include "../types.h"

namespace Platform {

class SDDriver {
public:
    using ReadSectorFn  = bool (*)(u32 lba, u8* buffer, void* ctx);
    using WriteSectorFn = bool (*)(u32 lba, const u8* buffer, void* ctx);

    static bool init();
    static bool is_ready();
    static bool is_sdhc();

    static bool read_sector(u32 lba, u8* buffer);
    static bool read_sectors(u32 lba, u32 count, u8* buffer);
    static bool write_sector(u32 lba, const u8* buffer);

    static void set_mock_backend(ReadSectorFn read_fn, WriteSectorFn write_fn, void* ctx);
    static void clear_mock_backend();
};

} // namespace Platform
