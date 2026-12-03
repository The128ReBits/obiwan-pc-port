/* "Controller removed" for a pad that is still there (issue #2, 0.4.1).
 *
 * sub_0009B700 (cdecl, [esp+4] = controller port 1..4) posts the game's
 * controller-removed event (0xBCD), which pauses with "Controller removed"
 * when it is the player's port. The game calls it when XGetDeviceChanges
 * reports a removal and, at level start (0x25C9E1), for every port whose
 * "connected" flag (0x49B97C + port - 1) the input poll has not set.
 *
 * Loading a level relaunches the process, and the emulated USB pad has to
 * enumerate again in the new one. On a slow PC it is still on its way when
 * the level makes that check, so the player's port reads as empty and the
 * game says the controller was removed, although the host pad was never
 * touched. The emulated pads are never unplugged (a host pad that goes away
 * just reports nothing pressed), so a removal for one of their ports is
 * never real: it is dropped here. Ports with no emulated pad keep the
 * game's behaviour. RECOMP_MANDO_QUITADO=1 restores the original for every
 * port.
 *
 * CMake renames the generated definition to obiwan_quitado_orig; it has no
 * caller in its own file, so every call reaches this one. */
#include <stdio.h>
#include <stdlib.h>
#include "recomp_types.h"

void obiwan_quitado_orig(void);
int xbox_OhciEmulatedPads(void);

void sub_0009B700(void)
{
    static int original = -1;
    uint32_t port = MEM32(g_esp + 4);

    if (original < 0) {
        const char *v = getenv("RECOMP_MANDO_QUITADO");
        original = v && v[0] == '1';
    }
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
