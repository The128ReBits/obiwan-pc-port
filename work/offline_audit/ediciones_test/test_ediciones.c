/* test_ediciones.c -- prueba offline de las ediciones (auditoría 2026-12-06).
 *
 * Usa el código real de tools/obiwan_ajustes.h (tabla aj_ediciones, firma del
 * XBE, búsqueda de datos, validación y carga del ini). No arranca el juego,
 * el lanzador ni el configurador.
 *
 *   test_ediciones.exe CARPETA_XBES CARPETA_TEMPORAL
 *
 * CARPETA_XBES tiene game\<edicion>\default.xbe sacados de las ISO por
 * extraer_xbe.py. CARPETA_TEMPORAL debe estar vacía o no existir (misma unidad,
 * para enlaces duros). */
#include "../../../tools/obiwan_ajustes.h"
#include <stdio.h>

static int g_ok, g_mal;
#define CHECK(c, ...) do { if (c) g_ok++; else { g_mal++; printf("FALLO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Paso 3 del lanzador (tools/lanzador_obiwan_completo9.c:377-425 y 479)
 * sin [Paths] carpeta_juego ni find_game_dir: elige carpeta de datos,
 * carpeta del código y RECOMP_XBOX_LANGUAGE para la edición elegida. */
enum { L_BIEN, L_FALTA_DATOS, L_NO_DATOS, L_SIN_BUILD, L_OTRA_ED, L_FALTA_BASE };
static int lanzador_paso3(const wchar_t *base, const wchar_t *dev, const AjEdicion **ped,
                          wchar_t *game, wchar_t *codigo, unsigned *idioma)
{
    const AjEdicion *ed = *ped, *ed_xbe; wchar_t xbe[MAX_PATH]; char hex[65];
    game[0] = codigo[0] = 0;
    if (ed->edicion_codigo && !aj_datos_edicion(base, dev, ed->id, game, MAX_PATH)) return L_FALTA_DATOS;
    if (!game[0] && !aj_datos_edicion(base, dev, ed->id, game, MAX_PATH)) return L_NO_DATOS;
    _snwprintf_s(xbe, MAX_PATH, _TRUNCATE, L"%s\\default.xbe", game);
    ed_xbe = aj_edicion_xbe(xbe, hex);
    if (ed_xbe && !ed_xbe->build) return L_SIN_BUILD;
    if (ed->edicion_codigo && ed_xbe != ed) return L_OTRA_ED;
    if (ed_xbe && ed_xbe != ed) ed = ed_xbe;
    if (ed->edicion_codigo) {
        char base_hex[65];
        if (!aj_datos_edicion(base, dev, ed->edicion_codigo, codigo, MAX_PATH) ||
            _snwprintf_s(xbe, MAX_PATH, _TRUNCATE, L"%ls\\default.xbe", codigo) < 0 ||
            aj_edicion_xbe(xbe, base_hex) != aj_edicion(ed->edicion_codigo))
            return L_FALTA_BASE;
    }
    *idioma = ed->idioma_xbox;
    *ped = ed;
    return L_BIEN;
}

static int crear_dirs(const wchar_t *d)
{
    wchar_t t[MAX_PATH]; wchar_t *p;
    wcsncpy_s(t, MAX_PATH, d, _TRUNCATE);
    for (p = t + 3; *p; p++)
        if (*p == L'\\') { *p = 0; CreateDirectoryW(t, NULL); *p = L'\\'; }
    return CreateDirectoryW(t, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

/* tmp\<raiz>\<sub>\<ed_dir>\default.xbe = enlace duro al XBE de <ed_xbe>. */
static int poner_xbe(const wchar_t *xbes, const wchar_t *dir, const char *ed_xbe)
{
    wchar_t src[MAX_PATH], dst[MAX_PATH];
    _snwprintf_s(src, MAX_PATH, _TRUNCATE, L"%s\\game\\%hs\\default.xbe", xbes, ed_xbe);
    _snwprintf_s(dst, MAX_PATH, _TRUNCATE, L"%s\\default.xbe", dir);
    if (!crear_dirs(dir)) return 0;
    if (CreateHardLinkW(dst, src, NULL)) return 1;
    return CopyFileW(src, dst, TRUE);
}

static int cuenta_items(const char *s)
{
    int n = 1;
    if (!s || !*s) return 0;
    for (; *s; s++) if (*s == ';') n++;
    return n;
}

int wmain(int argc, wchar_t **argv)
{
    static const struct { const char *id; unsigned idioma; } esperado[] = {
        { "usa", 1 }, { "europe", 1 }, { "spain", 5 }, { "france", 4 }, { "germany", 3 }, { "italy", 6 } };
    const wchar_t *xbes, *tmp;
    int i, j, il;
    if (argc < 3) { printf("uso: test_ediciones CARPETA_XBES CARPETA_TEMPORAL\n"); return 2; }
    xbes = argv[1]; tmp = argv[2];
    SetConsoleOutputCP(CP_UTF8);

    /* 1. tabla */
    printf("== tabla aj_ediciones (%d)\n", AJ_NED);
    { volatile int ned = AJ_NED; CHECK(ned == 6, "AJ_NED = %d", ned); }
    for (i = 0; i < AJ_NED; i++) {
        const AjEdicion *e = &aj_ediciones[i];
        CHECK(aj_edicion(e->id) == e, "aj_edicion(%s)", e->id);
        CHECK(strlen(e->sha256) == 64, "%s: sha de %zu caracteres", e->id, strlen(e->sha256));
        CHECK(e->idioma_xbox >= 1 && e->idioma_xbox <= 9, "%s: idioma_xbox %u", e->id, e->idioma_xbox);
        CHECK(e->partidas && *e->partidas, "%s: sin partidas", e->id);
        for (j = 0; j < 3; j++)
            CHECK(e->nombres_fr_de_it[j] && e->idiomas_fr_de_it[j], "%s: falta nombre fr/de/it %d", e->id, j);
        for (j = i + 1; j < AJ_NED; j++) {
            CHECK(_stricmp(e->id, aj_ediciones[j].id), "id repetido %s", e->id);
            CHECK(strcmp(e->sha256, aj_ediciones[j].sha256), "sha repetido %s/%s", e->id, aj_ediciones[j].id);
            CHECK(_stricmp(e->partidas, aj_ediciones[j].partidas), "partidas compartidas %s/%s", e->id, aj_ediciones[j].id);
        }
        if (e->edicion_codigo) {
            const AjEdicion *c = aj_edicion(e->edicion_codigo);
            CHECK(c != NULL, "%s: edicion_codigo %s no existe", e->id, e->edicion_codigo);
            CHECK(c && !c->edicion_codigo, "%s: la base también delega", e->id);
            CHECK(c && c->build, "%s: la base no tiene build", e->id);
            CHECK(e->build != NULL, "%s: localizada sin build", e->id);
            CHECK(c && !strcmp(c->id, "usa"), "%s: base %s (main.c solo acepta usa)", e->id, e->edicion_codigo);
        }
    }
    for (i = 0; i < (int)ARRAYSIZE(esperado); i++) {
        const AjEdicion *e = aj_edicion(esperado[i].id);
        CHECK(e && e->idioma_xbox == esperado[i].idioma, "%s: idioma_xbox %u, esperado %u",
              esperado[i].id, e ? e->idioma_xbox : 0, esperado[i].idioma);
        CHECK(e && (i < 2 ? !e->edicion_codigo : e->edicion_codigo != NULL), "%s: edicion_codigo", esperado[i].id);
    }

    /* 2. firma real de cada XBE sacado de su ISO */
    printf("== firma de los XBE de las ISO\n");
    for (i = 0; i < AJ_NED; i++) {
        wchar_t x[MAX_PATH]; char hex[65]; const AjEdicion *e;
        _snwprintf_s(x, MAX_PATH, _TRUNCATE, L"%s\\game\\%hs\\default.xbe", xbes, aj_ediciones[i].id);
        e = aj_edicion_xbe(x, hex);
        printf("  %-8s -> %-8s %s\n", aj_ediciones[i].id, e ? e->id : "(nada)", hex);
        CHECK(e == &aj_ediciones[i], "XBE de %s identificado como %s", aj_ediciones[i].id, e ? e->id : "nada");
    }

    /* 3. ajuste [Language] edicion */
    printf("== [Language] edicion\n");
    il = aj_indice("Language", "edicion");
    CHECK(il >= 0, "no existe [Language] edicion");
    if (il >= 0) {
        const AjDef *d = &aj_defs[il]; char id[64], out[AJ_VMAX]; int n = 0;
        while (aj_opcion(d, n, id, sizeof id, NULL, NULL)) {
            CHECK(aj_edicion(id) != NULL, "opción %s sin edición", id);
            n++;
        }
        CHECK(n == AJ_NED, "%d opciones para %d ediciones", n, AJ_NED);
        CHECK(cuenta_items(d->opc_es) == AJ_NED, "opc_es tiene %d", cuenta_items(d->opc_es));
        CHECK(cuenta_items(d->opc_en) == AJ_NED, "opc_en tiene %d", cuenta_items(d->opc_en));
        for (i = 0; i < AJ_NED; i++) {
            CHECK(aj_validar(il, aj_ediciones[i].id, out, sizeof out) && !strcmp(out, aj_ediciones[i].id),
                  "aj_validar(%s)", aj_ediciones[i].id);
        }
        CHECK(aj_validar(il, "FRANCE", out, sizeof out) && !strcmp(out, "france"), "mayúsculas no normalizan");
        CHECK(!aj_validar(il, "klingon", out, sizeof out), "acepta klingon");
        CHECK(aj_validar(il, d->defecto, out, sizeof out) && !strcmp(out, "usa"), "defecto %s", d->defecto);
    }

    /* 4. obiwan.ini con cada edición nueva */
    printf("== aj_cargar\n");
    CHECK(crear_dirs(tmp), "no puedo crear %ls", tmp);
    {
        static const char *ids[] = { "spain", "france", "germany", "italy" };
        for (i = 0; i < 4; i++) {
            wchar_t ini[MAX_PATH]; char txt[128]; FILE *f; AjConf *c = (AjConf *)calloc(1, sizeof *c); int r;
            _snwprintf_s(ini, MAX_PATH, _TRUNCATE, L"%s\\obiwan_%hs.ini", tmp, ids[i]);
            sprintf_s(txt, sizeof txt, "ini_version = %d\r\n[Language]\r\nedicion = %s\r\n", AJ_INI_VERSION, ids[i]);
            if (_wfopen_s(&f, ini, L"wb") || !f) { CHECK(0, "no puedo escribir el ini"); free(c); continue; }
            fputs(txt, f); fclose(f);
            r = aj_cargar(ini, c);
            CHECK(r == 1 && c->navisos == 0, "%s: aj_cargar %d avisos=%d: %s", ids[i], r, c->navisos, c->avisos);
            CHECK(il >= 0 && !strcmp(c->val[il], ids[i]), "%s: leído %s", ids[i], il >= 0 ? c->val[il] : "?");
            DeleteFileW(ini);
            free(c);
        }
    }

    /* 5. paso 3 del lanzador con datos reales (enlaces duros a los XBE) */
    printf("== lanzador (paso 3, replicado)\n");
    {
        wchar_t dev[MAX_PATH], game[MAX_PATH], codigo[MAX_PATH], d[MAX_PATH], vacio[MAX_PATH];
        const AjEdicion *ed; unsigned idioma; int r;
        /* a) importado en %LOCALAPPDATA%: dev\game\<id> */
        _snwprintf_s(dev, MAX_PATH, _TRUNCATE, L"%s\\dev", tmp);
        _snwprintf_s(vacio, MAX_PATH, _TRUNCATE, L"%s\\prog_vacio", tmp);
        crear_dirs(vacio);
        for (i = 0; i < AJ_NED; i++) {
            _snwprintf_s(d, MAX_PATH, _TRUNCATE, L"%s\\game\\%hs", dev, aj_ediciones[i].id);
            CHECK(poner_xbe(xbes, d, aj_ediciones[i].id), "no puedo poner %s", aj_ediciones[i].id);
        }
        for (i = 0; i < AJ_NED; i++) {
            ed = &aj_ediciones[i]; idioma = 0;
            r = lanzador_paso3(vacio, dev, &ed, game, codigo, &idioma);
            printf("  dev  %-8s r=%d idioma=%u codigo=%ls\n", aj_ediciones[i].id, r, idioma, codigo[0] ? codigo : L"(propio)");
            if (!aj_ediciones[i].build) { CHECK(r == L_SIN_BUILD, "%s: r=%d", aj_ediciones[i].id, r); continue; }
            CHECK(r == L_BIEN, "%s: r=%d", aj_ediciones[i].id, r);
            CHECK(idioma == aj_ediciones[i].idioma_xbox, "%s: idioma %u", aj_ediciones[i].id, idioma);
            if (aj_ediciones[i].edicion_codigo) {
                wchar_t esp[MAX_PATH];
                _snwprintf_s(esp, MAX_PATH, _TRUNCATE, L"%s\\game\\usa", dev);
                CHECK(!_wcsicmp(codigo, esp), "%s: código en %ls", aj_ediciones[i].id, codigo);
            } else CHECK(!codigo[0], "%s: no debería poner OBIWAN_CODE_DIR", aj_ediciones[i].id);
        }
        /* b) importado junto al programa: base\private\game\<id>, sin USA */
        {
            wchar_t base[MAX_PATH], dev2[MAX_PATH];
            _snwprintf_s(base, MAX_PATH, _TRUNCATE, L"%s\\prog", tmp);
            _snwprintf_s(dev2, MAX_PATH, _TRUNCATE, L"%s\\dev_vacio", tmp);
            crear_dirs(dev2);
            _snwprintf_s(d, MAX_PATH, _TRUNCATE, L"%s\\private\\game\\germany", base);
            poner_xbe(xbes, d, "germany");
            ed = aj_edicion("germany");
            r = lanzador_paso3(base, dev2, &ed, game, codigo, &idioma);
            printf("  prog germany sin usa: r=%d\n", r);
            CHECK(r == L_FALTA_BASE, "germany sin usa: r=%d", r);
            /* usa con el XBE de España: no vale como base */
            _snwprintf_s(d, MAX_PATH, _TRUNCATE, L"%s\\private\\game\\usa", base);
            poner_xbe(xbes, d, "spain");
            r = lanzador_paso3(base, dev2, &ed, game, codigo, &idioma);
            printf("  prog germany con usa falsa: r=%d\n", r);
            CHECK(r == L_FALTA_BASE, "usa falsa: r=%d", r);
            /* datos de Italia en la carpeta france: rechazo */
            _snwprintf_s(d, MAX_PATH, _TRUNCATE, L"%s\\private\\game\\france", base);
            poner_xbe(xbes, d, "italy");
            ed = aj_edicion("france");
            r = lanzador_paso3(base, dev2, &ed, game, codigo, &idioma);
            printf("  prog france con xbe de italy: r=%d\n", r);
            CHECK(r == L_OTRA_ED, "france/italy: r=%d", r);
            /* sin importar */
            ed = aj_edicion("italy");
            r = lanzador_paso3(base, dev2, &ed, game, codigo, &idioma);
            printf("  prog italy sin importar: r=%d\n", r);
            CHECK(r == L_FALTA_DATOS, "italy sin datos: r=%d", r);
            /* la carpeta del programa tiene prioridad sobre %LOCALAPPDATA% */
            _snwprintf_s(d, MAX_PATH, _TRUNCATE, L"%s\\prog2\\private\\game\\italy", tmp);
            poner_xbe(xbes, d, "italy");
            _snwprintf_s(base, MAX_PATH, _TRUNCATE, L"%s\\prog2", tmp);
            r = lanzador_paso3(base, dev, &ed, game, codigo, &idioma);
            printf("  prog2 italy + usa en dev: r=%d idioma=%u game=%ls\n", r, idioma, game);
            CHECK(r == L_BIEN && idioma == 6 && wcsstr(game, L"prog2\\private\\game\\italy"), "mezcla prog/dev: r=%d", r);
        }
    }

    printf("\nRESULTADO: %d bien, %d mal\n", g_ok, g_mal);
    return g_mal ? 1 : 0;
}
