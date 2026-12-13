/* Minimal stand-in for QEMU's osdep.h, for xemu's MCPX DSP sources only
 * (src/apu/dsp). Nothing outside that directory sees this include path. */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <inttypes.h>
#include <assert.h>

#define g_new0(type, n) ((type *)calloc((n), sizeof(type)))
#define g_free(p) free(p)
#ifndef MIN
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef ARRAY_SIZE
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#endif
