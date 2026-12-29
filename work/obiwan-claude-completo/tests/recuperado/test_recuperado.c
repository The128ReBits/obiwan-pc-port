/* Checks src/recuperado.c on a made-up script. Built with -DDISCO it has the
 * real table instead and takes <data folder> <output
 * folder>: it writes the restored files there and says what applied. */
#ifndef DISCO
#define RECUPERADO_TABLA "../tests/recuperado/tabla_prueba.h"
#endif
#include "../../src/recuperado.c"

static char out[1 << 20];
static int bad;

#ifndef DISCO
#define HEAD "title\r\n"
#define REST "keep\r\n  // spoken line\r\nkeep 2\r\nSay Droid hello\r\nextra\r\nend of talk\r\n// moved\r\nafter it\r\n//not here\r\nlast"
#define DONE "keep\r\n     spoken line\r\nkeep 2\r\n   moved\r\nSay DROID hello\r\n//extra\r\nend of talk\r\nWait\r\nafter it\r\nadded\r\n//not here\r\nlast"

#define FIXED "keep\r\n  // spoken line\r\nkeep 2\r\nSay DROID hello\r\nextra\r\nend of talk\r\n// moved\r\nafter it\r\nadded\r\n//not here\r\nlast"
#define CUT "keep\r\n     spoken line\r\nkeep 2\r\n   moved\r\nSay Droid hello\r\n//extra\r\nend of talk\r\nWait\r\nafter it\r\n//not here\r\nlast"

static int parts = RECUPERADO_CUT | RECUPERADO_FIX;
static void check(const char *what, const char *in, const char *want, int blocks, int lost)
{
    int b, l;
    size_t n = recuperado_apply(0, parts, in, strlen(in), out, sizeof out, &b, &l);
    int ok = b == blocks && l == lost && n == strlen(want) && !memcmp(out, want, n);
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) { printf("blocks %d lost %d\n%.*s\n", b, l, (int)n, out); bad++; }
}

int main(void)
{
    int b, l;
    const char *whole = HEAD "/*\r\nscene one\r\n*/\r\n" REST;
    check("every edit", whole, HEAD "\r\nscene one\r\n\r\n" DONE, 6, 0);
    check("another disc, lines moved", "new 1\r\nnew 2\r\n" HEAD "/*\r\nscene one\r\n*/\r\n" REST,
          "new 1\r\nnew 2\r\n" HEAD "\r\nscene one\r\n\r\n" DONE, 6, 0);
    check("a block with one end changed is left alone", HEAD "/*\r\nscene one\r\n*/ x\r\n" REST,
          HEAD "/*\r\nscene one\r\n*/ x\r\n" DONE, 5, 1);
    check("an unknown script is not written", "a\r\nb\r\n", "", 0, 6);
    check("an empty script", "", "", 0, 6);
    parts = RECUPERADO_FIX;
    check("only the fix", whole, HEAD "/*\r\nscene one\r\n*/\r\n" FIXED, 2, 0);
    parts = RECUPERADO_CUT;
    check("only the cut content", whole, HEAD "\r\nscene one\r\n\r\n" CUT, 4, 0);
    parts = 0;
    check("nothing asked", whole, "", 0, 0);
    parts = RECUPERADO_CUT | RECUPERADO_FIX;
    if (recuperado_apply(0, parts, whole, strlen(whole), out, 20, &b, &l)) { puts("FAIL short buffer"); bad++; }
    else puts("ok   short buffer");
    puts(bad ? "FAILED" : "all passed");
    return bad != 0;
}
#else
int main(int argc, char **argv)
{
    int parts = argc > 3 ? atoi(argv[3]) : RECUPERADO_CUT | RECUPERADO_FIX;
    static char in[1 << 20], path[1024];
    if (argc < 3) return 2;
    for (unsigned i = 0; i < recuperado_scripts(); i++) {
        int b, l;
        size_t n;
        FILE *f;
        snprintf(path, sizeof path, "%s/%s", argv[1], recuperado_name(i));
        if (!(f = fopen(path, "rb"))) { printf("%s missing\n", path); bad++; continue; }
        n = fread(in, 1, sizeof in, f);
        fclose(f);
        n = recuperado_apply(i, parts, in, n, out, sizeof out, &b, &l);
        printf("%s: %d parts, %d not here\n", recuperado_name(i), b, l);
        bad += l;
        snprintf(path, sizeof path, "%s/%s", argv[2], recuperado_name(i));
        if (n && (f = fopen(path, "wb")) != NULL) { fwrite(out, 1, n, f); fclose(f); }
    }
    return bad != 0;
}
#endif
