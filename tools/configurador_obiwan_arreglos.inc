/* Controles del configurador. El lanzador 11 ya interpreta estas asignaciones
 * mediante sus claves existentes o [Developer] extra; el INI sigue en v1. */
typedef struct {
    const char *var, *clave;
    int ayuda, defecto, sombras;
} Arreglo;

#define FIX(n, clave, defecto, sombras) { "RECOMP_FIX_" #n, clave, T_FIX_##n, defecto, sombras }
static const Arreglo k_arreglos[] = {
    FIX(APU_PANIC, "fix_apu_panic", 1, 0),
    FIX(BOOT_MENU, NULL, 1, 0),
    FIX(CAPTURA_PAUSA, NULL, 1, 0),
    FIX(CRASH_DIAG, NULL, 1, 0),
    FIX(CUBE_REFLECT, NULL, 1, 1),
    FIX(CUBE_REFLECT2, NULL, 1, 1),
    FIX(FF_FOGGEN, NULL, 1, 1),
    FIX(FF_GPU, NULL, 0, 0),
    FIX(FF_LIGHT2, NULL, 1, 1),
    FIX(FPSCLAMP, NULL, 1, 0),
    FIX(GPU_CONTIG_FIRST, NULL, 1, 0),
    FIX(GPU_DIAG_TIMERS, NULL, 1, 0),
    FIX(GPU_SURFACE_BOUNDS, NULL, 1, 0),
    FIX(GPU_WAIT, "fix_gpu_wait", 1, 0),
    FIX(LAST_SAMPLE, "fix_last_sample", 1, 0),
    FIX(MENU_CAMERA, NULL, 1, 0),
    FIX(MKB_LR, "fix_mkb_lr", 1, 0),
    FIX(PANORAMICA, "camara_panoramica", 1, 0),
    FIX(PB_BOUNDS, NULL, 1, 0),
    FIX(PB_BULK_REGS, NULL, 1, 0),
    FIX(PB_HOTSPIN, NULL, 1, 0),
    FIX(PB_INVENTORY_GATE, NULL, 1, 0),
    FIX(PB_WRAP, NULL, 1, 0),
    FIX(QUIET_REPORT, NULL, 1, 0),
    FIX(READ_BOUNCE, "fix_read_bounce", 1, 0),
    FIX(RELAUNCH_HANDOFF, NULL, 1, 0),
    FIX(SHADOW_PCF, "fix_shadow_pcf", 1, 1),
    FIX(SHADOW_SOFT, "sombras_suaves", 1, 1),
    FIX(STREAM_OFF, NULL, 1, 0),
    FIX(STREAM_STALE, "fix_stream_stale", 1, 0),
    FIX(SW_METHODS, "fix_sw_methods", 1, 0),
    FIX(T16_PRESENT_DIAG, NULL, 1, 0),
    FIX(T16_SWAMP_DIAG, NULL, 1, 0),
    FIX(T16_WATER_DIAG, NULL, 1, 0),
    FIX(TEX_LOD, "fix_tex_lod", 1, 0),
    FIX(TEXGEN, NULL, 1, 0),
    FIX(TEXSUM_FULL, NULL, 1, 0),
    FIX(UNHANDLED_GATE, NULL, 1, 0),
    FIX(VERTEX_FETCH_PLAN, NULL, 1, 0),
    FIX(VOLUME_TEX, NULL, 1, 0),
    FIX(WALK_CLASSIFY, NULL, 1, 0),
    FIX(WALK_FF_DIRTY, NULL, 1, 0),
    FIX(WALK_INDEX, NULL, 1, 0),
    FIX(ZBIAS_FLOAT, NULL, 1, 0),
    FIX(ZBIAS_SLOPE, NULL, 1, 0),
    FIX(ZBIAS_UNITS, NULL, 1, 0),
    FIX(ZONLY_CLEAR, NULL, 1, 1),
};
#undef FIX
#define N_ARREGLOS ((int)(sizeof k_arreglos / sizeof k_arreglos[0]))

static int ajuste_del_arreglo(const Arreglo *a)
{
    if (!a->clave) return -1;
    if (!strcmp(a->clave, "camara_panoramica")) return AJ("Display", a->clave);
    if (!strcmp(a->clave, "sombras_suaves")) return AJ("Graphics", a->clave);
    return AJ("Developer", a->clave);
}

/* Igual que aj_entorno: espacios iniciales omitidos, nombres de entorno
 * sin distinción de mayúsculas en Windows y la última asignación prevalece. */
static int extra_es_var(const char *p, size_t n, const char *var)
{
    size_t m = strlen(var);
    while (n && *p == ' ') { p++; n--; }
    return n > m && p[m] == '=' && !_strnicmp(p, var, m);
}

static int estado_arreglo(const Arreglo *a)
{
    int i = ajuste_del_arreglo(a);
    int dev = aj_dev_activo(&g_conf);
    int on = a->defecto;
    if (i >= 0 && (!aj_defs[i].dev || dev)) on = !strcmp(g_conf.val[i], "si");
    if (dev) {
        const char *p = V("Developer", "extra");
        while (*p) {
            const char *end = strchr(p, ';');
            if (!end) end = p + strlen(p);
            if (extra_es_var(p, (size_t)(end - p), a->var)) {
                const char *v = strchr(p, '=') + 1;
                /* FF_GPU solo acepta 1 exacto; los demás se desactivan con prefijo 0. */
                on = a->defecto ? v[0] != '0' : end - v == 1 && v[0] == '1';
            }
            p = *end ? end + 1 : end;
        }
    }
    return on;
}

static int quitar_extra(char *out, const char *in, const char *var)
{
    const char *p = in;
    size_t used = 0;
    int quitada = 0;
    while (*p) {
        const char *end = strchr(p, ';');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (extra_es_var(p, len, var)) quitada = 1;
        else {
            if (used) out[used++] = ';';
            memcpy(out + used, p, len);
            used += len;
        }
        p += len;
        if (*p == ';') p++;
    }
    out[used] = 0;
    if (!quitada) strcpy_s(out, AJ_VMAX, in);
    return quitada;
}

static int escribir_arreglo(const Arreglo *a, int on)
{
    int i = ajuste_del_arreglo(a);
    int ie = AJ("Developer", "extra");
    char extra[AJ_VMAX];
    quitar_extra(extra, g_conf.val[ie], a->var);
    if (i < 0 && on != a->defecto) {
        size_t used = strlen(extra);
        if (used + (used != 0) + strlen(a->var) + 2 >= AJ_VMAX - 1) {
            poner_estado(C_AVISO, L"%s", T(T_FIX_SPACE));
            return 0;
        }
        sprintf_s(extra + used, AJ_VMAX - used, "%s%s=%d", used ? ";" : "", a->var, on);
    }
    if (i >= 0) poner_val(i, on ? "si" : "no");
    poner_val(ie, extra);
    return 1;
}

static const Arreglo *arreglo_camara(void)
{
    int k;
    for (k = 0; k < N_ARREGLOS; k++)
        if (!strcmp(k_arreglos[k].var, "RECOMP_FIX_PANORAMICA")) return &k_arreglos[k];
    return NULL;
}

static const char *camara_visible(const char *ini)
{
    const Arreglo *a = arreglo_camara();
    return a ? (estado_arreglo(a) ? "si" : "no") : ini;
}

static void actualizar_arreglos(void)
{
    int k;
    for (k = 0; k < g_nctl; k++)
        if (g_ctl[k].kind == K_FIX)
            marcar(g_ctl[k].h, estado_arreglo(&k_arreglos[g_ctl[k].sub]));
}

static void cambiar_arreglo(int k)
{
    const Arreglo *a = &k_arreglos[k];
    int ie = AJ("Developer", "extra"), j;
    if (!aj_dev_activo(&g_conf) || !escribir_arreglo(a, !estado_arreglo(a))) return;
    actualizar_arreglos();
    for (j = 0; j < g_nctl; j++)
        if (g_ctl[j].kind == K_AJ_EDIT && g_ctl[j].aj == ie) {
            g_construyendo = 1;
            SetWindowTextW(g_ctl[j].h, W(g_conf.val[ie]));
            g_construyendo = 0;
        }
    poner_estado(C_GRIS, L"%s", L"");
    actualizar_sucio();
}

static void filas_arreglos(int solo_sombras)
{
    int k, activo = aj_dev_activo(&g_conf);
    for (k = 0; k < N_ARREGLOS; k++) {
        const Arreglo *a = &k_arreglos[k];
        const wchar_t *nombre;
        HWND b;
        wchar_t detalle[440];
        if (solo_sombras && !a->sombras) continue;
        nombre = W(a->var);
        b = boton(nombre, B_CHECK, estado_arreglo(a), g_x0, g_y, g_ancho, S(28), K_FIX, -1, k);
        if (b) EnableWindow(b, activo);
        _snwprintf_s(detalle, ARRAYSIZE(detalle), _TRUNCATE, L"%s  ·  %s",
                     T(a->ayuda), T(a->defecto ? T_DEFAULT_ON : T_DEFAULT_OFF));
        g_y += S(28) + texto_en(g_x0 + S(28), g_y + S(28), g_ancho - S(28), detalle, g_f_normal, C_GRIS) + S(9);
    }
}

static const char *const k_calidad[] = { "escala_interna", "antialias", "anisotropico", "mipmaps",
                                       "sombras_contacto", "resplandor", "luz_rebotada", "reflejos_suelo" };
#define K_LUZ 4   /* k_calidad: from here on, the new lighting */
static const struct {
    const char *id;
    const char *val[ARRAYSIZE(k_calidad)];
    const char *aspecto;
} k_perfiles_rapidos[] = {
    { "original",    { "1",   "no",         "1",  "si", "no", "no", "no", "no" }, NULL },
    { "rendimiento", { "1.5", "fxaa",       "8",  "si", "no", "no", "no", "no" }, NULL },
    { "calidad",     { "2",   "msaa4",      "16", "si", "no", "no", "no", "no" }, NULL },
    { "1440p",       { "3",   "msaa4",      "16", "si", "no", "no", "no", "no" }, "16:9" },
    { "4k",          { "4.5", "fxaa",       "16", "si", "no", "no", "no", "no" }, "16:9" },
    { "maximo",      { "4.5", "msaa8_fxaa", "16", "si", "no", "no", "no", "no" }, "16:9" },
    { "5k",          { "6",   "fxaa",       "16", "si", "no", "no", "no", "no" }, "16:9" },
    { "8k",          { "9",   "fxaa",       "16", "si", "no", "no", "no", "no" }, "16:9" },
    { "ultimate",    { "4.5", "msaa4_fxaa", "16", "si", "media", "medio", "media", "medios" }, "16:9" },
};

static const char *perfil_visible(void)
{
    const char *id = V("Graphics", "preset");
    size_t p, k;
    for (p = 0; p < ARRAYSIZE(k_perfiles_rapidos); p++)
        if (!strcmp(id, k_perfiles_rapidos[p].id)) {
            for (k = 0; k < ARRAYSIZE(k_calidad); k++)
                if (strcmp(V("Graphics", k_calidad[k]), k_perfiles_rapidos[p].val[k])) return "personalizado";
            if (k_perfiles_rapidos[p].aspecto && strcmp(V("Display", "aspecto"), k_perfiles_rapidos[p].aspecto)) return "personalizado";
            return id;
        }
    return id;
}

static void aplicar_perfil(void)
{
    const char *id = V("Graphics", "preset");
    size_t p, k;
    for (p = 0; p < ARRAYSIZE(k_perfiles_rapidos); p++)
        if (!strcmp(id, k_perfiles_rapidos[p].id)) {
            for (k = 0; k < ARRAYSIZE(k_calidad); k++)
                poner_val(AJ("Graphics", k_calidad[k]), k_perfiles_rapidos[p].val[k]);
            if (k_perfiles_rapidos[p].aspecto) poner_val(AJ("Display", "aspecto"), k_perfiles_rapidos[p].aspecto);
            return;
        }
}

static int es_ajuste_de_perfil(const AjDef *d)
{
    size_t k;
    for (k = 0; k < ARRAYSIZE(k_calidad); k++)
        if (!strcmp(d->clave, k_calidad[k])) return 1;
    return 0;
}
static int es_ajuste_de_luz(const AjDef *d)
{
    size_t k;
    for (k = K_LUZ; k < ARRAYSIZE(k_calidad); k++)
        if (!strcmp(d->clave, k_calidad[k])) return 1;
    return 0;
}
static int es_ajuste_de_calidad(const AjDef *d)
{
    return es_ajuste_de_perfil(d) && !es_ajuste_de_luz(d);
}
