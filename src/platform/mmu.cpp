#include "mmu.h"

#define MMU_SECTION_COUNT 4096u

void mmu_set_sections_in_table(u32* table, u32 phys_start, u32 size, u32 attrs)
{
    if (!table || size == 0) return;

    u32 first = phys_start >> 20;
    u32 phys_end = phys_start + size - 1u;
    if (phys_end < phys_start) {
        phys_end = 0xFFFFFFFFu;
    }
    u32 last = phys_end >> 20;
    if (first >= MMU_SECTION_COUNT) return;
    if (last >= MMU_SECTION_COUNT) last = MMU_SECTION_COUNT - 1u;

    for (u32 i = first; i <= last; ++i) {
        table[i] = (i << 20) | attrs;
    }
}

void mmu_build_l1_table(u32* table)
{
    if (!table) return;

    // 0x00000000..0x37FFFFFF (896 MB): Normal WB-WA Cacheable ARM RAM
    for (u32 i = 0; i < 896u; ++i) {
        table[i] = (i << 20) | MMU_SECT_NORMAL_WBWA;
    }
    // 0x38000000..0x3EFFFFFF (112 MB): Normal Non-Cacheable GPU/Framebuffer
    for (u32 i = 896u; i < 1008u; ++i) {
        table[i] = (i << 20) | MMU_SECT_NORMAL_NC;
    }
    // 0x3F000000..0x400FFFFF (17 MB): BCM2837 + ARM Local Peripherals (Device)
    for (u32 i = 1008u; i <= 1024u; ++i) {
        table[i] = (i << 20) | MMU_SECT_DEVICE;
    }
    // 0x40100000..0xFFFFFFFF: Unmapped Fault
    for (u32 i = 1025u; i < MMU_SECTION_COUNT; ++i) {
        table[i] = MMU_SECT_FAULT;
    }
}

#if defined(__arm__) && !defined(HOST_TEST)

#define CACHE_LINE_SIZE 64u

static u32 s_l1_page_table[MMU_SECTION_COUNT] __attribute__((aligned(16384)));

static inline void dsb_sy()
{
    asm volatile("dsb sy" ::: "memory");
}

static inline void isb()
{
    asm volatile("isb" ::: "memory");
}

static void dcache_invalidate_l1()
{
    // Select L1 Data Cache (Level = 0, InD = 0)
    u32 csselr = 0;
    asm volatile("mcr p15, 2, %0, c0, c0, 0" :: "r"(csselr) : "memory");
    isb();

    u32 ccsidr = 0;
    asm volatile("mrc p15, 1, %0, c0, c0, 0" : "=r"(ccsidr));

    u32 line_shift = (ccsidr & 0x7u) + 4u;
    u32 max_way = (ccsidr >> 3) & 0x3FFu;
    u32 max_set = (ccsidr >> 13) & 0x7FFFu;
    u32 way_shift = (max_way == 0) ? 31u : static_cast<u32>(__builtin_clz(max_way));

    for (u32 way = 0; way <= max_way; ++way) {
        for (u32 set = 0; set <= max_set; ++set) {
            u32 sw = (way << way_shift) | (set << line_shift);
            asm volatile("mcr p15, 0, %0, c7, c6, 2" :: "r"(sw) : "memory");
        }
    }
    dsb_sy();
}

void dcache_clean_range(const void* addr, u32 size)
{
    if (size == 0) return;
    u32 start = static_cast<u32>(reinterpret_cast<uintptr_t>(addr)) & ~(CACHE_LINE_SIZE - 1u);
    u32 end   = static_cast<u32>(reinterpret_cast<uintptr_t>(addr)) + size;
    for (u32 p = start; p < end; p += CACHE_LINE_SIZE) {
        asm volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(p) : "memory");
    }
    dsb_sy();
}

void dcache_invalidate_range(void* addr, u32 size)
{
    if (size == 0) return;
    u32 start = static_cast<u32>(reinterpret_cast<uintptr_t>(addr)) & ~(CACHE_LINE_SIZE - 1u);
    u32 end   = static_cast<u32>(reinterpret_cast<uintptr_t>(addr)) + size;
    for (u32 p = start; p < end; p += CACHE_LINE_SIZE) {
        asm volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(p) : "memory");
    }
    dsb_sy();
}

void dcache_clean_invalidate_range(const void* addr, u32 size)
{
    if (size == 0) return;
    u32 start = static_cast<u32>(reinterpret_cast<uintptr_t>(addr)) & ~(CACHE_LINE_SIZE - 1u);
    u32 end   = static_cast<u32>(reinterpret_cast<uintptr_t>(addr)) + size;
    for (u32 p = start; p < end; p += CACHE_LINE_SIZE) {
        asm volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(p) : "memory");
    }
    dsb_sy();
}

void mmu_init()
{
    mmu_build_l1_table(s_l1_page_table);
    dsb_sy();

    // Invalidate I-cache, Branch Predictor, L1 D-cache, and Unified TLB before enabling MMU
    u32 zero = 0;
    asm volatile("mcr p15, 0, %0, c7, c5, 0" :: "r"(zero) : "memory"); // ICIALLU
    asm volatile("mcr p15, 0, %0, c7, c5, 6" :: "r"(zero) : "memory"); // BPIALL
    dcache_invalidate_l1();
    asm volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(zero) : "memory"); // TLBIALL
    dsb_sy();
    isb();

    // Configure TTBCR=0 (use TTBR0 for full 4GB), DACR=client (0x55555555), TTBR0 WB-WA shareable
    u32 dacr = 0x55555555u;
    u32 ttbr0 = (static_cast<u32>(reinterpret_cast<uintptr_t>(s_l1_page_table)) & ~0x3FFFu) | 0x4Au;
    asm volatile("mcr p15, 0, %0, c2, c0, 2" :: "r"(zero) : "memory");
    asm volatile("mcr p15, 0, %0, c3, c0, 0" :: "r"(dacr) : "memory");
    asm volatile("mcr p15, 0, %0, c2, c0, 0" :: "r"(ttbr0) : "memory");
    dsb_sy();
    isb();

    // Enable MMU (M=0), Data Cache (C=2), Branch Prediction (Z=11), Instruction Cache (I=12)
    // Clear Alignment Check (A=1), TEX Remap (TRE=28), Access Flag (AFE=29)
    u32 sctlr = 0;
    asm volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr &= ~((1u << 1) | (1u << 28) | (1u << 29));
    sctlr |= (1u << 0) | (1u << 2) | (1u << 11) | (1u << 12);
    asm volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(sctlr) : "memory");
    dsb_sy();
    isb();
}

void mmu_mark_region_uncached(u32 phys_start, u32 size)
{
    if (size == 0) return;
    dcache_clean_invalidate_range(reinterpret_cast<void*>(static_cast<uintptr_t>(phys_start)), size);
    mmu_set_sections_in_table(s_l1_page_table, phys_start, size, MMU_SECT_NORMAL_NC);
    dcache_clean_range(s_l1_page_table, sizeof(s_l1_page_table));
    u32 zero = 0;
    asm volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(zero) : "memory"); // TLBIALL
    dsb_sy();
    isb();
}

#else

void dcache_clean_range(const void* /*addr*/, u32 /*size*/) {}
void dcache_invalidate_range(void* /*addr*/, u32 /*size*/) {}
void dcache_clean_invalidate_range(const void* /*addr*/, u32 /*size*/) {}
void mmu_init() {}
void mmu_mark_region_uncached(u32 /*phys_start*/, u32 /*size*/) {}

#endif
