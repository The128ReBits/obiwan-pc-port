/*
 * test_diag.c -- (Claude, 0.5.0) RECOMP_DIAG sin el juego.
 *
 * 1. diag_veredicto: un caso por veredicto, y los bordes que se colaban
 *    (vsync con Present bloqueado, tope con espera corta del limitador).
 * 2. diag_format -> diag_parse: lo que escribe el juego es lo que lee el
 *    lanzador.
 * 3. El informe del lanzador (tools/obiwan_informe.h) sobre una sesion
 *    inventada: secciones, porcentajes, avisos agrupados, y que no se escapa
 *    ninguna ruta.
 * Se compila como el lanzador dentro de Obi-Wan.exe: /W4 /WX /utf-8.
 */
#include "../../../../tools/obiwan_informe.h"

static int fallos, pruebas;

#define OK(c, ...) do { pruebas++; if (!(c)) { fallos++; printf("FALLO %s:%d: ", __FILE__, __LINE__); \
                        printf(__VA_ARGS__); printf("\n"); } } while (0)

static DiagSeg base(double fps)
{
    DiagSeg s;
    diag_seg_vacio(&s);
    s.t = 10; s.fps = fps; s.p50 = 1000.0 / (fps > 0 ? fps : 1); s.p99 = s.p50 * 1.3; s.max = s.p50 * 1.5;
    s.walk = 5; s.cap = 0; s.pres = 0.2; s.map = 0; s.vwait = 0; s.comp = 0;
    s.gpu = 4; s.cola = 0; s.juego = 80; s.juego_max = 55; s.render = 60; s.proc = 150; s.sis = 12;
    s.vsync = 0; s.hz = 165; s.tope = 0; s.un_nucleo = 0;
    return s;
}

static void veredictos(void)
{
    DiagSeg s;
    int v;
#define VER(esperado, desc) v = diag_veredicto(&s); \
    OK(v == (esperado), "%s: %s, esperaba %s", desc, diag_veredicto_id[v], diag_veredicto_id[esperado])

    s = base(0);                                VER(DV_SIN_IMAGEN, "sin frames");
    s = base(60); s.cap = 5;                    VER(DV_TOPE, "limitador 5 ms a 60");
    s = base(59.5); s.tope = 60; s.cap = 0.5;   VER(DV_TOPE, "en el tope con espera corta");
    s = base(59.5); s.tope = 60; s.cap = 0;     VER(DV_ESPERAS, "en el tope pero sin esperar: no es el tope");
    s = base(40); s.tope = 60; s.cap = 0.5;     VER(DV_ESPERAS, "lejos del tope");
    s = base(164); s.vsync = 1;                 VER(DV_VSYNC, "vsync a 165");
    s = base(30); s.vsync = 1; s.hz = 60; s.pres = 12;
                                                VER(DV_VSYNC, "vsync a la mitad con Present bloqueado");
    s = base(30); s.vsync = 1; s.hz = 60; s.pres = 0.5;
                                                VER(DV_ESPERAS, "30 con vsync pero Present sin esperar");
    s = base(80); s.cola = 0.9; s.gpu = 12;     VER(DV_GPU, "cola atrasada y GPU llena");
    s = base(80); s.cola = 0.9; s.gpu = 3;      VER(DV_ESPERAS, "cola atrasada pero GPU casi vacia");
    s = base(100); s.pres = 6;                  VER(DV_GPU, "Present bloquea sin vsync");
    s = base(100); s.vsync = 1; s.pres = 4;     VER(DV_ESPERAS, "Present con vsync: medio refresco no es la GPU");
    s = base(100); s.vsync = 1; s.pres = 6.5;   VER(DV_GPU, "Present con vsync mas alla del medio refresco");
    s = base(100); s.map = 3;                   VER(DV_GPU, "Map espera");
    s = base(100); s.comp = 4;                  VER(DV_SHADERS, "compilando shaders");
    s = base(100); s.juego_max = 95;            VER(DV_CPU_JUEGO, "un hilo del juego al 95");
    s = base(100); s.un_nucleo = 1; s.juego = 92;
                                                VER(DV_CPU_JUEGO, "juego en un nucleo al 92");
    s = base(100); s.walk = 9.5; s.pres = 0.3;  VER(DV_RENDER, "render 9.2 de 10 ms");
    s = base(100); s.walk = 9.5; s.pres = 3;    VER(DV_GPU, "walk alto por Present: no es el render");
    s = base(100);                              VER(DV_ESPERAS, "nada lleno");
    s = base(100); s.gpu = -1; s.cola = -1; s.walk = -1;
                                                VER(DV_ESPERAS, "sin medidas de GPU");
#undef VER
    s = base(100); s.max = 60;
    OK(diag_tirones(&s), "max 60 ms es tiron");
    s.max = 40;
    OK(!diag_tirones(&s), "max 40 ms no es tiron");
}

static void ida_y_vuelta(void)
{
    DiagSeg s = base(87.3), r;
    char line[1400], hilos[256], tagged[1500];
    int v, tir;
    s.t = 123.4; s.max = 61.5; s.gpu = -1; s.vram = 3100; s.vram_max = 15000; s.gate = 2;
    diag_format(&s, "render 65 juego-main 60 vertices*3 30", line, sizeof line);
    snprintf(tagged, sizeof tagged, "  [DIAG] %s", line);
    v = diag_parse(tagged, &r, &tir, hilos, sizeof hilos);
    OK(v == diag_veredicto(&s), "veredicto escrito %d, calculado %d", v, diag_veredicto(&s));
    OK(tir == 1, "tirones");
    OK(!strcmp(hilos, "render 65 juego-main 60 vertices*3 30"), "hilos '%s'", hilos);
    OK(r.t > 123.3 && r.t < 123.5 && r.fps > 87.2 && r.fps < 87.4, "t %.2f fps %.2f", r.t, r.fps);
    OK(r.gpu == -1, "gpu sin medir sigue -1 (%.2f)", r.gpu);
    OK(r.vram == 3100 && r.vram_max == 15000 && r.walk == 5 && r.max > 61.4 && r.max < 61.6,
       "vram %.0f/%.0f walk %.2f max %.2f", r.vram, r.vram_max, r.walk, r.max);
    OK(strstr(line, "=> esperas,tirones | hilos: render") != NULL, "cola de la linea: %s", strstr(line, "=>"));
    OK(diag_parse("  [DIAG] could not start the measuring thread", &r, NULL, NULL, 0) == -2, "mensaje sin campos");
    diag_parse("  [DIAG] GPU timestamps not available: gpu= and cola= stay '-'", &r, NULL, NULL, 0);
    OK(r.t < 0, "el mensaje de timestamps no lleva t");
}

static void limpieza(void)
{
    char o[300];
    inf_limpia("abro C:\\Users\\Alguien Con Espacios\\obi\\a.ini (bien)", o, sizeof o);
    OK(!strcmp(o, "abro <ruta> (bien)"), "'%s'", o);
    inf_limpia("monitor \\\\.\\DISPLAY1 2560x1440", o, sizeof o);
    OK(!strcmp(o, "monitor \\\\.\\DISPLAY1 2560x1440"), "'%s'", o);
    inf_limpia("red \\\\servidor\\juegos\\obi.iso y /c/Users/x/y.log fin", o, sizeof o);
    OK(!strstr(o, "servidor") && !strstr(o, "Users"), "'%s'", o);
    inf_limpia("ini=\"D:/Juegos/obi/obiwan.ini\" ok", o, sizeof o);
    OK(!strcmp(o, "ini=\"<ruta>\" ok"), "'%s'", o);
    /* las rutas de la Xbox se quedan (dicen que archivo era); las del PC no */
    inf_limpia("[FILE] z:\\data\\sfx\\a.wav (disp 1) -> C:\\Games\\obi\\z\\a.wav", o, sizeof o);
    OK(!strcmp(o, "[FILE] z:\\data\\sfx\\a.wav (disp 1) -> <ruta>"), "'%s'", o);
    inf_limpia("abro d:\\Users\\alguien\\a.ini (bien)", o, sizeof o);
    OK(!strcmp(o, "abro <ruta> (bien)"), "'%s'", o);
}

/* ---- una sesion inventada -------------------------------------------- */

static void escribe_sesion(FILE *f)
{
    int i;
    char line[1400];
    fprintf(f, "[LAUNCH] 07/12/2026 20:00:00 build=obiwan-claude-completo-9 modo=medir fe_notify=1 lanzador=exe11 edicion=ntsc-es\r\n");
    fprintf(f, "[AJUSTES] ini C:\\Users\\ejemplo\\AppData\\Local\\ObiWanRecomp-dev\\obiwan.ini (bien)\r\n");
    fprintf(f, "[AJUSTES] aviso: [Video] escala fuera de rango en C:\\Users\\ejemplo\\obiwan.ini: uso 4.5\r\n");
    fprintf(f, "[FRAMETIME] monitor \\\\.\\DISPLAY1 2560x1440 @ 165 Hz\r\n");
    fprintf(f, "[FRAMETIME] window: 2560x1440 fullscreen\r\n");
    fprintf(f, "[FRAMETIME] swap chain: 2560x1440 flip_discard 3 buffers\r\n");
    fprintf(f, "  [DIAG-CFG] pid=1234 gpu=\"NVIDIA GeForce RTX 5070 Ti\" vram_mb=16000 interna=3840x2160 msaa=8 aniso=16 "
               "escala=4.50 aspecto=1.333 vsync=0 tearing=1 tope_titulo=0 frame_cap=- ventana=completa "
               "monitor=2560x1440@165 swap=2560x1440 nucleos=16 un_nucleo=0 dxvk=0\n");
    fprintf(f, "  [DIAG-ENV] RECOMP_RENDER_SCALE=4.5 RECOMP_MSAA=8 RECOMP_SAVE_DIR=<ruta>\n");
    fprintf(f, "  [DIAG] GPU timestamps not available: gpu= and cola= stay '-'\n");
    for (i = 0; i < 120; i++) {
        DiagSeg s = base(85);
        const char *h = "render 62 juego-main 58 juego*6 21 vertices*4 25 audio 3";
        s.t = i + 1;
        if (i < 10) { s = base(0); s.t = i + 1; s.walk = -1; }                       /* carga */
        else if (i < 90) { s.fps = 85 + (i % 5); s.walk = 6; }                       /* esperas */
        else if (i < 110) { s.fps = 70; s.juego_max = 96; h = "juego-main 96 render 55"; }   /* cpu-juego */
        else { s.fps = 70; s.cola = 0.8; s.gpu = 13.5; s.max = 75; }                 /* gpu, con tiron */
        s.vram = 9000 + i; s.vram_max = 15000;
        diag_format(&s, h, line, sizeof line);
        fprintf(f, "  [DIAG] %s\n", line);
        if (i == 30) fprintf(f, "[D3D11] CreateTexture2D failed hr=0x80070057 for D:\\Juegos\\obi\\media\\tex.xpr\r\n");
        if (i == 31 || i == 32 || i == 33 || i == 34)
            fprintf(f, "[D3D11] CreateTexture2D failed hr=0x80070057 for D:\\Juegos\\obi\\media\\tex%d.xpr\r\n", i);
        if (i == 50 || i == 70) fprintf(f, "[AUDIO] timeout waiting for voice 12\r\n");
        if (i == 60) fprintf(f, "[KERNEL] NtCreateFile: not found \\\\?\\C:\\Games\\obi\\data\\x.bin\r\n");
        /* ruido de una partida sana: el juego busca archivos que no existen */
        if (i >= 5 && i < 8)
            fprintf(f, "[FILE] D:\\Juegos\\obi\\media\\opt%d.xpr (disp 1) -> 0xC0000034 FAILED (win32 err=2 ERROR_FILE_NOT_FOUND)\r\n", i);
        if (i == 9) fprintf(f, "[FIX] RECOMP_FIX_CRASH_DIAG on\r\n");
        if (i == 10 || i == 11)
            fprintf(f, "  [FILE] missing d:\\snapshot\\__ui_ss.t%d -> C:\\Games\\obi\\private\\game\\spain\\snapshot\\__ui_ss.t%d\n", i, i);
        if (i == 12) fprintf(f, "  [PATH] \\Device\\CdRom0\\snapshot\\__ui_ss.missing\n");
        if (i == 13) fprintf(f, "  [FILE] summary: 2 game files missing, 0 not found under absent directories, 3 failed opens\n");
        if (i == 14) fprintf(f, "  [FILE] missing d:\\media\\level3.xpr -> C:\\Games\\obi\\private\\game\\spain\\media\\level3.xpr\n");
        if (i == 15) fprintf(f, "  [FILE] z:\\data\\sfx\\ambience\\amb_01.wav (disp 2) -> 0xC0000001 FAILED (win32 err=80)\n");
        if (i == 16) fprintf(f, "  [FILE] z:\\data\\sfx\\interface\\ui_x.wav (disp 1) -> 0xC0000001 FAILED (win32 err=32 ERROR_SHARING_VIOLATION)\n");
        if (i == 112) fprintf(f, "  [GPUSTALL] frame 9000 140.20 ms walk_inclusive 130.00 shader_total 120.00 compile 118.00 (7 calls) map 0.00 vertex_wait 0.00 present_and_cap 2.00 title_gpu_waits 0\n");
        if (i == 113) fprintf(f, "  [GPUSTALL] frame 9100 250.00 ms walk_inclusive 8.00 shader_total 0.00 compile 0.00 (0 calls) map 0.00 vertex_wait 0.00 present_and_cap 1.00 title_gpu_waits 3\n");
        if (i == 114) fprintf(f, "  [GPUSTALL] frame 9200 105.00 ms walk_inclusive 100.00 shader_total 0.00 compile 0.00 (0 calls) map 90.00 vertex_wait 0.00 present_and_cap 1.00 title_gpu_waits 0\n");
        if (i == 60)   /* el juego se relanza al cambiar de nivel */
            fprintf(f, "  [DIAG-CFG] pid=5678 gpu=\"NVIDIA GeForce RTX 5070 Ti\" vram_mb=16000 interna=3840x2160 msaa=8 aniso=16 "
                       "escala=4.50 aspecto=1.333 vsync=0 tearing=1 tope_titulo=0 frame_cap=- ventana=completa "
                       "monitor=2560x1440@165 swap=2560x1440 nucleos=16 un_nucleo=0 dxvk=0\n");
    }
    fprintf(f, "[LAUNCH] todos los procesos del juego han terminado; codigo de la sesion: 0\r\n");
}

static wchar_t g_dir[260];

/* g_dir\\nombre; cuatro buferes, para pasar dos rutas en la misma llamada. */
static const wchar_t *en(const wchar_t *nombre)
{
    static wchar_t b[4][300];
    static int k;
    wchar_t *r = b[k++ & 3];
    _snwprintf_s(r, 300, _TRUNCATE, L"%s\\%s", g_dir, nombre);
    return r;
}

static char *leer_todo(const wchar_t *ruta)
{
    FILE *f = NULL;
    char *b;
    long n;
    if (_wfopen_s(&f, ruta, L"rb") || !f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)n + 1);
    if (b) { b[fread(b, 1, (size_t)n, f)] = 0; }
    fclose(f);
    return b;
}

#define TIENE(txt, s) OK(strstr((txt), (s)) != NULL, "el informe no dice: %s", (s))
#define NO_TIENE(txt, s) OK(strstr((txt), (s)) == NULL, "el informe no deberia decir: %s", (s))

static void informe(void)
{
    FILE *f = NULL;
    char *t;
    long n;
    {
        errno_t e = _wfopen_s(&f, en(L"sesion.log"), L"wb");
        OK(!e && f, "crear sesion.log (errno %d)", (int)e);
    }
    if (!f) return;
    escribe_sesion(f);
    fclose(f);
    n = inf_generar(en(L"sesion.log"), en(L"informe.txt"), 0);
    OK(n == 120, "segundos leidos %ld (120)", n);
    t = leer_todo(en(L"informe.txt"));
    OK(t != NULL, "leer el informe");
    if (!t) return;
    OK(!strncmp(t, "\xEF\xBB\xBF", 3), "BOM UTF-8 al principio");
    TIENE(t, "Segundos medidos: 120 (110 con imagen, 10 sin imagen");
    TIENE(t, "Lo que más limita: esperas, el 73% del tiempo con imagen.");
    TIENE(t, "   73%  esperas ");
    TIENE(t, "   18%  CPU del juego ");
    TIENE(t, "    9%  tarjeta gráfica ");
    TIENE(t, "NO son lo que limita");
    TIENE(t, "imagen interna 3840x2160, MSAA 8x");
    TIENE(t, "Imagen interna 3840x2160 en un monitor de 2560x1440 a 165 Hz (2.25 veces sus píxeles)");
    TIENE(t, "Tarjeta: NVIDIA GeForce RTX 5070 Ti (16000 MB)");
    TIENE(t, "Procesos del juego que dibujaron: 2");
    TIENE(t, "Sesión: 07/12/2026 20:00:00 build=obiwan-claude-completo-9 modo=medir");
    TIENE(t, "El juego terminó con código 0 (normal)");
    NO_TIENE(t, "El código del juego satura");          /* 18%: por debajo del 25% no se aconseja */
    TIENE(t, "El 73% del tiempo nada está al 100%");
    TIENE(t, "Segundos con tirones (algún frame de más de 50 ms): 10 de 110.");
    TIENE(t, "== LOS TIRONES MÁS GRANDES");
    TIENE(t, "3 en total");
    TIENE(t, "140.2 ms: render 130.0, shaders 118.0");
    TIENE(t, "-> compilando shaders");
    TIENE(t, "-> fuera del render");
    TIENE(t, "-> esperando a la GPU (Map)");
    TIENE(t, "[D3D11]                  x5");
    TIENE(t, "CreateTexture2D failed hr=0x80070057 for <ruta>");
    TIENE(t, "[AUDIO]                  x2");
    TIENE(t, "[KERNEL]                 x1");
    TIENE(t, "[AJUSTES]                x1");
    TIENE(t, "Aviso del diagnóstico: GPU timestamps not available");
    TIENE(t, "monitor \\\\.\\DISPLAY1 2560x1440 @ 165 Hz");
    TIENE(t, "RECOMP_RENDER_SCALE=4.5");
    TIENE(t, "Hilos que más gastan (media): juego-main 65, render 61, vertices 20, juego 17, audio 2");
    TIENE(t, "Máximo usado 9119 MB de 15000 MB");
    NO_TIENE(t, "ejemplo\\");
    NO_TIENE(t, "Otro proceso");          /* el segundo proceso solo cambia el pid */
    /* lo normal se cuenta aparte; un archivo del juego que falta de verdad, no */
    TIENE(t, "[FILE]                   x1      [FILE] missing d:\\media\\level3.xpr -> <ruta>");
    TIENE(t, "    x1      caches de sonido en Z: que no puede refrescar");
    NO_TIENE(t, "[PATH]");
    NO_TIENE(t, "[FIX] ");
    NO_TIENE(t, "summary");
    TIENE(t, "No cuentan (parecen errores pero son normales):");
    TIENE(t, "    x3      archivos que el juego busca y no existen");
    TIENE(t, "    x3      caches de pantallas");
    TIENE(t, "    x1      caches de sonido en Z:");
    TIENE(t, "    x1      arreglos del port activados");
    TIENE(t, "El juego no pide tope de FPS, RECOMP_FRAME_CAP -");
    NO_TIENE(t, "Juegos");
    NO_TIENE(t, "C:\\");                  /* rutas del PC: ninguna (las de la Xbox, d:\ z:\, si) */
    NO_TIENE(t, "D:\\");
    NO_TIENE(t, "Games");
    NO_TIENE(t, "Users");
    NO_TIENE(t, "juego*");
    if (fallos) printf("---- informe ----\n%s\n-----------------\n", t + 3);
    free(t);
}

static void informe_vacio(void)
{
    FILE *f = NULL;
    char *t;
    OK(!_wfopen_s(&f, en(L"vacio.log"), L"wb") && f, "crear vacio.log");
    if (!f) return;
    fprintf(f, "[LAUNCH] 07/12/2026 20:00:00 build=x modo=medir\r\n[KERNEL] fatal: no encuentro default.xbe\r\n");
    fclose(f);
    OK(inf_generar(en(L"vacio.log"), en(L"vacio.txt"), 3) == 0, "log sin [DIAG]");
    t = leer_todo(en(L"vacio.txt"));
    OK(t != NULL, "leer el informe vacio");
    if (!t) return;
    TIENE(t, "No hay líneas [DIAG]");
    TIENE(t, "código 3 (no es 0");
    TIENE(t, "[KERNEL]                 x1");
    TIENE(t, "Sin [DIAG-CFG]");
    free(t);
    OK(inf_generar(en(L"no-existe.log"), en(L"nada.txt"), 0) == -1, "log que no existe");
}

/* La carpeta de salida va como argumento (compilar.cmd usa %TEMP%: Windows
 * puede no dejar a un exe nuevo escribir dentro de Documentos). */
int wmain(int argc, wchar_t **argv)
{
    _snwprintf_s(g_dir, sizeof g_dir / sizeof g_dir[0], _TRUNCATE, L"%s", argc > 1 ? argv[1] : L".build");
    if (argc > 2) {   /* test_diag <salida> <log>: el informe de un log de verdad, en <salida>\real.txt */
        long n = inf_generar(argv[2], en(L"real.txt"), -1);
        printf("informe de un log: %ld segundos [DIAG]\n", n);
        return n < 0;
    }
    veredictos();
    ida_y_vuelta();
    limpieza();
    informe();
    informe_vacio();
    printf("diag_offline: %d pruebas, %d fallos\n", pruebas, fallos);
    printf("%s\n", fallos ? "FAIL" : "PASS");
    return fallos ? 1 : 0;
}
