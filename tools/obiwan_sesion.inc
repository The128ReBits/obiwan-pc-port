/* Shared top-level window for settings and the game framebuffer. */
#define TIMER_SESION 0x4f57u

static const char *V(const char *section, const char *key);

static VentanaJuego g_sesion;
static HANDLE g_sesion_proceso, g_sesion_stop;
static int g_sesion_cerrar;
static WINDOWPLACEMENT g_sesion_ajustes = { sizeof(WINDOWPLACEMENT) };

static void sesion_colocar_juego(void)
{
    int scale = atoi(V("Display", "escala_ventana"));
    unsigned monitor = (unsigned)atoi(V("Display", "monitor"));
    RECT frame = ventana_marco(W(V("Display", "aspecto")), scale > 0 ? scale : 2, monitor);
    if (IsZoomed(g_main)) ShowWindow(g_main, SW_RESTORE);
    SetWindowPos(g_main, NULL, frame.left, frame.top, frame.right - frame.left,
                 frame.bottom - frame.top, SWP_NOZORDER | SWP_NOACTIVATE);
    if (!_stricmp(V("Display", "modo"), "sin_bordes") && !g_sesion.fullscreen)
        ventana_pantalla_completa(&g_sesion);
}

static void sesion_controles(int show)
{
    const HWND controls[] = {g_nav, g_pagina, g_b_guardar, g_b_descartar,
                             g_b_jugar, g_b_reset, g_estado, g_sucio};
    size_t i;
    for (i = 0; i < ARRAYSIZE(controls); ++i) ShowWindow(controls[i], show);
}

static void sesion_adjuntar(HWND host, HWND view)
{
    DWORD pid = 0;
    if (!g_sesion_proceso || !view || GetParent(view) != host ||
        !GetWindowThreadProcessId(view, &pid) || !pid) return;
    if (!g_sesion.view) sesion_controles(SW_HIDE);
    g_sesion.view = view;
    SetPropW(host, OBIWAN_HOST_PID_PROP, (HANDLE)(UINT_PTR)pid);
    ventana_ajustar_vista(host, view);
    if (GetForegroundWindow() == host) PostMessageW(view, OBIWAN_HOST_FOCUS, 0, 0);
}

static void sesion_comprobar(void)
{
    DWORD code = 1;
    if (!g_sesion_proceso || WaitForSingleObject(g_sesion_proceso, 0) != WAIT_OBJECT_0) return;
    GetExitCodeProcess(g_sesion_proceso, &code);
    KillTimer(g_main, TIMER_SESION);
    CloseHandle(g_sesion_proceso);
    CloseHandle(g_sesion_stop);
    g_sesion_proceso = g_sesion_stop = NULL;
    g_sesion.view = NULL;
    RemovePropW(g_main, OBIWAN_HOST_PID_PROP);
    if (g_sesion_cerrar) { PostMessageW(g_main, WM_CLOSE, 0, 0); return; }
    if (g_sesion.fullscreen) ventana_pantalla_completa(&g_sesion);
    if (g_sesion_ajustes.length) SetWindowPlacement(g_main, &g_sesion_ajustes);
    sesion_controles(SW_SHOW);
    EnableWindow(g_b_jugar, TRUE);
    SetWindowTextW(g_main, L"Obi-Wan");
    colocar();
    actualizar_sucio();
    InvalidateRect(g_main, NULL, TRUE);
    SetFocus(g_nav);
    poner_estado(code ? C_ERROR : C_OK, L"%s", T(code ? T_GAME_EXIT_ERROR : T_GAME_EXIT_OK));
    pedir_rehacer();
}

static int sesion_arrancar(const wchar_t *exe, int medir)
{
    wchar_t name[90], cmd[3 * MAX_PATH];
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION proc;
    DWORD error;
    if (g_sesion_proceso) { SetLastError(ERROR_BUSY); return 0; }
    _snwprintf_s(name, ARRAYSIZE(name), _TRUNCATE, L"Local\\ObiWan.Fusion.Stop.%lu.%llu",
                 GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    g_sesion_stop = CreateEventW(NULL, TRUE, FALSE, name);
    if (!g_sesion_stop) return 0;
    if (_snwprintf_s(cmd, ARRAYSIZE(cmd), _TRUNCATE, L"\"%ls\" --worker %ls --ini \"%ls\" --host %llu --stop-event \"%ls\"",
                    exe, medir ? L"medir" : L"", g_ini, (unsigned long long)(UINT_PTR)g_main, name) < 0) {
        CloseHandle(g_sesion_stop);
        g_sesion_stop = NULL;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, g_base, &si, &proc)) {
        error = GetLastError();
        CloseHandle(g_sesion_stop);
        g_sesion_stop = NULL;
        SetLastError(error);
        return 0;
    }
    CloseHandle(proc.hThread);
    g_sesion_proceso = proc.hProcess;
    g_sesion.hwnd = g_main;
    g_sesion_cerrar = 0;
    EnableWindow(g_b_jugar, FALSE);
    g_sesion_ajustes.length = sizeof g_sesion_ajustes;
    if (!GetWindowPlacement(g_main, &g_sesion_ajustes)) g_sesion_ajustes.length = 0;
    sesion_colocar_juego();
    if (!SetTimer(g_main, TIMER_SESION, 100, NULL)) {
        error = GetLastError();
        SetEvent(g_sesion_stop);
        WaitForSingleObject(g_sesion_proceso, 1000);
        if (WaitForSingleObject(g_sesion_proceso, 0) != WAIT_OBJECT_0) TerminateProcess(g_sesion_proceso, 1);
        WaitForSingleObject(g_sesion_proceso, 1000);
        sesion_comprobar();
        SetLastError(error);
        return 0;
    }
    return 1;
}
