#ifndef MMU_H
#define MMU_H

#include "../types.h"

// ARMv7 Short-Descriptor 1 MB Section attributes (SCTLR.TRE = 0)
#define MMU_SECT_NORMAL_WBWA  0x00011C0Eu // TEX=001, C=1, B=1, S=1, AP=11, XN=0
#define MMU_SECT_NORMAL_NC    0x00011C12u // TEX=001, C=0, B=0, S=1, AP=11, XN=1
#define MMU_SECT_DEVICE       0x00000C16u // TEX=000, C=0, B=1, AP=11, XN=1
#define MMU_SECT_FAULT        0x00000000u // Unmapped fault

// Portable L1 page table builders (1 MB per entry, 4096 entries = 4 GB)
void mmu_build_l1_table(u32* table);
void mmu_set_sections_in_table(u32* table, u32 phys_start, u32 size, u32 attrs);

// Hardware MMU & Cortex-A53 cache maintenance
void mmu_init();
void mmu_mark_region_uncached(u32 phys_start, u32 size);
void dcache_clean_range(const void* addr, u32 size);
void dcache_invalidate_range(void* addr, u32 size);
void dcache_clean_invalidate_range(const void* addr, u32 size);

#endif // MMU_H
