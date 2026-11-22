#include "runtime.h"

extern "C" {

void* memset(void* dest, int val, size_t len)
{
    u8* ptr = (u8*)dest;
    u8 byte_val = (u8)val;

    // Fast 32-bit word fill if 4-byte aligned
    if ((((uintptr_t)ptr) & 3) == 0 && len >= 4) {
        u32 word_val = byte_val | (byte_val << 8) | (byte_val << 16) | (byte_val << 24);
        while (len >= 4) {
            *(u32*)ptr = word_val;
            ptr += 4;
            len -= 4;
        }
    }

    while (len--) {
        *ptr++ = byte_val;
    }
    return dest;
}

void* memcpy(void* dest, const void* src, size_t len)
{
    u8* d = (u8*)dest;
    const u8* s = (const u8*)src;

    // Fast 32-bit copy if both aligned
    if ((((uintptr_t)d | (uintptr_t)s) & 3) == 0 && len >= 4) {
        while (len >= 4) {
            *(u32*)d = *(const u32*)s;
            d += 4;
            s += 4;
            len -= 4;
        }
    }

    while (len--) {
        *d++ = *s++;
    }
    return dest;
}

// Freestanding operator delete stubs in case compiler generates virtual destructor calls
void operator delete(void*) noexcept {}
void operator delete[](void*) noexcept {}
void operator delete(void*, size_t) noexcept {}
void operator delete[](void*, size_t) noexcept {}

}
