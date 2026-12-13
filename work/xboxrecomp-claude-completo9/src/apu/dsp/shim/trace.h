/* QEMU trace points compiled out for the standalone DSP. */
#pragma once
#define TRACE_DSP56K_EXECUTE_INSTRUCTION_DISASM 0
#define trace_event_get_state(ev) 0
#define trace_dsp_read_peripheral(a, v) ((void)0)
#define trace_dsp_write_peripheral(a, v) ((void)0)
#define trace_dsp56k_execute_instruction(gp, pc) ((void)0)
#define trace_dsp56k_execute_instruction_disasm(t) ((void)0)
