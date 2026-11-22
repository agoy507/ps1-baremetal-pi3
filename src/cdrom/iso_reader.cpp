#include "iso_reader.h"
#include "../platform/runtime.h"

namespace PS1 {

namespace {

static char s_cue_scratch[4096];
static u8   s_raw_sector_scratch[2352] __attribute__((aligned(4)));

static char to_lower_ch(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

static bool ends_with_nocase(const char* str, const char* suffix) {
    u32 slen = 0;
    u32 xlen = 0;
    while (str && str[slen] != '\0') ++slen;
    while (suffix && suffix[xlen] != '\0') ++xlen;
    if (slen < xlen) return false;
    const char* tail = str + (slen - xlen);
    for (u32 i = 0; i < xlen; ++i) {
        if (to_lower_ch(tail[i]) != to_lower_ch(suffix[i])) return false;
    }
    return true;
}

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool has_sync_header(const u8* buf) {
    if (buf[0] != 0x00u || buf[11] != 0x00u) return false;
    for (u32 i = 1u; i <= 10u; ++i) {
        if (buf[i] != 0xFFu) return false;
    }
    return true;
}

} // namespace

u8 ISOReader::bcd_to_dec(u8 bcd) {
    u8 hi = static_cast<u8>((bcd >> 4) & 0x0Fu);
    u8 lo = static_cast<u8>(bcd & 0x0Fu);
    if (hi > 9u) hi = 9u;
    if (lo > 9u) lo = 9u;
    return static_cast<u8>(hi * 10u + lo);
}

u8 ISOReader::dec_to_bcd(u8 dec) {
    if (dec > 99u) dec = 99u;
    return static_cast<u8>(((dec / 10u) << 4) | (dec % 10u));
}

u32 ISOReader::msf_to_lba(u8 m, u8 s, u8 f) {
    // 1 second = 75 frames/sectors, 1 minute = 60 seconds = 4500 frames
    // 2-second pregap offset (150 sectors)
    u32 lba = (static_cast<u32>(m) * 60u * 75u) + (static_cast<u32>(s) * 75u) + static_cast<u32>(f);
    return (lba >= 150u) ? (lba - 150u) : 0u;
}

void ISOReader::lba_to_msf(u32 lba, u8& m, u8& s, u8& f) {
    u32 temp = lba + 150u;
    f = static_cast<u8>(temp % 75u);
    temp /= 75u;
    s = static_cast<u8>(temp % 60u);
    m = static_cast<u8>(temp / 60u);
}

bool ISOReader::parse_iso_header(const u8* sector_data) {
    if (!sector_data) return false;
    // Check ISO9660 Volume Descriptor signature "CD001" at offset 1
    return sector_data[1] == 'C' && sector_data[2] == 'D' &&
           sector_data[3] == '0' && sector_data[4] == '0' && sector_data[5] == '1';
}

bool ISOReader::parse_cue_bin_filename(const char* cue_text, u32 cue_len, char* out_name, u32 out_cap) {
    if (!cue_text || !out_name || out_cap < 2u) return false;
    out_name[0] = '\0';

    u32 i = 0;
    while (i < cue_len) {
        while (i < cue_len && is_space(cue_text[i])) ++i;
        if (i + 5u <= cue_len &&
            to_lower_ch(cue_text[i + 0u]) == 'f' &&
            to_lower_ch(cue_text[i + 1u]) == 'i' &&
            to_lower_ch(cue_text[i + 2u]) == 'l' &&
            to_lower_ch(cue_text[i + 3u]) == 'e' &&
            is_space(cue_text[i + 4u])) {
            i += 4u;
            while (i < cue_len && (cue_text[i] == ' ' || cue_text[i] == '\t')) ++i;
            if (i >= cue_len) return false;

            u32 start = i;
            u32 end = i;
            if (cue_text[i] == '"') {
                ++i;
                start = i;
                while (i < cue_len && cue_text[i] != '"' && cue_text[i] != '\r' && cue_text[i] != '\n') {
                    ++i;
                }
                end = i;
            } else {
                while (i < cue_len && !is_space(cue_text[i])) {
                    ++i;
                }
                end = i;
            }

            // Strip any leading folder path components
            u32 base = start;
            for (u32 k = start; k < end; ++k) {
                if (cue_text[k] == '/' || cue_text[k] == '\\') {
                    base = k + 1u;
                }
            }

            if (end <= base) return false;
            u32 name_len = end - base;
            if (name_len + 1u > out_cap) {
                name_len = out_cap - 1u;
            }
            for (u32 k = 0; k < name_len; ++k) {
                out_name[k] = cue_text[base + k];
            }
            out_name[name_len] = '\0';
            return true;
        }

        // Advance to next line
        while (i < cue_len && cue_text[i] != '\n') ++i;
        if (i < cue_len) ++i;
    }

    return false;
}

CDDiscImage::CDDiscImage()
    : m_mounted(false),
      m_is_fat32(false),
      m_raw_2352(false),
      m_sector_count(0u),
      m_file_info{},
      m_mem_data(nullptr),
      m_mem_size(0u)
{
}

void CDDiscImage::unmount() {
    m_mounted = false;
    m_is_fat32 = false;
    m_raw_2352 = false;
    m_sector_count = 0u;
    memset(&m_file_info, 0, sizeof(m_file_info));
    m_mem_data = nullptr;
    m_mem_size = 0u;
}

bool CDDiscImage::mount_memory(const u8* data, u32 size, bool is_raw_2352) {
    unmount();
    if (!data || size < (is_raw_2352 ? 2352u : 2048u)) return false;

    u32 stride = is_raw_2352 ? 2352u : 2048u;
    u32 sectors = size / stride;
    if (sectors == 0u || sectors > 0x180000u) return false;

    m_mounted = true;
    m_is_fat32 = false;
    m_raw_2352 = is_raw_2352;
    m_sector_count = sectors;
    m_mem_data = data;
    m_mem_size = size;
    return true;
}

bool CDDiscImage::mount_fat32(const Platform::FAT32FileInfo& file_info) {
    unmount();
    if (!Platform::FAT32Reader::is_mounted()) return false;

    Platform::FAT32FileInfo target = file_info;
    if (ends_with_nocase(file_info.name, ".cue")) {
        u32 read_len = (file_info.file_size < sizeof(s_cue_scratch) - 1u)
            ? file_info.file_size
            : static_cast<u32>(sizeof(s_cue_scratch) - 1u);
        if (read_len == 0u ||
            !Platform::FAT32Reader::read_file_chunk(file_info, 0u, reinterpret_cast<u8*>(s_cue_scratch), read_len)) {
            return false;
        }
        s_cue_scratch[read_len] = '\0';

        char bin_name[128];
        if (!ISOReader::parse_cue_bin_filename(s_cue_scratch, read_len, bin_name, sizeof(bin_name))) {
            return false;
        }

        char games_path[160] = "games/";
        u32 pos = 6u;
        for (u32 i = 0; bin_name[i] != '\0' && pos + 1u < sizeof(games_path); ++i) {
            games_path[pos++] = bin_name[i];
        }
        games_path[pos] = '\0';

        if (!Platform::FAT32Reader::find_file(games_path, target) &&
            !Platform::FAT32Reader::find_file(bin_name, target)) {
            return false;
        }
    }

    if (target.is_directory || target.file_size < 2048u) return false;

    u8 probe[16] = {};
    if (!Platform::FAT32Reader::read_file_chunk(target, 0u, probe, sizeof(probe))) {
        return false;
    }

    bool raw = has_sync_header(probe) ||
               (target.file_size >= 2352u &&
                (target.file_size % 2352u) == 0u &&
                (target.file_size % 2048u) != 0u);

    u32 stride = raw ? 2352u : 2048u;
    u32 sectors = target.file_size / stride;
    if (sectors == 0u || sectors > 0x180000u) return false;

    m_mounted = true;
    m_is_fat32 = true;
    m_raw_2352 = raw;
    m_sector_count = sectors;
    m_file_info = target;
    return true;
}

bool CDDiscImage::read_raw_bytes(u32 byte_offset, u8* dst, u32 length) const {
    if (!m_mounted || !dst || length == 0u) return false;
    if (m_is_fat32) {
        return Platform::FAT32Reader::read_file_chunk(m_file_info, byte_offset, dst, length);
    }
    if (!m_mem_data || byte_offset > m_mem_size || length > (m_mem_size - byte_offset)) {
        return false;
    }
    memcpy(dst, m_mem_data + byte_offset, length);
    return true;
}

bool CDDiscImage::read_sector_2048(u32 lba, u8* out_2048) const {
    if (!m_mounted || !out_2048 || lba >= m_sector_count) return false;
    if (!m_raw_2352) {
        return read_raw_bytes(lba * 2048u, out_2048, 2048u);
    }

    u32 base = lba * 2352u;
    if (!read_raw_bytes(base, s_raw_sector_scratch, 2352u)) {
        return false;
    }
    u32 data_off = (s_raw_sector_scratch[15] == 0x01u) ? 16u : 24u;
    memcpy(out_2048, &s_raw_sector_scratch[data_off], 2048u);
    return true;
}

bool CDDiscImage::read_sector_2340(u32 lba, u8* out_2340) const {
    if (!m_mounted || !out_2340 || lba >= m_sector_count) return false;
    if (m_raw_2352) {
        return read_raw_bytes(lba * 2352u + 12u, out_2340, 2340u);
    }

    memset(out_2340, 0, 2340u);
    u8 m = 0, s = 0, f = 0;
    ISOReader::lba_to_msf(lba, m, s, f);
    out_2340[0] = ISOReader::dec_to_bcd(m);
    out_2340[1] = ISOReader::dec_to_bcd(s);
    out_2340[2] = ISOReader::dec_to_bcd(f);
    out_2340[3] = 0x02u; // Mode 2

    return read_raw_bytes(lba * 2048u, &out_2340[12], 2048u);
}

} // namespace PS1
