#include "fat32.h"
#include "sd_driver.h"
#include "../platform/runtime.h"

namespace Platform {

namespace {

static bool s_mounted = false;
static u32  s_part_lba = 0;
static u32  s_fat_lba = 0;
static u32  s_data_lba = 0;
static u32  s_sectors_per_cluster = 0;
static u32  s_sectors_per_fat = 0;
static u32  s_root_cluster = 0;
static u32  s_total_clusters = 0;

static u8   s_fat_cache[512] __attribute__((aligned(4)));
static u32  s_fat_cache_lba = 0xFFFFFFFFu;
static u8   s_sec_buf[512] __attribute__((aligned(4)));

struct ClusterCursor {
    u32 first_cluster;
    u32 cluster_index;
    u32 cluster_num;
};
static constexpr u32 MAX_CLUSTER_CURSORS = 4u;
static ClusterCursor s_cluster_cursors[MAX_CLUSTER_CURSORS];
static u32           s_cursor_rr = 0u;

static void reset_cluster_cursors() {
    for (u32 i = 0; i < MAX_CLUSTER_CURSORS; ++i) {
        s_cluster_cursors[i] = {0u, 0u, 0u};
    }
    s_cursor_rr = 0u;
}

static inline u16 read_le16(const u8* p) {
    u16 v = 0;
    __builtin_memcpy(&v, p, sizeof(v));
    return v;
}

static inline u32 read_le32(const u8* p) {
    u32 v = 0;
    __builtin_memcpy(&v, p, sizeof(v));
    return v;
}

static char to_lower_ascii(char c) {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c + ('a' - 'A'));
    }
    return c;
}

static bool str_eq_nocase(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a != '\0' && *b != '\0') {
        if (to_lower_ascii(*a) != to_lower_ascii(*b)) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static void copy_str_bounded(char* dst, u32 cap, const char* src) {
    if (!dst || cap == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    u32 i = 0;
    while (i + 1u < cap && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

static u8 calc_sfn_checksum(const u8 sfn[11]) {
    u8 sum = 0;
    for (u32 i = 0; i < 11u; ++i) {
        sum = static_cast<u8>(((sum & 1u) ? 0x80u : 0u) + (sum >> 1) + sfn[i]);
    }
    return sum;
}

static void format_sfn(const u8 sfn[11], char out[13]) {
    u32 pos = 0;
    u32 base_len = 8u;
    while (base_len > 0u && sfn[base_len - 1u] == ' ') {
        --base_len;
    }
    for (u32 i = 0; i < base_len; ++i) {
        u8 ch = sfn[i];
        if (i == 0u && ch == 0x05u) ch = 0xE5u;
        out[pos++] = static_cast<char>(ch);
    }

    u32 ext_len = 3u;
    while (ext_len > 0u && sfn[8u + ext_len - 1u] == ' ') {
        --ext_len;
    }
    if (ext_len > 0u) {
        out[pos++] = '.';
        for (u32 i = 0; i < ext_len; ++i) {
            out[pos++] = static_cast<char>(sfn[8u + i]);
        }
    }
    out[pos] = '\0';
}

static bool try_parse_vbr(u32 part_lba, const u8* sec) {
    if (read_le16(&sec[510]) != 0xAA55u) return false;

    u16 bytes_per_sector = read_le16(&sec[11]);
    u8  sectors_per_cluster = sec[13];
    u16 reserved_sectors = read_le16(&sec[14]);
    u8  num_fats = sec[16];
    u16 root_entries = read_le16(&sec[17]);
    u16 total_sec_16 = read_le16(&sec[19]);
    u16 fat_sz_16 = read_le16(&sec[22]);
    u32 total_sec_32 = read_le32(&sec[32]);
    u32 fat_sz_32 = read_le32(&sec[36]);
    u32 root_cluster = read_le32(&sec[44]);

    if (bytes_per_sector != 512u) return false;
    if (sectors_per_cluster == 0u || sectors_per_cluster > 128u) return false;
    if ((sectors_per_cluster & (sectors_per_cluster - 1u)) != 0u) return false;
    if (reserved_sectors == 0u || num_fats == 0u) return false;
    if (root_entries != 0u || fat_sz_16 != 0u || fat_sz_32 == 0u) return false;
    if (root_cluster < 2u) return false;

    u32 total_sectors = (total_sec_16 != 0u) ? total_sec_16 : total_sec_32;
    u64 fat_total_sectors = static_cast<u64>(num_fats) * fat_sz_32;
    u64 sys_sectors_64 = static_cast<u64>(reserved_sectors) + fat_total_sectors;
    if (sys_sectors_64 >= total_sectors) return false;
    u32 sys_sectors = static_cast<u32>(sys_sectors_64);

    u32 data_sectors = total_sectors - sys_sectors;
    u32 total_clusters = data_sectors / sectors_per_cluster;
    if (total_clusters < 1u) return false;

    s_part_lba = part_lba;
    s_fat_lba = part_lba + reserved_sectors;
    s_data_lba = part_lba + sys_sectors;
    s_sectors_per_cluster = sectors_per_cluster;
    s_sectors_per_fat = fat_sz_32;
    s_root_cluster = root_cluster;
    s_total_clusters = total_clusters;
    s_fat_cache_lba = 0xFFFFFFFFu;
    s_mounted = true;
    return true;
}

static u32 cluster_to_lba(u32 cluster) {
    return s_data_lba + (cluster - 2u) * s_sectors_per_cluster;
}

static u32 next_cluster(u32 cluster) {
    if (!s_mounted || cluster < 2u || cluster >= s_total_clusters + 2u) {
        return 0u;
    }

    u32 fat_sec_offset = cluster >> 7;
    if (fat_sec_offset >= s_sectors_per_fat) return 0u;

    u32 fat_lba = s_fat_lba + fat_sec_offset;
    if (s_fat_cache_lba != fat_lba) {
        if (!SDDriver::read_sector(fat_lba, s_fat_cache)) {
            s_fat_cache_lba = 0xFFFFFFFFu;
            return 0u;
        }
        s_fat_cache_lba = fat_lba;
    }

    u32 ent = read_le32(&s_fat_cache[(cluster & 127u) * 4u]) & 0x0FFFFFFFu;
    if (ent < 2u || ent >= 0x0FFFFFF8u) {
        return 0u;
    }
    return ent;
}

struct DirSearchCtx {
    const char*    target_name;
    FAT32FileInfo* out_list;
    u32            max_list;
    u32            count;
    FAT32FileInfo  match_info;
    bool           found;
};

static void extract_lfn_chars(const u8* ent, u32 seq, char lfn_buf[128]) {
    static const u8 k_offsets[13] = {
        1u, 3u, 5u, 7u, 9u,
        14u, 16u, 18u, 20u, 22u, 24u,
        28u, 30u
    };
    u32 base = (seq - 1u) * 13u;
    for (u32 k = 0; k < 13u; ++k) {
        u16 ch = read_le16(&ent[k_offsets[k]]);
        if (ch == 0x0000u || ch == 0xFFFFu) {
            if (base + k < 127u) {
                lfn_buf[base + k] = '\0';
            }
            break;
        }
        if (base + k < 127u) {
            lfn_buf[base + k] = (ch >= 0x20u && ch < 0x80u) ? static_cast<char>(ch) : '_';
        }
    }
}

static bool scan_directory_cluster(u32 start_cluster, DirSearchCtx& ctx) {
    u32 cluster = (start_cluster < 2u) ? s_root_cluster : start_cluster;

    char lfn_buf[128];
    lfn_buf[0] = '\0';
    bool lfn_valid = false;
    u8   lfn_expected_seq = 0;
    u8   lfn_checksum = 0;

    for (u32 hop = 0; hop < 4096u && cluster >= 2u; ++hop) {
        u32 base_lba = cluster_to_lba(cluster);
        for (u32 s = 0; s < s_sectors_per_cluster; ++s) {
            if (!SDDriver::read_sector(base_lba + s, s_sec_buf)) {
                return false;
            }

            for (u32 e = 0; e < 16u; ++e) {
                const u8* ent = &s_sec_buf[e * 32u];
                u8 first = ent[0];

                if (first == 0x00u) {
                    return true; // End of directory
                }
                if (first == 0xE5u) {
                    lfn_valid = false;
                    continue;
                }

                u8 attr = ent[11];
                if (attr == 0x0Fu) {
                    u8 ord = ent[0];
                    u8 seq = ord & 0x1Fu;
                    if (seq < 1u || seq > 20u) {
                        lfn_valid = false;
                        continue;
                    }
                    if ((ord & 0x40u) != 0u) {
                        memset(lfn_buf, 0, sizeof(lfn_buf));
                        lfn_valid = true;
                        lfn_checksum = ent[13];
                        extract_lfn_chars(ent, seq, lfn_buf);
                        lfn_expected_seq = static_cast<u8>(seq - 1u);
                    } else if (lfn_valid && seq == lfn_expected_seq && ent[13] == lfn_checksum) {
                        extract_lfn_chars(ent, seq, lfn_buf);
                        lfn_expected_seq = static_cast<u8>(seq - 1u);
                    } else {
                        lfn_valid = false;
                    }
                    continue;
                }

                bool has_lfn = lfn_valid && (lfn_expected_seq == 0u) &&
                               (lfn_checksum == calc_sfn_checksum(ent)) && (lfn_buf[0] != '\0');
                lfn_valid = false;

                // Skip volume label entries
                if ((attr & 0x08u) != 0u) {
                    continue;
                }

                char sfn[13];
                format_sfn(ent, sfn);
                if (str_eq_nocase(sfn, ".") || str_eq_nocase(sfn, "..")) {
                    continue;
                }

                const char* display_name = has_lfn ? lfn_buf : sfn;
                u32 first_cl = ((static_cast<u32>(read_le16(&ent[20])) << 16) | read_le16(&ent[26])) & 0x0FFFFFFFu;
                u32 file_sz = read_le32(&ent[28]);
                bool is_dir = (attr & 0x10u) != 0u;

                if (ctx.target_name != nullptr) {
                    if ((has_lfn && str_eq_nocase(lfn_buf, ctx.target_name)) ||
                        str_eq_nocase(sfn, ctx.target_name)) {
                        copy_str_bounded(ctx.match_info.name, sizeof(ctx.match_info.name), display_name);
                        ctx.match_info.first_cluster = first_cl;
                        ctx.match_info.file_size = is_dir ? 0u : file_sz;
                        ctx.match_info.is_directory = is_dir;
                        ctx.found = true;
                        return true;
                    }
                } else if (ctx.out_list != nullptr && ctx.count < ctx.max_list) {
                    FAT32FileInfo& dst = ctx.out_list[ctx.count++];
                    copy_str_bounded(dst.name, sizeof(dst.name), display_name);
                    dst.first_cluster = first_cl;
                    dst.file_size = is_dir ? 0u : file_sz;
                    dst.is_directory = is_dir;
                    if (ctx.count >= ctx.max_list) {
                        return true;
                    }
                }
            }
        }
        cluster = next_cluster(cluster);
    }
    return true;
}

} // namespace

bool FAT32Reader::mount() {
    s_mounted = false;
    s_fat_cache_lba = 0xFFFFFFFFu;
    reset_cluster_cursors();

    if (!SDDriver::is_ready()) {
        if (!SDDriver::init()) {
            return false;
        }
    }

    u8 mbr[512];
    if (!SDDriver::read_sector(0u, mbr)) {
        return false;
    }
    if (read_le16(&mbr[510]) != 0xAA55u) {
        return false;
    }

    // Check MBR partition table entries for FAT32 types (0x0B / 0x0C)
    for (u32 i = 0; i < 4u; ++i) {
        const u8* pe = &mbr[446u + i * 16u];
        u8 part_type = pe[4];
        if (part_type == 0x0Bu || part_type == 0x0Cu || part_type == 0x0Eu) {
            u32 part_lba = read_le32(&pe[8]);
            u32 part_secs = read_le32(&pe[12]);
            if (part_lba > 0u && part_secs > 0u) {
                u8 vbr[512];
                if (SDDriver::read_sector(part_lba, vbr) && try_parse_vbr(part_lba, vbr)) {
                    return true;
                }
            }
        }
    }

    // Fallback: superfloppy VBR directly at LBA 0
    return try_parse_vbr(0u, mbr);
}

void FAT32Reader::unmount() {
    s_mounted = false;
    s_fat_cache_lba = 0xFFFFFFFFu;
    reset_cluster_cursors();
}

bool FAT32Reader::is_mounted() {
    return s_mounted;
}

bool FAT32Reader::find_file(const char* path, FAT32FileInfo& info) {
    if (!s_mounted || !path) return false;

    const char* p = path;
    while (*p == '/' || *p == '\\') ++p;
    if (*p == '\0') {
        copy_str_bounded(info.name, sizeof(info.name), "/");
        info.first_cluster = s_root_cluster;
        info.file_size = 0u;
        info.is_directory = true;
        return true;
    }

    u32 cur_cluster = s_root_cluster;
    char segment[128];

    while (*p != '\0') {
        u32 len = 0;
        while (*p != '\0' && *p != '/' && *p != '\\') {
            if (len + 1u < sizeof(segment)) {
                segment[len++] = *p;
            }
            ++p;
        }
        segment[len] = '\0';
        while (*p == '/' || *p == '\\') ++p;

        if (len == 0u) continue;

        DirSearchCtx ctx = {};
        ctx.target_name = segment;
        if (!scan_directory_cluster(cur_cluster, ctx) || !ctx.found) {
            return false;
        }

        if (*p != '\0') {
            if (!ctx.match_info.is_directory) {
                return false;
            }
            cur_cluster = (ctx.match_info.first_cluster < 2u) ? s_root_cluster
                                                               : ctx.match_info.first_cluster;
        } else {
            info = ctx.match_info;
            return true;
        }
    }

    return false;
}

u32 FAT32Reader::list_directory(const char* dir_path, FAT32FileInfo* out_entries, u32 max_entries) {
    if (!s_mounted || !out_entries || max_entries == 0u) return 0u;

    u32 start_cluster = s_root_cluster;
    if (dir_path != nullptr && dir_path[0] != '\0') {
        FAT32FileInfo dir_info = {};
        if (!find_file(dir_path, dir_info) || !dir_info.is_directory) {
            return 0u;
        }
        start_cluster = (dir_info.first_cluster < 2u) ? s_root_cluster : dir_info.first_cluster;
    }

    DirSearchCtx ctx = {};
    ctx.target_name = nullptr;
    ctx.out_list = out_entries;
    ctx.max_list = max_entries;
    ctx.count = 0u;

    if (!scan_directory_cluster(start_cluster, ctx)) {
        return 0u;
    }
    return ctx.count;
}

static bool locate_file_position(
    const FAT32FileInfo& info,
    u32 offset,
    u32 length,
    u32& out_cluster,
    u32& out_sector_in_cluster,
    u32& out_byte_in_sector)
{
    if (!s_mounted || info.is_directory) return false;
    if (offset > info.file_size || length > info.file_size - offset) return false;
    if (length == 0u) return true;
    if (info.first_cluster < 2u) return false;

    u32 cluster_bytes = s_sectors_per_cluster * 512u;
    u32 skip_clusters = offset / cluster_bytes;
    u32 cluster = info.first_cluster;
    u32 start_hop = 0u;

    s32 match_idx = -1;
    for (u32 i = 0; i < MAX_CLUSTER_CURSORS; ++i) {
        if (s_cluster_cursors[i].first_cluster == info.first_cluster &&
            s_cluster_cursors[i].cluster_num >= 2u) {
            match_idx = static_cast<s32>(i);
            if (skip_clusters >= s_cluster_cursors[i].cluster_index) {
                cluster = s_cluster_cursors[i].cluster_num;
                start_hop = s_cluster_cursors[i].cluster_index;
            }
            break;
        }
    }

    for (u32 i = start_hop; i < skip_clusters; ++i) {
        cluster = next_cluster(cluster);
        if (cluster < 2u) return false;
    }

    u32 slot = (match_idx >= 0) ? static_cast<u32>(match_idx) : s_cursor_rr;
    if (match_idx < 0) {
        s_cursor_rr = (s_cursor_rr + 1u) % MAX_CLUSTER_CURSORS;
    }
    s_cluster_cursors[slot] = {info.first_cluster, skip_clusters, cluster};

    u32 off_in_cluster = offset - (skip_clusters * cluster_bytes);
    out_cluster = cluster;
    out_sector_in_cluster = off_in_cluster >> 9;
    out_byte_in_sector = off_in_cluster & 511u;
    return true;
}

bool FAT32Reader::read_file_chunk(const FAT32FileInfo& info, u32 offset, u8* buffer, u32 length) {
    if (!buffer) return false;
    u32 cluster = 0;
    u32 sector_in_cluster = 0;
    u32 byte_in_sector = 0;
    if (!locate_file_position(info, offset, length, cluster, sector_in_cluster, byte_in_sector)) {
        return false;
    }
    if (length == 0u) return true;

    u32 remaining = length;
    u8* dst = buffer;

    while (remaining > 0u) {
        if (sector_in_cluster >= s_sectors_per_cluster) {
            cluster = next_cluster(cluster);
            if (cluster < 2u) return false;
            sector_in_cluster = 0u;
        }

        u32 lba = cluster_to_lba(cluster) + sector_in_cluster;
        if (!SDDriver::read_sector(lba, s_sec_buf)) {
            return false;
        }

        u32 chunk = 512u - byte_in_sector;
        if (chunk > remaining) chunk = remaining;
        memcpy(dst, &s_sec_buf[byte_in_sector], chunk);

        dst += chunk;
        remaining -= chunk;
        byte_in_sector = 0u;
        ++sector_in_cluster;
    }

    return true;
}

bool FAT32Reader::write_file_chunk(const FAT32FileInfo& info, u32 offset, const u8* buffer, u32 length) {
    if (!buffer) return false;
    u32 cluster = 0;
    u32 sector_in_cluster = 0;
    u32 byte_in_sector = 0;
    if (!locate_file_position(info, offset, length, cluster, sector_in_cluster, byte_in_sector)) {
        return false;
    }
    if (length == 0u) return true;

    u32 remaining = length;
    const u8* src = buffer;

    while (remaining > 0u) {
        if (sector_in_cluster >= s_sectors_per_cluster) {
            cluster = next_cluster(cluster);
            if (cluster < 2u) return false;
            sector_in_cluster = 0u;
        }

        u32 lba = cluster_to_lba(cluster) + sector_in_cluster;
        u32 chunk = 512u - byte_in_sector;
        if (chunk > remaining) chunk = remaining;

        if (byte_in_sector == 0u && chunk == 512u) {
            if (!SDDriver::write_sector(lba, src)) {
                return false;
            }
        } else {
            if (!SDDriver::read_sector(lba, s_sec_buf)) {
                return false;
            }
            memcpy(&s_sec_buf[byte_in_sector], src, chunk);
            if (!SDDriver::write_sector(lba, s_sec_buf)) {
                return false;
            }
        }

        src += chunk;
        remaining -= chunk;
        byte_in_sector = 0u;
        ++sector_in_cluster;
    }

    return true;
}

} // namespace Platform
