/* test_importar_iso.c -- prueba offline de las ISO reducidas con el importador
 * real del configurador (auditoría 2026-12-06).
 *
 * Incluye tools/configurador_obiwan_tareas.inc sin cambios, con el mismo
 * preámbulo que tools/configurador_obiwan.c (cabeceras, textos y globales).
 * Ese archivo lo usan "Configurar Obi-Wan.exe" y "Obi-Wan.exe" (fusión).
 * No abre ventanas ni arranca el juego, el lanzador ni el configurador:
 * solo lee las ISO y escribe dentro de CARPETA_TEMPORAL.
 *
 *   test_importar_iso.exe CARPETA_REDUCIDAS CARPETA_ORIGINALES CARPETA_TEMPORAL
 *
 * CARPETA_TEMPORAL debe estar vacía o no existir. Hace de carpeta del
 * programa (g_base = TEMP\prog) y de %LOCALAPPDATA% (g_local = TEMP\local),
 * así que nunca toca la instalación ni los datos reales.
 *
 *  1. Identifica (como --identificar) las 6 ISO reducidas y las 6 originales:
 *     misma edición, mismo número de archivos y mismo SHA-256 del XBE.
 *  2. Importa entera la reducida de USA en TEMP\prog\private\game\usa.
 *  3. Importa entera la reducida de Francia en TEMP\prog\private\game\france.
 *     Como en una instalación con USA: lo igual a USA se enlaza, el resto se copia.
 *  4. Repetir la importación de Francia: se niega (ya importada).
 *  5. Vuelve a verificar las dos carpetas leyendo del disco (SHA-256).
 *  6. Una ISO reducida cortada (primeros 64 MB) se rechaza sin crear nada.
 *
 * Los EXTRACCION.json se comparan después con el inventario de las ISO
 * originales (comparar_extraccion.py). */

#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <uxtheme.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <mmdeviceapi.h>
#include <propidl.h>
#include <functiondiscoverykeys_devpkey.h>
#include <xaudio2.h>
#include <xinput.h>
#include <wincodec.h>
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "obiwan_ajustes.h"

#pragma warning(disable: 4204)
#pragma warning(disable: 4505)

enum {
#define TX(id, ...) id,
#include "configurador_obiwan_textos.h"
#undef TX
    T_N
};
static const char *const g_idiomas[] = { TX_IDIOMAS };
#define N_IDIOMAS ((int)(sizeof g_idiomas / sizeof g_idiomas[0]))
static const char *const g_tx[T_N][N_IDIOMAS] = {
#define TX(id, ...) { __VA_ARGS__ },
#include "configurador_obiwan_textos.h"
#undef TX
};

static HINSTANCE g_inst;
static wchar_t g_base[MAX_PATH];
static wchar_t g_local_raiz[MAX_PATH];
static wchar_t g_local[MAX_PATH];
static wchar_t g_ini[MAX_PATH];
static AjConf g_conf, g_guardada;
static int g_lang;
static int g_dpi = 96, g_dpi_forzado;
static int g_oscuro, g_tema_forzado;
static int g_captura;
static HANDLE g_out = INVALID_HANDLE_VALUE;

#include "configurador_obiwan_tareas.inc"

/* ------------------------------------------------------------------ */
static int g_ok, g_mal;
#define CHECK(c, ...) do { if (c) g_ok++; else { g_mal++; printf("FALLO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const struct { const wchar_t *nombre; const char *id; } ISOS[] = {
    { L"USA", "usa" }, { L"Europe", "europe" }, { L"Spain", "spain" },
    { L"France", "france" }, { L"Germany", "germany" }, { L"Italy", "italy" } };
#define N_ISOS ((int)ARRAYSIZE(ISOS))

static const char *texto_error(int e)
{
    if (!e) return "sin error";
    return e > 0 && e < T_N ? g_tx[e][0] : "?";
}

static void ruta_iso(wchar_t *o, const wchar_t *dir, const wchar_t *nombre)
{
    _snwprintf_s(o, MAX_PATH, _TRUNCATE, L"%s\\Star Wars - Obi-Wan (%s).iso", dir, nombre);
}

static int progreso(void *ctx, int hecho, int total, const wchar_t *que)
{
    (void)ctx; (void)que;
    if (total > 1 && hecho && hecho % 2000 == 0) { printf("    %d/%d\n", hecho, total); fflush(stdout); }
    return 0;
}

static int identificar(const wchar_t *iso, Importacion *im)
{
    memset(im, 0, sizeof *im);
    wcsncpy_s(im->iso, MAX_PATH, iso, _TRUNCATE);
    im->solo_identificar = 1;
    return importar_iso(im, NULL, NULL, NULL);
}

static int importar(const wchar_t *iso, const wchar_t *destino, Importacion *im, double *seg)
{
    ULONGLONG t0 = GetTickCount64(); volatile LONG cancelar = 0; int r;
    memset(im, 0, sizeof *im);
    wcsncpy_s(im->iso, MAX_PATH, iso, _TRUNCATE);
    if (destino) wcsncpy_s(im->destino, MAX_PATH, destino, _TRUNCATE);
    r = importar_iso(im, progreso, NULL, &cancelar);
    *seg = (double)(GetTickCount64() - t0) / 1000.0;
    return r;
}

static int info_arch(const wchar_t *p, BY_HANDLE_FILE_INFORMATION *bi)
{
    HANDLE h = CreateFileW(p, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    int ok;
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = GetFileInformationByHandle(h, bi) != 0;
    CloseHandle(h);
    return ok;
}

/* Archivos de dir que son el mismo archivo (enlace duro) que el de igual ruta en base. */
static int contar_enlaces(const wchar_t *dir, const wchar_t *base, unsigned long long *bytes, int *raros)
{
    Extraccion x; int i, enl = 0;
    *bytes = 0; *raros = 0;
    if (!extraccion_leer(dir, &x)) return -1;
    for (i = 0; i < x.n; i++) {
        wchar_t rel[MAX_PATH], a[MAX_PATH * 2], b[MAX_PATH * 2], *c; BY_HANDLE_FILE_INFORMATION fa, fb;
        u8w(x.a[i].path, rel, MAX_PATH);
        for (c = rel; *c; c++) if (*c == L'/') *c = L'\\';
        _snwprintf_s(a, MAX_PATH * 2, _TRUNCATE, L"%s\\%s", dir, rel);
        _snwprintf_s(b, MAX_PATH * 2, _TRUNCATE, L"%s\\%s", base, rel);
        if (!info_arch(a, &fa)) { (*raros)++; continue; }
        if (fa.nNumberOfLinks < 2) continue;
        if (info_arch(b, &fb) && fa.dwVolumeSerialNumber == fb.dwVolumeSerialNumber &&
            fa.nFileIndexHigh == fb.nFileIndexHigh && fa.nFileIndexLow == fb.nFileIndexLow) {
            enl++; *bytes += x.a[i].size;
        } else (*raros)++;
    }
    free(x.a);
    return enl;
}

static void comprobar_carpeta(const char *id, const wchar_t *dir, int esperados)
{
    Verif v; ULONGLONG t0 = GetTickCount64(); int r;
    r = verificar(dir, 0, &v, NULL, NULL);
    printf("  %-8s total=%d bien=%d cambiados=%d faltan=%d sobran=%d (%.1f s)\n", id, v.total, v.ok,
           v.cambiados, v.faltan, v.sobran, (double)(GetTickCount64() - t0) / 1000.0);
    if (v.detalle.p) printf("%s", v.detalle.p);
    CHECK(r && !v.sin_json && v.total == esperados && v.ok == esperados && !v.cambiados && !v.faltan && !v.sobran,
          "%s: verificación", id);
    free(v.detalle.p);
}

int wmain(int argc, wchar_t **argv)
{
    const wchar_t *red, *orig, *tmp;
    int narch[N_ISOS] = {0}, i;
    if (argc < 4) { printf("uso: test_importar_iso CARPETA_REDUCIDAS CARPETA_ORIGINALES CARPETA_TEMPORAL\n"); return 2; }
    SetConsoleOutputCP(CP_UTF8);
    red = argv[1]; orig = argv[2]; tmp = argv[3];
    if (!dir_vacio(tmp) || es_arch(tmp)) { printf("CARPETA_TEMPORAL tiene que estar vacía o no existir\n"); return 2; }
    wcsncpy_s(g_local_raiz, MAX_PATH, tmp, _TRUNCATE);
    _snwprintf_s(g_base, MAX_PATH, _TRUNCATE, L"%s\\prog", tmp);
    _snwprintf_s(g_local, MAX_PATH, _TRUNCATE, L"%s\\local", tmp);
    if (!crear_dirs(g_base) || !crear_dirs(g_local)) { printf("no puedo crear la carpeta temporal\n"); return 2; }

    /* 1. identificar */
    printf("== 1. identificar (importar_iso con solo_identificar, como --identificar)\n");
    for (i = 0; i < N_ISOS; i++) {
        wchar_t pr[MAX_PATH], po[MAX_PATH]; Importacion ir, io; Iso s; int rr, ro, ar, ao;
        unsigned long long br = 0, bo = 0, tr = 0, to = 0;
        ruta_iso(pr, red, ISOS[i].nombre); ruta_iso(po, orig, ISOS[i].nombre);
        ar = iso_abrir(&s, pr); if (!ar) { br = s.base; tr = s.tam; iso_cerrar(&s, pr); }
        ao = iso_abrir(&s, po); if (!ao) { bo = s.base; to = s.tam; iso_cerrar(&s, po); }
        rr = identificar(pr, &ir);
        ro = identificar(po, &io);
        printf("  %-8s reducida: %s, partición 0x%llX, %llu bytes, %d archivos, XBE %s\n", ISOS[i].id,
               rr ? (ir.ed ? ir.ed->id : "?") : texto_error(ir.error), br, tr, ir.narch, ir.hex);
        printf("  %-8s original: %s, partición 0x%llX, %llu bytes, %d archivos, XBE %s\n", "",
               ro ? (io.ed ? io.ed->id : "?") : texto_error(io.error), bo, to, io.narch, io.hex);
        CHECK(!ar && br == 0, "%s: la reducida no abre en la partición 0 (%d, 0x%llX)", ISOS[i].id, ar, br);
        CHECK(!ao && bo == 0x18300000ull, "%s: la original no abre en 0x18300000", ISOS[i].id);
        CHECK(rr && ir.error == 0 && ir.ed && !strcmp(ir.ed->id, ISOS[i].id), "%s: reducida identificada como %s (%s)",
              ISOS[i].id, ir.ed ? ir.ed->id : "nada", texto_error(ir.error));
        CHECK(ro && io.error == 0 && io.ed && !strcmp(io.ed->id, ISOS[i].id), "%s: original identificada como %s (%s)",
              ISOS[i].id, io.ed ? io.ed->id : "nada", texto_error(io.error));
        CHECK(ir.narch == io.narch && ir.narch > 8000, "%s: %d archivos en la reducida, %d en la original", ISOS[i].id, ir.narch, io.narch);
        CHECK(!strcmp(ir.hex, io.hex), "%s: XBE distinto", ISOS[i].id);
        CHECK(tr && to && tr * 3 < to, "%s: la reducida no ocupa menos de un tercio", ISOS[i].id);
        narch[i] = io.narch;
    }

    /* 2. importar USA */
    {
        wchar_t pr[MAX_PATH], usa[MAX_PATH], fr[MAX_PATH], j[MAX_PATH], t[MAX_PATH]; Importacion im; double seg; int r;
        unsigned long long bytes; int enl, raros;
        _snwprintf_s(usa, MAX_PATH, _TRUNCATE, L"%s\\private\\game\\usa", g_base);
        _snwprintf_s(fr, MAX_PATH, _TRUNCATE, L"%s\\private\\game\\france", g_base);

        printf("== 2. importar la reducida de USA (destino por defecto)\n");
        ruta_iso(pr, red, L"USA");
        r = importar(pr, NULL, &im, &seg);
        printf("  usa: r=%d error=%d (%s) archivos=%d donde=%ls  %.1f s\n", r, im.error, texto_error(im.error), im.narch, im.donde, seg);
        CHECK(r == 1 && im.error == 0 && im.ed && !strcmp(im.ed->id, "usa"), "usa: importación");
        CHECK(im.narch == narch[0], "usa: %d archivos, esperados %d", im.narch, narch[0]);
        CHECK(!_wcsicmp(im.donde, usa), "usa: destino %ls", im.donde);
        _snwprintf_s(j, MAX_PATH, _TRUNCATE, L"%s\\EXTRACCION.json", usa);
        _snwprintf_s(t, MAX_PATH, _TRUNCATE, L"%s.importando", usa);
        CHECK(es_arch(j) && !es_dir(t), "usa: falta EXTRACCION.json o quedó .importando");

        /* 3. importar Francia junto a USA */
        printf("== 3. importar la reducida de Francia (con USA ya importada)\n");
        ruta_iso(pr, red, L"France");
        r = importar(pr, NULL, &im, &seg);
        printf("  france: r=%d error=%d (%s) archivos=%d donde=%ls  %.1f s\n", r, im.error, texto_error(im.error), im.narch, im.donde, seg);
        CHECK(r == 1 && im.error == 0 && im.ed && !strcmp(im.ed->id, "france"), "france: importación");
        CHECK(im.narch == narch[3], "france: %d archivos, esperados %d", im.narch, narch[3]);
        CHECK(!_wcsicmp(im.donde, fr), "france: destino %ls", im.donde);
        _snwprintf_s(j, MAX_PATH, _TRUNCATE, L"%s\\EXTRACCION.json", fr);
        _snwprintf_s(t, MAX_PATH, _TRUNCATE, L"%s.importando", fr);
        CHECK(es_arch(j) && !es_dir(t), "france: falta EXTRACCION.json o quedó .importando");
        enl = contar_enlaces(fr, usa, &bytes, &raros);
        printf("  france: %d archivos enlazados a los de USA (%.2f GB), %d raros\n", enl, (double)bytes / 1073741824.0, raros);
        CHECK(enl > 0 && raros == 0, "france: enlaces %d, raros %d", enl, raros);
        CHECK(enl < narch[3], "france: todo enlazado (no debería)");

        /* 4. repetir */
        printf("== 4. repetir la importación de Francia\n");
        r = importar(pr, NULL, &im, &seg);
        printf("  france otra vez: r=%d error=%d (%s)\n", r, im.error, texto_error(im.error));
        CHECK(r == 0 && im.error == T_E_YA_IMPORTADA, "france repetida: error %d", im.error);
        CHECK(!es_dir(t), "france repetida: dejó .importando");

        /* 5. verificar */
        printf("== 5. verificar las carpetas importadas (SHA-256 leyendo del disco)\n");
        comprobar_carpeta("usa", usa, narch[0]);
        comprobar_carpeta("france", fr, narch[3]);
    }

    /* 6. ISO cortada */
    printf("== 6. ISO reducida cortada (primeros 64 MB de la de Francia)\n");
    {
        wchar_t pr[MAX_PATH], dcort[MAX_PATH], cort[MAX_PATH], dest[MAX_PATH], t[MAX_PATH];
        static unsigned char buf[1 << 20]; HANDLE fi, fo; DWORD rd, wr; int k, ok = 1, r; Importacion im; double seg;
        ruta_iso(pr, red, L"France");
        _snwprintf_s(dcort, MAX_PATH, _TRUNCATE, L"%s\\cortada", tmp);
        crear_dirs(dcort);
        ruta_iso(cort, dcort, L"France");
        fi = CreateFileW(pr, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        fo = CreateFileW(cort, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (fi == INVALID_HANDLE_VALUE || fo == INVALID_HANDLE_VALUE) ok = 0;
        for (k = 0; ok && k < 64; k++)
            ok = ReadFile(fi, buf, sizeof buf, &rd, NULL) && rd == sizeof buf && WriteFile(fo, buf, rd, &wr, NULL) && wr == rd;
        if (fi != INVALID_HANDLE_VALUE) CloseHandle(fi);
        if (fo != INVALID_HANDLE_VALUE) CloseHandle(fo);
        CHECK(ok, "no pude escribir la ISO cortada");
        _snwprintf_s(dest, MAX_PATH, _TRUNCATE, L"%s\\destino_cortada", tmp);
        _snwprintf_s(t, MAX_PATH, _TRUNCATE, L"%s.importando", dest);
        r = importar(cort, dest, &im, &seg);
        printf("  cortada: r=%d error=%d (%s) detalle=%ls\n", r, im.error, texto_error(im.error), im.detalle);
        CHECK(r == 0 && im.error == T_E_ESTRUCTURA, "cortada: error %d", im.error);
        CHECK(!es_dir(dest) && !es_dir(t), "cortada: creó carpetas");
    }

    printf("\nRESULTADO: %d bien, %d mal\n", g_ok, g_mal);
    return g_mal ? 1 : 0;
}
