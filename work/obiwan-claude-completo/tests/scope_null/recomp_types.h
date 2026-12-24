/* Test stand-in for the generated recomp_types.h (src/recomp/gen, not in the
 * repository): just what src/ambito.c uses. Guest memory is a flat array
 * whose first page reads as zeros, as the port maps guest page 0. */
#ifndef SCOPE_TEST_RECOMP_TYPES_H
#define SCOPE_TEST_RECOMP_TYPES_H
#include <stdint.h>

#define SCOPE_TEST_MEM_SIZE 0x00100000u
extern uint8_t scope_test_mem[SCOPE_TEST_MEM_SIZE];
extern uint32_t g_eax, g_ecx, g_esp;
#define MEM32(addr) (*(volatile uint32_t *)&scope_test_mem[(uint32_t)(addr) & (SCOPE_TEST_MEM_SIZE - 1u)])
#define MEM8(addr)  (*(volatile uint8_t *)&scope_test_mem[(uint32_t)(addr) & (SCOPE_TEST_MEM_SIZE - 1u)])
#endif
