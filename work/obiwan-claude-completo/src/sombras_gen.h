/* Forced include (/FI) for the generated file that holds 0x62AB0, the call
 * that draws one shadow caster chosen by the selection at 0x227150. Only the
 * definition, written "sub_00062AB0(void)", becomes obiwan_caster_orig; calls
 * reach the wrapper in sombras.c. Same pattern as submit_gpu_gen.h. */
#ifndef OBIWAN_SOMBRAS_GEN_H
#define OBIWAN_SOMBRAS_GEN_H

void sub_00062AB0(void);
void obiwan_caster_orig(void);
#define OBIWAN_CASTER_void obiwan_caster_orig(void)
#define OBIWAN_CASTER_ (sub_00062AB0)()
#define sub_00062AB0(arg) OBIWAN_CASTER_##arg

#endif
