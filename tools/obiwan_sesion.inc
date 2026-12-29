/* Shared top-level window for settings and the game framebuffer. */
#define TIMER_SESION 0x4f57u

static const char *V(const char *section, const char *key);

static VentanaJuego g_sesion;
static HANDLE g_sesion_proceso, g_sesion_stop;
static int g_sesion_cerrar;
static WINDOWPLACEMENT g_sesion_ajustes = { sizeof(WINDOWPLACEMENT) };
static int g_mando_activo;   /* configurador_obiwan_paginas.inc */
static void sesion_menu_soltar(void);
static void sesion_menu_cerrar(void);
static void sesion_menu_alternar(void);
static int g_menu_dialogo;
static ULONGLONG g_menu_ultimo;
static int g_menu_tecla;     /* F7 / Ctrl+Mayús+M ya pulsadas en la última vuelta */

/* (0.4.3) El juego solo ve el F7 si su vista tiene el foco del teclado; si
 * el foco se queda en esta ventana (clic en el borde, Alt+Tab), la tecla se
 * perdía. Se mira también aquí, cada 30 ms, mientras esta ventana es la
 * activa. Ctrl+Mayús+M sirve en teclados sin F7. */
static int sesion_tecla_menu(void)
{
    if (GetAsyncKeyState(VK_F7) & 0x8000) return 1;
    return (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000) &&
           (GetAsyncKeyState('M') & 0x8000);
}
static AjConf g_lanzada;
static int g_relanzar;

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
    /* Al volver a mostrarlos, colocar() decide si caben. */
    if (show == SW_HIDE)
        for (i = 0; i < ARRAYSIZE(g_b_enlace); ++i) ShowWindow(g_b_enlace[i], SW_HIDE);
}

static void sesion_adjuntar(HWND host, HWND view)
{
    DWORD pid = 0;
    if (!g_sesion_proceso || !view || GetParent(view) != host ||
        !GetWindowThreadProcessId(view, &pid) || !pid) return;
    if (g_sesion_cerrar || g_relanzar) {
        PostMessageW(view, OBIWAN_HOST_STOP, 0, 0);
        return;
    }
    if (!g_sesion.view && !g_menu) sesion_controles(SW_HIDE);
    g_sesion.view = view;
    SetPropW(host, OBIWAN_HOST_PID_PROP, (HANDLE)(UINT_PTR)pid);
    ventana_ajustar_vista(host, view);
    /* La nueva vista pudo arrancar mientras cambiaba el estado del menú. */
    PostMessageW(view, OBIWAN_HOST_PAUSE, (WPARAM)g_menu, 0);
}

static void sesion_detener(void)
{
    if (g_sesion.view) PostMessageW(g_sesion.view, OBIWAN_HOST_STOP, 0, 0);
    SetEvent(g_sesion_stop);
}

static void sesion_comprobar(void)
{
    DWORD code = 1;
    if (g_sesion_proceso && IsWindow(g_sesion.view)) {
        HWND fg = GetForegroundWindow();
        int pulsada = sesion_tecla_menu();
        int nueva = pulsada && !g_menu_tecla;
        g_menu_tecla = pulsada;
        if (nueva && (fg == g_main || fg == g_sesion.view)) sesion_menu_alternar();
    }
    if (!g_sesion_proceso || WaitForSingleObject(g_sesion_proceso, 0) != WAIT_OBJECT_0) return;
    if (g_menu) { sesion_menu_soltar(); SetWindowTextW(g_b_jugar, T(T_JUGAR)); }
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
    if (g_relanzar) { g_relanzar = 0; lanzar(0); return; }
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
    g_menu_tecla = sesion_tecla_menu();
    g_menu_ultimo = 0;
    memcpy(g_lanzada.val, g_guardada.val, sizeof g_lanzada.val);
    EnableWindow(g_b_jugar, FALSE);
    g_sesion_ajustes.length = sizeof g_sesion_ajustes;
    if (!GetWindowPlacement(g_main, &g_sesion_ajustes)) g_sesion_ajustes.length = 0;
    sesion_colocar_juego();
    if (!SetTimer(g_main, TIMER_SESION, 30, NULL)) {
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

static WORD g_menu_pad, g_menu_rep;
static ULONGLONG g_menu_t;
static int g_menu_pad_listo;

/* La vista oculta y muestra su propia ventana. Su hilo sigue atendiendo
 * mensajes mientras el invitado espera al final de un fotograma. */
static void sesion_menu_abrir(void)
{
    if (g_menu || g_sesion_cerrar || g_relanzar || !g_sesion_proceso || !IsWindow(g_sesion.view))
        return;
    if (!SetPropW(g_main, OBIWAN_HOST_PAUSE_PROP, (HANDLE)(UINT_PTR)1)) return;
    if (!PostMessageW(g_sesion.view, OBIWAN_HOST_PAUSE, 1, 0)) {
        RemovePropW(g_main, OBIWAN_HOST_PAUSE_PROP);
        return;
    }
    g_menu_ultimo = GetTickCount64();
    g_menu = 1;
    g_menu_tecla = sesion_tecla_menu();
    g_menu_pad_listo = 0;
    g_menu_rep = 0;
    sesion_controles(SW_SHOW);
    SetWindowTextW(g_b_jugar, T(T_VOLVER_JUEGO));
    EnableWindow(g_b_jugar, TRUE);
    SetWindowTextW(g_main, L"Obi-Wan");
    colocar();
    actualizar_sucio();
    rehacer_pagina(1);
    InvalidateRect(g_main, NULL, TRUE);
    SetFocus(g_nav);
    poner_estado(C_GRIS, L"%s", T(T_MENU_PAUSA));
}

static void sesion_menu_soltar(void)
{
    if (!g_menu) return;
    if (g_mando_activo) { KillTimer(g_pagina, TIMER_MANDO); g_mando_activo = 0; }
    g_menu = 0;
    g_menu_ultimo = GetTickCount64();
    RemovePropW(g_main, OBIWAN_HOST_PAUSE_PROP);
}

static void sesion_menu_cerrar(void)
{
    int reiniciar = 0;
    if (!g_menu || g_menu_dialogo || g_sesion_cerrar || g_relanzar) return;
    if (hay_cambios()) {
        int r;
        g_menu_dialogo = IDCANCEL;
        r = MessageBoxW(g_main, T(T_MENU_GUARDAR), T(T_TITULO), MB_YESNOCANCEL | MB_ICONQUESTION);
        g_menu_dialogo = 0;
        if (!g_menu || (r != IDYES && r != IDNO)) return;
        if (r == IDYES) { if (!guardar()) return; }
        else memcpy(g_conf.val, g_guardada.val, sizeof g_conf.val);
    }
    if (memcmp(g_guardada.val, g_lanzada.val, sizeof g_lanzada.val)) {
        g_menu_dialogo = IDNO;
        reiniciar = MessageBoxW(g_main, T(T_MENU_REINICIAR), T(T_TITULO),
                                MB_YESNO | MB_ICONQUESTION) == IDYES;
        g_menu_dialogo = 0;
        if (!g_menu) return;
    }
    sesion_menu_soltar();
    SetWindowTextW(g_b_jugar, T(T_JUGAR));
    EnableWindow(g_b_jugar, FALSE);
    if (reiniciar) {
        g_relanzar = 1;
        poner_estado(C_GRIS, L"%s", T(T_MENU_REINICIANDO));
        sesion_detener();
        return;
    }
    sesion_controles(SW_HIDE);
    if (g_sesion.view) {
        ventana_ajustar_vista(g_main, g_sesion.view);
        PostMessageW(g_sesion.view, OBIWAN_HOST_PAUSE, 0, 0);
    }
    InvalidateRect(g_main, NULL, TRUE);
}

static void sesion_menu_alternar(void)
{
    if (g_menu_ultimo && GetTickCount64() - g_menu_ultimo < 500) return;
    if (g_menu) sesion_menu_cerrar(); else sesion_menu_abrir();
}

static void sesion_menu_foco(HWND ventana, BOOL anterior)
{
    HWND foco = GetFocus();
    HWND destino = GetNextDlgTabItem(ventana, IsChild(ventana, foco) ? foco : NULL, anterior);
    if (destino) SetFocus(destino);
}

/* Los botones vienen de la misma lectura XInput y SDL2 que usa el juego. */
static void sesion_menu_mando(WORD b)
{
    const WORD cruceta = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN |
                         XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
    HWND fg = GetForegroundWindow(), foco;
    WORD nuevo;
    ULONGLONG now = GetTickCount64();
    if (!g_menu) return;
    if (fg != g_main && (!g_menu_dialogo || !fg || GetWindow(fg, GW_OWNER) != g_main)) {
        g_menu_pad_listo = 0;
        return;
    }
    if (!g_menu_pad_listo) { g_menu_pad_listo = 1; g_menu_pad = b; g_menu_rep = 0; return; }
    nuevo = (WORD)(b & ~g_menu_pad);
    g_menu_pad = b;
    if (nuevo & cruceta) { g_menu_rep = (WORD)(nuevo & cruceta); g_menu_t = now + 400; }
    else if ((b & g_menu_rep) && now >= g_menu_t) { nuevo |= (WORD)(b & g_menu_rep); g_menu_t = now + 120; }
    else if (!(b & g_menu_rep)) g_menu_rep = 0;

    if (fg != g_main) {
        if (nuevo & XINPUT_GAMEPAD_B) PostMessageW(fg, WM_COMMAND, (WPARAM)g_menu_dialogo, 0);
        else if (nuevo & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_START)) {
            foco = GetFocus();
            if (IsChild(fg, foco)) PostMessageW(foco, BM_CLICK, 0, 0);
        } else if (nuevo & cruceta) {
            sesion_menu_foco(fg, (nuevo & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_LEFT)) != 0);
        }
        return;
    }
    if (nuevo & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_START)) { sesion_menu_cerrar(); return; }
    if (g_mando_activo) return;
    if (nuevo & XINPUT_GAMEPAD_DPAD_DOWN) sesion_menu_foco(g_main, FALSE);
    if (nuevo & XINPUT_GAMEPAD_DPAD_UP) sesion_menu_foco(g_main, TRUE);
    foco = GetFocus();
    if (IsChild(g_main, foco)) {
        if (nuevo & XINPUT_GAMEPAD_DPAD_LEFT) PostMessageW(foco, WM_KEYDOWN, VK_LEFT, 0);
        if (nuevo & XINPUT_GAMEPAD_DPAD_RIGHT) PostMessageW(foco, WM_KEYDOWN, VK_RIGHT, 0);
        if (nuevo & XINPUT_GAMEPAD_A) {
            wchar_t clase[16];
            if (GetClassNameW(foco, clase, ARRAYSIZE(clase)) && !_wcsicmp(clase, L"Button"))
                PostMessageW(foco, BM_CLICK, 0, 0);
            else {
                PostMessageW(foco, WM_KEYDOWN, VK_SPACE, 0);
                PostMessageW(foco, WM_KEYUP, VK_SPACE, 0);
            }
        }
    }
    if (nuevo & XINPUT_GAMEPAD_LEFT_SHOULDER) { ir_a_pagina(g_pag - 1); SetFocus(g_nav); }
    if (nuevo & XINPUT_GAMEPAD_RIGHT_SHOULDER) { ir_a_pagina(g_pag + 1); SetFocus(g_nav); }
}
