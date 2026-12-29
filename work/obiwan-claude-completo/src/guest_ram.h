/* The end of the guest's mapped memory: the upper bound for a pointer the
 * title holds. Not 64 MB: the map is 384 MB (RECOMP_MAP_MB), the big levels
 * always took the heap past 64 MB, and since RECOMP_FIX_HEAP_ABOVE_WINDOW all
 * of it is up there. */
#ifndef OBIWAN_GUEST_RAM_H
#define OBIWAN_GUEST_RAM_H

#include <stddef.h>
#include <stdint.h>

extern size_t xbox_GetMappedSize(void);
#define GUEST_RAM_END ((uint32_t)xbox_GetMappedSize())

#endif
