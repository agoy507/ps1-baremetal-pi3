#ifndef RUNTIME_H
#define RUNTIME_H

#include "../types.h"

#ifdef HOST_TEST
#include <string.h>
#else
extern "C" {
    void* memset(void* dest, int val, size_t len);
    void* memcpy(void* dest, const void* src, size_t len);
}
#endif

#endif // RUNTIME_H
