#pragma once

#include "../types.h"
#include "../storage/fat32.h"

namespace PS1 {

struct CDTrack {
    u32  lba_start;
    u32  sector_count;
    bool is_audio;
};

class ISOReader {
public:
    static bool parse_iso_header(const u8* sector_data);
    static u32  msf_to_lba(u8 m, u8 s, u8 f);
    static void lba_to_msf(u32 lba, u8& m, u8& s, u8& f);
    static u8   bcd_to_dec(u8 bcd);
    static u8   dec_to_bcd(u8 dec);
    static bool parse_cue_bin_filename(const char* cue_text, u32 cue_len, char* out_name, u32 out_cap);
};

class CDDiscImage {
public:
    CDDiscImage();

    bool mount_fat32(const Platform::FAT32FileInfo& file_info);
    bool mount_memory(const u8* data, u32 size, bool is_raw_2352);
    void unmount();

    bool is_mounted() const      { return m_mounted; }
    bool is_raw_2352() const     { return m_raw_2352; }
    u32  get_sector_count() const { return m_sector_count; }

    bool read_sector_2048(u32 lba, u8* out_2048) const;
    bool read_sector_2340(u32 lba, u8* out_2340) const;

private:
    bool                    m_mounted;
    bool                    m_is_fat32;
    bool                    m_raw_2352;
    u32                     m_sector_count;
    Platform::FAT32FileInfo m_file_info;
    const u8*               m_mem_data;
    u32                     m_mem_size;

    bool read_raw_bytes(u32 byte_offset, u8* dst, u32 length) const;
};

} // namespace PS1
