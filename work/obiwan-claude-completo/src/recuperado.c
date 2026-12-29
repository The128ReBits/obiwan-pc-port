/* (Claude, 2026-12-28) Content LucasArts switched off and left on the disc.
 *
 * The mission scripts and the lists of who and what stands in each mission
 * (.act) are text files the game reads at run time, and several still hold
 * lines, scenes, characters and objects that were commented out before the
 * game shipped. With RECOMP_CONTENIDO_CORTADO=1 the port makes, from the
 * player's own disc, copies of those files with the commented parts active
 * again, writes them under <save folder>\ObiWanPatches\overlay and points the
 * data overlay (kernel_path.c) at them. The game folder is never written, and
 * without the option nothing here runs but the fix below.
 *
 * RECOMP_FIX_MUTE_LINES (on; 0 turns it off): three alarm lines of the tower
 * prison (L05_3B) are recorded on the disc and never heard on the American
 * and first European ones. Two are called "BattleDroid..." in the script and
 * "Battledroid..." in the table, which minds the case; LucasArts corrected
 * them on the French, German, Italian and Spanish discs. The third has no
 * entry in any table, and there it was commented out. Levels bring their own
 * packed tables, so its entry goes to announcer.dlg, always read as text.
 *
 * The table below has no game text: each edit is a line number, a hash of
 * that line with its two neighbours, and an operation. The regional discs
 * move some lines, so the hash is searched for around the number. Edits come
 * in blocks (an opening comment mark without its closing one would swallow
 * the rest of the file): a block with one edit missing is left out whole.
 * Lines of an .act go to its end (M): put back in their old place they make
 * fixed objects listed after them vanish. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recuperado.h"

enum { MAX_LINES = 4096, MAX_SCRIPT = 1 << 20, WINDOW = 40 };

typedef struct {
    uint8_t block;          /* edits that only make sense together */
    char op;                /* U uncomment, X blank, C comment out,
                               S swap `from` for `to`, I replace the line by
                               `to`, M uncomment and move after line `after`,
                               A add `to` after line `after` */
    uint16_t line, after;   /* 1-based, in the USA script */
    uint64_t hash;
    const char *from, *to;
} edit_t;

/* `name` is the path below data\. `fix` has a bit for each block that belongs
 * to RECOMP_FIX_MUTE_LINES; the others are restored content. */
typedef struct { const char *name; const edit_t *edits; unsigned count; uint32_t fix; } script_t;

#ifndef RECUPERADO_TABLA                 /* the test brings its own */
#define RECUPERADO_TABLA "recuperado_tabla.h"
#endif
#include RECUPERADO_TABLA

unsigned recuperado_scripts(void) { return sizeof s_scripts / sizeof *s_scripts; }
const char *recuperado_name(unsigned i) { return s_scripts[i].name; }

typedef struct { const char *p; size_t n; } span_t;

uint64_t recuperado_hash(const char *p, size_t n, uint64_t h)
{
    while (n--) { h ^= (unsigned char)*p++; h *= 0x100000001B3ull; }
    return h;
}

static uint64_t line_hash(const span_t *l, int n, int i)
{
    uint64_t h = 0xCBF29CE484222325ull;
    for (int k = i - 1; k <= i + 1; k++) {
        if (k >= 0 && k < n) h = recuperado_hash(l[k].p, l[k].n, h);
        h = recuperado_hash("\n", 1, h);
    }
    return h;
}

/* The nearest line with this hash, or -1. */
static int find_line(const span_t *l, int n, int want, uint64_t hash)
{
    for (int d = 0; d <= WINDOW; d++) {
        if (want - d >= 0 && want - d < n && line_hash(l, n, want - d) == hash) return want - d;
        if (d && want + d < n && line_hash(l, n, want + d) == hash) return want + d;
    }
    return -1;
}

typedef struct { char *p; size_t n, cap; int bad; } out_t;

static void put(out_t *o, const char *p, size_t n)
{
    if (o->n + n > o->cap) { o->bad = 1; return; }
    memcpy(o->p + o->n, p, n);
    o->n += n;
}

/* The line without its comment mark; the columns stay where they were. */
static int put_uncommented(out_t *o, span_t l)
{
    size_t i = 0;
    while (i < l.n && (l.p[i] == ' ' || l.p[i] == '\t')) i++;
    if (i + 2 > l.n || l.p[i] != '/' || l.p[i + 1] != '/') return 0;
    put(o, l.p, i);
    put(o, "  ", 2);
    put(o, l.p + i + 2, l.n - i - 2);
    return 1;
}

static const char *find_text(span_t l, const char *what)
{
    size_t w = strlen(what);
    for (size_t i = 0; i + w <= l.n; i++)
        if (!memcmp(l.p + i, what, w)) return l.p + i;
    return NULL;
}

/* Applies the edits of script `which` to `in`. Returns the new size, or 0
 * when nothing applies. `parts` says which blocks to look at. *blocks and
 * *lost count the blocks put in and left out. */
size_t recuperado_apply(unsigned which, int parts, const char *in, size_t size,
                        char *out, size_t capacity, int *blocks, int *lost)
{
    static span_t line[MAX_LINES];
    static int where[MAX_LINES];
    const script_t *s = &s_scripts[which];
    uint32_t bad = 0, seen = 0;
    uint32_t wanted = (parts & RECUPERADO_CUT ? ~s->fix : 0) | (parts & RECUPERADO_FIX ? s->fix : 0);
    out_t o = { out, 0, capacity, 0 };
    int n = 0;

    *blocks = *lost = 0;
    if (s->count > MAX_LINES || !wanted) return 0;
    for (size_t at = 0; ; ) {
        size_t end = at;
        while (end < size && !(in[end] == '\r' && end + 1 < size && in[end + 1] == '\n')) end++;
        if (n == MAX_LINES) return 0;
        line[n].p = in + at;
        line[n++].n = end - at;
        if (end >= size) break;
        at = end + 2;
    }
    for (unsigned e = 0; e < s->count; e++) {
        const edit_t *d = &s->edits[e];
        int at = where[e] = find_line(line, n, d->line - 1, d->hash);
        size_t i = 0;
        if (!(wanted >> d->block & 1)) { bad |= 1u << d->block; continue; }
        seen |= 1u << d->block;
        if (at >= 0 && (d->op == 'U' || d->op == 'M')) {
            while (i < line[at].n && (line[at].p[i] == ' ' || line[at].p[i] == '\t')) i++;
            if (i + 2 > line[at].n || line[at].p[i] != '/' || line[at].p[i + 1] != '/') at = -1;
        }
        if (at >= 0 && d->op == 'S' && !find_text(line[at], d->from)) at = -1;
        if (at < 0) bad |= 1u << d->block;
    }
    for (int b = 0; b < 32; b++)
        if (seen >> b & 1) { if (bad >> b & 1) ++*lost; else ++*blocks; }
    if (!*blocks) return 0;

    for (int i = 0; i < n; i++) {
        const edit_t *d = NULL;         /* on a shared line the first edit counts */
        if (i) put(&o, "\r\n", 2);
        for (unsigned e = 0; e < s->count; e++)
            if (where[e] == i && s->edits[e].op != 'A' && !(bad >> s->edits[e].block & 1)) { d = &s->edits[e]; break; }
        if (!d) put(&o, line[i].p, line[i].n);
        else if (d->op == 'U') put_uncommented(&o, line[i]);
        else if (d->op == 'C') { put(&o, "//", 2); put(&o, line[i].p, line[i].n); }
        else if (d->op == 'I') put(&o, d->to, strlen(d->to));
        else if (d->op == 'S') {
            const char *f = find_text(line[i], d->from);
            size_t before = (size_t)(f - line[i].p), w = strlen(d->from);
            put(&o, line[i].p, before);
            put(&o, d->to, strlen(d->to));
            put(&o, f + w, line[i].n - before - w);
        }                               /* X and M leave the line empty */
        for (unsigned e = 0; e < s->count; e++) {
            const edit_t *m = &s->edits[e];
            if ((m->op == 'M' || m->op == 'A') && !(bad >> m->block & 1) &&
                where[e] + (m->after - m->line) == i) {
                put(&o, "\r\n", 2);
                if (m->op == 'A') put(&o, m->to, strlen(m->to));
                else put_uncommented(&o, line[where[e]]);
            }
        }
    }
    return o.bad ? 0 : o.n;
}

#ifdef _WIN32
#include <wchar.h>
#include <windows.h>

static size_t read_all(const wchar_t *path, char *bytes, size_t capacity)
{
    FILE *f = _wfopen(path, L"rb");
    size_t got = 0;
    if (!f) return 0;
    got = fread(bytes, 1, capacity, f);
    if (fgetc(f) != EOF) got = 0;       /* longer than any script */
    fclose(f);
    return got;
}

static int save_all(const wchar_t *dir, const wchar_t *path, const char *bytes, size_t size)
{
    wchar_t temporary[MAX_PATH];
    FILE *f;
    int saved = 0;
    if (!GetTempFileNameW(dir, L"obi", 0, temporary)) return 0;
    if ((f = _wfopen(temporary, L"wb")) != NULL) {
        size_t written = fwrite(bytes, 1, size, f);
        saved = fclose(f) == 0 && written == size;
    }
    if (saved && MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileW(temporary);
    return 0;
}

/* The folders of `path` after its first `root` characters. */
static int make_folders(wchar_t *path, size_t root)
{
    for (wchar_t *p = path + root + 1; (p = wcschr(p, L'\\')) != NULL; p++) {
        *p = 0;
        int there = CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
        *p = L'\\';
        if (!there) return 0;
    }
    return 1;
}

/* Called before the game opens its first file of the disc: the overlay
 * folder is read once, at that moment. */
void recuperado_prepare(const char *game_dir, const char *save_dir)
{
    const char *on = getenv("RECOMP_CONTENIDO_CORTADO"), *user = getenv("RECOMP_DATA_OVERLAY");
    const char *fix = getenv("RECOMP_FIX_MUTE_LINES");
    int parts = (on && on[0] == '1' ? RECUPERADO_CUT : 0) | (fix && fix[0] == '0' ? 0 : RECUPERADO_FIX);
    wchar_t game[MAX_PATH], dir[MAX_PATH], folder[MAX_PATH], from[MAX_PATH], to[MAX_PATH];
    size_t root;
    char overlay[MAX_PATH * 3];
    char *in, *out, *old;
    int total = 0, missing = 0, files = 0;

    if (!parts) return;
    if (snprintf(overlay, sizeof overlay, "%s\\ObiWanPatches\\overlay", save_dir) >= (int)sizeof overlay)
        return;
    /* A level change starts the program again with the same environment. */
    if (user && user[0] && strcmp(user, overlay)) {
        fprintf(stderr, "[RECUPERADO] RECOMP_DATA_OVERLAY is in use: nothing restored\n");
        return;
    }
    if (!MultiByteToWideChar(CP_UTF8, 0, game_dir, -1, game, MAX_PATH) ||
        !MultiByteToWideChar(CP_UTF8, 0, save_dir, -1, dir, MAX_PATH))
        return;
    root = wcslen(dir);
    in = malloc(MAX_SCRIPT); out = malloc(MAX_SCRIPT); old = malloc(MAX_SCRIPT);
    for (unsigned i = 0; in && out && old && i < recuperado_scripts(); i++) {
        int blocks = 0, lost = 0;
        size_t size, made = 0;
        if (_snwprintf_s(from, MAX_PATH, _TRUNCATE, L"%ls\\data\\%hs", game, recuperado_name(i)) < 0 ||
            _snwprintf_s(to, MAX_PATH, _TRUNCATE, L"%ls\\ObiWanPatches\\overlay\\data\\%hs", dir, recuperado_name(i)) < 0 ||
            !make_folders(to, root))
            break;
        *wcsrchr(wcscpy(folder, to), L'\\') = 0;
        size = read_all(from, in, MAX_SCRIPT);
        if (size) made = recuperado_apply(i, parts, in, size, out, MAX_SCRIPT, &blocks, &lost);
        missing += lost;
        if (!made) { DeleteFileW(to); continue; }   /* never leave an old one behind */
        if ((read_all(to, old, MAX_SCRIPT) != made || memcmp(old, out, made)) &&
            !save_all(folder, to, out, made)) {
            DeleteFileW(to);
            continue;
        }
        total += blocks;
        files++;
    }
    free(in); free(out); free(old);
    if (files) _putenv_s("RECOMP_DATA_OVERLAY", overlay);
    fprintf(stderr, "[RECUPERADO] %d parts restored in %d files, %d not on this disc\n",
            total, files, missing);
}
#else
void recuperado_prepare(const char *game_dir, const char *save_dir)
{
    (void)game_dir; (void)save_dir;
}
#endif
