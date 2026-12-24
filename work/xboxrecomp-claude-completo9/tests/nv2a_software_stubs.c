/* The software NV2A harnesses provide no window or D3D11 renderer. */
#include <stdint.h>
#include <stdlib.h>

volatile uint32_t g_pb_runs;

int nv2a_gpu_tt_active(void) { return 0; }

void xbox_D3dSoftwareMethod(uint32_t param, uint32_t data, uint32_t color)
{
    (void)param;
    (void)data;
    (void)color;
    abort();
}

void nv2a_gpu_tt_note(uint32_t subch, uint32_t method, uint32_t param)
{
    (void)subch;
    (void)method;
    (void)param;
    abort();
}

void nv2a_gpu_tt_scanout(uint32_t offset) { (void)offset; abort(); }
void nv2a_gpu_tt_present(void) { abort(); }

void tt_pb_exec_method(uint32_t subch, uint32_t method, uint32_t param)
{
    (void)subch;
    (void)method;
    (void)param;
    abort();
}

void tt_pb_exec_report(void) { abort(); }

int tt_pb_exec_stream(uint32_t method, const uint32_t *words, uint32_t count, int noninc)
{
    (void)method;
    (void)words;
    (void)count;
    (void)noninc;
    abort();
}
