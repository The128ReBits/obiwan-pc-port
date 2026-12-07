/*
 * diag_veredicto.h -- (Claude, 0.5.0) RECOMP_DIAG: what holds the frame rate.
 *
 * Plain C, no Windows: the game writes one [DIAG] line per second with these
 * fields (nv2a_gpu_tt.c), the launcher reads them back to write the session
 * report (tools/obiwan_informe.h), and tests/diag_offline checks both ends
 * against the same functions. A field that was not measured is -1. The
 * launcher is built with /W4 /WX: everything here is inline, so a file that
 * uses only part of it gets no "unreferenced function" warning.
 *
 * Times are milliseconds per presented frame, averaged over the second.
 *   walk  render thread walking the pushbuffer and drawing with D3D11. It
 *         includes the present below, which happens inside a walk.
 *   cap   the frame limiter's wait (frame_limit: title cap or RECOMP_FRAME_CAP)
 *   pres  IDXGISwapChain::Present itself (blocks when the GPU queue is full,
 *         or on vsync)
 *   map   waiting for D3D11 Map of dynamic buffers (the GPU still using them)
 *   vwait waiting for the vertex worker threads
 *   comp  compiling shaders the first time they are seen
 *   gpu   GPU time from the frame's first command to its last (timestamp
 *         queries). An upper bound of the GPU's work for the frame: it also
 *         counts the gaps where the GPU waited for the CPU's next commands.
 *         Well below the frame time: the graphics card is not what limits.
 *         Near the frame time: either, and cola decides.
 *   cola  when a frame ends, how many earlier frames the GPU still had not
 *         finished (averaged). 0: the GPU keeps up with the CPU. 0.5 or more:
 *         on half the frames the GPU took longer than the CPU, it is behind.
 * CPU figures are percent of one core over the second (GetThreadTimes):
 *   juego     all the title's threads added up; juego_max the busiest one
 *   render    the pushbuffer thread (the walk above, and its idle polling)
 *   proc      the whole process; sis the whole machine (percent of all cores)
 */
#ifndef DIAG_VEREDICTO_H
#define DIAG_VEREDICTO_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#define DIAG_FN static __inline
#else
#define DIAG_FN static inline
#endif

typedef struct DiagSeg {
    double t;                       /* seconds since the first frame */
    double fps, p50, p99, max;      /* frame times, ms */
    double h33, h50;                /* frames over 33.4 / 50 ms */
    double walk, cap, pres, map, vwait, comp;
    double gpu, cola;
    double juego, juego_max, render, proc, sis;
    double waits, vbl, gate;        /* per second: title GPU waits, guest vblanks, gate ms */
    double vram, vram_max;          /* MB used / budget, local video memory */
    double vsync, hz, tope;         /* vsync 0/1, monitor Hz, frame limit Hz (0 none) */
    double un_nucleo;               /* 1: the title's threads share one core */
} DiagSeg;

enum {
    DV_SIN_IMAGEN, DV_TOPE, DV_VSYNC, DV_GPU, DV_SHADERS,
    DV_CPU_JUEGO, DV_RENDER, DV_ESPERAS, DV_N
};

static const char *const diag_veredicto_id[DV_N] = {
    "sin-imagen", "tope", "vsync", "gpu", "shaders", "cpu-juego", "render", "esperas"
};

static const char *const diag_veredicto_texto[DV_N] = {
    "no salen imagenes (pantalla de carga, pausa, o el juego no presenta)",
    "el limitador de FPS espera a proposito (tope del juego o RECOMP_FRAME_CAP)",
    "la sincronia vertical sujeta los FPS a la frecuencia del monitor",
    "la tarjeta grafica no da mas: baja escala interna o MSAA",
    "compilacion de shaders (tirones la primera vez que aparece algo)",
    "el codigo del juego (CPU) no da mas: un nucleo al limite",
    "el hilo de render (recorrer el pushbuffer y enviar a D3D11) no da mas",
    "nada esta saturado: los hilos se esperan entre si (sincronia juego/GPU)"
};

DIAG_FN int diag_cerca(double a, double b, double tol) { return b > 0 && a >= b * (1.0 - tol) && a <= b * (1.0 + tol); }

/* Which part holds the frame rate over one second. Order matters: a deliberate
 * wait (limiter, vsync) explains everything below it, so it is named first.
 *   tope     the limiter waited a quarter of the frame, or the frame rate sits
 *            on the limit and the limiter waited at all
 *   vsync    vsync on and the frame rate on the refresh (or on 1/2, 1/3 of it
 *            with Present blocking: vsync rounds a late frame to the next one)
 *   gpu      the GPU queue stays behind with a GPU span near the frame, or
 *            Present blocks a quarter of the frame (beyond the half refresh
 *            vsync costs on average), or Map waits a fifth of it
 *   shaders  first-time shader compiles take a fifth of the frame
 *   cpu-juego one title thread at 85% of a core (or the title held to one core
 *            and its threads at 90% together)
 *   render   the render thread busy (walk without Present and limiter) for
 *            85% of the frame
 *   esperas  none of the above */
DIAG_FN int diag_veredicto(const DiagSeg *s)
{
    double f, pres_gpu;
    if (s->fps < 1.0) return DV_SIN_IMAGEN;
    f = 1000.0 / s->fps;
    if (s->cap >= 0 && (s->cap >= 0.25 * f ||
                        (s->tope > 0 && diag_cerca(s->fps, s->tope, 0.05) && s->cap >= 0.02 * f)))
        return DV_TOPE;
    if (s->vsync > 0 && s->hz > 0) {
        double r = s->fps / s->hz;
        if ((r >= 0.95 && r <= 1.05) ||
            (s->pres >= 0.25 * f && ((r >= 0.475 && r <= 0.525) || (r >= 0.316 && r <= 0.35))))
            return DV_VSYNC;
    }
    pres_gpu = s->pres < 0 ? -1 : s->pres - (s->vsync > 0 && s->hz > 0 ? 500.0 / s->hz : 0);
    if ((s->cola >= 0.5 && (s->gpu < 0 || s->gpu >= 0.85 * f)) ||
        pres_gpu >= 0.25 * f ||
        (s->map >= 0 && s->map >= 0.20 * f))
        return DV_GPU;
    if (s->comp >= 0 && s->comp >= 0.20 * f) return DV_SHADERS;
    if (s->juego_max >= 85.0 || (s->un_nucleo > 0 && s->juego >= 90.0)) return DV_CPU_JUEGO;
    if (s->walk >= 0 && s->walk - (s->pres > 0 ? s->pres : 0) - (s->cap > 0 ? s->cap : 0) >= 0.85 * f)
        return DV_RENDER;
    return DV_ESPERAS;
}

/* Hitches: a frame over 50 ms in the second. */
DIAG_FN int diag_tirones(const DiagSeg *s) { return s->max > 50.0; }

/* Key order of the line. diag_parse accepts any order and unknown keys. */
#define DIAG_CAMPOS(X) \
    X(t, "%.1f") X(fps, "%.1f") X(p50, "%.2f") X(p99, "%.2f") X(max, "%.2f") \
    X(h33, "%.0f") X(h50, "%.0f") X(walk, "%.2f") X(cap, "%.2f") X(pres, "%.2f") \
    X(map, "%.2f") X(vwait, "%.2f") X(comp, "%.2f") X(gpu, "%.2f") X(cola, "%.2f") \
    X(juego, "%.0f") X(juego_max, "%.0f") X(render, "%.0f") X(proc, "%.0f") X(sis, "%.0f") \
    X(waits, "%.0f") X(vbl, "%.1f") X(gate, "%.0f") X(vram, "%.0f") X(vram_max, "%.0f") \
    X(vsync, "%.0f") X(hz, "%.0f") X(tope, "%.0f") X(un_nucleo, "%.0f")

DIAG_FN void diag_seg_vacio(DiagSeg *s)
{
#define DIAG_X(k, f) s->k = -1;
    DIAG_CAMPOS(DIAG_X)
#undef DIAG_X
}

/* "t=12.0 fps=87.3 ... => cpu-juego[,tirones] | hilos: name pct ..." (no tag). */
DIAG_FN size_t diag_format(const DiagSeg *s, const char *hilos, char *out, size_t n)
{
    size_t k = 0;
    int v = diag_veredicto(s), w;
    if (!n) return 0;
    out[0] = 0;
#define DIAG_X(key, f) \
    if (k < n) { \
        if (s->key < 0) w = snprintf(out + k, n - k, "%s" #key "=-", k ? " " : ""); \
        else w = snprintf(out + k, n - k, "%s" #key "=" f, k ? " " : "", s->key); \
        if (w > 0) k += (size_t)w; \
    }
    DIAG_CAMPOS(DIAG_X)
#undef DIAG_X
    if (k < n) {
        w = snprintf(out + k, n - k, " => %s%s | hilos:%s%s", diag_veredicto_id[v],
                     diag_tirones(s) ? ",tirones" : "", hilos && hilos[0] ? " " : "", hilos ? hilos : "");
        if (w > 0) k += (size_t)w;
    }
    if (k >= n) k = n - 1;
    out[k] = 0;
    return k;
}

DIAG_FN int diag_veredicto_por_id(const char *p, size_t len)
{
    int i;
    for (i = 0; i < DV_N; i++)
        if (strlen(diag_veredicto_id[i]) == len && !strncmp(p, diag_veredicto_id[i], len)) return i;
    return -1;
}

/* Reads a line from diag_format (the "[DIAG]" tag and anything before it may
 * be there). Returns the verdict written in the line (-1 if none), fills s
 * and, if wanted, the thread list. 0 fields read -> returns -2. */
DIAG_FN int diag_parse(const char *line, DiagSeg *s, int *tirones, char *hilos, size_t hn)
{
    const char *p = strstr(line, "[DIAG]");
    const char *end, *q;
    int got = 0, v = -1;
    diag_seg_vacio(s);
    if (tirones) *tirones = 0;
    if (hilos && hn) hilos[0] = 0;
    p = p ? p + 6 : line;
    end = strstr(p, "=>");
    if (!end) end = p + strlen(p);
    while (p < end) {
        const char *eq;
        char key[24];
        size_t kl;
        while (p < end && *p == ' ') p++;
        eq = p;
        while (eq < end && *eq != '=' && *eq != ' ') eq++;
        if (eq >= end || *eq != '=') { while (p < end && *p != ' ') p++; continue; }
        kl = (size_t)(eq - p);
        if (kl && kl < sizeof key) {
            double val = -1;
            memcpy(key, p, kl); key[kl] = 0;
            if (eq[1] != '-') val = atof(eq + 1);
#define DIAG_X(k, f) if (!strcmp(key, #k)) { s->k = val; got++; } else
            DIAG_CAMPOS(DIAG_X) {}
#undef DIAG_X
        }
        p = eq + 1;
        while (p < end && *p != ' ') p++;
    }
    if (*end == '=') {
        size_t vl;
        q = end + 2;
        while (*q == ' ') q++;
        vl = strcspn(q, ", |\r\n");
        v = diag_veredicto_por_id(q, vl);
        if (tirones && !strncmp(q + vl, ",tirones", 8)) *tirones = 1;
        q = strstr(q, "hilos:");
        if (q && hilos && hn) {
            size_t l;
            q += 6;
            while (*q == ' ') q++;
            l = strcspn(q, "\r\n");
            if (l >= hn) l = hn - 1;
            memcpy(hilos, q, l); hilos[l] = 0;
        }
    }
    return got ? v : -2;
}

#endif /* DIAG_VEREDICTO_H */
