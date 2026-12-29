#ifndef OBIWAN_MENU_SECRETO_H
#define OBIWAN_MENU_SECRETO_H
#include <stdint.h>
int menu_secreto_on(void);
void menu_secreto_pad(uint32_t handle, uint32_t state);
void menu_secreto_frame(void (*frame)(void));
#endif
