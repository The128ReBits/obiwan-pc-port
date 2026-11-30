/* D3D11 presentation for the framebuffer window (see gpu_present.c). */
#ifndef XBOX_GPU_PRESENT_H
#define XBOX_GPU_PRESENT_H
#if defined(_WIN32)
#include <windows.h>
#include <stdint.h>

int  gpu_present_enabled(void);                 /* RECOMP_D3D_PRESENT=1 */
int  gpu_present_init(HWND hwnd, uint32_t width, uint32_t height);
/* width*height B8G8R8A8; returns 1 only when the present waited for vsync
 * (so the caller need not sleep), 0 when unpaced or nothing was shown. */
int  gpu_present_frame(const uint32_t *pixels);
int  gpu_present_active(void);
void gpu_present_shutdown(void);

/* 2026-11-29 (Codex completo-9): Win32 window handoff on title relaunch. */
#define XBOX_RELAUNCH_HANDOFF_TIMEOUT_MS 20000u
#define XBOX_RELAUNCH_WINDOW_ENV "RECOMP_RELAUNCH_WINDOW"
HANDLE xbox_FramebufferPrepareRelaunch(void);
void xbox_FramebufferRetireForRelaunch(void);
LONG xbox_FramebufferRelaunchPresentStage(void);
void xbox_FramebufferRelaunchPresented(HWND hwnd, LONG stage, HRESULT result);
#endif
#endif
