/* The little of the generated recomp_types.h that panoramica.c and
 * desbloqueo.c use, over a fake guest memory (test_main.c). */
#pragma once
#include <stdint.h>

#define RECOMP_TLS
extern uint32_t g_esp, g_ecx;
extern uint8_t *guest;
#define MEM8(at) (*(volatile uint8_t *)(guest + (uint32_t)(at)))
#define MEM32(at) (*(volatile uint32_t *)(guest + (uint32_t)(at)))
#define MEMF(at) (*(volatile float *)(guest + (uint32_t)(at)))
