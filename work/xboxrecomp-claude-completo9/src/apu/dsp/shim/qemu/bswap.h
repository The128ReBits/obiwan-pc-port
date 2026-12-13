/* The DSP keeps PRAM words in host order; x86-64 and arm64 are little
 * endian, so QEMU's little-endian accessors are plain loads and stores. */
#pragma once
#include <stdint.h>
#include <string.h>
static inline uint32_t ldl_le_p(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void stl_le_p(void *p, uint32_t v) { memcpy(p, &v, 4); }
