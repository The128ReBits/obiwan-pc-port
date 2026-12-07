/*
 * obiwan_informe.h -- (Claude, 0.5.0) el informe de "Jugar y medir".
 *
 * Cuando termina una sesion medida, el lanzador relee su log y escribe
 * informe-<fecha>.txt al lado: que sujeta los FPS segundo a segundo (las
 * lineas [DIAG] del juego, src/kernel/diag_veredicto.h), los FPS, en que se
 * va el tiempo de cada frame, que hilos gastan CPU, la memoria de video, con
 * que se dibuja ([DIAG-CFG], [DIAG-ENV], las lineas de pantalla de
 * [FRAMETIME]), los peores segundos, los frames de mas de 100 ms
 * ([GPUSTALL]) y los avisos y errores del log agrupados por etiqueta.
 * Las rutas se tapan (<ruta>): el informe se puede compartir tal cual.
 *
 * C sobre FILE*: tests/diag_offline le pasa un log de ejemplo. Todo inline
 * (DIAG_FN): el lanzador se compila con /W4 /WX dentro de Obi-Wan.exe.
 * El texto va en UTF-8 (el lanzador se compila con /utf-8).
 */
#ifndef OBIWAN_INFORME_H
#define OBIWAN_INFORME_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../work/xboxrecomp-claude-completo9/src/kernel/diag_veredicto.h"

#define INF_FN DIAG_FN
#define INF_MAXSEG 200000L     /* 55 horas de segundos */
#define INF_MAXHILOS 64
#define INF_MAXTAGS 48
#define INF_MAXSTALL 8
#define INF_MAXCFG 4
#define INF_MAXPANT 8
#define INF_MAXMSG 4

typedef struct { DiagSeg s; int v; } InfSeg;
typedef struct { char nombre[40]; double suma; } InfHilo;
typedef struct { char tag[28]; long n; char ej[220]; } InfTag;
typedef struct { double ms, walk, comp, map, vwait, pres; long waits; } InfStall;
typedef struct { double k; size_t i; } InfOrden;

typedef struct Informe {
    InfSeg *seg;
    size_t nseg, capseg;
    long nlineas;
    InfHilo hilos[INF_MAXHILOS];
    int nhilos;
    InfTag tags[INF_MAXTAGS];
    int ntags;
    long tags_fuera;
    InfStall stall[INF_MAXSTALL];
    int nstall;
    long stall_n;
    char cfg[INF_MAXCFG][720];
    int ncfg;
    long nprocesos;
    char env[1400];
    char lanz[320];
    char pant[INF_MAXPANT][320];
    int npant;
    char msg[INF_MAXMSG][200];
    int nmsg;
    long normales[8];     /* lineas que parecen error y son normales, por inf_normal[] */
} Informe;

/* ---- tapar rutas ---------------------------------------------------- */

INF_FN int inf_letra(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

/* "d:\media\x.xpr", "z:\data\sfx\...": rutas de la Xbox, que el juego escribe
 * en minuscula y que dicen que archivo era. Se quedan salvo que lleven una
 * carpeta de usuario. */
INF_FN int inf_es_ruta_xbox(const char *p)
{
    const char *e;
    if (!(p[0] == 'd' || p[0] == 't' || p[0] == 'u' || p[0] == 'z') || p[1] != ':' || p[2] != '\\')
        return 0;
    for (e = p; *e && *e != ' ' && *e != '"'; e++) {
        char c[7];
        int i;
        for (i = 0; i < 7 && e[i]; i++)
            c[i] = (char)((e[i] >= 'A' && e[i] <= 'Z') ? e[i] - 'A' + 'a' : e[i]);
        if (i == 7 && !memcmp(c, "\\users\\", 7)) return 0;
    }
    return 1;
}

INF_FN int inf_es_ruta(const char *p)
{
    if (p[0] == '\\' && p[1] == '\\' && p[2] == '.' && p[3] == '\\') return 0;   /* \\.\DISPLAY1 */
    if (inf_es_ruta_xbox(p)) return 0;
    if (inf_letra(p[0]) && p[1] == ':' && (p[2] == '\\' || p[2] == '/')) return 1;
    if (p[0] == '\\' && p[1] == '\\') return 1;
    if (p[0] == '/' && inf_letra(p[1]) && p[2] == '/') return 1;                  /* /c/Users/... */
    return 0;
}

/* Copia s tapando cada ruta hasta despues de su ultima barra (las carpetas
 * pueden llevar espacios) y la palabra que sigue. */
INF_FN void inf_limpia(const char *in, char *out, size_t n)
{
    size_t k = 0;
    if (!n) return;
    while (*in && k + 1 < n) {
        if (inf_es_ruta(in)) {
            const char *r = "<ruta>", *e = in, *sep = in;
            while (*e && *e != '"' && *e != '\r' && *e != '\n') {
                if (*e == '\\' || *e == '/') sep = e;
                e++;
            }
            while (*sep && *sep != ' ' && *sep != '"' && *sep != '\r' && *sep != '\n') sep++;
            while (*r && k + 1 < n) out[k++] = *r++;
            in = sep;
            continue;
        }
        out[k++] = (char)(((unsigned char)*in < 32) ? ' ' : *in);
        in++;
    }
    out[k] = 0;
}

/* ---- leer el log ------------------------------------------------------ */

static const char *const inf_claves[] = {
    "error", "fail", "lost", "timeout", "timed out", "starv", "exception", "crash",
    "could not", "cannot", "can't", "unable", "missing", "not found", "removed", "hung",
    "fatal", "denied", "invalid", "fallback", "unhandled", "not handled", "not available",
    "no se pudo", "no puedo", "no encuentro", "falta ", "aviso", "warning"
};

/* Lineas que no son avisos aunque lleven una de las palabras. */
static const char *const inf_no_aviso[] = {
    "[DIAG]", "[DIAG-CFG]", "[DIAG-ENV]", "[GPUSTALL]", "[FRAMETIME]", "[PORTPERF", "[MEDIR]",
    "[FILE] summary:", "[FILE] missing at watchdog"   /* resumen de lineas que ya se contaron */
};

/* Lineas que llevan una de las palabras pero son normales en una partida
 * sana: se cuentan aparte para que el informe no asuste. */
typedef struct InfNormal { const char *texto, *y; const char *que; } InfNormal;
static const InfNormal inf_normal[] = {
    { "0xC0000034", NULL,         "archivos que el juego busca y no existen (lo hace siempre)" },
    { "\\snapshot\\__", NULL,     "caches de pantallas (snapshot\\__*_ss) que el juego busca y aun no existen" },
    { "FAILED (win32 err=80)", NULL, "caches de sonido en Z: que ya existian de otra partida (luego las abre)" },
    { " z:\\", "ERROR_SHARING_VIOLATION",
                                  "caches de sonido en Z: que no puede refrescar porque ya los usa (sigue con la copia que hay)" },
    { "[FIX] RECOMP_", NULL,      "arreglos del port activados (solo dicen que estan encendidos)" },
    { "(handled", NULL,           "esperas de la GPU que el port ya resolvio" },
};

INF_FN int inf_es_normal(const char *l)
{
    int i;
    for (i = 0; i < (int)(sizeof inf_normal / sizeof inf_normal[0]); i++)
        if (strstr(l, inf_normal[i].texto) && (!inf_normal[i].y || strstr(l, inf_normal[i].y))) return i;
    return -1;
}

INF_FN int inf_tiene_clave(const char *l)
{
    char b[640];
    size_t i, n = 0;
    for (i = 0; i < sizeof inf_no_aviso / sizeof inf_no_aviso[0]; i++)
        if (strstr(l, inf_no_aviso[i])) return 0;
    while (l[n] && n + 1 < sizeof b) {
        char c = l[n];
        b[n] = (char)((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
        n++;
    }
    b[n] = 0;
    for (i = 0; i < sizeof inf_claves / sizeof inf_claves[0]; i++)
        if (strstr(b, inf_claves[i])) return 1;
    return 0;
}

INF_FN void inf_etiqueta(const char *l, char *tag, size_t n)
{
    const char *p = l, *e;
    while (*p == ' ' || *p == '\t') p++;
    e = *p == '[' ? strchr(p, ']') : NULL;
    if (!e || e - p > 26) snprintf(tag, n, "(sin etiqueta)");
    else snprintf(tag, n, "%.*s", (int)(e - p + 1), p);
}

INF_FN void inf_aviso(Informe *I, const char *l)
{
    char tag[28];
    int i;
    inf_etiqueta(l, tag, sizeof tag);
    for (i = 0; i < I->ntags; i++)
        if (!strcmp(I->tags[i].tag, tag)) { I->tags[i].n++; return; }
    if (I->ntags >= INF_MAXTAGS) { I->tags_fuera++; return; }
    snprintf(I->tags[I->ntags].tag, sizeof I->tags[0].tag, "%s", tag);
    I->tags[I->ntags].n = 1;
    {
        const char *p = l;
        while (*p == ' ' || *p == '\t') p++;
        inf_limpia(p, I->tags[I->ntags].ej, sizeof I->tags[0].ej);
    }
    I->ntags++;
}

INF_FN void inf_hilo_suma(Informe *I, const char *nombre, double pct)
{
    int i;
    for (i = 0; i < I->nhilos; i++)
        if (!strcmp(I->hilos[i].nombre, nombre)) { I->hilos[i].suma += pct; return; }
    if (I->nhilos >= INF_MAXHILOS) {
        I->hilos[INF_MAXHILOS - 1].suma += pct;   /* el ultimo hace de "otros" */
        return;
    }
    snprintf(I->hilos[I->nhilos].nombre, sizeof I->hilos[0].nombre, "%s", nombre);
    I->hilos[I->nhilos].suma = pct;
    I->nhilos++;
}

/* "render 65 juego-main 60 vertices*3 30": nombre (puede llevar espacios),
 * luego su porcentaje. Un grupo "nombre*N" cuenta como "nombre". */
INF_FN void inf_hilos(Informe *I, const char *h)
{
    char nombre[40];
    size_t nl = 0;
    nombre[0] = 0;
    while (*h) {
        const char *e;
        int num = 1;
        while (*h == ' ') h++;
        if (!*h) break;
        e = h;
        while (*e && *e != ' ') {
            if (!((*e >= '0' && *e <= '9') || *e == '.')) num = 0;
            e++;
        }
        if (num && nl) {
            char *star = strrchr(nombre, '*');
            if (star) *star = 0;
            inf_hilo_suma(I, nombre, atof(h));
            nl = 0;
            nombre[0] = 0;
        } else {
            const char *c = h;
            if (nl && nl + 1 < sizeof nombre) nombre[nl++] = ' ';
            while (c < e && nl + 1 < sizeof nombre) nombre[nl++] = *c++;
            nombre[nl] = 0;
        }
        h = e;
    }
}

INF_FN double inf_num(const char *l, const char *clave)
{
    const char *p = strstr(l, clave);
    return p ? atof(p + strlen(clave)) : -1;
}

INF_FN void inf_stall(Informe *I, const char *l)
{
    const char *p = strstr(l, "[GPUSTALL] frame ");
    InfStall s;
    int i, peor = -1;
    if (!p) return;
    p += 17;
    while (*p >= '0' && *p <= '9') p++;
    memset(&s, 0, sizeof s);
    s.ms = atof(p);
    s.walk = inf_num(l, "walk_inclusive ");
    s.comp = inf_num(l, "compile ");
    s.map = inf_num(l, " map ");
    s.vwait = inf_num(l, "vertex_wait ");
    s.pres = inf_num(l, "present_and_cap ");
    s.waits = (long)inf_num(l, "title_gpu_waits ");
    I->stall_n++;
    if (I->nstall < INF_MAXSTALL) { I->stall[I->nstall++] = s; return; }
    for (i = 0; i < I->nstall; i++)
        if (peor < 0 || I->stall[i].ms < I->stall[peor].ms) peor = i;
    if (s.ms > I->stall[peor].ms) I->stall[peor] = s;
}

INF_FN void inf_pantalla(Informe *I, const char *l)
{
    static const char *const que[] = { "monitor ", "window:", "DWM ", "DXGI output", "swap chain:", "present:" };
    const char *p = strstr(l, "[FRAMETIME] ");
    size_t i;
    if (!p || I->npant >= INF_MAXPANT || I->nprocesos > 1) return;
    p += 12;
    for (i = 0; i < sizeof que / sizeof que[0]; i++)
        if (!strncmp(p, que[i], strlen(que[i]))) {
            inf_limpia(p, I->pant[I->npant++], sizeof I->pant[0]);
            return;
        }
}

/* Una linea del log, sin el salto de linea. */
INF_FN void inf_linea(Informe *I, const char *l)
{
    const char *p;
    I->nlineas++;
    if ((p = strstr(l, "[DIAG-CFG]")) != NULL) {
        I->nprocesos++;
        if (I->ncfg < INF_MAXCFG) inf_limpia(p + 11, I->cfg[I->ncfg++], sizeof I->cfg[0]);
        return;
    }
    if ((p = strstr(l, "[DIAG-ENV]")) != NULL) {
        if (!I->env[0]) inf_limpia(p + 10, I->env, sizeof I->env);
        return;
    }
    if (strstr(l, "[DIAG]")) {
        DiagSeg s;
        char hilos[512];
        /* Los mensajes del diagnostico ("GPU timestamps not available: gpu=
         * ...") no son segundos: todo segundo lleva t=. */
        if (diag_parse(l, &s, NULL, hilos, sizeof hilos) == -2 || s.t < 0) {
            if (I->nmsg < INF_MAXMSG) {
                p = strstr(l, "[DIAG]") + 6;
                while (*p == ' ') p++;
                inf_limpia(p, I->msg[I->nmsg++], sizeof I->msg[0]);
            }
            return;
        }
        if (I->nseg >= (size_t)INF_MAXSEG) return;
        if (I->nseg == I->capseg) {
            size_t nc = I->capseg ? I->capseg * 2 : 1024;
            InfSeg *ns = (InfSeg *)realloc(I->seg, nc * sizeof *ns);
            if (!ns) return;
            I->seg = ns;
            I->capseg = nc;
        }
        I->seg[I->nseg].s = s;
        I->seg[I->nseg].v = diag_veredicto(&s);
        I->nseg++;
        if (s.fps >= 1.0) inf_hilos(I, hilos);
        return;
    }
    if (strstr(l, "[GPUSTALL] frame ")) { inf_stall(I, l); return; }
    if (strstr(l, "[FRAMETIME] ")) { inf_pantalla(I, l); return; }
    if (!I->lanz[0] && (p = strstr(l, "[LAUNCH] ")) != NULL && strstr(l, "build=")) {
        inf_limpia(p + 9, I->lanz, sizeof I->lanz);
        return;
    }
    if (inf_tiene_clave(l)) {
        int k = inf_es_normal(l);
        if (k >= 0) I->normales[k]++;
        else inf_aviso(I, l);
    }
}

INF_FN void inf_leer(Informe *I, FILE *f)
{
    char b[8192];
    while (fgets(b, sizeof b, f)) {
        size_t n = strlen(b);
        while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0;
        if (n) inf_linea(I, b);
    }
}

INF_FN void inf_liberar(Informe *I)
{
    free(I->seg);
    I->seg = NULL;
    I->nseg = I->capseg = 0;
}

/* ---- cuentas ------------------------------------------------------------ */

INF_FN int inf_cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

INF_FN int inf_cmp_orden(const void *a, const void *b)
{
    const InfOrden *x = (const InfOrden *)a, *y = (const InfOrden *)b;
    if (x->k != y->k) return x->k < y->k ? -1 : 1;
    return x->i < y->i ? -1 : x->i > y->i;      /* empate: por orden en el log */
}

/* Escribe s y rellena hasta w columnas (los acentos son 2 bytes en UTF-8). */
INF_FN void inf_pad(FILE *o, const char *s, int w)
{
    int c = 0;
    const unsigned char *p;
    for (p = (const unsigned char *)s; *p; p++)
        if ((*p & 0xC0) != 0x80) c++;
    fputs(s, o);
    while (c++ < w) fputc(' ', o);
}

/* La linea de [DIAG-CFG] sin su "pid=N ": dos procesos con la misma
 * configuracion no son "otro proceso" distinto. */
INF_FN const char *inf_sin_pid(const char *c)
{
    if (strncmp(c, "pid=", 4) != 0) return c;
    while (*c && *c != ' ') c++;
    while (*c == ' ') c++;
    return c;
}

INF_FN double inf_pct(const double *v, size_t n, double q)
{
    size_t i;
    if (!n) return -1;
    i = (size_t)(q * (double)(n - 1) + 0.5);
    return v[i < n ? i : n - 1];
}

typedef struct { double suma, peso; } InfMedia;
INF_FN void inf_m(InfMedia *m, double x, double peso) { if (x >= 0) { m->suma += x * peso; m->peso += peso; } }
INF_FN double inf_mv(const InfMedia *m) { return m->peso > 0 ? m->suma / m->peso : -1; }

/* Valores de [DIAG-CFG]: "clave=valor" o clave="valor con espacios". */
INF_FN int inf_cfg_txt(const char *c, const char *clave, char *out, size_t n)
{
    char k[32];
    const char *p, *e;
    snprintf(k, sizeof k, " %s=", clave);
    if (!strncmp(c, k + 1, strlen(k + 1))) p = c + strlen(k + 1);   /* primera clave */
    else if ((p = strstr(c, k)) != NULL) p += strlen(k);
    else { if (n) out[0] = 0; return 0; }
    if (*p == '"') { p++; e = strchr(p, '"'); if (!e) e = p + strlen(p); }
    else { e = p; while (*e && *e != ' ') e++; }
    snprintf(out, n, "%.*s", (int)(e - p), p);
    return 1;
}

INF_FN double inf_cfg_num(const char *c, const char *clave)
{
    char v[64];
    return inf_cfg_txt(c, clave, v, sizeof v) && v[0] != '-' ? atof(v) : -1;
}

/* "3840x2160" o "2560x1440@165" */
INF_FN void inf_cfg_wh(const char *c, const char *clave, double *w, double *h, double *hz)
{
    char v[64], *e;
    *w = *h = -1;
    if (hz) *hz = -1;
    if (!inf_cfg_txt(c, clave, v, sizeof v)) return;
    *w = strtod(v, &e);
    if (*e != 'x') { *w = -1; return; }
    *h = strtod(e + 1, &e);
    if (hz && *e == '@') *hz = strtod(e + 1, &e);
}

INF_FN const char *inf_sino(double v) { return v < 0 ? "?" : v > 0 ? "sí" : "no"; }

INF_FN void inf_col(FILE *o, const char *etq, double v, const char *fmt, const char *nota)
{
    char b[32];
    if (v < 0) snprintf(b, sizeof b, "-");
    else snprintf(b, sizeof b, fmt, v);
    fputs("  ", o);
    inf_pad(o, etq, 34);
    fprintf(o, " %9s%s%s\n", b, nota[0] ? "  " : "", nota);
}

static const char *const inf_veredicto_es[DV_N] = {
    "sin imagen", "tope de FPS", "vsync", "tarjeta gráfica", "compilar shaders",
    "CPU del juego", "hilo de render", "esperas"
};

static const char *const inf_explica[DV_N] = {
    "no salen imágenes: cargas, pausa o el juego no presenta",
    "el limitador de FPS espera a propósito (tope del juego o RECOMP_FRAME_CAP)",
    "la sincronía vertical ata los FPS a la frecuencia del monitor",
    "la tarjeta gráfica no da más (la cola de la GPU va atrasada o Present espera a la GPU)",
    "compilar shaders la primera vez que aparece cada efecto",
    "el código del juego satura un núcleo de la CPU",
    "el hilo de render del port (recorrer el pushbuffer y mandar a D3D11) va al límite",
    "nada está al 100%: juego, render y GPU se esperan entre sí"
};

INF_FN void inf_seg_linea(FILE *o, const InfSeg *g)
{
    const DiagSeg *s = &g->s;
    double f = s->fps > 0 ? 1000.0 / s->fps : 0;
    double neto = s->walk < 0 ? -1 : s->walk - (s->pres > 0 ? s->pres : 0) - (s->cap > 0 ? s->cap : 0);
    char gpu[16], cola[16], ren[16], comp[16], jm[16];
    if (s->gpu < 0) snprintf(gpu, sizeof gpu, "-"); else snprintf(gpu, sizeof gpu, "%.1f", s->gpu);
    if (s->cola < 0) snprintf(cola, sizeof cola, "-"); else snprintf(cola, sizeof cola, "%.2f", s->cola);
    if (s->walk < 0) snprintf(ren, sizeof ren, "-"); else snprintf(ren, sizeof ren, "%.1f", neto < 0 ? 0 : neto);
    if (s->comp < 0) snprintf(comp, sizeof comp, "-"); else snprintf(comp, sizeof comp, "%.1f", s->comp);
    if (s->juego_max < 0) snprintf(jm, sizeof jm, "-"); else snprintf(jm, sizeof jm, "%.0f", s->juego_max);
    fprintf(o, "  %7.1f %6.1f %8.1f %7.1f  ", s->t, s->fps, f, s->max);
    inf_pad(o, inf_veredicto_es[g->v], 17);
    fprintf(o, " %6s %5s %6s %7s %5s\n", gpu, cola, ren, comp, jm);
}

INF_FN const char *inf_stall_causa(const InfStall *s)
{
    double neto = s->walk - (s->pres > 0 ? s->pres : 0) - (s->comp > 0 ? s->comp : 0) -
                  (s->map > 0 ? s->map : 0) - (s->vwait > 0 ? s->vwait : 0);
    if (s->comp >= 0.5 * s->ms) return "compilando shaders";
    if (s->map >= 0.5 * s->ms) return "esperando a la GPU (Map)";
    if (s->pres >= 0.5 * s->ms) return "Present: esperando a la GPU o al monitor";
    if (s->vwait >= 0.5 * s->ms) return "esperando a los hilos de vértices";
    if (neto >= 0.5 * s->ms) return "el hilo de render trabajando";
    return "fuera del render: el juego tardó en mandar el frame (carga, CPU del juego o espera)";
}

/* ---- escribir el informe ----------------------------------------------- */

INF_FN void inf_escribir(const Informe *I, FILE *o, long codigo)
{
    size_t i, nimg = 0, nsin = 0, ntir = 0;
    long cuenta[DV_N];
    InfMedia fps_v[DV_N];
    double *fps = NULL, *p99 = NULL;
    InfOrden *ord = NULL;
    InfMedia m_walk = { 0, 0 }, m_pres = { 0, 0 }, m_cap = { 0, 0 }, m_map = { 0, 0 }, m_vw = { 0, 0 };
    InfMedia m_comp = { 0, 0 }, m_gpu = { 0, 0 }, m_cola = { 0, 0 }, m_p50 = { 0, 0 };
    InfMedia m_jg = { 0, 0 }, m_jm = { 0, 0 }, m_ren = { 0, 0 }, m_proc = { 0, 0 }, m_sis = { 0, 0 };
    InfMedia m_waits = { 0, 0 }, m_vbl = { 0, 0 };
    InfMedia e_jm = { 0, 0 }, e_ren = { 0, 0 }, e_gpu = { 0, 0 };
    double sum_fps = 0, vram = -1, vram_max = -1, max_t = 0;
    const char *cfg = I->ncfg ? I->cfg[I->ncfg - 1] : "";
    double iw = -1, ih = -1, mw = -1, mh = -1, mhz = -1, msaa = -1, escala = -1;
    int top = -1, v;

    memset(cuenta, 0, sizeof cuenta);
    memset(fps_v, 0, sizeof fps_v);
    inf_cfg_wh(cfg, "interna", &iw, &ih, NULL);
    inf_cfg_wh(cfg, "monitor", &mw, &mh, &mhz);
    msaa = inf_cfg_num(cfg, "msaa");
    escala = inf_cfg_num(cfg, "escala");
    fputs("\xEF\xBB\xBF", o);
    fprintf(o, "INFORME DE RENDIMIENTO - Star Wars Obi-Wan, port de PC\n");
    fprintf(o, "Hecho al cerrar \"Jugar y medir\". No lleva rutas de tu PC: se puede compartir tal cual.\n");
    if (I->lanz[0]) fprintf(o, "Sesión: %s\n", I->lanz);
    if (codigo >= 0)
        fprintf(o, "El juego terminó con código %ld%s\n", codigo,
                codigo == 0 ? " (normal)" : " (no es 0: cerró con un error)");
    if (I->nprocesos > 1)
        fprintf(o, "Procesos del juego que dibujaron: %ld (el juego se relanza al cambiar de nivel; t vuelve a 0 en cada uno)\n",
                I->nprocesos);
    fprintf(o, "\n");

    if (I->nseg) {
        fps = (double *)malloc(I->nseg * sizeof *fps);
        p99 = (double *)malloc(I->nseg * sizeof *p99);
        ord = (InfOrden *)malloc(I->nseg * sizeof *ord);
    }
    if (!I->nseg || !fps || !p99 || !ord) {
        fprintf(o, "No hay líneas [DIAG] en el log: el juego no llegó a dibujar, o esta versión no trae el diagnóstico.\n\n");
        goto config;
    }

    for (i = 0; i < I->nseg; i++) {
        const DiagSeg *s = &I->seg[i].s;
        double w;
        v = I->seg[i].v;
        if (s->t > max_t) max_t = s->t;
        if (s->fps < 1.0) { nsin++; continue; }
        w = s->fps;                       /* pesar por frames */
        fps[nimg] = s->fps;
        p99[nimg] = s->p99 >= 0 ? s->p99 : 0;
        nimg++;
        sum_fps += s->fps;
        cuenta[v]++;
        inf_m(&fps_v[v], s->fps, 1);
        if (s->max > 50.0) ntir++;
        if (s->walk >= 0) {
            double neto = s->walk - (s->pres > 0 ? s->pres : 0) - (s->cap > 0 ? s->cap : 0);
            inf_m(&m_walk, neto < 0 ? 0 : neto, w);
            if (v == DV_ESPERAS) inf_m(&e_ren, (neto < 0 ? 0 : neto) * s->fps / 10.0, 1);   /* % del frame */
        }
        inf_m(&m_pres, s->pres, w);
        inf_m(&m_cap, s->cap, w);
        inf_m(&m_map, s->map, w);
        inf_m(&m_vw, s->vwait, w);
        inf_m(&m_comp, s->comp, w);
        inf_m(&m_gpu, s->gpu, w);
        inf_m(&m_cola, s->cola, w);
        inf_m(&m_p50, s->p50, w);
        inf_m(&m_jg, s->juego, 1);
        inf_m(&m_jm, s->juego_max, 1);
        inf_m(&m_ren, s->render, 1);
        inf_m(&m_proc, s->proc, 1);
        inf_m(&m_sis, s->sis, 1);
        inf_m(&m_waits, s->waits, 1);
        inf_m(&m_vbl, s->vbl, 1);
        if (v == DV_ESPERAS) {
            inf_m(&e_jm, s->juego_max, 1);
            if (s->gpu >= 0) inf_m(&e_gpu, s->gpu * s->fps / 10.0, 1);
        }
        if (s->vram > vram) vram = s->vram;
        if (s->vram_max > 0) vram_max = s->vram_max;
    }
    for (v = 1; v < DV_N; v++)
        if (cuenta[v] && (top < 0 || cuenta[v] > cuenta[top])) top = v;

    if (!nimg) {
        fprintf(o, "Medido %.0f s pero sin imagen en ningún segundo (%lu líneas [DIAG]).\n\n", max_t,
                (unsigned long)I->nseg);
        goto config;
    }
    qsort(fps, nimg, sizeof *fps, inf_cmp_d);
    qsort(p99, nimg, sizeof *p99, inf_cmp_d);

    fprintf(o, "== RESUMEN ==\n");
    fprintf(o, "Segundos medidos: %lu (%lu con imagen, %lu sin imagen: cargas, pausa o vídeos).\n",
            (unsigned long)I->nseg, (unsigned long)nimg, (unsigned long)nsin);
    fprintf(o, "FPS: media %.1f, mediana %.1f; el 5%% de segundos más lentos va a %.1f o menos; el 5%% más rápido a %.1f o más.\n",
            sum_fps / (double)nimg, inf_pct(fps, nimg, 0.5), inf_pct(fps, nimg, 0.05), inf_pct(fps, nimg, 0.95));
    fprintf(o, "Frame típico %.2f ms. En un segundo normal, el 1%% de frames más lentos tarda %.1f ms o más (%.0f FPS).\n",
            inf_mv(&m_p50), inf_pct(p99, nimg, 0.5), inf_pct(p99, nimg, 0.5) > 0 ? 1000.0 / inf_pct(p99, nimg, 0.5) : 0);
    fprintf(o, "Segundos con tirones (algún frame de más de 50 ms): %lu de %lu.\n", (unsigned long)ntir, (unsigned long)nimg);
    if (top > 0)
        fprintf(o, "Lo que más limita: %s, el %.0f%% del tiempo con imagen.\n", inf_veredicto_es[top],
                100.0 * (double)cuenta[top] / (double)nimg);
    fprintf(o, "\n");

    fprintf(o, "== QUÉ SUJETA LOS FPS (segundo a segundo) ==\n");
    {
        int hecho[DV_N], j;
        memset(hecho, 0, sizeof hecho);
        for (j = 1; j < DV_N; j++) {
            int b = -1, x;
            for (x = 1; x < DV_N; x++)
                if (!hecho[x] && cuenta[x] && (b < 0 || cuenta[x] > cuenta[b])) b = x;
            if (b < 0) break;
            hecho[b] = 1;
            fprintf(o, "  %3.0f%%  ", 100.0 * (double)cuenta[b] / (double)nimg);
            inf_pad(o, inf_veredicto_es[b], 17);
            fprintf(o, " a %5.1f FPS de media: %s\n", inf_mv(&fps_v[b]), inf_explica[b]);
        }
    }
    fprintf(o, "\n");

    fprintf(o, "== QUÉ PUEDES PROBAR ==\n");
    {
        double sh[DV_N];
        int dicho = 0, j;
        for (j = 0; j < DV_N; j++) sh[j] = (double)cuenta[j] / (double)nimg;
        if (sh[DV_GPU] >= 0.25) {
            fprintf(o, "- La tarjeta gráfica es el límite el %.0f%% del tiempo.", 100.0 * sh[DV_GPU]);
            if (iw > 0 && escala > 0)
                fprintf(o, " Baja la escala interna (ahora %.2f: imagen de %.0fx%.0f).", escala, iw, ih);
            if (mh > 0 && iw > 0 && mw > 0 && iw * ih > 1.2 * mw * mh)
                fprintf(o, " Con escala %.2f sale a la altura de tu monitor (%.0fx%.0f), %.1f veces menos píxeles.",
                        mh / 480.0, mw, mh, iw * ih / (mw * mh));
            if (msaa >= 4) fprintf(o, " O baja el MSAA de %.0fx a %.0fx.", msaa, msaa / 2);
            fprintf(o, "\n");
            dicho++;
        } else if (sh[DV_GPU] < 0.10 && ((iw > 0 && mw > 0 && iw * ih > 1.5 * mw * mh) || msaa >= 8)) {
            fprintf(o, "- Tus gráficos son exigentes (");
            if (iw > 0) fprintf(o, "imagen interna %.0fx%.0f", iw, ih);
            if (msaa > 0) fprintf(o, "%sMSAA %.0fx", iw > 0 ? ", " : "", msaa);
            fprintf(o, "), pero NO son lo que limita: la gráfica va sobrada el %.0f%% del tiempo. Bajarlos no dará más FPS.\n",
                    100.0 * (1.0 - sh[DV_GPU]));
            dicho++;
        }
        if (sh[DV_TOPE] >= 0.25) {
            double t = inf_cfg_num(cfg, "tope_titulo");
            char fc[32];
            inf_cfg_txt(cfg, "frame_cap", fc, sizeof fc);
            fprintf(o, "- El limitador frena los FPS a propósito el %.0f%% del tiempo", 100.0 * sh[DV_TOPE]);
            if (fc[0] && fc[0] != '-') fprintf(o, " (RECOMP_FRAME_CAP=%s): quítalo o súbelo si quieres más.\n", fc);
            else if (t > 0) fprintf(o, " (el propio juego pide %.0f FPS: en menús y vídeos es lo normal).\n", t);
            else fprintf(o, ".\n");
            dicho++;
        }
        if (sh[DV_VSYNC] >= 0.25) {
            fprintf(o, "- La sincronía vertical ata los FPS a tu monitor");
            if (mhz > 0) fprintf(o, " (%.0f Hz)", mhz);
            fprintf(o, " el %.0f%% del tiempo: es lo esperado. Sin vsync verías más FPS (y quizá tearing).\n",
                    100.0 * sh[DV_VSYNC]);
            dicho++;
        }
        if (sh[DV_SHADERS] >= 0.10) {
            fprintf(o, "- Compilar shaders frena el %.0f%% del tiempo: pasa la primera vez que sale cada efecto y debería bajar al repetir zona.\n",
                    100.0 * sh[DV_SHADERS]);
            dicho++;
        }
        if (sh[DV_CPU_JUEGO] >= 0.25) {
            fprintf(o, "- El código del juego satura un núcleo el %.0f%% del tiempo. Los ajustes gráficos no cambian esto: es trabajo del port.\n",
                    100.0 * sh[DV_CPU_JUEGO]);
            if (inf_cfg_num(cfg, "un_nucleo") > 0)
                fprintf(o, "  Además el juego está atado a un solo núcleo (RECOMP_GUEST_CPUS o RECOMP_GUEST_LOCK): quítalo.\n");
            dicho++;
        }
        if (sh[DV_RENDER] >= 0.25) {
            fprintf(o, "- El hilo de render del port es el límite el %.0f%% del tiempo. Bajar escala o MSAA casi no ayuda: es trabajo del port. Manda este informe.\n",
                    100.0 * sh[DV_RENDER]);
            dicho++;
        }
        if (sh[DV_ESPERAS] >= 0.25) {
            fprintf(o, "- El %.0f%% del tiempo nada está al 100%%: el juego, el render y la GPU se esperan entre sí. Bajar gráficos no subirá los FPS.\n",
                    100.0 * sh[DV_ESPERAS]);
            fprintf(o, "  En esos segundos: el hilo del juego más ocupado va al %.0f%% de un núcleo, el render trabaja el %.0f%% del frame",
                    inf_mv(&e_jm), inf_mv(&e_ren));
            if (inf_mv(&e_gpu) >= 0) fprintf(o, " y la GPU, como mucho, el %.0f%%", inf_mv(&e_gpu));
            fprintf(o, ".\n  Es un problema de sincronía del port: este informe es justo lo que hace falta para arreglarlo.\n");
            dicho++;
        }
        if (vram > 0 && vram_max > 0 && vram >= 0.9 * vram_max) {
            fprintf(o, "- La memoria de vídeo está casi llena (%.0f de %.0f MB): baja la escala interna o quita las texturas Ultra.\n",
                    vram, vram_max);
            dicho++;
        }
        if (inf_mv(&m_sis) >= 85) {
            fprintf(o, "- El PC entero va al %.0f%%: cierra programas pesados (navegador, grabación, descargas).\n", inf_mv(&m_sis));
            dicho++;
        }
        if (I->stall_n > 0 && I->stall_n >= (long)(nimg / 30 + 3)) {
            fprintf(o, "- Hay %ld frames de más de 100 ms: mira abajo qué los causa.\n", I->stall_n);
            dicho++;
        }
        if (!dicho) fprintf(o, "- Nada claro que tocar: ninguna pieza destaca. Manda este informe tal cual.\n");
        fprintf(o, "- Para comparar versiones, juega la misma zona con \"Jugar y medir\" y compara estos informes: si los FPS y el\n"
                   "  veredicto no cambian, la mejora no toca lo que a ti te limita.\n");
    }
    fprintf(o, "\n");

    fprintf(o, "== DÓNDE SE VA EL TIEMPO DE UN FRAME (media) ==\n");
    inf_col(o, "frame completo (1000 / FPS)", 1000.0 * (double)nimg / sum_fps, "%.2f ms", "");
    inf_col(o, "render en CPU (sin Present)", inf_mv(&m_walk), "%.2f ms", "recorrer el pushbuffer y llamar a D3D11");
    inf_col(o, "Present", inf_mv(&m_pres), "%.2f ms", "espera a la cola de la GPU o al vsync");
    inf_col(o, "limitador de FPS", inf_mv(&m_cap), "%.2f ms", "espera a propósito");
    inf_col(o, "esperas de Map", inf_mv(&m_map), "%.2f ms", "la GPU aún usa el búfer");
    inf_col(o, "esperas a los hilos de vértices", inf_mv(&m_vw), "%.2f ms", "");
    inf_col(o, "compilar shaders", inf_mv(&m_comp), "%.2f ms", "");
    inf_col(o, "GPU, del primer al último comando", inf_mv(&m_gpu), "%.2f ms",
            "máximo: incluye huecos en que la GPU espera a la CPU");
    inf_col(o, "cola de la GPU", inf_mv(&m_cola), "%.2f", "frames atrasados de media (0 = va sobrada)");
    fprintf(o, "\n");

    fprintf(o, "== CPU (en %% de un núcleo: 100 = un núcleo entero) ==\n");
    inf_col(o, "hilos del juego, sumados", inf_mv(&m_jg), "%.0f", "");
    inf_col(o, "el hilo del juego más ocupado", inf_mv(&m_jm), "%.0f", "85 o más: ese núcleo no da más");
    inf_col(o, "hilo de render", inf_mv(&m_ren), "%.0f", "");
    inf_col(o, "proceso entero", inf_mv(&m_proc), "%.0f", "");
    inf_col(o, "PC entero (% de todos los núcleos)", inf_mv(&m_sis), "%.0f %%", "");
    inf_col(o, "esperas del juego a la GPU, por s", inf_mv(&m_waits), "%.0f", "");
    inf_col(o, "vblanks del juego, por s", inf_mv(&m_vbl), "%.1f", "");
    if (I->nhilos) {
        int hecho[INF_MAXHILOS], j, puestos = 0;
        memset(hecho, 0, sizeof hecho);
        fprintf(o, "  Hilos que más gastan (media):");
        for (j = 0; j < I->nhilos && puestos < 12; j++) {
            int b = -1, x;
            for (x = 0; x < I->nhilos; x++)
                if (!hecho[x] && (b < 0 || I->hilos[x].suma > I->hilos[b].suma)) b = x;
            if (b < 0) break;
            hecho[b] = 1;
            if (I->hilos[b].suma / (double)nimg < 1.0) break;
            fprintf(o, "%s %s %.0f", puestos ? "," : "", I->hilos[b].nombre, I->hilos[b].suma / (double)nimg);
            puestos++;
        }
        fprintf(o, "\n");
    }
    fprintf(o, "\n");

    fprintf(o, "== MEMORIA DE VÍDEO ==\n");
    if (vram >= 0 && vram_max > 0)
        fprintf(o, "  Máximo usado %.0f MB de %.0f MB que Windows deja al juego (%.0f%%).\n\n", vram, vram_max,
                100.0 * vram / vram_max);
    else fprintf(o, "  No medida.\n\n");

config:
    fprintf(o, "== CON QUÉ SE DIBUJA ==\n");
    if (I->ncfg) {
        char gpu[160], vent[32], fc[32];
        double vmb = inf_cfg_num(cfg, "vram_mb");
        inf_cfg_txt(cfg, "gpu", gpu, sizeof gpu);
        inf_cfg_txt(cfg, "ventana", vent, sizeof vent);
        inf_cfg_txt(cfg, "frame_cap", fc, sizeof fc);
        fprintf(o, "  Tarjeta: %s", gpu[0] ? gpu : "?");
        if (vmb > 0) fprintf(o, " (%.0f MB)", vmb);
        fprintf(o, "\n");
        if (iw > 0) {
            fprintf(o, "  Imagen interna %.0fx%.0f", iw, ih);
            if (mw > 0) fprintf(o, " en un monitor de %.0fx%.0f a %.0f Hz (%.2f veces sus píxeles)", mw, mh, mhz,
                                iw * ih / (mw * mh));
            fprintf(o, "\n");
        }
        fprintf(o, "  MSAA %.0fx, anisotrópico %.0fx, escala %.2f, vsync %s, tearing %s, ventana %s\n",
                msaa, inf_cfg_num(cfg, "aniso"), escala, inf_sino(inf_cfg_num(cfg, "vsync")),
                inf_sino(inf_cfg_num(cfg, "tearing")), vent[0] ? vent : "?");
        {
            double tt = inf_cfg_num(cfg, "tope_titulo");
            if (tt > 0) fprintf(o, "  Tope que pide el juego %.0f FPS", tt);
            else fprintf(o, "  El juego no pide tope de FPS");
        }
        fprintf(o, ", RECOMP_FRAME_CAP %s, núcleos %.0f, juego en un solo núcleo %s, Vulkan (DXVK) %s\n",
                fc[0] ? fc : "-", inf_cfg_num(cfg, "nucleos"),
                inf_sino(inf_cfg_num(cfg, "un_nucleo")), inf_sino(inf_cfg_num(cfg, "dxvk")));
        for (i = 0; i + 1 < (size_t)I->ncfg; i++)
            if (strcmp(inf_sin_pid(I->cfg[i]), inf_sin_pid(cfg)) != 0) fprintf(o, "  Otro proceso: %s\n", I->cfg[i]);
    } else fprintf(o, "  Sin [DIAG-CFG] en el log.\n");
    if (I->env[0]) fprintf(o, "  Ajustes RECOMP_ que recibió el juego:%s\n", I->env);
    for (i = 0; i < (size_t)I->npant; i++) fprintf(o, "  %s\n", I->pant[i]);
    for (i = 0; i < (size_t)I->nmsg; i++) fprintf(o, "  Aviso del diagnóstico: %s\n", I->msg[i]);
    fprintf(o, "\n");
    if (!nimg) goto stalls;

    {
        size_t n = 0, j;
        const char *cab = "        t    FPS frame ms  máx ms  veredicto           gpu  cola render shaders juego\n";
        for (i = 0; i < I->nseg; i++)
            if (I->seg[i].s.fps >= 1.0) { ord[n].k = I->seg[i].s.fps; ord[n].i = i; n++; }
        qsort(ord, n, sizeof *ord, inf_cmp_orden);
        fprintf(o, "== LOS SEGUNDOS MÁS LENTOS ==\n%s", cab);
        for (j = 0; j < n && j < 10; j++) inf_seg_linea(o, &I->seg[ord[j].i]);
        fprintf(o, "  (t en segundos; gpu, render y shaders en ms por frame; juego = %% de un núcleo del hilo más ocupado)\n\n");
        n = 0;
        for (i = 0; i < I->nseg; i++)
            if (I->seg[i].s.fps >= 1.0 && I->seg[i].s.max > 50.0) { ord[n].k = -I->seg[i].s.max; ord[n].i = i; n++; }
        if (n) {
            qsort(ord, n, sizeof *ord, inf_cmp_orden);
            fprintf(o, "== LOS TIRONES MÁS GRANDES (el frame más largo de cada segundo) ==\n%s", cab);
            for (j = 0; j < n && j < 10; j++) inf_seg_linea(o, &I->seg[ord[j].i]);
            fprintf(o, "\n");
        }
    }

stalls:
    if (I->stall_n) {
        InfStall s[INF_MAXSTALL];
        int j, x;
        memcpy(s, I->stall, sizeof s);
        for (j = 0; j < I->nstall; j++)           /* de peor a mejor */
            for (x = j + 1; x < I->nstall; x++)
                if (s[x].ms > s[j].ms) { InfStall t = s[j]; s[j] = s[x]; s[x] = t; }
        fprintf(o, "== FRAMES DE MÁS DE 100 ms ==\n  %ld en total. Los peores:\n", I->stall_n);
        for (j = 0; j < I->nstall; j++)
            fprintf(o, "  %8.1f ms: render %.1f, shaders %.1f, Map %.1f, vértices %.1f, Present+tope %.1f -> %s\n",
                    s[j].ms, s[j].walk, s[j].comp, s[j].map, s[j].vwait, s[j].pres, inf_stall_causa(&s[j]));
        fprintf(o, "\n");
    }

    fprintf(o, "== AVISOS Y ERRORES DEL LOG (por etiqueta) ==\n");
    if (!I->ntags) fprintf(o, "  Ninguno.\n");
    else {
        int hecho[INF_MAXTAGS], j;
        memset(hecho, 0, sizeof hecho);
        for (j = 0; j < I->ntags && j < 25; j++) {
            int b = -1, x;
            for (x = 0; x < I->ntags; x++)
                if (!hecho[x] && (b < 0 || I->tags[x].n > I->tags[b].n)) b = x;
            hecho[b] = 1;
            fprintf(o, "  %-24s x%-6ld %s\n", I->tags[b].tag, I->tags[b].n, I->tags[b].ej);
        }
        if (I->ntags > 25) fprintf(o, "  ... y %d etiquetas más.\n", I->ntags - 25);
        if (I->tags_fuera) fprintf(o, "  ... y %ld líneas de otras etiquetas.\n", I->tags_fuera);
    }
    {
        int j, cab = 0;
        for (j = 0; j < (int)(sizeof inf_normal / sizeof inf_normal[0]); j++) {
            if (!I->normales[j]) continue;
            if (!cab) fprintf(o, "  No cuentan (parecen errores pero son normales):\n");
            cab = 1;
            fprintf(o, "    x%-6ld %s\n", I->normales[j], inf_normal[j].que);
        }
    }
    fprintf(o, "\n");

    fprintf(o, "== CÓMO SE LEE ==\n"
               "Cada segundo el juego anota cuánto tarda cada parte del frame y qué hilos gastan CPU, y le pone un veredicto:\n");
    for (v = 1; v < DV_N; v++) {
        fputs("  ", o);
        inf_pad(o, inf_veredicto_es[v], 17);
        fprintf(o, " %s\n", inf_explica[v]);
    }
    fprintf(o, "\"GPU\" es el tiempo entre el primer y el último comando del frame en la tarjeta: es un máximo, porque\n"
               "también cuenta los huecos en que la tarjeta espera a la CPU. La \"cola\" dice si la tarjeta va atrasada.\n"
               "Las líneas [DIAG] del log (una por segundo) tienen todos los números.\n"
               "Si lo compartes (por ejemplo en GitHub), adjunta este archivo; el log completo lleva rutas de tu PC.\n");
    free(fps);
    free(p99);
    free(ord);
}

#ifdef _WIN32
#include <share.h>
/* Lee el log y escribe el informe. Devuelve los segundos [DIAG] leidos, o -1
 * si no pudo abrir uno de los dos archivos. El log se abre compartido: el
 * lanzador todavia lo tiene abierto para escribir. */
INF_FN long inf_generar(const wchar_t *log_path, const wchar_t *out_path, long codigo)
{
    FILE *in, *out = NULL;
    Informe *I;
    long n;
    in = _wfsopen(log_path, L"rb", _SH_DENYNO);
    if (!in) return -1;
    I = (Informe *)calloc(1, sizeof *I);
    if (!I) { fclose(in); return -1; }
    inf_leer(I, in);
    fclose(in);
    if (_wfopen_s(&out, out_path, L"w") || !out) { inf_liberar(I); free(I); return -1; }
    inf_escribir(I, out, codigo);
    fclose(out);
    n = (long)I->nseg;
    inf_liberar(I);
    free(I);
    return n;
}
#endif

#endif /* OBIWAN_INFORME_H */
