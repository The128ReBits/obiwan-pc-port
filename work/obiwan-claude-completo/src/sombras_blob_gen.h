/* Forced include (/FI) for the generated file that holds 0x233350, the blob
 * shadow builder (it projects blobshadow.tbm, MEM32(0x4F2838), onto the
 * ground under one object). Only the definition, written
 * "sub_00233350(void)", becomes obiwan_blob_orig; calls (the tail jump in the
 * same file and the dispatch table) reach the wrapper in sombras.c. Same
 * pattern as sombras_gen.h. */
#ifndef OBIWAN_SOMBRAS_BLOB_GEN_H
#define OBIWAN_SOMBRAS_BLOB_GEN_H

void sub_00233350(void);
void obiwan_blob_orig(void);
#define OBIWAN_BLOB_void obiwan_blob_orig(void)
#define OBIWAN_BLOB_ (sub_00233350)()
#define sub_00233350(arg) OBIWAN_BLOB_##arg

#endif
