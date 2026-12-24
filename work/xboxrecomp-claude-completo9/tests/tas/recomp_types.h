/* The little of the generated recomp_types.h that tas.c uses, over a fake
 * guest memory (test_main.c). */
#pragma once
#include <stdint.h>

#define RECOMP_TLS __declspec(thread)
extern RECOMP_TLS uint32_t g_esp, g_eax, g_ecx, g_esi;
extern uint8_t *guest;
#define MEM8(at) (*(volatile uint8_t *)(guest + (uint32_t)(at)))
#define MEM32(at) (*(volatile uint32_t *)(guest + (uint32_t)(at)))
