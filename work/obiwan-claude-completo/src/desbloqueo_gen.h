/* Forced include (/FI) for the one generated file that holds
 * LoadProfileSavegame (0xB1D90) and RunFrontEndFlow (0xB7830); CMake adds it
 * only to that file. See src/desbloqueo.c.
 *
 * Every caller of LoadProfileSavegame is in that same file, so the plain
 * rename used for panoramica.c would rename the calls too. Here only the
 * definition, written "Name(void)", becomes obiwan_*_orig; a call written
 * "Name()" (the tail jump 0xB9770 -> 0xB7830) or "(Name)()" (RECOMP_ABI_CALL)
 * keeps the name and reaches the wrapper in desbloqueo.c. */
#ifndef OBIWAN_DESBLOQUEO_GEN_H
#define OBIWAN_DESBLOQUEO_GEN_H

void LoadProfileSavegame(void);
void RunFrontEndFlow(void);
void obiwan_lps_orig(void);
void obiwan_rfe_orig(void);

#define OBIWAN_LPS_SEL_void obiwan_lps_orig(void)
#define OBIWAN_LPS_SEL_ (LoadProfileSavegame)()
#define LoadProfileSavegame(v) OBIWAN_LPS_SEL_##v

#define OBIWAN_RFE_SEL_void obiwan_rfe_orig(void)
#define OBIWAN_RFE_SEL_ (RunFrontEndFlow)()
#define RunFrontEndFlow(v) OBIWAN_RFE_SEL_##v

#endif
