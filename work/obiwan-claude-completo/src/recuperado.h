#ifndef OBIWAN_RECUPERADO_H
#define OBIWAN_RECUPERADO_H
#include <stddef.h>
#include <stdint.h>
void recuperado_prepare(const char *game_dir, const char *save_dir);
enum { RECUPERADO_CUT = 1, RECUPERADO_FIX = 2 };     /* what to put back */
/* For the test. */
unsigned recuperado_scripts(void);
const char *recuperado_name(unsigned i);
uint64_t recuperado_hash(const char *p, size_t n, uint64_t h);
size_t recuperado_apply(unsigned which, int parts, const char *in, size_t size,
                        char *out, size_t capacity, int *blocks, int *lost);
#endif
