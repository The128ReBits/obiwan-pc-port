/* tas.c: recording and playback of a game for repeatable tests. */
#ifndef OBIWAN_TAS_H
#define OBIWAN_TAS_H
#include <stdint.h>

void tas_start(void);   /* main.c, before the guest runs */
int tas_active(void);
void tas_pad(uint32_t site, uint32_t state);   /* mando.c, after each read */

#endif
