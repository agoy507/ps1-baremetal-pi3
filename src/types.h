#ifndef TYPES_H
#define TYPES_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef uint8_t   u8;
typedef uint16_t  u16;
typedef uint32_t  u32;
typedef uint64_t  u64;

typedef int8_t    s8;
typedef int16_t   s16;
typedef int32_t   s32;
typedef int64_t   s64;

// Volatile MMIO register read/write helpers
#define mmio_read32(addr)       (*(volatile u32 *)(addr))
#define mmio_write32(addr, val) ((*(volatile u32 *)(addr)) = (val))

// Memory barrier instruction
#if defined(__arm__) || defined(__aarch64__)
#define memory_barrier()        asm volatile("dmb sy" ::: "memory")
#else
#define memory_barrier()        asm volatile("" ::: "memory")
#endif

#endif // TYPES_H
