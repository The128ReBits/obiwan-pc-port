/* Controller startup notification and diagnostics on the USA XBE.
 *
 * sub_0009B700 (cdecl, [esp+4] = controller port 1..4) posts the game's
 * controller-removed event (0xBCD), which pauses with "Controller removed"
 * when it is the player's port. The game calls it when XGetDeviceChanges
 * reports a removal and, at level start (0x25C9E1), for every port whose
 * "connected" flag (0x49B97C + port - 1) the input poll has not set.
 *
 * The USB device enumerates again when a level relaunches. Suppress the
 * premature notification for emulated pads. The original XAPI opens the
 * pad and polls it normally once OHCI has finished handling its requests.
 *
 * CMake renames the generated definitions so the original routines remain
 * available and their callers reach these wrappers. */
#include <stdio.h>
#include <stdlib.h>
#include "recomp_types.h"
#include "tas.h"
#include "menu_secreto.h"

void obiwan_quitado_orig(void);
void obiwan_pad_read_orig(void);
int xbox_OhciEmulatedPads(void);

static int mando_option(const char *name)
{
    const char *v = getenv(name);
    return v && v[0] == '1';
}

void Xbe_XInputGetState(void)
{
    static RECOMP_TLS int trace = -1;
    static RECOMP_TLS unsigned reports;
    static RECOMP_TLS uint32_t last_caller, last_handle, last_result;
    static RECOMP_TLS int last_active;
    uint32_t handle, state, caller;
    int active = 0;

    if (trace < 0) trace = mando_option("RECOMP_MANDO_TRACE");
    if (!trace && !tas_active() && !menu_secreto_on()) {
        obiwan_pad_read_orig();
        return;
    }
    caller = MEM32(g_esp);
    handle = MEM32(g_esp + 4);
    state = MEM32(g_esp + 8);
    obiwan_pad_read_orig();
    tas_pad(caller, state);
    menu_secreto_pad(handle, state);
    if (!trace) return;
    if (g_eax == 0) {
        unsigned i;
        active = MEM16(state + 4) != 0;
        for (i = 0; i < 8 && !active; ++i)
            active = MEM8(state + 6 + i) > 30;
        for (i = 0; i < 4 && !active; ++i)
            active = abs((int16_t)MEM16(state + 14 + i * 2)) > 8192;
    }
    if (reports >= 40 || (reports && last_handle == handle &&
                          last_caller == caller && last_result == g_eax &&
                          last_active == active))
        return;
    ++reports;
    last_caller = caller;
    last_handle = handle;
    last_result = g_eax;
    last_active = active;
    fprintf(stderr, "[MANDO] XInputGetState ret=%08X handle=%08X resultado=%u activo=%d\n",
            (unsigned)caller, (unsigned)handle, (unsigned)g_eax, active);
}

void sub_0009B700(void)
{
    static int original = -1;
    uint32_t port = MEM32(g_esp + 4);

    if (original < 0) original = mando_option("RECOMP_MANDO_QUITADO");
    if (!original && port >= 1 && port <= (uint32_t)xbox_OhciEmulatedPads()) {
        static unsigned dropped;
        if (dropped++ < 8) {
            fprintf(stderr, "[MANDO] aviso de mando quitado en el puerto %u ignorado: "
                            "el mando emulado sigue conectado\n", (unsigned)port);
            fflush(stderr);
        }
        g_esp += 4;                     /* ret: the caller pops the argument */
        return;
    }
    obiwan_quitado_orig();
}
