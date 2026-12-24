/* Forced include (/FI) for the generated file that holds 0xE31D0, the script
 * variable lookup that climbs the scope chain. Only the definition becomes
 * obiwan_scope_orig; calls (the title's and its own recursion) reach the
 * wrapper in ambito.c. Same pattern as sombras_gen.h. */
#ifndef OBIWAN_AMBITO_GEN_H
#define OBIWAN_AMBITO_GEN_H

void sub_000E31D0(void);
void obiwan_scope_orig(void);
#define OBIWAN_SCOPE_void obiwan_scope_orig(void)
#define OBIWAN_SCOPE_ (sub_000E31D0)()
#define sub_000E31D0(arg) OBIWAN_SCOPE_##arg

#endif
