#pragma once
#include <stdint.h>

#define RECOMP_TLS __declspec(thread)
extern uint32_t g_esp, g_eax, g_ecx, g_edx;
extern uint8_t *guest;
#define MEM8(at) (*(uint8_t *)(guest + (uint32_t)(at)))
#define MEM32(at) (*(uint32_t *)(guest + (uint32_t)(at)))

#define esp g_esp
#define eax g_eax
#define ecx g_ecx
#define edx g_edx
extern uint32_t ebx, edi, esi;
#define PUSH32(stack, value) do { (stack) -= 4; MEM32(stack) = (value); } while (0)
#define POP32(stack, value) do { (value) = MEM32(stack); (stack) += 4; } while (0)
#define RECOMP_ABI_CALL(address, function) function()
#define LO8(value) ((uint8_t)(value))
#define SET_LO8(value, byte) ((value) = ((value) & ~0xFFu) | (uint8_t)(byte))
#define ZX8(value) ((uint32_t)(uint8_t)(value))
#define TEST_NZ(a, b) ((a) & (b))
#define TEST_Z(a, b) (!TEST_NZ(a, b))
#define CMP_EQ(a, b) ((a) == (b))
#define CMP_NE(a, b) ((a) != (b))
#define CMP_B(a, b) ((a) < (b))
