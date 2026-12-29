/* Test stand-in for the generated recomp_types.h (src/recomp/gen, not in the
 * repository): just what src/postura.c uses. Guest memory is a flat array
 * whose first page reads as zeros, as the port maps guest page 0. */
#ifndef POSE_TEST_RECOMP_TYPES_H
#define POSE_TEST_RECOMP_TYPES_H
#include <stdint.h>

#define POSE_TEST_MEM_SIZE 0x00100000u
extern uint8_t pose_test_mem[POSE_TEST_MEM_SIZE];
extern uint32_t g_eax, g_ecx, g_esp;
#define MEM32(addr) (*(volatile uint32_t *)&pose_test_mem[(uint32_t)(addr) & (POSE_TEST_MEM_SIZE - 1u)])
#define MEM8(addr)  (*(volatile uint8_t *)&pose_test_mem[(uint32_t)(addr) & (POSE_TEST_MEM_SIZE - 1u)])
#endif
