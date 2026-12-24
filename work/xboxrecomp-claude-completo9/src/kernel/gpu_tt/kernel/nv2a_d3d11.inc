/*
 * nv2a_d3d11.inc -- Direct3D 11 backend for the pushbuffer executor.
 *
 * Included by nv2a_pb_exec.c after nv2a_sw3d.inc, whose decoded state it
 * reuses: vertex programs still run on the CPU (sw3d_vertex), and the
 * register combiners, blending, depth and stencil the title programmed are
 * handed to the GPU. The software rasteriser stays as the fallback
 * ([Display] renderer=software, or when no D3D11 device can be made) and as
 * the reference the replay tool compares against.
 *
 * Surfaces: every colour and zeta surface the title draws into gets a D3D
 * texture, found again by its guest address. A stage whose texture address is
 * one of those binds the GPU copy (render-to-texture, the back-buffer copy for
 * the heat haze, the depth buffer sampled as A8R8G8B8); anything else is
 * decoded from guest memory by the same texture cache the software path uses
 * and uploaded. Guest memory is not written back except on request
 * (gpu_readback: frame dumps, the replay tool, captures).
 *
 * All calls happen on the executor's thread under the pushbuffer lock, so the
 * immediate context needs no further locking.
 */
#define COBJMACROS
#include <d3d11.h>
#include <dxgi1_6.h>   /* (1.9.3) IDXGIFactory5: tearing; (1.9.7) IDXGIOutput6, IDXGISwapChain3: HDR */
#include <d3dcompiler.h>
#include <psapi.h>
#include "../platform/d3dcompile_dyn.h"
#include "../platform/d3d11_dyn.h"
#include "nv2a_d3d11_shaders.h"
#include "nv2a_depth_texture.h"
#include "video/gpu_present.h"  /* 2026-11-29 (Codex completo-9): relaunch readiness. */

extern HWND xbox_FramebufferHwnd(void);
extern void xbox_FramebufferSetGpuOwned(int on);
extern int xbox_RecompFix(const char *name);   /* (Claude completo) RECOMP_FIX_<name>, kernel_bridge.c */

/* Process-start options: do not scan the CRT environment on every draw.
 * Presence semantics are preserved, including a value of "0". */
static int gpu_cached_option(unsigned option)
{
    static int ready;
    static unsigned flags;
    if (!ready) {
        static const char *const names[] = {
            "RECOMP_SURF_LOG",
            "RECOMP_TEX_STATS",
            "RECOMP_ULTRA_STATELOG",
            "RECOMP_GPU_NOCULL",
            "RECOMP_GPU_CULLFLIP",
            "RECOMP_GPU_NOZCLIP",
            "RECOMP_GPU_ZFORMAT",
            "RECOMP_GPU_DEPTH_LOG",
            "RECOMP_SURF_LOG2",
            "RECOMP_STAGE_MODES",
            "RECOMP_BATCH_SHAPES",
            "RECOMP_FB_DUMP",
        };
        unsigned i;
        for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
            if (getenv(names[i])) flags |= 1u << i;
        ready = 1;
    }
    return (flags & (1u << option)) != 0;
}

static int s_gpu_mode = -1;             /* -1 undecided, 0 software, 1 D3D11 */
static ID3D11Device *g_dev;
static ID3D11DeviceContext *g_ctx;
static IDXGISwapChain *g_sc;
static ID3D11RenderTargetView *g_sc_rtv;
static HWND g_sc_hwnd;
static UINT g_sc_w, g_sc_h;
static ID3D11VertexShader *g_vs, *g_vs_quad, *g_vs_present, *g_vs_blit;
static ID3D11PixelShader *g_ps_sh_one, *g_ps_sh_dil, *g_ps_sh_ero, *g_ps_sh_fill, *g_ps_sh_down;   /* (1.9.3) shadow repair */
static ID3D11PixelShader *g_ps_flat;   /* (0.5.5 A2) ps_main, FLATQ = nointerpolation */
static ID3D11PixelShader *g_ps, *g_ps_clear, *g_ps_present, *g_ps_copy, *g_ps_fxaa, *g_ps_zres, *g_ps_zprobe, *g_ps_menu;
static ID3D11PixelShader *g_ps_sres, *g_ps_sres_bit;
static ID3D11PixelShader *g_ps_menu_left, *g_ps_menu_right;
/* (issue #11) the adapted menus' side light, one texel per row and side */
static ID3D11PixelShader *g_ps_menu_glow;
static ID3D11Texture2D *g_menu_glow_tex;
static ID3D11RenderTargetView *g_menu_glow_rtv;
static ID3D11ShaderResourceView *g_menu_glow_srv;
static int g_menu_adapt;

/* Internal resolution: every render target and depth buffer is allocated at
 * the scale requested in RECOMP_RENDER_SCALE (1 to 12). The title still
 * sees its own sizes; viewports,
 * scissors and copies are scaled, CPU-written pixels are scaled up on upload
 * and read-backs scaled down. */
static float g_rsf = 1.0f;   /* 4.5 gives 2160 lines */
extern int xbox_MoviePlaying(void);
/* Horizontal / vertical scale actually applied, with extra width for a
 * widescreen picture (RECOMP_ASPECT > 4:3) so the stretched frame keeps full
 * horizontal detail. */
static float g_rsx = 1.0f, g_rsy = 1.0f;
static float g_aspect = 4.0f / 3.0f;     /* shape of the picture on screen */
/* (1.9) the frame-sized targets within the largest texture the card takes
 * (16384 wide): 12x at 32:9 would be 20480 -- both scales come down */
static void rs_fit(void)
{
    float mx = 16384.0f, k = 1.0f;
    if (640.0f * g_rsx > mx) k = mx / (640.0f * g_rsx);
    if (480.0f * g_rsy * k > mx) k = mx / (480.0f * g_rsy);
    if (k < 1.0f) {
        g_rsx *= k; g_rsy *= k;
        fprintf(stderr, "  [GPU] internal resolution held to %.0f x %.0f (the largest texture: %.0f)\n", 640.0f * g_rsx, 480.0f * g_rsy, mx);
        fflush(stderr);
    }
}
/* Widescreen bookkeeping. A frame is shown at g_aspect only when it drew 3D
 * (a real vertex program) and the title's camera was widened recently
 * (g_ws_cam_tick, set by the game's widescreen hook); menus, loading screens
 * and movies are 2D and stay 4:3. In a wide frame, the title's 2D overlay
 * (pass-through programs: HUD, text) is drawn at 4:3 proportions in the
 * middle instead of stretched; full-width overlays (fades) still cover all. */
volatile uint64_t g_ws_cam_tick;
volatile int xbox_opening_crawl;
static int g_frame_3d, g_wide_prev;
static int g_dialogue_hud;
static unsigned g_present_n;
static unsigned g_inspect_frame = UINT32_MAX;

static int gpu_frame_log_on(void)
{
    static int frame = -2;
    if (frame == -2) {
        const char *value = getenv("RECOMP_GPU_FRAME_LOG");
        frame = value ? atoi(value) : -1;
    }
    return g_present_n == g_inspect_frame || (frame >= 0 && g_present_n == (unsigned)frame);
}
static uint32_t g_frame_b0;   /* (Obi-Wan port, testing) s_3d.batches at the last present */

static int gpu_overlay_trace(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *value = getenv("RECOMP_FIX_OVERLAY_TRACE");
        enabled = value && value[0] == '1' && xbox_RecompFix("OVERLAY_TRACE");
    }
    return enabled && gpu_frame_log_on();
}
/* Only frame-sized targets are drawn larger: the 128/256-pixel offscreen
 * passes (reflections, shadows, lava, glow) gain little from it and would
 * cost the square of the scale in fill. */
#define GS_SCALED(w, h) ((w) >= 320 && (h) >= 200)
#define RSX_(v, w, h) ((uint32_t)((float)(v) * (GS_SCALED(w, h) ? g_rsx : 1.0f) + 0.5f))
#define RSY_(v, w, h) ((uint32_t)((float)(v) * (GS_SCALED(w, h) ? g_rsy : 1.0f) + 0.5f))
/* a coordinate on surface s */
#define SX(s, v) ((uint32_t)((float)(v) * (float)(s)->pw / (float)(s)->w + 0.5f))
#define SY(s, v) ((uint32_t)((float)(v) * (float)(s)->ph / (float)(s)->h + 0.5f))

/* Texture filtering options: RECOMP_ANISO=2..16 (anisotropic filtering on
 * mipmapped stages), RECOMP_MIPMAPS=0 to keep textures at their top level
 * only (the old behaviour). */
static int g_aniso = -1, g_mips = -1;
/* Options the settings overlay can change while running (src/video/gfx_menu.c). */
#include "../video/gfx_menu.h"
static long g_gfx_seen = 1;
static volatile long long g_perf_present_ticks;   /* (1.9.3) time in Present, for [PERF] */
static volatile long long g_perf_cap_ticks;       /* (Claude, 0.5.0) of which frame_limit, for RECOMP_DIAG */
static void diag_gpu_end(void);                   /* nv2a_gpu_tt.c, RECOMP_DIAG */
static void diag_gpu_begin(void);
static long long g_stall_map_ticks;
static long long g_stall_vertex_wait_ticks;

static HRESULT gpu_map(ID3D11Resource *res, D3D11_MAP mode, UINT flags, D3D11_MAPPED_SUBRESOURCE *mapping)
{
    long long start = tt_stall_clock();
    HRESULT hr = ID3D11DeviceContext_Map(g_ctx, res, 0, mode, flags, mapping);
    if (start) g_stall_map_ticks += tt_stall_clock() - start;
    return hr;
}
static int g_tear;   /* (1.9.3) the swap chain may tear: with vsync off, frames go out at once */
static int g_aa_on = -1, g_vsync_on = -1, g_stretch_on = -1, g_hwvp_user = 1;

static void gpu_set_resolution(float scale, float aspect)
{
    g_rsf = scale;
    g_aspect = aspect;
    g_rsy = scale;
    g_rsx = scale * (aspect / (4.0f / 3.0f));
    rs_fit();
}
/* Menus fill the screen: a frame that drew no 3D (menus, the upgrade and
 * results screens, loading screens) is drawn inside the TV safe area, the
 * full picture scaled by 593/640 about its middle with black round it; it
 * is shown that much larger, so the art reaches the screen's edges and the
 * margin falls outside. Movies and play are left as they are.
 * RECOMP_MENU_FILL=0: as before. */
static float menu_fill_zoom(int menu2d)
{
    /* (the F10 menu's "Menus"; [Display] menu_fill, RECOMP_MENU_FILL) */
    return (xbox_GfxGet(GFX_MENUFILL) == 0 && menu2d) ? 640.0f / 593.0f : 1.0f;
}

/* Movies in widescreen (1.7.8): with a wide picture chosen ([Display]
 * aspect wider than 4:3), a movie fills the window's width at its own shape,
 * the top and bottom cut -- the game's films are letterboxed inside 4:3
 * (about 1.85:1), so at 16:9 the picture fills the screen with nothing of it
 * lost and nothing stretched. Off: the films looked zoomed in; as before
 * (4:3, or stretched with "Stretch to fill") unless RECOMP_MOVIE_FILL=1. */
static int movie_fill(int movie, float ww, float wh, float *pw, float *ph)
{
    /* (the F10 menu's "Movies in widescreen", off by default: the films look
     * a little close; [Display] movie_fill, RECOMP_MOVIE_FILL) */
    /* (Obi-Wan port 2026-11-29) RECOMP_MOVIE_FILL=2: the movie stretched to
     * the whole window (each player chooses: 0 original 4:3, 1 fill the
     * width with the top and bottom cut, 2 stretched). Any picture shape. */
    int mode = xbox_GfxGet(GFX_MOVIEFILL);
    if (!movie || ww / wh <= 4.0f / 3.0f + 0.01f) return 0;
    if (mode == 2) { *pw = ww; *ph = wh; return 1; }
    if (mode != 1 || g_aspect <= 1.34f) return 0;
    static int safe_fit = -1;
    if (safe_fit < 0) safe_fit = xbox_RecompFix("MOVIE_SAFE_FIT");
    if (safe_fit) {
        /* Recorded subtitles can occupy the movie's top or bottom bands.
         * Scale the whole authored 4:3 image to the available viewport. */
        *ph = wh;
        *pw = wh * (4.0f / 3.0f);
        return 1;
    }
    *pw = ww; *ph = ww * 0.75f;
    return 1;
}

static float g_lod_bias;   /* (1.9.7) the More page's texture sharpness (negative: sharper) */
static void gpu_filter_opts(void)
{
    if (g_aniso < 0) {
        g_lod_bias = xbox_GfxGetF(GFX_LOD);
        const char *a = getenv("RECOMP_ANISO"), *m = getenv("RECOMP_MIPMAPS");
        g_aniso = a ? atoi(a) : 1;
        if (g_aniso < 1) g_aniso = 1;
        if (g_aniso > 16) g_aniso = 16;
        g_mips = !(m && m[0] == '0');
        fprintf(stderr, "  [D3D11] texture filtering: mipmaps %s, anisotropic x%d\n", g_mips ? "on" : "off", g_aniso);
    }
}

static ID3D11InputLayout *g_il;
static ID3D11Buffer *g_vb, *g_ib, *g_cb_vs, *g_cb_ps, *g_cb_cl, *g_cb_post;
static float g_post[24] = { 1, 0, 1, 0 };   /* brightness (gamma), sharpening, saturation; (1.9.7) the colour look (4 x 4), HDR */
static int g_hdr_on, g_hdr_want = -1, g_sc_recreate;   /* (1.9.7) HDR: on the screen now, asked for, the swap chain to be made again */
static float g_hdr_peak = 600.0f;   /* the screen's peak brightness, nits */
/* (1.9.7) the picture's adjustments from the settings: brightness, sharpening (a movie's own while one plays), saturation,
 * the colour look (Athelas' four, MIT) and HDR */
static void post_fill(void)
{
    static const float looks[4][13] = {   /* contrast, pivot, sat, vibrance, gamma, shadow rgb, light rgb */
        { 1.00f, 0.30f, 1.00f, 0.00f, 1.00f,  0.000f, 0.000f,  0.000f,  0.000f, 0.000f,  0.000f },
        { 1.12f, 0.30f, 1.06f, 0.15f, 0.97f, -0.012f, 0.006f,  0.028f,  0.045f, 0.018f, -0.030f },
        { 1.08f, 0.30f, 1.30f, 0.35f, 0.93f,  0.000f, 0.000f,  0.000f,  0.010f, 0.005f,  0.000f },
        { 1.15f, 0.30f, 0.72f, 0.00f, 1.05f, -0.020f, 0.000f,  0.025f,  0.012f, 0.006f, -0.006f } };
    int lk = xbox_GfxGet(GFX_LOOK); float st = xbox_GfxGetF(GFX_LOOKSTR), ms = xbox_GfxGetF(GFX_MOVIESHARP);
    if (lk < 0 || lk > 3) lk = 0;
    static int edge = -1;
    if (edge < 0) edge = xbox_RecompFix("PRESENT_EDGE");
    g_post[0] = xbox_GfxGetF(GFX_BRIGHT); g_post[1] = xbox_GfxGetF(GFX_SHARP); g_post[2] = xbox_GfxGetF(GFX_COLOR);
    /* (Claude completo-9, 2026-12-12, issue #9) post.w: present_uv's edge, see nv2a_d3d11_shaders.h. */
    g_post[3] = edge ? 1.0f : 0.0f;
    if (g_post[0] < 0.5f) g_post[0] = 1.0f;
    if (g_post[2] < 0.0f) g_post[2] = 1.0f;
    if (ms > 0 && xbox_MoviePlaying()) g_post[1] = ms;
    g_post[4] = looks[lk][0]; g_post[5] = looks[lk][1]; g_post[6] = looks[lk][2]; g_post[7] = looks[lk][3];
    g_post[8] = looks[lk][4]; g_post[9] = lk ? st : 0.0f; g_post[10] = g_post[11] = 0;
    g_post[12] = looks[lk][5]; g_post[13] = looks[lk][6]; g_post[14] = looks[lk][7]; g_post[15] = 0;
    g_post[16] = looks[lk][8]; g_post[17] = looks[lk][9]; g_post[18] = looks[lk][10]; g_post[19] = 0;
    {   float paper = xbox_GfxGetF(GFX_HDRPAPER); if (paper < 80.0f) paper = 200.0f;
        g_post[20] = g_hdr_on ? 1.0f : 0.0f; g_post[21] = paper / 80.0f; g_post[22] = g_hdr_peak > paper ? g_hdr_peak / paper : 1.0f; g_post[23] = 0; }
}
static UINT g_vb_cap, g_ib_cap;
static ID3D11SamplerState *g_present_smp;

/* ---------------- surfaces ---------------- */

typedef struct {
    uint32_t base, w, h, is_depth, format;
    float depth_scale; /* window depth units represented by normalized SRV value 1 */
    uint32_t pw, ph;                    /* dimensions after internal scaling */
    ID3D11Texture2D *tex;
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *srv;
    uint32_t mem_sum;                   /* guest memory checksum when last in sync */
    uint32_t pitch;                     /* bytes per row of the guest copy */
    uint64_t used;
    uint32_t synced_run;                /* pushbuffer run of the last memory check */
    unsigned synced_frame;              /* (1.9.5) and the frame */
    uint64_t wr;                        /* when last bound as a target */
    uint64_t rw;                        /* when last written: drawn into with writes on, cleared, copied to, re-read from memory */
    /* (1.9) MSAA: drawing goes to a multisampled copy (mtex; rtv / dsv are
     * its views then, rtv1 / dsv1 the plain texture's). ms_new: drawn since
     * the plain texture was made from it (resolved before anything reads
     * it); ss_new: the plain texture written another way (an upload, a copy)
     * since -- drawn into the multisampled one before it is drawn on. */
    ID3D11Texture2D *mtex;
    ID3D11RenderTargetView *rtv1;
    ID3D11DepthStencilView *dsv1;
    ID3D11ShaderResourceView *msrv;
    uint8_t ms_new, ss_new, ms_samples;
    uint16_t stencil_value;
    uint64_t allocation_id;
    uint64_t rgb_write;
    unsigned rgb_frame;
    uint32_t rgb_pitch;
    uint64_t sync_rw;                   /* rw when the guest copy was last taken or adopted */
    uint32_t lock_seq;  /* CPU-lock count when the guest copy was last taken (RECOMP_SYNC_NEED_LOCK) */
} GSurf;
#define GSURF_STENCIL_VARYING 256u
static int g_msaa = 1;   /* samples: 1 (none), 2, 4 or 8 */
static uint64_t g_wr_clock;
extern volatile uint32_t g_pb_runs;
/* (Claude, Jin'ha 5 h, test final) 48 -> 64, the most one bit per slot allows:
 * with RECOMP_MAXSHADOWS=16 a fight in L02_1a wanted more than 48 surfaces
 * a frame and the slots thrashed (see gsurf_churn below). */
#define GSURF_MAX 64
static GSurf g_surf[GSURF_MAX];
static uint64_t g_surf_by_base[256];
static unsigned g_rgb_epoch = 1;
static uint64_t g_surf_ms_bytes;
static uint64_t g_clock;

_Static_assert(GSURF_MAX <= 64, "render target index needs one bit per slot");

#include "nv2a_d3d11_stage_probe.inc"

/* Sparse buckets avoid scanning all render targets when binding ordinary
 * textures. A bucket can contain several views and colliding base addresses. */
static uint64_t *gsurf_bucket(uint32_t base)
{
    uint32_t hash = (base ^ (base >> 16)) * 0x9E3779B1u;
    return &g_surf_by_base[hash >> 24];
}

static GSurf *gsurf_next(uint64_t *slots)
{
#ifdef _MSC_VER
    unsigned long i;
    _BitScanForward64(&i, *slots);
#else
    unsigned i = (unsigned)__builtin_ctzll(*slots);
#endif
    *slots &= *slots - 1;
    return &g_surf[i];
}

/* (Claude completo-9, Codex tarea 11) RECOMP_FIX_GPU_SURFACE_BOUNDS. SA_05 and L05_7 died with
 * 0xC0000005 at host 0x84010000 -- the first byte after the contiguous view -- inside a system
 * DLL, with guest_esp=0 (a native thread). A surface whose base + pitch*h crosses the end of the
 * 64 MB window makes the upload (UpdateSubresource), the checksum or the readback run past it.
 * The console's GPU would wrap or read open bus; we skip the copy and log [SURF-BOUNDS].
 * =0: copy without the check, as before. Cost: one compare per surface sync.
 *
 * (Claude, offline audit 2026-12-06) RECOMP_FIX_GPU_SURFACE_MAPPED. A base outside the
 * window was not checked at all. Between RAM's last mirror and the window, and from the
 * window's end up to the tiled aperture, nothing is mapped for the guest: on Windows those
 * host ranges are free or belong to other allocations. A colour surface there faulted in
 * UpdateSubresource on its first bind (tests/perf_offline --cases o_surface_gap and
 * o_surface_above, 0xC0000005 in gsurf_upload), and a readback would have written into
 * whatever the host has there. A base outside the window now gets the rule textures,
 * vertices and blits already use (tt_guest_span_valid): RAM from 0x1000 up to its mapped
 * size, nothing above. The title's surfaces are physical offsets inside RAM, so only a
 * stray offset lands outside. =0: unchecked outside the window, as before. */
static uint64_t gpu_surface_copy_room(uint32_t base)
{
    const uint64_t end = (uint64_t)XBOX_CONTIG_BASE + XBOX_CONTIG_SIZE;
    static int fix = -1, outside = -1;

    if (base < XBOX_CONTIG_BASE || base > end) {
        uint64_t ram;
        if (outside < 0) outside = xbox_RecompFix("GPU_SURFACE_MAPPED");
        if (!outside) return UINT64_MAX;
        if (base >= XBOX_CONTIG_BASE || base < 0x1000u) return 0;
        ram = xbox_GetMemorySize();
        if (ram > XBOX_CONTIG_BASE) ram = XBOX_CONTIG_BASE;
        return base < ram ? ram - base : 0;
    }
    if (fix < 0) fix = xbox_RecompFix("GPU_SURFACE_BOUNDS");
    return fix ? end - base : UINT64_MAX;
}

static int gpu_surface_copy_fits(const char *operation, uint32_t base, uint32_t pitch,
                                 uint32_t rows, uint32_t row_bytes)
{
    static unsigned reported;
    if (!rows || (uint64_t)(rows - 1) * pitch + row_bytes <= gpu_surface_copy_room(base))
        return 1;
    if (reported < 8) {
        ++reported;
        fprintf(stderr, "  [SURF-BOUNDS] skipped %s: base=%08X pitch=%u rows=%u row_bytes=%u\n",
                operation, base, pitch, rows, row_bytes);
    }
    return 0;
}

static uint32_t gpu_mem_sum(uint32_t base, uint32_t bytes)
{
    const uint8_t *m = (const uint8_t *)xbox_GetMemoryOffset() + base;
    uint64_t room = gpu_surface_copy_room(base);
    uint32_t h = 2166136261u, i, step;
    if (bytes > room) bytes = (uint32_t)room;
    step = bytes / 1024;
    if (step < 4) step = 4;
    for (i = 0; i + 4 <= bytes && i < 1024 * step; i += step)
        h = (h ^ *(const uint32_t *)(m + (i & ~3u))) * 16777619u;
    return h;
}

/* Scratch 1x texture for scaled uploads/read-backs. */
static ID3D11Texture2D *g_one_tex; static ID3D11ShaderResourceView *g_one_srv;
static ID3D11RenderTargetView *g_one_rtv; static uint32_t g_one_w, g_one_h;
static ID3D11SamplerState *g_copy_smp;
static void gpu_sh_reset(void);
static int gpu_one(uint32_t w, uint32_t h)
{
    D3D11_TEXTURE2D_DESC td;
    if (g_one_tex && g_one_w >= w && g_one_h >= h) return 1;
    if (g_one_srv) ID3D11ShaderResourceView_Release(g_one_srv);
    if (g_one_rtv) ID3D11RenderTargetView_Release(g_one_rtv);
    if (g_one_tex) ID3D11Texture2D_Release(g_one_tex);
    g_one_srv = NULL; g_one_rtv = NULL; g_one_tex = NULL;
    if (w < g_one_w) w = g_one_w;
    if (h < g_one_h) h = g_one_h;
    memset(&td, 0, sizeof td);
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_one_tex))) { g_one_tex = NULL; return 0; }
    ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_one_tex, NULL, &g_one_srv);
    ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_one_tex, NULL, &g_one_rtv);
    g_one_w = w; g_one_h = h;
    return g_one_srv && g_one_rtv;
}

/* Draw srv (its top-left uw x uh of a sw x sh texture) onto rtv's top-left
 * dw x dh, alpha included. */
static void gpu_copy_scaled(ID3D11ShaderResourceView *srv, uint32_t uw, uint32_t uh, uint32_t sw, uint32_t sh,
                            ID3D11RenderTargetView *rtv, uint32_t dw, uint32_t dh)
{
    D3D11_VIEWPORT vp;
    float uvs[4];
    ID3D11ShaderResourceView *none = NULL;
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)dw; vp.Height = (float)dh; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(g_ctx, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
    uvs[0] = (float)uw / (float)sw; uvs[1] = (float)uh / (float)sh; uvs[2] = uvs[3] = 0;
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, uvs, 0, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_present, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_copy, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &srv);
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &g_copy_smp);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &none);
    gpu_sh_reset();
}

/* Guest pixels (w x h at pitch) into a colour surface, scaled if need be. */


/* (Claude, test final 2026-12-01) Surfaces dropped since the last flush of
 * the context. Direct3D 11 frees a released texture only after the commands
 * that used it reach the card; a frame that makes and drops hundreds of
 * scaled targets (slot thrash) piles them up in memory until the system runs
 * out (74 GB on the first L02_1a test). gsurf_churn() flushes when the pile
 * passes 512 MB and says so once a second. RECOMP_SURF_CHURN_FLUSH=0 off. */
static uint64_t g_surf_dropped_bytes;
static unsigned g_surf_made_n, g_surf_flush_n;
static void gsurf_churn(void)
{
    static int on = -1;
    static DWORD said;
    if (on < 0) {
        const char *e = getenv("RECOMP_SURF_CHURN_FLUSH");
        on = !(e && e[0] == '0');
    }
    if (!on || g_surf_dropped_bytes < (512ull << 20)) return;
    ID3D11DeviceContext_Flush(g_ctx);
    g_surf_dropped_bytes = 0;
    if (!g_surf_flush_n++) {   /* the first time: who holds the slots */
        fprintf(stderr, "  [SURF] churn: slots at the first flush (flip %u):\n", g_rgb_epoch);
        for (int i = 0; i < GSURF_MAX; i++) {
            const GSurf *c = &g_surf[i];
            if (!c->tex) continue;
            fprintf(stderr, "  [SURF]   %2d %s %08X %ux%u -> %ux%u ms %u flip %u used %llu\n", i,
                    c->is_depth ? "zeta  " : "colour", c->base, c->w, c->h, c->pw, c->ph,
                    c->mtex ? c->ms_samples : 1u, c->rgb_frame, (unsigned long long)c->used);
        }
    }
    {
        DWORD now = GetTickCount();
        if (now - said >= 1000u) {
            static unsigned lines;
            said = now;
            if (lines++ < 40)
                fprintf(stderr, "  [SURF] churn: %u surfaces made, %u flushes to free dropped ones (slots %d)\n",
                        g_surf_made_n, g_surf_flush_n, GSURF_MAX);
        }
    }
}

static void gsurf_free(GSurf *s)
{
    if (s->tex) g_surf_dropped_bytes += (uint64_t)s->pw * s->ph * 4u * (1u + (s->mtex ? s->ms_samples : 0u));
    if (s->tex) *gsurf_bucket(s->base) &= ~(UINT64_C(1) << (s - g_surf));
    if (s->rtv) ID3D11RenderTargetView_Release(s->rtv);
    if (s->dsv) ID3D11DepthStencilView_Release(s->dsv);
    if (s->mtex) {
        g_surf_ms_bytes -= (uint64_t)s->pw * s->ph * s->ms_samples * 4;
        if (s->rtv1) ID3D11RenderTargetView_Release(s->rtv1);
        if (s->dsv1) ID3D11DepthStencilView_Release(s->dsv1);
        if (s->msrv) ID3D11ShaderResourceView_Release(s->msrv);
        ID3D11Texture2D_Release(s->mtex);
    }
    if (s->srv) ID3D11ShaderResourceView_Release(s->srv);
    if (s->tex) ID3D11Texture2D_Release(s->tex);
    memset(s, 0, sizeof *s);
}

static void gsurf_upload(GSurf *s, const uint8_t *m, uint32_t pitch)
{
    D3D11_BOX b = { 0, 0, 0, s->w, s->h, 1 };
    if (s->mtex) { s->ss_new = 1; s->ms_new = 0; }   /* (the whole surface: what was drawn is replaced) */
    if (s->pw == s->w && s->ph == s->h) {
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)s->tex, 0, &b, m, pitch, 0);
        return;
    }
    if (!s->rtv1 || !gpu_one(s->w, s->h)) return;
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_one_tex, 0, &b, m, pitch, 0);
    gpu_copy_scaled(g_one_srv, s->w, s->h, g_one_w, g_one_h, s->rtv1, s->pw, s->ph);
}

/* ---- (1.9) MSAA ---- */
static int g_msaa_bad;   /* a multisampled surface could not be made: off at the next frame */
static int gpu_limit_render_memory(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = xbox_RecompFix("RENDER_MEMORY_BUDGET");
    return enabled;
}

/* the samples for a surface this size: fewer when the picture is huge (a
 * 12x internal resolution at 8x would want gigabytes) */
static int msaa_samples(uint32_t pw, uint32_t ph)
{
    int n = g_msaa;
    uint64_t pair_budget = (gpu_limit_render_memory() ? 256ull : 1536ull) << 20;
    while (n > 1 && (uint64_t)pw * ph * (uint64_t)n * 8u > pair_budget) n >>= 1;
    while (n > 1) {
        UINT q1 = 0, q2 = 0;
        ID3D11Device_CheckMultisampleQualityLevels(g_dev, DXGI_FORMAT_B8G8R8A8_UNORM, (UINT)n, &q1);
        ID3D11Device_CheckMultisampleQualityLevels(g_dev, DXGI_FORMAT_R24G8_TYPELESS, (UINT)n, &q2);
        if (q1 && q2) break;
        n >>= 1;
    }
    return n;
}
static int gpu_zeta_is_16(void)
{
    return ((s_gpu.format >> 4) & 0xF) == 1;
}

static int gpu_zeta_is_float(void)
{
    return (s_ffr[0x0290 / 4] & (1u << 12)) != 0;  /* NV097_SET_CONTROL0_Z_FORMAT */
}

static float gpu_depth_scale(void)
{
    int z16 = gpu_zeta_is_16();
    if (!gpu_cached_option(6)) {
        if (s_clip_max > 0.0f) return s_clip_max;
        if (gpu_zeta_is_float()) return nvdepth_max(z16 ? 0x2D : 0x2B);
    }
    return z16 ? 65535.0f : 16777215.0f;
}

static float gpu_clear_zeta(GSurf *s, UINT flags)
{
    uint32_t word = s_cb_scratch[0];
    int z16 = gpu_zeta_is_16();
    float depth = nvdepth_clear_value(word, z16, gpu_zeta_is_float(), gpu_depth_scale());
    UINT8 stencil = z16 ? 0 : (UINT8)(word & 0xFF);
    ID3D11DeviceContext_ClearDepthStencilView(g_ctx, s->dsv, flags, depth, stencil);
    if (flags & D3D11_CLEAR_STENCIL) s->stencil_value = stencil;
    return depth;
}

static void gsurf_ms_make(GSurf *s, const D3D11_TEXTURE2D_DESC *plain)
{
    D3D11_TEXTURE2D_DESC td = *plain;
    int n;
    /* Small shadow maps and effects are sampled at their original texel
     * centers. Keep them single-sampled and avoid resolving their depth. */
    s->ms_samples = 1; /* A refusal is remembered until this slot is replaced. */
    if (!GS_SCALED(s->w, s->h)) return;
    n = msaa_samples(td.Width, td.Height);
    if (n <= 1) return;
    uint64_t bytes = (uint64_t)td.Width * td.Height * (unsigned)n * 4;
    if (gpu_limit_render_memory() && g_surf_ms_bytes + bytes > (768ull << 20)) return;
    td.SampleDesc.Count = (UINT)n; td.SampleDesc.Quality = 0;
    td.BindFlags = s->is_depth ? (D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE) : D3D11_BIND_RENDER_TARGET;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &s->mtex))) { s->mtex = NULL; g_msaa_bad = 1; return; }
    if (s->is_depth) {
        D3D11_DEPTH_STENCIL_VIEW_DESC dd;
        D3D11_SHADER_RESOURCE_VIEW_DESC sd;
        ID3D11DepthStencilView *v = NULL;
        memset(&dd, 0, sizeof dd);
        dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; dd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
        memset(&sd, 0, sizeof sd);
        sd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
        if (FAILED(ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)s->mtex, &dd, &v))) v = NULL;
        ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)s->mtex, &sd, &s->msrv);
        if (!v || !s->msrv) {
            if (v) ID3D11DepthStencilView_Release(v);
            if (s->msrv) ID3D11ShaderResourceView_Release(s->msrv);
            s->msrv = NULL;
            ID3D11Texture2D_Release(s->mtex);
            s->mtex = NULL;
            g_msaa_bad = 1;
            return;
        }
        s->dsv1 = s->dsv; s->dsv = v;
        {
        gpu_clear_zeta(s, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL);
        }
    } else {
        ID3D11RenderTargetView *v = NULL;
        float z[4] = { 0, 0, 0, 0 };
        if (FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)s->mtex, NULL, &v))) {
            ID3D11Texture2D_Release(s->mtex); s->mtex = NULL; g_msaa_bad = 1; return;
        }
        s->rtv1 = s->rtv; s->rtv = v;
        ID3D11DeviceContext_ClearRenderTargetView(g_ctx, s->rtv, z);
        s->ss_new = 1;
    }
    s->ms_samples = (uint8_t)n;
    g_surf_ms_bytes += bytes;
}
/* the plain texture made from what was drawn (before anything reads it) */
static void gsurf_resolve(GSurf *s)
{
    if (!s || !s->mtex || !s->ms_new) return;
    s->ms_new = 0;
    if (!s->is_depth) {
        ID3D11DeviceContext_ResolveSubresource(g_ctx, (ID3D11Resource *)s->tex, 0, (ID3D11Resource *)s->mtex, 0, DXGI_FORMAT_B8G8R8A8_UNORM);
        return;
    }
    if (!g_ps_zres || !s->msrv || !s->dsv1) return;
    {   /* depth: one sample each, written as depth (a depth surface cannot be resolved) */
        static ID3D11DepthStencilState *dss;
        D3D11_VIEWPORT vp;
        float uvs[4] = { 1, 1, 0, 0 };
        ID3D11ShaderResourceView *none = NULL;
        if (!dss) {
            D3D11_DEPTH_STENCIL_DESC d;
            memset(&d, 0, sizeof d);
            d.DepthEnable = TRUE; d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; d.DepthFunc = D3D11_COMPARISON_ALWAYS;
            if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &d, &dss))) return;
        }
        vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)s->pw; vp.Height = (float)s->ph; vp.MinDepth = 0; vp.MaxDepth = 1;
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, s->dsv1);
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
        ID3D11DeviceContext_RSSetState(g_ctx, NULL);
        ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, dss, 0);
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, uvs, 0, 0);
        ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_present, NULL, 0);
        ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
        ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_zres, NULL, 0);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 7, 1, &s->msrv);
        ID3D11DeviceContext_Draw(g_ctx, 3, 0);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 7, 1, &none);
        gpu_sh_reset();
    }
}
/* the multisampled copy made from the plain texture (written another way) */
static void gsurf_push(GSurf *s)
{
    if (!s || !s->mtex || !s->ss_new || s->is_depth) return;
    s->ss_new = 0;
    gpu_copy_scaled(s->srv, s->pw, s->ph, s->pw, s->ph, s->rtv, s->pw, s->ph);
}

/* Preserve sample zero's stencil before throwing away a multisampled zeta.
 * The ordinary depth SRV only resolves depth. Older devices can still copy
 * stencil with one masked replacement per bit. */
static void gsurf_resolve_stencil(const GSurf *s)
{
    static ID3D11DepthStencilState *states[8];
    ID3D11ShaderResourceView *src, *none = NULL;
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {0};
    D3D11_VIEWPORT vp = { 0, 0, (float)s->pw, (float)s->ph, 0, 1 };
    unsigned passes = g_ps_sres ? 1 : 8;
    if (s->format != 0x20 || !s->dsv1 || (!g_ps_sres && !g_ps_sres_bit)) return;
    if (s->stencil_value < GSURF_STENCIL_VARYING) {
        ID3D11DeviceContext_ClearDepthStencilView(g_ctx, s->dsv1, D3D11_CLEAR_STENCIL, 0, (UINT8)s->stencil_value);
        return;
    }
    for (unsigned i = 0; i < passes; i++) {
        if (states[i]) continue;
        D3D11_DEPTH_STENCIL_DESC d = {0};
        d.DepthFunc = D3D11_COMPARISON_ALWAYS;
        d.StencilEnable = TRUE;
        d.StencilReadMask = 0xFF;
        d.StencilWriteMask = g_ps_sres ? 0xFF : (UINT8)(1u << i);
        d.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        d.FrontFace.StencilFailOp = d.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        d.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
        d.BackFace = d.FrontFace;
        if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &d, &states[i]))) return;
    }
    view.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)s->mtex, &view, &src))) return;
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, s->dsv1);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(g_ctx, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_quad, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 8, 1, &src);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_sres ? g_ps_sres : g_ps_sres_bit, NULL, 0);
    if (!g_ps_sres) {
        ID3D11DeviceContext_ClearDepthStencilView(g_ctx, s->dsv1, D3D11_CLEAR_STENCIL, 0, 0);
        ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
    }
    for (unsigned i = 0; i < passes; i++) {
        unsigned bit = 1u << i;
        if (!g_ps_sres) {
            float value[4] = { (float)bit, 0, 0, 0 };
            ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, value, 0, 0);
        }
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, states[i], bit);
        ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    }
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 8, 1, &none);
    ID3D11ShaderResourceView_Release(src);
    gpu_sh_reset();
}

/* a surface drawn without its multisampled copy from now on (its pair
 * has none) */
static void gsurf_ms_drop(GSurf *s)
{
    if (!s || !s->mtex) return;
    gsurf_resolve(s);
    if (s->is_depth) {
        gsurf_resolve_stencil(s);
        if (s->dsv) ID3D11DepthStencilView_Release(s->dsv);
        s->dsv = s->dsv1; s->dsv1 = NULL;
    }
    else { if (s->rtv) ID3D11RenderTargetView_Release(s->rtv); s->rtv = s->rtv1; }
    if (s->msrv) ID3D11ShaderResourceView_Release(s->msrv);
    s->msrv = NULL;
    ID3D11Texture2D_Release(s->mtex);
    g_surf_ms_bytes -= (uint64_t)s->pw * s->ph * s->ms_samples * 4;
    s->ms_samples = 1;
    s->mtex = NULL; s->ms_new = s->ss_new = 0;
}

static GSurf *gsurf_find(uint32_t base, int depth)
{
    uint64_t slots = *gsurf_bucket(base);
    while (slots) {
        GSurf *s = gsurf_next(&slots);
        if (s->base == base && (depth < 0 || (int)s->is_depth == depth))
            return s;
    }
    return NULL;
}

static GSurf *gsurf_present_view(uint32_t base)
{
    GSurf *first = gsurf_find(base, 0), *latest = first;
    static int enabled = -1;
    if (enabled < 0) enabled = xbox_RecompFix("PRESENT_SURFACE_WRITE_ORDER");
    if (!enabled || !first) return first;
    /* A second colour format at the same guest address can have its own
     * target slot. For identically sized views, present the latest contents
     * written there. A differently sized view can be an offscreen pass. */
    for (GSurf *candidate = first + 1; candidate < g_surf + GSURF_MAX; ++candidate)
        if (candidate->tex && !candidate->is_depth && candidate->base == base &&
            candidate->w == first->w && candidate->h == first->h && candidate->rw > latest->rw)
            latest = candidate;
    return latest;
}

/* testing (RECOMP_SURF_LOG): does a texture lie inside a render target */
static int gsurf_near(uint32_t off)
{
    int i;
    for (i = 0; i < GSURF_MAX; i++)
        if (g_surf[i].tex && off >= g_surf[i].base && off < g_surf[i].base + g_surf[i].w * g_surf[i].h * 4)
            return 1;
    return 0;
}

#define GSURF_TARGET_CACHE_SIZE 64u
static GSurf *g_surf_target_cache[GSURF_TARGET_CACHE_SIZE];

static int gsurf_matches_target(const GSurf *s, uint32_t base, uint32_t w,
                                uint32_t h, uint32_t format, int depth)
{
    /* A zeta view has to match both dimensions. A color view can grow. */
    return s->tex && s->base == base && s->is_depth == (uint32_t)depth &&
        s->format == format && (!depth || (s->w == w && s->h == h));
}

static GSurf **gsurf_target_cache_entry(uint32_t base, uint32_t w, uint32_t h,
                                        uint32_t format, int depth)
{
    static int enabled = -1;
    uint32_t key = (base >> 7) ^ (base >> 13) ^ format;
    if (enabled < 0) enabled = xbox_RecompFix("GPU_SURFACE_TARGET_CACHE");
    if (!enabled) return NULL;
    if (depth) key ^= w ^ (h << 3) ^ 31u;
    return &g_surf_target_cache[key & (GSURF_TARGET_CACHE_SIZE - 1u)];
}

static GSurf *gsurf_find_target(uint32_t base, uint32_t w, uint32_t h, uint32_t format,
                                int depth, GSurf *cached, GSurf **victim)
{
    *victim = NULL;
    /* A slot can have been cleared, resized or recycled since last use. */
    if (cached && gsurf_matches_target(cached, base, w, h, format, depth)) return cached;
    for (int i = 0; i < GSURF_MAX; i++) {
        GSurf *candidate = &g_surf[i];
        if (gsurf_matches_target(candidate, base, w, h, format, depth)) return candidate;
        if (!*victim || (!candidate->tex && (*victim)->tex) ||
            (candidate->tex && (*victim)->tex && candidate->used < (*victim)->used))
            *victim = candidate;
    }
    /* (Claude, Jin'ha 5 h) RECOMP_GSURF_KEEP_EPOCH, on by default (=0 off);
     * Codex's offline test d (tests/jinha5h) shows plain LRU
     * evicting the colour target the world was drawn to in this very frame
     * when a frame asks for a 49th distinct surface (shadow zetas + effect
     * targets); the recreated view comes back from guest RAM, black at the
     * centre. With this on, the victim skips colour surfaces written in the
     * current epoch, unless every slot holds one (then plain LRU, as now). */
    if (*victim && (*victim)->tex && !(*victim)->is_depth && (*victim)->rgb_frame == g_rgb_epoch) {
        static int keep_epoch = -1;
        if (keep_epoch < 0) {
            const char *e = getenv("RECOMP_GSURF_KEEP_EPOCH");
            keep_epoch = !(e && e[0] == '0');   /* on by default since 2026-12-01; =0 turns it off */
            if (keep_epoch) fprintf(stderr, "[FIX] RECOMP_GSURF_KEEP_EPOCH on (default, Jin'ha)\n");
        }
        if (keep_epoch) {
            /* (test final, 2026-12-01) only a slot not used since this
             * flip began. Before, the first test of L02_1a with 16 shadows
             * left a handful of unprotected slots that the frame's own depth
             * surfaces (the 2880x2160 main zeta among them) kept evicting
             * from each other at every draw: hundreds of 4.5x textures made
             * and dropped a frame, 74 GB of commit and a lost device in 40 s.
             * With nothing old enough, plain LRU as before. */
            static unsigned epoch_seen;
            static uint64_t epoch_clock;
            GSurf *alt = NULL;
            if (epoch_seen != g_rgb_epoch) { epoch_seen = g_rgb_epoch; epoch_clock = g_clock; }
            for (int i = 0; i < GSURF_MAX; i++) {
                GSurf *c = &g_surf[i];
                if (!c->tex || (!c->is_depth && c->rgb_frame == g_rgb_epoch)) continue;
                if (c->used > epoch_clock) continue;   /* used this flip: keep it */
                if (!alt || c->used < alt->used) alt = c;
            }
            if (alt) *victim = alt;
        }
    }
    return NULL;
}

static void gsurf_sync_from_mem(GSurf *s);

static GSurf *gsurf_get(uint32_t base, uint32_t w, uint32_t h, int depth, int for_draw)
{
    GSurf *s, *victim, **cache_entry;
    D3D11_TEXTURE2D_DESC td;
    HRESULT hr;
    static int preserve_growth = -1;
    uint32_t format = depth ? (s_gpu.format & 0xF0u) : (s_gpu.format & 0xFu);
    cache_entry = gsurf_target_cache_entry(base, w, h, format, depth);
    s = gsurf_find_target(base, w, h, format, depth, cache_entry ? *cache_entry : NULL, &victim);
    ID3D11Texture2D *keep = NULL;     /* a colour surface that grows keeps what it holds */
    uint32_t keep_pw = 0, keep_ph = 0, keep_w = 0, keep_h = 0;
    uint64_t keep_rw = 0, keep_allocation = 0;
    uint64_t keep_rgb_write = 0;
    unsigned keep_rgb_frame = 0;
    uint32_t keep_rgb_pitch = 0;
    D3D11_BOX keep_box = {0};
    if (s && s->w >= w && s->h >= h) {
        if (for_draw && g_msaa > 1 && !s->ms_samples) {
            ID3D11Texture2D_GetDesc(s->tex, &td);
            gsurf_ms_make(s, &td);
        }
        s->used = ++g_clock;
        if (depth && stage_probe_enabled()) stage_probe_zeta(s);
        if (cache_entry) *cache_entry = s;
        return s;
    }
    if (s) {
        if (w < s->w) w = s->w;
        if (h < s->h) h = s->h;
        if (!depth && s->tex) {
            if (preserve_growth < 0) preserve_growth = xbox_RecompFix("GROW_SURFACE_COLOR");
            if (preserve_growth) {
                gsurf_sync_from_mem(s);
                gsurf_resolve(s);
            }
            keep = s->tex; ID3D11Texture2D_AddRef(keep);
            keep_pw = s->pw; keep_ph = s->ph; keep_w = s->w; keep_h = s->h;
            keep_rw = s->rw;
            keep_allocation = s->allocation_id;
            keep_rgb_write = s->rgb_write;
            keep_rgb_frame = s->rgb_frame;
            keep_rgb_pitch = s->rgb_pitch;
        }
        gsurf_free(s);
    }
    else {
        s = victim;
        if (stage_probe_enabled()) stage_probe_evict(s);
        gsurf_free(s);
    }
    g_surf_made_n++;
    gsurf_churn();

    memset(&td, 0, sizeof td);
    td.Width = RSX_(w, w, h); td.Height = RSY_(h, w, h); td.MipLevels = 1; td.ArraySize = 1;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
    if (depth) {
        td.Format = DXGI_FORMAT_R24G8_TYPELESS;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    } else {
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    }
    hr = ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &s->tex);
    if (FAILED(hr)) goto create_failed;
    if (depth) {
        D3D11_DEPTH_STENCIL_VIEW_DESC dd;
        D3D11_SHADER_RESOURCE_VIEW_DESC sd;
        memset(&dd, 0, sizeof dd);
        dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; dd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        hr = ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)s->tex, &dd, &s->dsv);
        if (FAILED(hr)) goto create_failed;
        memset(&sd, 0, sizeof sd);
        sd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sd.Texture2D.MipLevels = 1;
        hr = ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)s->tex, &sd, &s->srv);
        if (FAILED(hr)) goto create_failed;
        {
            /* A zeta surface starts at the title's clear value, as the
             * software z-buffer does: titles with an inverted depth range
             * never clear depth and rely on it. */
            gpu_clear_zeta(s, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL);
            s->depth_scale = gpu_depth_scale();
        }
    } else {
        hr = ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)s->tex, NULL, &s->rtv);
        if (FAILED(hr)) goto create_failed;
        hr = ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)s->tex, NULL, &s->srv);
        if (FAILED(hr)) goto create_failed;
        {
            float z[4] = {0, 0, 0, 0};
            ID3D11DeviceContext_ClearRenderTargetView(g_ctx, s->rtv, z);
        }
        if (keep) {
            /* Grown (a later copy reaching further down, as the heat haze's
             * second patch does): the old contents carry over. Re-creating
             * it cleared the first patch to black -- the black boxes over
             * the lava. Only when both are at the same scale. */
            if (keep_pw * w == td.Width * keep_w && keep_ph * h == td.Height * keep_h) {
                keep_box = (D3D11_BOX){ 0, 0, 0, keep_pw, keep_ph, 1 };
                if (!preserve_growth)
                    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)s->tex, 0, 0, 0, 0,
                                                              (ID3D11Resource *)keep, 0, &keep_box);
            }
        }
    }
    s->base = base; s->w = w; s->h = h; s->is_depth = (uint32_t)depth; s->format = format;
    s->allocation_id = s->used = ++g_clock;
    s->pw = RSX_(w, w, h); s->ph = RSY_(h, w, h);
    if (!depth) s->rtv1 = s->rtv;   /* (the plain texture's view; another when multisampled) */
    if (g_msaa > 1 && (for_draw || !gpu_limit_render_memory())) gsurf_ms_make(s, &td);
    if (gpu_cached_option(0)) {
        static int n;
        if (n++ < 200)
            fprintf(stderr, "  [SURF] new %s %08X %ux%u (fmt %08X pitch %08X, clip %u,%u %ux%u)\n", depth ? "zeta" : "colour",
                    base, w, h, s_gpu.format, s_gpu.pitch, s_gpu.clip_x, s_gpu.clip_y, s_gpu.clip_w, s_gpu.clip_h);
    }
    s->mem_sum = 0;
    if (!depth) {
        /* Start from what the guest has there: a surface the CPU filled (or
         * the software path drew before the switch) keeps its picture. */
        const uint8_t *m = (const uint8_t *)xbox_GetMemoryOffset() + base;
        uint32_t pitch = s_gpu.pitch && (s_gpu.pitch & 0xFFFF) >= w * 4 ? (s_gpu.pitch & 0xFFFF) : w * 4;
        if (dma_resolve(s_gpu.color_offset) != base) pitch = w * 4;
        if (gpu_surface_copy_fits("initial upload", base, pitch, h, w * 4)) {
            gsurf_upload(s, m, pitch);
            s->pitch = pitch;
            s->mem_sum = gpu_mem_sum(base, pitch * h);
            s->rw = ++g_wr_clock;
            s->sync_rw = s->rw;
        }
    }
    if (keep) {
        /* The guest upload initializes newly exposed pixels. Restore the
         * overlap afterwards, since that upload covered the whole texture. */
        if (preserve_growth && keep_box.right) {
            ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)s->tex, 0, 0, 0, 0,
                                                      (ID3D11Resource *)keep, 0, &keep_box);
            if (!s->rw) s->rw = keep_rw;
            s->allocation_id = keep_allocation;
            s->rgb_write = keep_rgb_write;
            s->rgb_frame = keep_rgb_frame;
            s->rgb_pitch = keep_rgb_pitch;
        }
        ID3D11Texture2D_Release(keep);
    }
    *gsurf_bucket(base) |= UINT64_C(1) << (s - g_surf);
    if (depth && stage_probe_enabled()) stage_probe_zeta(s);
    if (cache_entry) *cache_entry = s;
    return s;

create_failed:
    gsurf_free(s);
    if (keep) ID3D11Texture2D_Release(keep);
    {
        static unsigned failures;
        if (failures++ < 5)
            fprintf(stderr, "  [SURF] could not create %s %08X %ux%u (0x%08lX)\n",
                    depth ? "zeta" : "colour", base, w, h, (unsigned long)hr);
    }
    return NULL;
}

/* (Claude, Jin'ha 5 h) Locks the CPU took on surfaces and textures, from the
 * game's D3D_BlockOnResource / Lock2DSurface (src/submit_gpu.c). Design taken
 * from Obi Comp (goodthanksdev/XboxXBE-Recomp, MIT: d3d8.cpp MarkDirty and
 * LatchCpuWrite): a render target is reloaded from guest memory only after
 * the CPU locked it. Used only with RECOMP_SYNC_NEED_LOCK=1; races between
 * the game thread and the GPU thread only make a lock look older or newer. */
#define CPU_LOCK_RING 256u
static volatile uint32_t g_cpu_lock_base[CPU_LOCK_RING];
static volatile uint32_t g_cpu_lock_seqs[CPU_LOCK_RING];
static volatile uint32_t g_cpu_lock_seq;

void xbox_GpuCpuLocked(uint32_t common, uint32_t data, uint32_t why)
{
    uint32_t kind = common & 0x70000u, n;
    (void)why;
    if (kind != 0x40000u && kind != 0x50000u) return;   /* textures and surfaces only */
    n = g_cpu_lock_seq + 1u;
    g_cpu_lock_base[n % CPU_LOCK_RING] = data & 0x07FFFFFFu;
    g_cpu_lock_seqs[n % CPU_LOCK_RING] = n;
    g_cpu_lock_seq = n;
}

/* Did the CPU lock memory inside this surface since its guest copy was last
 * taken? With the ring overrun, assume it did (the old behaviour). */
static int gsurf_cpu_locked(const GSurf *s)
{
    uint32_t now = g_cpu_lock_seq, base = s->base & 0x07FFFFFFu, size = s->pitch * s->h, i;
    if (now == s->lock_seq) return 0;
    if (now - s->lock_seq >= CPU_LOCK_RING) return 1;
    for (i = 0; i < CPU_LOCK_RING; i++) {
        uint32_t q = g_cpu_lock_seqs[i];
        if (q - s->lock_seq - 1u < now - s->lock_seq && g_cpu_lock_base[i] - base < size) return 1;
    }
    return 0;
}

/* The GPU copy of a surface lives on the card; the guest's copy in memory
 * only changes when the CPU writes it -- Bink drawing a movie frame, a
 * loading screen. If memory has changed since the two were last in sync,
 * the CPU drew: take its picture. (v22/v23 kept showing the first frame of
 * the New Line Cinema logo while the movie played on.) */
static void gsurf_sync_from_mem(GSurf *s)
{
    uint32_t sum;
    if (!s || s->is_depth || !s->pitch) return;
    /* The CPU can only have written the surface between pushbuffer runs:
     * check once per run, not once per draw (a thousand draws a frame, each
     * reading a thousand scattered words of a 1 MB surface). */
    if (s->synced_run == g_pb_runs) return;
    /* (1.9.5) and once a frame: the runs come many to a frame at high frame
     * rates, and each check reads a thousand scattered cache lines (the
     * CPU's pictures -- movies, loading screens -- change at most once a
     * frame). RECOMP_SURF_SYNC_RUN=1: every run. */
    {
        static int every_run = -1;
        if (every_run < 0) every_run = getenv("RECOMP_SURF_SYNC_RUN") != NULL;
        if (!every_run && s->synced_frame == g_present_n + 1u) { s->synced_run = g_pb_runs; return; }
    }
    s->synced_run = g_pb_runs;
    s->synced_frame = g_present_n + 1u;
    if (!gpu_surface_copy_fits("upload", s->base, s->pitch, s->h, s->w * 4)) return;
    {
        LARGE_INTEGER q0, q1;
        static int trace = -1, keep_drawn = -1, need_lock = -1;
        if (trace < 0) {
            const char *e = getenv("RECOMP_SURF_SYNC_TRACE");
            trace = e && *e && *e != '0';
        }
        if (keep_drawn < 0) {   /* on by default; RECOMP_SYNC_KEEP_DRAWN=0 turns it off */
            const char *e = getenv("RECOMP_SYNC_KEEP_DRAWN");
            keep_drawn = !(e && e[0] == '0');   /* on by default since 2026-12-01; =0 turns it off */
            if (keep_drawn) fprintf(stderr, "[FIX] RECOMP_SYNC_KEEP_DRAWN on (default, Jin'ha)\n");
        }
        if (need_lock < 0) {    /* Obi Comp's dirty epoch; on by default, RECOMP_SYNC_NEED_LOCK=0 turns it off */
            const char *e = getenv("RECOMP_SYNC_NEED_LOCK");
            need_lock = !(e && e[0] == '0');   /* on by default since 2026-12-01 (Jin'ha flicker, E2) */
            if (need_lock) fprintf(stderr, "[FIX] RECOMP_SYNC_NEED_LOCK on (default, Jin'ha)\n");
        }
        if (gpu_diag_timers()) QueryPerformanceCounter(&q0);
        sum = gpu_mem_sum(s->base, s->pitch * s->h);
        if (sum != s->mem_sum) {
            /* (Claude, Jin'ha 5 h) Guest RAM of a render target changed. The GPU
             * copy may hold pixels drawn since the last sync -- this frame's RGB
             * world -- which the upload replaces with the guest's stale bytes.
             * RECOMP_SURF_SYNC_TRACE=1 names each such upload. The candidate
             * RECOMP_SYNC_KEEP_DRAWN (on by default, =0 off) keeps RGB drawn in the current flip
             * (CPU pictures -- movies, loading screens -- reach the surface at
             * the first bind of a flip, before the GPU draws on it). */
            int drawn = s->rw != s->sync_rw;
            int drawn_now = drawn && s->rgb_frame == g_rgb_epoch && s->rgb_write >= s->sync_rw;
            int locked = gsurf_cpu_locked(s);
            /* NEED_LOCK only guards pixels the GPU drew since the last sync: a surface
             * it never drew on (a movie or loading screen the CPU paints) has
             * nothing to lose, so the CPU's picture goes up even without a lock. */
            int keep = (keep_drawn > 0 && drawn_now) || (need_lock > 0 && !locked && drawn);
            if (trace) {
                static unsigned lines;
                if (lines++ < 400)
                    fprintf(stderr, "  [SURFSYNC] frame %u epoch %u base %08X %ux%u pitch %u slot %d alloc %llu "
                            "gpu_drawn %d rgb_now %d locked %d %s\n", g_present_n, g_rgb_epoch, s->base, s->w, s->h,
                            s->pitch, (int)(s - g_surf), (unsigned long long)s->allocation_id, drawn, drawn_now, locked,
                            keep ? "kept" : "uploaded");
            }
            if (!keep) {
                gsurf_upload(s, (const uint8_t *)xbox_GetMemoryOffset() + s->base, s->pitch);
                g_slow_sync_n++;
            }
            if (gpu_diag_timers()) { QueryPerformanceCounter(&q1); g_slow_sync_t += q1.QuadPart - q0.QuadPart; }
            if (keep && need_lock > 0 && !locked && drawn) return;   /* wait for a lock; recheck next frame */
            s->mem_sum = sum;
            s->lock_seq = g_cpu_lock_seq;
            if (keep) { s->sync_rw = s->rw; return; }
        } else {
            if (gpu_diag_timers()) { QueryPerformanceCounter(&q1); g_slow_sync_t += q1.QuadPart - q0.QuadPart; }
            return;
        }
    }
    s->rw = ++g_wr_clock;
    s->sync_rw = s->rw;
}

/* ---------------- textures from guest memory ---------------- */

typedef struct {
    uint32_t off, color, w, h, pitch, levels, ver, hash;
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    uint64_t used;
} GTex;
/* Content hashes of the textures drawn this frame and last frame (for the
 * title's overlays: "is the game's HUD on screen"). */
#define FHASH_MAX 512
#define FHASH_INDEX_SIZE (2u * FHASH_MAX)
static uint32_t g_fhash[2][FHASH_MAX];
static uint16_t g_fhash_index[FHASH_INDEX_SIZE];
static int g_fhash_n[2], g_fhash_cur;
static void fhash_note(uint32_t h)
{
    static int indexed = -1;
    int c = g_fhash_cur, i, n = g_fhash_n[c];
    if (n == FHASH_MAX) return;
    if (indexed < 0) indexed = xbox_RecompFix("FRAME_TEX_INDEX");
    if (indexed) {
        /* The ordered array still serves HUD and overlay queries. Only the
         * current frame's duplicate detection needs the index. */
        uint32_t slot = ((h ^ (h >> 16)) * 0x9E3779B1u) >> 22;
        while (g_fhash_index[slot]) {
            if (g_fhash[c][g_fhash_index[slot] - 1] == h) return;
            slot = (slot + 1u) & (FHASH_INDEX_SIZE - 1u);
        }
        g_fhash_index[slot] = (uint16_t)(n + 1);
    } else {
        for (i = 0; i < n; i++) if (g_fhash[c][i] == h) return;
    }
    g_fhash[c][n] = h;
    g_fhash_n[c] = n + 1;
}
/* All of last frame's texture hashes (for finding what a screen is made of). */
int xbox_FrameTextureList(uint32_t *out, int max)
{
    int p = g_fhash_cur ^ 1, i, n = g_fhash_n[p] < max ? g_fhash_n[p] : max;
    for (i = 0; i < n; i++) out[i] = g_fhash[p][i];
    return n;
}
int xbox_FrameUsedTexture(uint32_t hash)
{
    int p = g_fhash_cur ^ 1, i;
    for (i = 0; i < g_fhash_n[p]; i++) if (g_fhash[p][i] == hash) return 1;
    return 0;
}
static GTex g_tex[TEX_INDEX_CAPACITY];
static TexIndex g_tex_index;
static uint64_t g_tex_bytes;

static uint64_t gtex_bytes(uint32_t w, uint32_t h, unsigned levels)
{
    uint64_t bytes = 0;
    for (unsigned i = 0; i < levels; ++i) {
        bytes += (uint64_t)w * h * 4;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    return bytes;
}

static void gtex_drop(GTex *entry)
{
    if (!entry->tex) return;
    g_tex_bytes -= gtex_bytes(entry->w, entry->h, entry->levels);
    ID3D11ShaderResourceView_Release(entry->srv);
    ID3D11Texture2D_Release(entry->tex);
    memset(entry, 0, sizeof *entry);
}
#include "nv2a_d3d11_depth.inc"

#include "nv2a_d3d11_bc.inc"

/* Ultra textures (nv2a_ultra.inc): the pack's pictures as BC7 textures,
 * all their levels, made when their file has been read */
static ID3D11ShaderResourceView **g_usrv;
static ID3D11Texture2D **g_utex;
static int s_ultra_used;     /* the last gtex_get gave a pack picture */
static int s_ultra_pend;     /* (1.9.5) a gtex_get since the stages were bound found a pack picture not yet ready */
static void ultra_gpu_drop(int i)
{
    if (g_usrv[i]) ID3D11ShaderResourceView_Release(g_usrv[i]);
    if (g_utex[i]) ID3D11Texture2D_Release(g_utex[i]);
    g_usrv[i] = NULL; g_utex[i] = NULL;
    g_ultra_bytes -= g_uf[i].size;
    InterlockedExchange(&g_uf[i].state, 0);
}
static ID3D11ShaderResourceView *ultra_gpu_get(int idx)
{
    UltraFile *u = &g_uf[idx];
    if (!g_usrv) {
        g_usrv = (ID3D11ShaderResourceView **)calloc((size_t)g_uicap, sizeof *g_usrv);
        g_utex = (ID3D11Texture2D **)calloc((size_t)g_uicap, sizeof *g_utex);
        if (!g_usrv || !g_utex) return NULL;
    }
    if (u->state == 3 && g_usrv[idx]) { u->used = ++g_ultra_clock; return g_usrv[idx]; }
    if (u->state == 2) {
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sd[16];
        uint32_t l, W = u->w, H = u->h, off = 0;
        memset(&td, 0, sizeof td);
        td.Width = u->w; td.Height = u->h; td.MipLevels = u->levels > 16 ? 16 : u->levels; td.ArraySize = 1;
        td.Format = (DXGI_FORMAT)98;   /* BC7_UNORM */
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        for (l = 0; l < td.MipLevels; l++) {
            sd[l].pSysMem = u->data + off; sd[l].SysMemPitch = ((W + 3) / 4) * 16; sd[l].SysMemSlicePitch = 0;
            off += ((W + 3) / 4) * ((H + 3) / 4) * 16;
            W = W > 1 ? W / 2 : 1; H = H > 1 ? H / 2 : 1;
        }
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, sd, &g_utex[idx]))
            || FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_utex[idx], NULL, &g_usrv[idx]))) {
            static int said;
            if (!said++) fprintf(stderr, "  [ULTRA] the graphics card took no BC7 texture: Ultra textures off\n");
            if (g_utex[idx]) ID3D11Texture2D_Release(g_utex[idx]);
            g_utex[idx] = NULL; g_usrv[idx] = NULL;
            free(u->data); u->data = NULL;
            InterlockedExchange(&u->state, -1);
            return NULL;
        }
        free(u->data); u->data = NULL;
        g_ultra_bytes += u->size;
        u->used = ++g_ultra_clock;
        InterlockedExchange(&u->state, 3);
        while (g_ultra_bytes > ultra_budget()) {   /* over the budget: the least used go */
            int i, old = -1;
            for (i = 0; i < g_uin; i++)
                if (i != idx && g_uf[i].state == 3 && g_usrv[i] && (old < 0 || g_uf[i].used < g_uf[old].used)) old = i;
            if (old < 0) break;
            ultra_gpu_drop(old);
        }
        return g_usrv[idx];
    }
    if (u->state == 0) ultra_request(idx);
    return NULL;
}

static unsigned gpu_texture_levels(const Texture *t, uint32_t format, uint32_t control)
{
    unsigned levels = (format >> 16) & 15;
    unsigned limit = ((control >> 6) & 0xFFFu) + 1;
    unsigned extent = t->width > t->height ? t->width : t->height;
    unsigned available = 1;
    if (!g_mips || levels <= 1 || !tex_size_from_format(t->color) || nvdepth_format(t->color))
        return 1;
    while ((extent >>= 1) != 0) ++available;
    if (levels > limit) levels = limit;
    return levels < available ? levels : available;
}

static ID3D11ShaderResourceView *gtex_get(const Texture *t, unsigned levels)
{
    if (nvdepth_format(t->color)) { s_ultra_used = 0; return gtex_depth_get(t); }
    uint32_t ver = 0;
    const uint32_t *argb;
    GTex *e = NULL;
    /* (1.9.3) The same texture bound again with nothing that could change
     * it -- the same content-check epoch, no GPU write since, the same
     * decode settings: the view it got last time, without the texture
     * cache's lookups and checks (several binds a draw, thousands of draws
     * a frame). Not for Ultra pictures (their choice depends on the draw). */
    static struct { uint32_t off, color, w, h, pitch, levels, ep, wgen, hash; long trev; int uon; GTex *e; ID3D11ShaderResourceView *srv; } gm[4096];
    static int nomemo = -1;
    uint32_t slot = ((t->offset >> 8) ^ (t->offset >> 17) ^ (t->color * 31u) ^ (t->width << 2) ^ (t->height << 5)) & 4095u;
    if (nomemo < 0) nomemo = getenv("RECOMP_TEX_NO_MEMO") != NULL;
    s_ultra_used = 0;
    static unsigned st_hit, st_call, st_key, st_ep, st_wgen, st_other, st_lin; static DWORD st_t;
    if (gpu_cached_option(1)) {
        typeof(gm[0]) *m = &gm[slot];
        st_call++; if (t->pitch) st_lin++;
        if (!(m->srv && m->off == t->offset && m->color == t->color && m->w == t->width && m->h == t->height && m->pitch == t->pitch && m->levels == levels)) st_key++;
        else if (m->ep != texc_epoch(t)) st_ep++;
        else if (m->wgen != s_wgen) st_wgen++;
        else if (!(m->trev == xbox_tex_rev && m->uon == g_ultra_on && m->e->srv == m->srv)) st_other++;
        else st_hit++;
        if (GetTickCount() - st_t > 2000) {
            st_t = GetTickCount();
            fprintf(stderr, "  [TEXSTAT] binds %u: hit %u, other texture %u, new check epoch %u, GPU wrote %u, other %u; linear %u; runs %u\n",
                    st_call, st_hit, st_key, st_ep, st_wgen, st_other, st_lin, g_pb_runs);
            st_call = st_hit = st_key = st_ep = st_wgen = st_other = st_lin = 0;
        }
    }
    if (!nomemo) {
        typeof(gm[0]) *m = &gm[slot];
        if (m->srv && m->off == t->offset && m->color == t->color && m->w == t->width && m->h == t->height && m->pitch == t->pitch && m->levels == levels
                && m->ep == texc_epoch(t) && m->wgen == s_wgen && m->trev == xbox_tex_rev && m->uon == g_ultra_on
                && m->e->srv == m->srv && m->e->off == t->offset && m->e->color == t->color
                && m->e->w == t->width && m->e->h == t->height && m->e->pitch == t->pitch
                && m->e->levels == levels) {
            fhash_note(m->hash);
            tex_index_touch(&g_tex_index, (uint16_t)(m->e - g_tex + 1));
            return m->srv;
        }
    }
    argb = texc_get_ver(t, &ver);
    if (!argb) return NULL;
    fhash_note(s_texc_last_hash);
    if (s_texc_last_uidx >= 0 && g_ultra_on == 1 && ultra_sky_check(s_texc_last_uidx, t, s_3d.depth_test, s_3d.depth_mask)) {   /* Ultra textures: the pack's picture, once it is read */
        ID3D11ShaderResourceView *hd = ultra_gpu_get(s_texc_last_uidx);
        if (gpu_cached_option(2)) {   /* testing: the draw state of each pack picture's first uses */
                static uint32_t seen[2048]; static int ns; int q; uint32_t key = s_texc_last_hash ^ (t->addr_u << 4) ^ (t->addr_v << 8) ^ ((uint32_t)s_3d.depth_test << 12) ^ ((uint32_t)s_3d.depth_mask << 13);
                for (q = 0; q < ns && seen[q] != key; q++) {}
                if (q == ns && ns < 2048) { seen[ns++] = key; fprintf(stderr, "  [USTATE] %08X %ux%u addr %u %u ztest %d zwrite %d %s\n", s_texc_last_hash, t->width, t->height, t->addr_u, t->addr_v, s_3d.depth_test, s_3d.depth_mask, g_ui[s_texc_last_uidx].path); }
            }
        if (hd) {
            s_ultra_used = 1;
            return hd;
        }
        s_ultra_pend = 1;   /* (1.9.5) its pack picture not ready yet */
    }
    unsigned bucket = tex_index_bucket(t->offset, t->color, t->width, t->height, t->pitch, levels);
    for (uint16_t slot = g_tex_index.buckets[bucket]; slot;
         slot = g_tex_index.slots[slot].collision) {
        GTex *c = &g_tex[slot - 1];
        if (c->off == t->offset && c->color == t->color && c->w == t->width
                && c->h == t->height && c->pitch == t->pitch && c->levels == levels) {
            e = c;
            tex_index_touch(&g_tex_index, slot);
            break;
        }
    }
    if (!e) {
        D3D11_TEXTURE2D_DESC td;
        ID3D11Texture2D *tex;
        ID3D11ShaderResourceView *srv;
        memset(&td, 0, sizeof td);
        gpu_filter_opts();
        td.Width = t->width; td.Height = t->height; td.MipLevels = levels; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        /* The lower levels are still generated from the base level.
         * Only allocate levels the title made available for sampling. */
        if (levels > 1) {
            td.BindFlags |= D3D11_BIND_RENDER_TARGET;
            td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        }
        uint64_t bytes = gtex_bytes(t->width, t->height, levels);
        while (gpu_limit_render_memory() && g_tex_bytes + bytes > (256ull << 20))
            gtex_drop(&g_tex[tex_index_remove_oldest(&g_tex_index) - 1]);
        g_slow_new_n++;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &tex))) return NULL;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)tex, NULL, &srv))) {
            ID3D11Texture2D_Release(tex);
            return NULL;
        }
        e = &g_tex[tex_index_insert(&g_tex_index, bucket) - 1];
        gtex_drop(e);
        *e = (GTex){ .off = t->offset, .color = t->color, .w = t->width, .h = t->height,
                     .pitch = t->pitch, .levels = levels, .ver = ver - 1, .tex = tex, .srv = srv };
        g_tex_bytes += bytes;
    }
    if (e->ver != ver) {
        LARGE_INTEGER uq0, uq1;
        if (gpu_diag_timers()) QueryPerformanceCounter(&uq0);
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)e->tex, 0, NULL, argb, t->width * 4, 0);
        if (e->levels > 1) ID3D11DeviceContext_GenerateMips(g_ctx, e->srv);
        e->ver = ver;
        if (gpu_diag_timers()) { QueryPerformanceCounter(&uq1); g_slow_up_t += uq1.QuadPart - uq0.QuadPart; g_slow_up_n++; }
    }
    if (!nomemo && s_texc_last_uidx < 0) {
        typeof(gm[0]) *m = &gm[slot];
        m->off = t->offset; m->color = t->color; m->w = t->width; m->h = t->height; m->pitch = t->pitch; m->levels = levels;
        m->ep = texc_epoch(t); m->wgen = s_wgen; m->hash = s_texc_last_hash; m->trev = xbox_tex_rev; m->uon = g_ultra_on;
        m->e = e; m->srv = e->srv;
    }
    return e->srv;
}

/* ---------------- state objects (small caches) ---------------- */

typedef struct { uint64_t key[3]; void *obj; uint64_t used; } GState;
static uint64_t g_state_clock;
#define GSTATE_MAX 128
typedef struct {
    GState entries[GSTATE_MAX];
    GState *last, *hashed[64];
} GStateCache;
static GStateCache g_blend_c, g_ds_c, g_rs_c, g_smp_c;
/* (1.9.3) per-frame Direct3D call counts, for the log's [PERFD3D] line */
static unsigned g_slow_b0; static uint64_t g_slow_v0, g_slow_t0;
static volatile unsigned g_cnt_vpc, g_cnt_cbps, g_cnt_srv, g_cnt_ps, g_cnt_vs, g_cnt_il, g_cnt_om, g_cnt_rt;
static void *gstate_find(GStateCache *cache, const uint64_t k[3])
{
    GState *state = cache->last;
    /* A repeated blend/depth/raster state can skip the hash completely. */
    if (state && state->obj && !memcmp(state->key, k, sizeof state->key)) {
        state->used = ++g_state_clock;
        return state->obj;
    }
    uint32_t h = (uint32_t)((k[0] * 0x9E3779B97F4A7C15ull ^ k[1] * 0xC2B2AE3D27D4EB4Full ^ k[2] * 0x165667B19E3779F9ull) >> 58);
    state = cache->hashed[h];
    if (state && state->obj && !memcmp(state->key, k, sizeof state->key)) {
        cache->last = state;
        state->used = ++g_state_clock;
        return state->obj;
    }
    for (unsigned i = 0; i < GSTATE_MAX && cache->entries[i].obj; i++) {
        state = &cache->entries[i];
        if (!memcmp(state->key, k, sizeof state->key)) {
            cache->last = cache->hashed[h] = state;
            state->used = ++g_state_clock;
            return state->obj;
        }
    }
    return NULL;
}
static void gstate_put(GStateCache *cache, const uint64_t k[3], void *o)
{
    GState *c = cache->entries;
    int i, victim = 0;
    for (i = 0; i < GSTATE_MAX; i++) {
        if (!c[i].obj) { victim = i; break; }
        if (c[i].used < c[victim].used) victim = i;
    }
    /* A full cache used to abandon every new object's owning reference.
     * Keep a bounded LRU. The D3D context owns a reference to bound states. */
    if (c[victim].obj) IUnknown_Release((IUnknown *)c[victim].obj);
    memcpy(c[victim].key, k, sizeof c[victim].key);
    c[victim].obj = o;
    c[victim].used = ++g_state_clock;
}

static D3D11_BLEND gl_blend(uint32_t f, int alpha)
{
    switch (f) {
    case 0x0000: return D3D11_BLEND_ZERO;
    case 0x0001: return D3D11_BLEND_ONE;
    case 0x0300: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
    case 0x0301: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
    case 0x0302: return D3D11_BLEND_SRC_ALPHA;
    case 0x0303: return D3D11_BLEND_INV_SRC_ALPHA;
    case 0x0304: return D3D11_BLEND_DEST_ALPHA;
    case 0x0305: return D3D11_BLEND_INV_DEST_ALPHA;
    case 0x0306: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
    case 0x0307: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
    case 0x0308: return D3D11_BLEND_SRC_ALPHA_SAT;
    case 0x8001: case 0x8003: return D3D11_BLEND_BLEND_FACTOR;
    case 0x8002: case 0x8004: return D3D11_BLEND_INV_BLEND_FACTOR;
    default:     return D3D11_BLEND_ONE;
    }
}
static D3D11_BLEND_OP gl_blend_op(uint32_t e)
{
    switch (e) {
    case 0x800A: return D3D11_BLEND_OP_SUBTRACT;
    case 0x800B: return D3D11_BLEND_OP_REV_SUBTRACT;
    case 0x8007: return D3D11_BLEND_OP_MIN;
    case 0x8008: return D3D11_BLEND_OP_MAX;
    default:     return D3D11_BLEND_OP_ADD;
    }
}
static D3D11_COMPARISON_FUNC gl_cmp(uint32_t f)
{
    return (D3D11_COMPARISON_FUNC)((f & 0xF) + 1);   /* GL 0x200+n -> D3D n+1 */
}
static D3D11_STENCIL_OP gl_sop(uint32_t op)
{
    switch (op) {
    case 0x0000: return D3D11_STENCIL_OP_ZERO;
    case 0x1E01: return D3D11_STENCIL_OP_REPLACE;
    case 0x1E02: return D3D11_STENCIL_OP_INCR_SAT;
    case 0x1E03: return D3D11_STENCIL_OP_DECR_SAT;
    case 0x150A: return D3D11_STENCIL_OP_INVERT;
    case 0x8507: return D3D11_STENCIL_OP_INCR;
    case 0x8508: return D3D11_STENCIL_OP_DECR;
    default:     return D3D11_STENCIL_OP_KEEP;
    }
}

/* Shadow of what is bound on the context, so a draw only sends the state
 * that changed: a frame is a thousand draws, and re-sending every target,
 * viewport, constant buffer and state object each time is most of the CPU
 * cost of the renderer. Anything that binds behind the draw path's back
 * (clear, present, debug marks) calls gpu_sh_reset. */
static struct {
    ID3D11RenderTargetView *rtv; ID3D11DepthStencilView *dsv; int tg;
    float vw, vh; D3D11_RECT sc; int sc_ok;
    ID3D11BlendState *bs; float bf[4]; int bs_ok;
    ID3D11DepthStencilState *ds; UINT sref; int ds_ok;
    ID3D11RasterizerState *rs;
    ID3D11ShaderResourceView *srv[4]; ID3D11SamplerState *smp[4]; int tex_ok;
    float cbvs[4]; int cbvs_ok;
    unsigned char cbps[1264]; int cbps_ok;     /* the PS constants: 8 stages x 7 + 23 float4 (0.5.5 A3: +6 bump) */
    int pipe;                                  /* 1: the draw pipeline below is valid */
    ID3D11InputLayout *il; ID3D11Buffer *vb; UINT vbs, vboff;
    ID3D11VertexShader *vs; ID3D11PixelShader *ps; ID3D11Buffer *ib;
    int topo; int ibfmt;                       /* (1.9.5) the raw-vertex path changes these too */
    ID3D11Buffer *vb1;                         /* slot 1: the constant stream for inputs a draw has no data for */
} g_sh;
static void gpu_sh_reset(void) { memset(&g_sh, 0, sizeof g_sh); }

/* (1.9.3) Bind a draw's pipeline, sending only what differs from the last
 * draw: both draw paths share the index buffer, topology and constant
 * buffers, and consecutive draws mostly share the layout, vertex buffer and
 * shaders too. Re-sending all ten of these every draw was a large part of
 * the driver time per draw. vb NULL: leave the vertex buffer as it is. */
static ID3D11Buffer *g_cb_vpc;        /* (nv2a_d3d11_vp.inc) */
static void gpu_bind_pipe2(ID3D11InputLayout *il, ID3D11Buffer *vb, UINT stride,
                           ID3D11VertexShader *vs, ID3D11PixelShader *ps, ID3D11Buffer *ib);
static void gpu_bind_pipe(ID3D11InputLayout *il, ID3D11Buffer *vb, UINT stride,
                          ID3D11VertexShader *vs, ID3D11PixelShader *ps)
{
    gpu_bind_pipe2(il, vb, stride, vs, ps, g_ib);
}
static void gpu_bind_pipe2(ID3D11InputLayout *il, ID3D11Buffer *vb, UINT stride,
                           ID3D11VertexShader *vs, ID3D11PixelShader *ps, ID3D11Buffer *ib)
{
    static int nocache = -1;
    if (nocache < 0) nocache = getenv("RECOMP_GPU_NO_PIPECACHE") != NULL;
    if (g_sh.pipe != 1 || nocache) {
        ID3D11Buffer *cbs[3] = { g_cb_vs, NULL, g_cb_vpc };
        g_sh.topo = 0;
        ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 0, 3, cbs);
        ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 1, 1, &g_cb_ps);
        g_sh.pipe = 1;
        g_sh.il = (ID3D11InputLayout *)(intptr_t)-1; g_sh.vb = (ID3D11Buffer *)(intptr_t)-1; g_sh.vbs = 0;
        g_sh.vs = (ID3D11VertexShader *)(intptr_t)-1; g_sh.ps = (ID3D11PixelShader *)(intptr_t)-1;
        g_sh.ib = (ID3D11Buffer *)(intptr_t)-1;
    }
    if (g_sh.topo != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) {
        ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_sh.topo = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    }
    if (ib && (ib != g_sh.ib || g_sh.ibfmt != DXGI_FORMAT_R32_UINT)) {
        ID3D11DeviceContext_IASetIndexBuffer(g_ctx, ib, DXGI_FORMAT_R32_UINT, 0); g_sh.ib = ib; g_sh.ibfmt = DXGI_FORMAT_R32_UINT;
    }
    if (il != g_sh.il) { ID3D11DeviceContext_IASetInputLayout(g_ctx, il); g_sh.il = il; g_cnt_il++; }
    if (vb && (vb != g_sh.vb || stride != g_sh.vbs || g_sh.vboff)) {
        UINT off = 0;
        ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &vb, &stride, &off);
        g_sh.vb = vb; g_sh.vbs = stride; g_sh.vboff = 0;
    }
    if (vs != g_sh.vs) { ID3D11DeviceContext_VSSetShader(g_ctx, vs, NULL, 0); g_sh.vs = vs; g_cnt_vs++; }
    if (ps != g_sh.ps) { ID3D11DeviceContext_PSSetShader(g_ctx, ps, NULL, 0); g_sh.ps = ps; g_cnt_ps++; }
}

static void gpu_set_blend(int write_mask_only_clear)
{
    uint64_t k[3];
    ID3D11BlendState *bs;
    uint32_t m = s_3d.color_mask;
    UINT8 wm = (UINT8)(((m & 0x00010000u) ? 1 : 0) | ((m & 0x00000100u) ? 2 : 0)
                     | ((m & 0x00000001u) ? 4 : 0) | ((m & 0x01000000u) ? 8 : 0));
    int en = s_gpu.blend_enable && !write_mask_only_clear;
    k[0] = ((uint64_t)en << 63) | ((uint64_t)wm << 48) | ((uint64_t)s_3d.blend_eq << 32)
         | ((uint64_t)(s_gpu.blend_sfactor & 0xFFFF) << 16) | (s_gpu.blend_dfactor & 0xFFFF);
    k[1] = 0; k[2] = 0;
    bs = (ID3D11BlendState *)gstate_find(&g_blend_c, k);
    if (!bs) {
        D3D11_BLEND_DESC d;
        memset(&d, 0, sizeof d);
        d.RenderTarget[0].BlendEnable = en;
        d.RenderTarget[0].SrcBlend = gl_blend(s_gpu.blend_sfactor, 0);
        d.RenderTarget[0].DestBlend = gl_blend(s_gpu.blend_dfactor, 0);
        d.RenderTarget[0].BlendOp = gl_blend_op(s_3d.blend_eq);
        d.RenderTarget[0].SrcBlendAlpha = gl_blend(s_gpu.blend_sfactor, 1);
        d.RenderTarget[0].DestBlendAlpha = gl_blend(s_gpu.blend_dfactor, 1);
        d.RenderTarget[0].BlendOpAlpha = gl_blend_op(s_3d.blend_eq);
        d.RenderTarget[0].RenderTargetWriteMask = wm;
        if (FAILED(ID3D11Device_CreateBlendState(g_dev, &d, &bs))) return;
        gstate_put(&g_blend_c, k, bs);
    }
    {
        float bf[4];
        uint32_t c = s_3d.blend_color;
        int alpha_const = s_gpu.blend_sfactor == 0x8003 || s_gpu.blend_sfactor == 0x8004
                       || s_gpu.blend_dfactor == 0x8003 || s_gpu.blend_dfactor == 0x8004;
        bf[0] = ((c >> 16) & 0xFF) / 255.0f; bf[1] = ((c >> 8) & 0xFF) / 255.0f;
        bf[2] = (c & 0xFF) / 255.0f; bf[3] = (c >> 24) / 255.0f;
        if (alpha_const) bf[0] = bf[1] = bf[2] = bf[3];
        if (g_sh.bs_ok && g_sh.bs == bs && !memcmp(g_sh.bf, bf, sizeof bf)) return;
        g_sh.bs = bs; memcpy(g_sh.bf, bf, sizeof bf); g_sh.bs_ok = 1; g_cnt_om++;
        ID3D11DeviceContext_OMSetBlendState(g_ctx, bs, bf, 0xFFFFFFFFu);
    }
}

static void gpu_set_depth(int have_dsv)
{
    uint64_t k[3];
    ID3D11DepthStencilState *ds;
    int dt = have_dsv && s_3d.depth_test, st = have_dsv && s_3d.stencil_test;
    k[0] = ((uint64_t)dt << 63) | ((uint64_t)(dt && s_3d.depth_mask) << 62) | ((uint64_t)st << 61)
         | ((uint64_t)(s_3d.depth_func & 0xF) << 48) | ((uint64_t)(s_3d.st_func & 0xF) << 40)
         | ((uint64_t)(s_3d.st_mask & 0xFF) << 32) | ((uint64_t)(s_3d.st_wmask & 0xFF) << 24);
    k[1] = ((uint64_t)s_3d.st_fail << 32) | s_3d.st_zfail;
    k[2] = s_3d.st_zpass;
    ds = (ID3D11DepthStencilState *)gstate_find(&g_ds_c, k);
    if (!ds) {
        D3D11_DEPTH_STENCIL_DESC d;
        memset(&d, 0, sizeof d);
        d.DepthEnable = dt;
        d.DepthWriteMask = (dt && s_3d.depth_mask) ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        d.DepthFunc = gl_cmp(s_3d.depth_func);
        d.StencilEnable = st;
        d.StencilReadMask = (UINT8)s_3d.st_mask;
        d.StencilWriteMask = (UINT8)s_3d.st_wmask;
        d.FrontFace.StencilFailOp = gl_sop(s_3d.st_fail);
        d.FrontFace.StencilDepthFailOp = gl_sop(s_3d.st_zfail);
        d.FrontFace.StencilPassOp = gl_sop(s_3d.st_zpass);
        d.FrontFace.StencilFunc = gl_cmp(s_3d.st_func);
        d.BackFace = d.FrontFace;
        if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &d, &ds))) return;
        gstate_put(&g_ds_c, k, ds);
    }
    if (g_sh.ds_ok && g_sh.ds == ds && g_sh.sref == (s_3d.st_ref & 0xFF)) return;
    g_sh.ds = ds; g_sh.sref = s_3d.st_ref & 0xFF; g_sh.ds_ok = 1; g_cnt_om++;
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, ds, s_3d.st_ref & 0xFF);
}

/* (Claude completo-9) the targets made current, defined further down. */
static GSurf *g_cur_rt, *g_cur_ds;

static int gpu_set_raster(void)
{
    uint64_t k[3];
    ID3D11RasterizerState *rs;
    D3D11_CULL_MODE cm = D3D11_CULL_NONE;
    float bias = 0.0f, slope = 0.0f;
    static int ztol = -1;
    /* (issue #16) fixed-function points go out as sprites (gpu_points):
     * the NV2A never culls a point, so they get no culling here, whatever
     * the title's polygon cull, front and back included. */
    const int points = s_gpu.prim == NV_PRIM_POINTS && s_3d.mode == 0;
    if (s_3d.cull_enable && !gpu_cached_option(3) && !points) {
        if (s_3d.cull_face == 0x408) return 0;        /* front and back: nothing drawn */
        cm = s_3d.cull_face == 0x404 ? D3D11_CULL_FRONT : D3D11_CULL_BACK;
    }
    /* (Obi-Wan port) SET_POLY_OFFSET_FILL_ENABLE with SET_POLYGON_OFFSET_
     * SCALE_FACTOR/BIAS, glPolygonOffset(factor, units) as xemu feeds them:
     * the bias is in depth-buffer units, as D3D's DepthBias on a 24-bit
     * buffer. Obi-Wan pulls its decals forward with (-3, -6) and pushes the
     * depth-only pass back with (1, 2). */
    if (s_ffr[0x0338 / 4]) {
        bias = ffr_f(0x0388); slope = ffr_f(0x0384);
        /* (Claude completo-9, 2026-11-29) RECOMP_FIX_ZBIAS_UNITS: the bias is in
         * window-z units of the zeta in use (0..zmax, gpu_depth_scale), and window z
         * reaches D3D as z / zmax; DepthBias counts 1/2^24 steps of our D24 buffer.
         * Kept as it was, a 16-bit zeta lost 256x of it, and the hero's 256x256
         * float-Z16 shadow map (offset 1, 2; zmax 511.9375 when the title sets the
         * format's maximum) about 32768x: with r_maxshadows=1 he is the only caster,
         * so the missing offset shows as his own shadow speckling his face and tunic
         * (issue #5 of Obi Comp, read in the code, not yet compared on screen). The
         * slope term is the same in both (dz/dx of normalised depth). =0: as before. */
        static int zb = -1, zf = -1;
        const float zmax = gpu_depth_scale();
        if (zb < 0) zb = xbox_RecompFix("ZBIAS_UNITS");
        if (zf < 0) zf = xbox_RecompFix("ZBIAS_FLOAT");
        /* (Claude completo-9, 2026-11-29) RECOMP_FIX_ZBIAS_FLOAT: on a float zeta
         * the NV2A adds the bias to the depth word, so one unit is one step of
         * the float at that depth (2^(exponent-12) for the 16-bit float), not a
         * whole window-z unit (hakuX #1109 notes, xemu fork; not measured here).
         * The hero's shadow map sits near window z 21 (c[96] of the caster draws
         * in superlog2, frame 17311): bias 2 came out 256x too large, which
         * pushes his shadow off his feet and drops his self-shadowing. D3D takes
         * one bias per draw, so the step is taken at the draw's origin depth
         * (vertex program c[96] row z / row w, through the c58/c59 viewport).
         * Unknown depth: as ZBIAS_UNITS. =0: as ZBIAS_UNITS. */
        if (zb && zf && s_3d.mode && gpu_zeta_is_float() && gpu_zeta_is_16()
            && zmax > 0.0f && zmax < 16777215.0f) {
            const float *M = &s_3d.c[96][0];
            float zo = (M[15] > 0.0f && isfinite(M[15]) && isfinite(M[11]))
                     ? (M[11] / M[15]) * s_3d.c[58][2] + s_3d.c[59][2] : 0.0f;
            if (zo > 0.0f && zo < zmax) {
                int e;
                (void)frexpf(zo, &e);
                e -= 1;                         /* floor(log2 zo) */
                if (e < -7) e = -7;
                bias *= ldexpf(1.0f, e - 12);
            }
        }
        if (zb && zmax > 0.0f && zmax < 16777215.0f) bias *= 16777216.0f / zmax;
        /* (Claude completo-9, 2026-11-29) RECOMP_FIX_ZBIAS_SLOPE: the NV2A takes the
         * slope across its own pixels; our targets are render_scale times larger,
         * so the depth change per pixel D3D measures is that many times smaller
         * and the slope term came out 4.5x weaker at 2160 lines (the decals the
         * title pulls forward with (-3, -6) on the frame; the 256x256 shadow map
         * is not scaled, GS_SCALED, so it stays as it was). Scaled by the target's
         * vertical scale (idea from OpenCE PR #540; not compared on screen).
         * =0: as before. */
        {
            static int zs = -1;
            const GSurf *t = g_cur_ds ? g_cur_ds : g_cur_rt;
            if (zs < 0) zs = xbox_RecompFix("ZBIAS_SLOPE");
            if (zs && t && t->h && t->ph > t->h) slope *= (float)t->ph / (float)t->h;
        }
    }
    else if (s_3d.mode == 2 && s_3d.depth_test && ztol < 0) {
        /* Vertex-program draws come one depth unit forward. Training paints
         * its room with the fixed-function unit (on the CPU here) and then
         * again with a vertex program (on the GPU), LEQUAL, no offset: the
         * NV2A gives both the same depth, but our two paths round 1 unit of
         * 2^24 apart and the second pass fell behind the first (hatching,
         * or the room left green). One unit is enough (tested 1, 3, 8);
         * RECOMP_GPU_ZTOL=n changes it, 0 turns it off. */
        const char *e = getenv("RECOMP_GPU_ZTOL");
        ztol = e ? atoi(e) : 1;
    }
    if (!s_ffr[0x0338 / 4] && s_3d.mode == 2 && s_3d.depth_test && ztol > 0) bias = (float)-ztol;
    if (!isfinite(bias)) bias = 0.0f;
    if (!isfinite(slope)) slope = 0.0f;
    k[0] = ((uint64_t)cm << 8) | (s_3d.front_face == 0x900 ? 0 : 1);
    { uint32_t b, sl; memcpy(&b, &bias, 4); memcpy(&sl, &slope, 4); k[1] = b; k[2] = sl; }
    rs = (ID3D11RasterizerState *)gstate_find(&g_rs_c, k);
    if (!rs) {
        D3D11_RASTERIZER_DESC d;
        memset(&d, 0, sizeof d);
        d.FillMode = D3D11_FILL_SOLID;
        d.CullMode = cm;
        /* Window y grows down in both, so "clockwise" means the same thing
         * to the NV2A and to D3D's rasteriser. */
        d.FrontCounterClockwise = (s_3d.front_face != 0x900) ^ (gpu_cached_option(4));
        d.DepthClipEnable = gpu_cached_option(5) ? FALSE : TRUE;   /* NV2A clips z at SET_CLIP_MIN/MAX */
        d.ScissorEnable = TRUE;
        d.DepthBias = (INT)bias;
        d.SlopeScaledDepthBias = slope;
        if (FAILED(ID3D11Device_CreateRasterizerState(g_dev, &d, &rs))) return 0;
        gstate_put(&g_rs_c, k, rs);
    }
    if (g_sh.rs != rs) { g_sh.rs = rs; ID3D11DeviceContext_RSSetState(g_ctx, rs); }
    return 1;
}

/* D3D11 sampler borders are RGBA in [0,1]. The guest register is ARGB. */
static void gpu_sampler_border(float rgba[4], uint32_t argb)
{
    rgba[0] = ((argb >> 16) & 255) / 255.0f;
    rgba[1] = ((argb >> 8) & 255) / 255.0f;
    rgba[2] = (argb & 255) / 255.0f;
    rgba[3] = (argb >> 24) / 255.0f;
}

static D3D11_FILTER gpu_texture_filter(uint32_t reg)
{
    unsigned min = (reg >> 16) & 0x3F, mag = (reg >> 24) & 0xF;
    unsigned mag_linear = mag >= 2;
    unsigned min_linear = min == 2 || min == 4 || min == 6 || min == 7 || (!min && mag_linear);
    unsigned mip_linear = min == 5 || min == 6;
    return (D3D11_FILTER)((min_linear << 4) | (mag_linear << 2) | mip_linear);
}

/* (Claude completo-4) TEX_LOD: the stage's SET_TEXTURE_CONTROL0 (MIN/MAX_LOD_CLAMP,
 * bits 18-29 and 6-17) and SET_TEXTURE_FILTER (MIPMAP_LOD_BIAS, bits 0-12, signed,
 * 1/256), set by gpu_stages just before gpu_sampler_ex and cleared after. Read as
 * xemu does (pgraph/texture.c and vk/texture.c: the clamps are mip levels, cut to
 * the texture's levels; the bias is a signed 5.8 number). The value the game sends
 * most, 0x4003FFC0 with bias 0, gives the same sampler as before.
 * RECOMP_FIX_TEX_LOD=0: ignore both, as before. */
static uint32_t g_smp_ctl0, g_smp_filt;
/* (Claude, 0.5.5 report A4, 2026-12-13) RECOMP_FIX_TEX_ADDRESS_P: a volume stage's
 * third address mode (TEX_ADDRESS bits 16-19, P / r) for the sampler's AddressW.
 * 0 = not a volume (CLAMP, as before). Set by gpu_stages around gpu_sampler_ex. */
static uint32_t g_smp_addrw;

static ID3D11SamplerState *gpu_sampler_ex(uint32_t au, uint32_t av, D3D11_FILTER filter, int mip, uint32_t border)
{
    uint64_t k[3];
    ID3D11SamplerState *s;
    static int lod_fix = -1;
    uint32_t minl = 0, maxl = 0xFFF;
    int bias = 0;
    gpu_filter_opts();
    if (!g_mips) mip = 0;
    if (lod_fix < 0) lod_fix = xbox_RecompFix("TEX_LOD");
    if (lod_fix && mip && g_smp_ctl0) {
        minl = (g_smp_ctl0 >> 18) & 0xFFF; maxl = (g_smp_ctl0 >> 6) & 0xFFF;
        bias = (int)(g_smp_filt & 0x1FFF); if (bias & 0x1000) bias -= 0x2000;
        if (maxl < minl) maxl = minl;
        if (minl || maxl != 0xFFF || bias) {   /* the first few values that change anything */
            static uint32_t seen[8]; static int ns; int q;
            uint32_t key = (g_smp_ctl0 & 0x3FFFFFC0u) ^ ((uint32_t)bias & 0x1FFF);
            for (q = 0; q < ns && seen[q] != key; q++) {}
            if (q == ns && ns < 8) {
                seen[ns++] = key;
                fprintf(stderr, "  [TEXLOD] control0 %08X filter %08X: mip levels %u..%u, bias %+.3f (used by the sampler)\n",
                        g_smp_ctl0, g_smp_filt, minl, maxl, bias / 256.0f);
            }
        }
    }
    k[0] = ((uint64_t)au << 16) | ((uint64_t)av << 8) | (uint64_t)filter | ((uint64_t)mip << 32)
         | ((uint64_t)(g_smp_addrw & 0xF) << 40);
    k[1] = au == 4 || av == 4 || g_smp_addrw == 4 ? border : 0;
    k[2] = ((uint64_t)minl << 32) | ((uint64_t)maxl << 16) | (uint64_t)(bias & 0x1FFF);
    s = (ID3D11SamplerState *)gstate_find(&g_smp_c, k);
    if (!s) {
        D3D11_SAMPLER_DESC d;
        D3D11_TEXTURE_ADDRESS_MODE m[3];
        uint32_t a[3] = { au, av, g_smp_addrw };
        int i;
        for (i = 0; i < 3; i++)
            m[i] = a[i] == 1 ? D3D11_TEXTURE_ADDRESS_WRAP : a[i] == 2 ? D3D11_TEXTURE_ADDRESS_MIRROR
                 : a[i] == 4 ? D3D11_TEXTURE_ADDRESS_BORDER : D3D11_TEXTURE_ADDRESS_CLAMP;
        memset(&d, 0, sizeof d);
        d.Filter = filter;
        if (filter == D3D11_FILTER_MIN_MAG_MIP_LINEAR && mip && g_aniso > 1) { d.Filter = D3D11_FILTER_ANISOTROPIC; d.MaxAnisotropy = g_aniso; }
        d.AddressU = m[0]; d.AddressV = m[1]; d.AddressW = g_smp_addrw ? m[2] : D3D11_TEXTURE_ADDRESS_CLAMP;
        gpu_sampler_border(d.BorderColor, (uint32_t)k[1]);
        d.MaxLOD = mip ? D3D11_FLOAT32_MAX : 0.0f;
        if (mip) d.MipLODBias = g_lod_bias;   /* (1.9.7) texture sharpness */
        if (mip && (minl || maxl != 0xFFF || bias)) {   /* (Claude completo-4) TEX_LOD */
            float b = g_lod_bias + bias / 256.0f;
            d.MinLOD = (float)minl;
            if (maxl != 0xFFF) d.MaxLOD = (float)maxl;
            d.MipLODBias = b < -16.0f ? -16.0f : b > 15.99f ? 15.99f : b;
        }
        d.ComparisonFunc = D3D11_COMPARISON_NEVER;
        if (FAILED(ID3D11Device_CreateSamplerState(g_dev, &d, &s))) return NULL;
        gstate_put(&g_smp_c, k, s);
    }
    return s;
}

static void gpu_update_present_sampler(void)
{
    ID3D11SamplerState *sampler = gpu_sampler_ex(3, 3, D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, 0, 0);
    if (!sampler) return;
    /* Presentation and copies keep this pointer across draws. Own a
     * reference independent of the cache's lifetime. */
    ID3D11SamplerState_AddRef(sampler);
    if (g_present_smp) ID3D11SamplerState_Release(g_present_smp);
    g_present_smp = g_copy_smp = sampler;
}

/* ---------------- init ---------------- */

static ID3DBlob *gpu_compile_def(const char *entry, const char *target, const D3D_SHADER_MACRO *defs)
{
    ID3DBlob *b = NULL, *err = NULL;
    HRESULT hr = D3DCompile(s_hlsl_src, sizeof s_hlsl_src - 1, "nv2a", defs, NULL, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &err);
    if (FAILED(hr)) {
        fprintf(stderr, "  [D3D11] shader %s failed: %s\n", entry,
                err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        if (err) ID3D10Blob_Release(err);
        return NULL;
    }
    if (err) ID3D10Blob_Release(err);
    return b;
}
static ID3DBlob *gpu_compile(const char *entry, const char *target) { return gpu_compile_def(entry, target, NULL); }

static ID3D11Buffer *gpu_cbuf(UINT size)
{
    D3D11_BUFFER_DESC d;
    ID3D11Buffer *b = NULL;
    memset(&d, 0, sizeof d);
    d.ByteWidth = (size + 15) & ~15u; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ID3D11Device_CreateBuffer(g_dev, &d, NULL, &b);
    return b;
}

static int gpu_init(void)
{
    D3D_FEATURE_LEVEL fl;
    ID3DBlob *b;
    const char *e = getenv("RECOMP_RENDERER");
    if (e && !_stricmp(e, "software")) return 0;
    if (!d3dcompiler_load()) return 0;
    {
        /* Feature level 11_0 exactly: the shaders are shader model 5. Asking
         * for 11_1 fails outright on a Windows 7 without the platform update,
         * and a 10_x card (older Intel graphics) would make the device and
         * then fail every shader. */
        static const D3D_FEATURE_LEVEL want[1] = { D3D_FEATURE_LEVEL_11_0 };
        HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, want, 1, D3D11_SDK_VERSION,
                                       &g_dev, &fl, &g_ctx);
        if (FAILED(hr)) {
            fprintf(stderr, "  [D3D11] no Direct3D 11 (feature level 11_0) graphics card or driver (0x%08lX); "
                            "using the software renderer\n", (unsigned long)hr);
            g_dev = NULL; g_ctx = NULL;
            return 0;
        }
    }
    {
        /* which card, for reports */
        IDXGIDevice *dd = NULL; IDXGIAdapter *ad = NULL; DXGI_ADAPTER_DESC ds;
        if (SUCCEEDED(ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&dd)) && dd) {
            if (SUCCEEDED(IDXGIDevice_GetAdapter(dd, &ad)) && ad) {
                if (SUCCEEDED(IDXGIAdapter_GetDesc(ad, &ds)))
                    fprintf(stderr, "  [D3D11] graphics: %ls (vendor %04X device %04X, %lu MB)\n", ds.Description,
                            ds.VendorId, ds.DeviceId, (unsigned long)(ds.DedicatedVideoMemory >> 20));
                IDXGIAdapter_Release(ad);
            }
            IDXGIDevice_Release(dd);
        }
    }
    if (!(b = gpu_compile("vs_main", "vs_5_0"))) return 0;
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_vs);
    {
        D3D11_INPUT_ELEMENT_DESC il[8] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0,   D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 96,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 112, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        if (FAILED(ID3D11Device_CreateInputLayout(g_dev, il, 8, ID3D10Blob_GetBufferPointer(b),
                                                  ID3D10Blob_GetBufferSize(b), &g_il))) return 0;
    }
    ID3D10Blob_Release(b);
    if (!(b = gpu_compile("ps_main", "ps_5_0"))) return 0;
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps);
    ID3D10Blob_Release(b);
    {   /* (0.5.5 A2) RECOMP_FIX_FLAT_SHADE: ps_main with flat colours (FLATQ in
         * struct VO); without it a flat draw falls back to g_ps (smooth). */
        static const D3D_SHADER_MACRO flat_def[] = { { "FLATQ", "nointerpolation" }, { NULL, NULL } };
        if (xbox_RecompFix("FLAT_SHADE") && (b = gpu_compile_def("ps_main", "ps_5_0", flat_def))) {
            ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_flat);
            ID3D10Blob_Release(b);
        }
    }
    if (!(b = gpu_compile("vs_quad", "vs_5_0"))) return 0;
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_vs_quad);
    ID3D10Blob_Release(b);
    if (!(b = gpu_compile("ps_clear", "ps_5_0"))) return 0;
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_clear);
    ID3D10Blob_Release(b);
    if (!(b = gpu_compile("vs_present", "vs_5_0"))) return 0;
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_vs_present);
    ID3D10Blob_Release(b);
    if (!(b = gpu_compile("ps_present", "ps_5_0"))) return 0;
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_present);
    ID3D10Blob_Release(b);
    if ((b = gpu_compile("ps_fxaa", "ps_5_0"))) {
        ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_fxaa);
        ID3D10Blob_Release(b);
    }
    if ((b = gpu_compile("vs_blit", "vs_5_0"))) {
        ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_vs_blit);
        ID3D10Blob_Release(b);
    }
    if (!(b = gpu_compile("ps_copy", "ps_5_0"))) return 0;
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_copy);
    {
        const char *adapt = getenv("RECOMP_MENU_ADAPT");
        g_menu_adapt = adapt && adapt[0] == '1';
        if (g_menu_adapt) {
            const char *entries[] = {"ps_menu_left", "ps_menu_right"};
            ID3D11PixelShader **shaders[] = {&g_ps_menu_left, &g_ps_menu_right};
            for (unsigned side = 0; side < 2; ++side) {
                ID3DBlob *edge = gpu_compile(entries[side], "ps_5_0");
                if (edge) {
                    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(edge),
                                                  ID3D10Blob_GetBufferSize(edge), NULL, shaders[side]);
                    ID3D10Blob_Release(edge);
                }
            }
            {   /* (issue #11) the light worked out once per row: a 2x480 strip */
                ID3DBlob *glow = gpu_compile("ps_menu_glow", "ps_5_0");
                D3D11_TEXTURE2D_DESC td;
                if (glow) {
                    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(glow),
                                                  ID3D10Blob_GetBufferSize(glow), NULL, &g_ps_menu_glow);
                    ID3D10Blob_Release(glow);
                }
                memset(&td, 0, sizeof td);
                td.Width = 2; td.Height = 480; td.MipLevels = 1; td.ArraySize = 1;
                td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
                if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_menu_glow_tex))) {
                    ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_menu_glow_tex, NULL, &g_menu_glow_srv);
                    ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_menu_glow_tex, NULL, &g_menu_glow_rtv);
                }
            }
            if (!g_ps_menu_left || !g_ps_menu_right || !g_ps_menu_glow ||
                !g_menu_glow_srv || !g_menu_glow_rtv) g_menu_adapt = 0;
        }
    }
    {   ID3D10Blob *bm = gpu_compile("ps_menu", "ps_5_0");   /* (1.9.7) the overlays on an HDR screen */
        if (bm) { ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(bm), ID3D10Blob_GetBufferSize(bm), NULL, &g_ps_menu); ID3D10Blob_Release(bm); } }
    ID3D10Blob_Release(b);
    {   /* (1.9.3) the shadow repair's passes (none: shadows as the game draws them) */
        static const char *const nm[5] = { "ps_sh_one", "ps_sh_dil", "ps_sh_ero", "ps_sh_fill", "ps_sh_down" };
        ID3D11PixelShader **out[5] = { &g_ps_sh_one, &g_ps_sh_dil, &g_ps_sh_ero, &g_ps_sh_fill, &g_ps_sh_down };
        int i;
        for (i = 0; i < 5; i++)
            if ((b = gpu_compile(nm[i], "ps_5_0"))) {
                ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, out[i]);
                ID3D10Blob_Release(b);
            }
    }
    if ((b = gpu_compile("ps_zres", "ps_5_0"))) {
        ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_zres);
        ID3D10Blob_Release(b);
    }
    if (xbox_RecompFix("MSAA_STENCIL_RESOLVE")) {
        D3D11_FEATURE_DATA_D3D11_OPTIONS2 caps = {0};
        if (SUCCEEDED(ID3D11Device_CheckFeatureSupport(g_dev, D3D11_FEATURE_D3D11_OPTIONS2, &caps, sizeof caps)) &&
            caps.PSSpecifiedStencilRefSupported && (b = gpu_compile("ps_sres", "ps_5_0"))) {
            ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_sres);
            ID3D10Blob_Release(b);
        }
        if (!g_ps_sres && (b = gpu_compile("ps_sres_bit", "ps_5_0"))) {
            ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_sres_bit);
            ID3D10Blob_Release(b);
        }
    }
    if ((b = gpu_compile("ps_zprobe", "ps_5_0"))) {
        ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_ps_zprobe);
        ID3D10Blob_Release(b);
    }
    {
        g_msaa = xbox_GfxMsaa();
        if (g_msaa > 1) fprintf(stderr, "  [D3D11] MSAA requested: %dx\n", g_msaa);
        gpu_set_resolution(xbox_GfxScaleF(), xbox_GfxAspect());
        fprintf(stderr, "  [D3D11] internal frame: %ux%u (picture %.3f:1)\n",
                RSX_(640, 640, 480), RSY_(480, 640, 480), g_aspect);
    }
    {
        const char *e = getenv("RECOMP_HW_VP");
        g_hwvp_user = !(e && e[0] == '0');
    }
    g_cb_vs = gpu_cbuf(16);
    g_cb_ps = gpu_cbuf(sizeof g_sh.cbps);
    g_cb_cl = gpu_cbuf(16);
    g_cb_post = gpu_cbuf(sizeof g_post);
    /* (Claude, offline audit 2026-12-06) RECOMP_FIX_GPU_INIT_CHECK (on; =0 off).
     * The shaders and constant buffers every clear, draw and present uses were
     * made without a check: one Create* failing here (video memory, a driver
     * reset as the game starts) left the renderer up with a NULL constant
     * buffer, and the first clear passed it to UpdateSubresource -- an access
     * violation inside d3d11.dll (tests/perf_offline --fail-sweep create). Now
     * the software renderer takes over, as when a shader does not compile. */
    if (xbox_RecompFix("GPU_INIT_CHECK")) {
        const void *const need[] = { g_vs, g_il, g_ps, g_vs_quad, g_ps_clear, g_vs_present, g_ps_present,
                                     g_ps_copy, g_cb_vs, g_cb_ps, g_cb_cl, g_cb_post };
        for (unsigned i = 0; i < sizeof need / sizeof need[0]; i++)
            if (!need[i]) {
                fprintf(stderr, "  [D3D11] could not make the renderer's shaders or buffers (#%u); "
                                "using the software renderer\n", i);
                fflush(stderr);
                return 0;
            }
    }
    post_fill();
    if (g_cb_post) ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_post, 0, NULL, g_post, 0, 0);
    gpu_update_present_sampler();
    fprintf(stderr, "  [D3D11] renderer up (feature level %x)\n", (unsigned)fl);
    fflush(stderr);
    return 1;
}

static int gpu_on(void)
{
    if (s_gpu_mode < 0) {
        s_gpu_mode = gpu_init();
        if (s_gpu_mode) xbox_FramebufferSetGpuOwned(1);
    }
    return s_gpu_mode;
}

/* ---------------- drawing ---------------- */

typedef struct { float p[4], d0[4], d1[4], fog[4], t[4][4]; } GVert;
static GVert *g_verts;
static uint32_t *g_idx, g_verts_cap, g_idx_cap;
static uint32_t *g_slot, *g_slot_gen;
static uint32_t g_gen = 1;

/* Dynamic vertex/index data goes into one large ring per buffer: append
 * with MAP_NO_OVERWRITE, and only when the ring is full start over with
 * MAP_DISCARD. A DISCARD per draw (hundreds a frame) makes the driver rename
 * the buffer every time. Returns the byte offset the data landed at, or
 * 0xFFFFFFFF on failure. */
static UINT g_vb_pos, g_ib_pos;
static ID3D11Buffer *g_cpu_mesh;
static UINT g_cpu_mesh_cap, g_cpu_mesh_pos;
static UINT gpu_upload_ranges(ID3D11Buffer **buf, UINT *cap, UINT *pos, UINT bind,
                              const void *data, UINT bytes, const void *tail, UINT tail_bytes, UINT align)
{
    D3D11_MAPPED_SUBRESOURCE ms;
    D3D11_MAP mode = D3D11_MAP_WRITE_NO_OVERWRITE;
    UINT at, total = bytes + tail_bytes;
    if (!*buf || *cap < total) {
        D3D11_BUFFER_DESC d;
        if (*buf) ID3D11Buffer_Release(*buf);
        *cap = total < (8u << 20) ? (8u << 20) : total * 2;
        memset(&d, 0, sizeof d);
        d.ByteWidth = *cap; d.Usage = D3D11_USAGE_DYNAMIC; d.BindFlags = bind;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        *buf = NULL;
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &d, NULL, buf))) { *cap = 0; return 0xFFFFFFFFu; }
        g_sh.pipe = 0;                     /* a new buffer must be bound */
        *pos = *cap;                       /* force a DISCARD on first use */
    }
    static int per_draw = -1;
    if (per_draw < 0) per_draw = getenv("RECOMP_GPU_DISCARD") != NULL;   /* wined3d maps NO_OVERWRITE slowly */
    at = (*pos + align - 1) / align * align;
    if (at > *cap - total || per_draw) { at = 0; mode = D3D11_MAP_WRITE_DISCARD; }
    if (FAILED(gpu_map((ID3D11Resource *)*buf, mode, 0, &ms)))
        return 0xFFFFFFFFu;
    memcpy((char *)ms.pData + at, data, bytes);
    if (tail_bytes) memcpy((char *)ms.pData + at + bytes, tail, tail_bytes);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)*buf, 0);
    *pos = at + total;
    return at;
}

static UINT gpu_upload(ID3D11Buffer **buf, UINT *cap, UINT *pos, UINT bind, const void *data, UINT bytes, UINT align)
{
    return gpu_upload_ranges(buf, cap, pos, bind, data, bytes, NULL, 0, align);
}

/* The colour and zeta targets the title has bound, made current. */
static GSurf *g_cur_rt, *g_cur_ds;

/* Keep the address and pitch from the draw that wrote the visible channels.
 * The pending flip can already have a different render target and pitch bound. */
static uint32_t g_present_draw_base, g_present_draw_pitch;
static GSurf *g_present_draw_surface;
static uint64_t g_present_draw_allocation;

/* RECOMP_RENDER_TRACE=N samples every Nth flip without a GPU readback.
 * The batch counts are submissions, so a merged draw is counted once. */
typedef struct {
    uint64_t allocation;
    unsigned world, overlay, clears;
    uint32_t last_clear;
} RenderSurfaceTrace;
static RenderSurfaceTrace g_render_surfaces[GSURF_MAX];
static unsigned g_render_trace_epoch, g_render_repairs, g_render_nmaps;
static uint32_t g_render_maps[16];

static int gpu_render_trace(void)
{
    static int period = -1;
    if (period < 0) {
        const char *opt = getenv("RECOMP_RENDER_TRACE");
        period = opt ? atoi(opt) : 0;
        if (period < 0) period = 0;
    }
    if (!period || (g_rgb_epoch - 1) % (unsigned)period) return 0;
    if (g_render_trace_epoch != g_rgb_epoch) {
        g_render_trace_epoch = g_rgb_epoch;
        g_render_nmaps = g_render_repairs = 0;
        memset(g_render_surfaces, 0, sizeof g_render_surfaces);
    }
    return 1;
}

static RenderSurfaceTrace *gpu_render_trace_surface(const GSurf *s)
{
    RenderSurfaceTrace *t = &g_render_surfaces[s - g_surf];
    if (t->allocation != s->allocation_id) {
        *t = (RenderSurfaceTrace){0};
        t->allocation = s->allocation_id;
    }
    return t;
}

static void gpu_render_trace_present(uint32_t base, const GSurf *view, uint32_t scanout)
{
    if (!gpu_render_trace()) return;
    if (!view) view = gsurf_present_view(base);
    fprintf(stderr, "  [RENDERTRACE] flip %u scanout %08X present %08X allocation %llu repairs %u shadow_maps %u",
            g_rgb_epoch, scanout, base, (unsigned long long)(view ? view->allocation_id : 0),
            g_render_repairs, g_render_nmaps);
    for (unsigned i = 0; i < g_render_nmaps; i++) fprintf(stderr, " %08X", g_render_maps[i]);
    fputc('\n', stderr);
    for (unsigned i = 0; i < GSURF_MAX; i++) {
        const GSurf *s = &g_surf[i];
        const RenderSurfaceTrace *t = &g_render_surfaces[i];
        if (!s->tex || t->allocation != s->allocation_id || !(t->world || t->overlay || t->clears))
            continue;
        fprintf(stderr, "  [RENDERTRACE]   target %08X %ux%u allocation %llu world %u overlay %u clears %u last %08X\n",
                s->base, s->w, s->h, (unsigned long long)s->allocation_id, t->world,
                t->overlay, t->clears, t->last_clear);
    }
}

static void gsurf_mark_written(GSurf *s)
{
    s->rw = ++g_wr_clock;
    if (s->mtex) s->ms_new = 1;
}

static void gsurf_mark_rgb(GSurf *s, uint32_t pitch)
{
    s->rgb_frame = g_rgb_epoch;
    s->rgb_write = s->rw;
    s->rgb_pitch = pitch;
}

/* All three vertex paths must publish their writes after submitting. The
 * texture binder uses this order to select overlapping colour/depth views. */
static void gpu_record_draw_writes(void)
{
    if (stage_probe_enabled()) stage_probe_count(g_cur_rt, 1);
    if (s_3d.color_mask) {
        gsurf_mark_written(g_cur_rt);
        if (s_3d.color_mask & 0x00010101u) {
            gsurf_mark_rgb(g_cur_rt, s_gpu.pitch & 0xFFFFu);
            if (gpu_render_trace()) {
                RenderSurfaceTrace *t = gpu_render_trace_surface(g_cur_rt);
                if (s_3d.depth_test || (s_3d.mode == 2 && s_vpd_len > 3)) t->world++;
                else t->overlay++;
            }
            g_present_draw_base = g_cur_rt->base;
            g_present_draw_pitch = s_gpu.pitch & 0xFFFFu;
            g_present_draw_surface = g_cur_rt;
            g_present_draw_allocation = g_cur_rt->allocation_id;
        }
    }
    if (!g_cur_ds) return;
    int stencil_write = s_3d.stencil_test && (s_3d.st_wmask & 0xFF)
                     && (gl_sop(s_3d.st_fail) != D3D11_STENCIL_OP_KEEP
                         || gl_sop(s_3d.st_zfail) != D3D11_STENCIL_OP_KEEP
                         || gl_sop(s_3d.st_zpass) != D3D11_STENCIL_OP_KEEP);
    if (stencil_write) g_cur_ds->stencil_value = GSURF_STENCIL_VARYING;
    if (s_3d.depth_test && s_3d.depth_mask) {
        g_cur_ds->depth_scale = gpu_depth_scale();
        gsurf_mark_written(g_cur_ds);
    } else if (stencil_write) {
        gsurf_mark_written(g_cur_ds);
    }
}
/* (1.9.3) Character shadows without the pale streaks.
 *
 * The game draws its character shadows as stencil volumes: the volume's
 * faces counted into the stencil (decrement, then increment), alpha only,
 * then two full-screen passes darken where the count is not zero, the
 * second clearing it. The volume the game's CPU code builds is not closed
 * everywhere, so thin lines inside a shadow keep a count of 0 and stay lit
 * -- the pale streaks and stripes across shadows, in every level, at any
 * resolution, the same in the software renderer.
 *
 * The repair, just before the first darkening pass: the stencil's "not zero"
 * as a mask (resolved from its samples with MSAA), closed -- dilated and
 * eroded by a few pixels, a pass per axis -- and the stencil set to 1 where
 * the closed mask covers a pixel the shadow missed completely. The game's
 * own passes then darken as before; nothing the shadow covered changes, its
 * edges included. Gaps up to 4 pixels wide at 640x480 are closed (scaled
 * with the internal resolution). */
static ID3D11Texture2D *g_shm_tex[3], *g_shm_mtex;
static ID3D11RenderTargetView *g_shm_rtv[3], *g_shm_mrtv;
static ID3D11ShaderResourceView *g_shm_srv[3];
static UINT g_shm_w, g_shm_h, g_shm_n, g_shm_d;   /* (the full-size mask; [1] [2] are 1/d of it) */
static int g_sh_pending, g_sh_skipping;
static uint64_t g_sh_color_id, g_sh_zeta_id;
static unsigned g_sh_frame;

static int shadow_pass_matches(void)
{
    return g_cur_rt && g_cur_ds && g_cur_rt->allocation_id == g_sh_color_id &&
           g_cur_ds->allocation_id == g_sh_zeta_id && g_rgb_epoch == g_sh_frame;
}

static int shadow_repair_scope_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = xbox_RecompFix("SHADOW_REPAIR_SCOPE");
    return enabled;
}
static void shm_free(void)
{
    int i;
    for (i = 0; i < 3; i++) {
        if (g_shm_srv[i]) ID3D11ShaderResourceView_Release(g_shm_srv[i]);
        if (g_shm_rtv[i]) ID3D11RenderTargetView_Release(g_shm_rtv[i]);
        if (g_shm_tex[i]) ID3D11Texture2D_Release(g_shm_tex[i]);
        g_shm_srv[i] = NULL; g_shm_rtv[i] = NULL; g_shm_tex[i] = NULL;
    }
    if (g_shm_mrtv) ID3D11RenderTargetView_Release(g_shm_mrtv);
    if (g_shm_mtex) ID3D11Texture2D_Release(g_shm_mtex);
    g_shm_mrtv = NULL; g_shm_mtex = NULL;
    g_shm_w = g_shm_h = g_shm_n = g_shm_d = 0;
}
static int shm_make(UINT w, UINT h, UINT n, UINT dd)
{
    D3D11_TEXTURE2D_DESC td;
    int i;
    if (g_shm_w == w && g_shm_h == h && g_shm_n == n && g_shm_d == dd && g_shm_tex[0]) return 1;
    shm_free();
    memset(&td, 0, sizeof td);
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (i = 0; i < 3; i++) {
        td.Width = i ? (w + dd - 1) / dd : w; td.Height = i ? (h + dd - 1) / dd : h;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_shm_tex[i]))) { g_shm_tex[i] = NULL; shm_free(); return 0; }
        ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_shm_tex[i], NULL, &g_shm_rtv[i]);
        ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_shm_tex[i], NULL, &g_shm_srv[i]);
        if (!g_shm_rtv[i] || !g_shm_srv[i]) { shm_free(); return 0; }
    }
    if (n > 1) {
        td.Width = w; td.Height = h;
        td.SampleDesc.Count = n; td.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_shm_mtex))) { g_shm_mtex = NULL; shm_free(); return 0; }
        if (FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_shm_mtex, NULL, &g_shm_mrtv))) { shm_free(); return 0; }
    }
    g_shm_w = w; g_shm_h = h; g_shm_n = n; g_shm_d = dd;
    return 1;
}
static int is_sop_count(uint32_t op) { return op == 0x1E02 || op == 0x1E03 || op == 0x8507 || op == 0x8508; }
static void shadow_repair(int radius, UINT dd)
{
    static ID3D11DepthStencilState *ds_mask, *ds_fill;
    static ID3D11RasterizerState *rs;
    static ID3D11BlendState *bs_amax;
    static UINT8 mask_rm = 0, mask_ref = 0; static int mask_func = -1;
    D3D11_TEXTURE2D_DESC rd;
    D3D11_VIEWPORT vp;
    UINT n = 1, i;
    float cb[4] = { 0, 0, 0, 0 };
    float black[4] = { 0, 0, 0, 0 };
    ID3D11ShaderResourceView *none[2] = { NULL, NULL };
    ID3D11RenderTargetView *rt;
    if (!g_ps_sh_one || !g_ps_sh_dil || !g_ps_sh_ero || !g_ps_sh_fill || !g_ps_sh_down || !g_cur_rt || !g_cur_ds || !g_cur_ds->dsv) return;
    if (g_cur_rt->mtex) { ID3D11Texture2D_GetDesc(g_cur_rt->mtex, &rd); n = rd.SampleDesc.Count; }
    if (dd < 1) dd = 1;
    if (!shm_make(g_cur_rt->pw, g_cur_rt->ph, n, dd)) return;
    if (!rs) {
        D3D11_RASTERIZER_DESC d;
        memset(&d, 0, sizeof d);
        d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_NONE; d.DepthClipEnable = FALSE;
        if (FAILED(ID3D11Device_CreateRasterizerState(g_dev, &d, &rs))) return;
    }
    if (!ds_mask || mask_rm != (UINT8)s_3d.st_mask || mask_func != (int)s_3d.st_func) {
        D3D11_DEPTH_STENCIL_DESC d;
        if (ds_mask) ID3D11DepthStencilState_Release(ds_mask), ds_mask = NULL;
        memset(&d, 0, sizeof d);
        d.DepthEnable = FALSE; d.StencilEnable = TRUE;
        d.StencilReadMask = (UINT8)s_3d.st_mask; d.StencilWriteMask = 0;
        d.FrontFace.StencilFailOp = d.FrontFace.StencilDepthFailOp = d.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
        d.FrontFace.StencilFunc = gl_cmp(s_3d.st_func);
        d.BackFace = d.FrontFace;
        if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &d, &ds_mask))) { ds_mask = NULL; return; }
        mask_rm = (UINT8)s_3d.st_mask; mask_func = (int)s_3d.st_func;
    }
    mask_ref = (UINT8)s_3d.st_ref;
    if (!ds_fill) {
        D3D11_DEPTH_STENCIL_DESC d;
        memset(&d, 0, sizeof d);
        d.DepthEnable = FALSE; d.StencilEnable = TRUE; d.StencilReadMask = 0xFF; d.StencilWriteMask = 0xFF;
        d.FrontFace.StencilFailOp = d.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        d.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE; d.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        d.BackFace = d.FrontFace;
        if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &d, &ds_fill))) { ds_fill = NULL; return; }
    }
    if (!bs_amax) {
        D3D11_BLEND_DESC bd;
        memset(&bd, 0, sizeof bd);
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE; bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_MAX;
        bd.RenderTarget[0].SrcBlendAlpha = bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALPHA;
        if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bd, &bs_amax))) { bs_amax = NULL; return; }
    }
    if (!g_cur_rt->srv) return;
    /* the picture's alpha as it stands (MSAA: from its samples) */
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    if (g_cur_rt->mtex)
        ID3D11DeviceContext_ResolveSubresource(g_ctx, (ID3D11Resource *)g_cur_rt->tex, 0, (ID3D11Resource *)g_cur_rt->mtex, 0, DXGI_FORMAT_B8G8R8A8_UNORM);
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)g_shm_w; vp.Height = (float)g_shm_h; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(g_ctx, rs);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_quad, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, none);
    /* 1: the mask -- 1 where the stencil passes the darkening's own test */
    rt = n > 1 ? g_shm_mrtv : g_shm_rtv[0];
    ID3D11DeviceContext_ClearRenderTargetView(g_ctx, rt, black);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &rt, g_cur_ds->dsv);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, ds_mask, mask_ref);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 2, 1, &g_cur_rt->srv);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_sh_one, NULL, 0);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 2, 1, none);
    if (n > 1) {
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
        ID3D11DeviceContext_ResolveSubresource(g_ctx, (ID3D11Resource *)g_shm_tex[0], 0, (ID3D11Resource *)g_shm_mtex, 0, DXGI_FORMAT_R8_UNORM);
    }
    /* 2: (1.9.3) the mask at 1/dd of the size (each pixel the largest of
     * its dd x dd), closed there -- dilated (1 -> 2 -> 1), eroded (1 -> 2
     * -> 1): at a high internal resolution the closing at full size read
     * dozens of neighbours for millions of pixels, four times a frame, and
     * held the frame rate down */
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
    vp.Width = (float)((g_shm_w + dd - 1) / dd); vp.Height = (float)((g_shm_h + dd - 1) / dd);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    cb[0] = (float)radius; cb[1] = 0; cb[2] = (float)dd;
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, cb, 0, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_shm_rtv[1], NULL);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &g_shm_srv[0]);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_sh_down, NULL, 0);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, none);
    for (i = 0; i < 4; i++) {
        static const int src[4] = { 1, 2, 1, 2 }, dst[4] = { 2, 1, 2, 1 };
        cb[1] = (float)(i & 1);
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, cb, 0, 0);
        ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_shm_rtv[dst[i]], NULL);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &g_shm_srv[src[i]]);
        ID3D11DeviceContext_PSSetShader(g_ctx, i < 2 ? g_ps_sh_dil : g_ps_sh_ero, NULL, 0);
        ID3D11DeviceContext_Draw(g_ctx, 3, 0);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, none);
    }
    vp.Width = (float)g_shm_w; vp.Height = (float)g_shm_h;
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    /* 3: where the closed mask has the shadow: its strength into the picture's
     * alpha (the larger of the two), and the stencil set so the darkening
     * passes (a value its test passes: the reference with its lowest
     * compared bit flipped) */
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_cur_rt->rtv, g_cur_ds->dsv);
    {
        ID3D11ShaderResourceView *two[2] = { g_shm_srv[0], g_shm_srv[1] };
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, two);
    }
    {
        UINT8 m = (UINT8)s_3d.st_mask, low = (UINT8)(m & (UINT8)(0u - m));
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, ds_fill, (UINT8)(mask_ref ^ (low ? low : 1)));
    }
    ID3D11DeviceContext_OMSetBlendState(g_ctx, bs_amax, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_sh_fill, NULL, 0);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, none);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    gsurf_mark_written(g_cur_rt);
    gsurf_mark_written(g_cur_ds);
    g_cur_ds->stencil_value = GSURF_STENCIL_VARYING;
    if (gpu_render_trace()) g_render_repairs++;
    /* the game's draw goes on as it was bound */
    {
        D3D11_RECT sc = g_sh.sc;
        int sc_ok = g_sh.sc_ok;
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_cur_rt->rtv, g_cur_ds->dsv);
        vp.Width = (float)g_cur_rt->pw; vp.Height = (float)g_cur_rt->ph;
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
        gpu_sh_reset();
        g_sh.tg = 1; g_sh.rtv = g_cur_rt->rtv; g_sh.dsv = g_cur_ds->dsv;
        g_sh.vw = vp.Width; g_sh.vh = vp.Height;
        if (sc_ok) { ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, &sc); g_sh.sc = sc; g_sh.sc_ok = 1; }
    }
}
/* Before each draw: 1 = leave this draw out (shadows off) */
static int shadow_hook(void)
{
    static int q = -1; static unsigned rev = ~0u; static int rbase = -1;
    int vol, dark;
    if (rev != xbox_gfx_rev) {
        const char *e = getenv("RECOMP_SHADOW_R");   /* testing: the radius (0: as the game draws them) */
        rev = xbox_gfx_rev;
        q = 3;   /* (High: gaps up to 4 pixels wide at 640x480 closed) */
        rbase = e ? atoi(e) : -1;
    }
    if (!s_3d.stencil_test) { g_sh_skipping = 0; return 0; }
    vol = s_3d.color_mask == 0x01000000u && (is_sop_count(s_3d.st_zpass) || is_sop_count(s_3d.st_zfail));
    if (vol) {
        g_sh_pending = 1;
        g_sh_skipping = 0;
        g_sh_color_id = g_cur_rt ? g_cur_rt->allocation_id : 0;
        g_sh_zeta_id = g_cur_ds ? g_cur_ds->allocation_id : 0;
        g_sh_frame = g_rgb_epoch;
        return q == 0;
    }
    dark = s_3d.st_func == 0x205 /* NOTEQUAL */ && (g_sh_pending || g_sh_skipping) &&
           (!shadow_repair_scope_enabled() || shadow_pass_matches());
    if (!dark) { g_sh_skipping = 0; return 0; }
    if (q == 0) { g_sh_pending = 0; g_sh_skipping = 1; return 1; }
    if (g_sh_pending) {
        int r = rbase >= 0 ? rbase : q >= 4 ? 3 : q == 3 ? 2 : q == 2 ? 1 : 0;
        g_sh_pending = 0;
        if (r > 0) {
            float k = g_rsy > g_rsx ? g_rsy : g_rsx;
            /* (the closing at about two base pixels' worth of the internal
             * resolution per mask pixel) */
            UINT dd = k >= 4.0f ? (UINT)(k / 2.0f) : 1;
            int rr = (int)(r * k / (float)dd + 0.99f);
            if (rr > 24) rr = 24;
            {
                LARGE_INTEGER q0, q1;
                if (gpu_diag_timers()) QueryPerformanceCounter(&q0);
                shadow_repair(rr, dd);
                if (gpu_diag_timers()) { QueryPerformanceCounter(&q1); g_slow_sh_t += q1.QuadPart - q0.QuadPart; g_slow_sh_n++; }
            }
            {   /* testing: TT_SHLOG -- the repairs made, once a second */
                static int lg = -1; static unsigned nrep; static DWORD t0;
                if (lg < 0) lg = getenv("TT_SHLOG") != NULL;
                if (lg) { nrep++; if (GetTickCount() - t0 > 1000) { fprintf(stderr, "  [SHADOW] %u repairs (radius %d at 1/%u)\n", nrep, rr, dd); nrep = 0; t0 = GetTickCount(); } }
            }
        }
    }
    return 0;
}
/* Rebind after a texture sync or depth resolve temporarily used the
 * immediate context for its own draw. */
static void gpu_apply_draw_targets(void)
{
    D3D11_VIEWPORT vp;
    D3D11_RECT sc;
    if (!g_sh.tg || g_sh.rtv != g_cur_rt->rtv || g_sh.dsv != (g_cur_ds ? g_cur_ds->dsv : NULL)) {
        g_sh.rtv = g_cur_rt->rtv; g_sh.dsv = g_cur_ds ? g_cur_ds->dsv : NULL; g_sh.tg = 1;
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, g_sh.rtv ? 1 : 0,
                                             g_sh.rtv ? &g_cur_rt->rtv : NULL, g_sh.dsv);
        g_sh.tex_ok = 0;   /* D3D unbinds any texture that is now a target */
    }
    if (g_sh.vw != (float)g_cur_rt->pw || g_sh.vh != (float)g_cur_rt->ph) {
        vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (float)g_cur_rt->pw; vp.Height = (float)g_cur_rt->ph;
        vp.MinDepth = 0; vp.MaxDepth = 1;
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
        g_sh.vw = vp.Width; g_sh.vh = vp.Height;
    }
    sc.left = (LONG)SX(g_cur_rt, s_gpu.clip_x); sc.top = (LONG)SY(g_cur_rt, s_gpu.clip_y);
    sc.right = (LONG)SX(g_cur_rt, s_gpu.clip_x + s_gpu.clip_w); sc.bottom = (LONG)SY(g_cur_rt, s_gpu.clip_y + s_gpu.clip_h);
    {   /* (0.5.5 A1) RECOMP_FIX_WINDOW_CLIP: the NV2A window rectangles too
         * (nv2a_window_clip, in surface pixels like the surface clip) */
        int wx0, wy0, wx1, wy1;
        if (nv2a_window_clip(&wx0, &wy0, &wx1, &wy1)) {
            LONG l = (LONG)SX(g_cur_rt, wx0), t = (LONG)SY(g_cur_rt, wy0);
            LONG r = (LONG)SX(g_cur_rt, wx1), b = (LONG)SY(g_cur_rt, wy1);
            if (sc.left < l) sc.left = l;
            if (sc.top < t) sc.top = t;
            if (sc.right > r) sc.right = r;
            if (sc.bottom > b) sc.bottom = b;
            if (sc.right < sc.left) sc.right = sc.left;
            if (sc.bottom < sc.top) sc.bottom = sc.top;
        }
    }
    if (!g_sh.sc_ok || memcmp(&g_sh.sc, &sc, sizeof sc)) {
        ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, &sc);
        g_sh.sc = sc; g_sh.sc_ok = 1;
    }
    {
        float c[4];
        /* Window z goes to D3D depth as z / zmax, and the D3D rasteriser
         * clips 0 <= z <= w exactly where the NV2A clips at SET_CLIP_MIN/MAX
         * (the title sets 0 and the depth format's maximum). */
        float zmax = gpu_depth_scale();
        if (gpu_cached_option(7) && g_cur_ds && g_cur_rt->w <= 256) {
            static unsigned n;
            if (n++ < 8) fprintf(stderr, "  [DEPTHRT] %08X %ux%u fmt %X ctl0 %X clipmax %.9g zmax %.9g vpz %.9g\n",
                g_cur_ds->base, g_cur_ds->w, g_cur_ds->h, s_gpu.format, s_ffr[0x290 / 4], s_clip_max, zmax, s_3d.c[58][2]);
        }
        /* (Claude completo-9, 2026-12-12, issue #14) c[3] = 16 makes the
         * vertex shaders truncate window x/y to 1/16 pixel, as the NV2A
         * rasteriser does. The Xbox D3D viewport offset 0.53125 then lands
         * on 0.5, so a full-target quad (0.53125..W+0.53125) covers row and
         * column 0. Unsnapped, D3D11 leaves them unpainted: the Jin'ha
         * water ripple maps kept a stale edge that showed as lines across
         * the water. RECOMP_FIX_SUBPIXEL_SNAP=0 restores the old mapping. */
        static int snap = -1;
        if (snap < 0) snap = xbox_RecompFix("SUBPIXEL_SNAP");
        c[0] = 2.0f / (float)g_cur_rt->w; c[1] = 2.0f / (float)g_cur_rt->h; c[2] = 1.0f / zmax; c[3] = snap ? 16.0f : 0.0f;
        if (!g_sh.cbvs_ok || memcmp(g_sh.cbvs, c, sizeof c)) {
            ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_vs, 0, NULL, c, 0, 0);
            memcpy(g_sh.cbvs, c, sizeof c); g_sh.cbvs_ok = 1;
        }
    }
}

/* (Claude completo-6, RECOMP_FIX_ZONLY_CLEAR) Set by gpu_clear around its
 * bind when the clear touches no colour channel. */
static int s_bind_zonly_clear;

static int gpu_bind_targets(int need_depth)
{
    static int zeta_only = -1;
    static GSurf depth_only_view;
    uint32_t base = dma_resolve(s_gpu.color_offset);
    uint32_t bpp = surface_bpp();
    uint32_t w, h;
    /* A null color offset is valid in a depth-only pass. Its scissor and
     * zeta belong to the shadow map. The color pitch may still belong to
     * the back buffer and is irrelevant to its size. */
    int depth_only = !s_gpu.color_offset && need_depth && s_zeta_offset &&
                     (!s_3d.color_mask || s_bind_zonly_clear);
    if ((!s_gpu.color_offset && !depth_only) || !s_gpu.clip_w || !s_gpu.clip_h) return 0;
    if (zeta_only < 0) zeta_only = xbox_RecompFix("ZETA_ONLY_TARGET");
    if (zeta_only && depth_only) {
        g_cur_ds = gsurf_get(dma_resolve(s_zeta_offset), s_gpu.clip_x + s_gpu.clip_w,
                             s_gpu.clip_y + s_gpu.clip_h, 1, 1);
        if (!g_cur_ds) return 0;
        g_cur_ds->wr = ++g_wr_clock;
        depth_only_view.w = g_cur_ds->w;
        depth_only_view.h = g_cur_ds->h;
        depth_only_view.pw = g_cur_ds->pw;
        depth_only_view.ph = g_cur_ds->ph;
        depth_only_view.ms_samples = g_cur_ds->ms_samples;
        g_cur_rt = &depth_only_view;
        gpu_apply_draw_targets();
        return 1;
    }
    w = (bpp && (s_gpu.pitch & 0xFFFF) / (bpp ? bpp : 4) >= s_gpu.clip_x + s_gpu.clip_w)
        ? (s_gpu.pitch & 0xFFFF) / bpp : s_gpu.clip_x + s_gpu.clip_w;
    if (((s_gpu.format >> 8) & 0xF) == 2) w = s_gpu.clip_x + s_gpu.clip_w;   /* swizzled: no pitch */
    h = s_gpu.clip_y + s_gpu.clip_h;
    g_cur_rt = gsurf_get(base, w, h, 0, 1);
    if (!g_cur_rt) return 0;
    g_cur_rt->wr = ++g_wr_clock;
    gsurf_sync_from_mem(g_cur_rt);
    g_cur_ds = NULL;
    if (need_depth) {
        /* No zeta offset seen yet (a replayed capture starts mid-stream):
         * a private zeta for this colour target. */
        uint32_t zb = s_zeta_offset ? dma_resolve(s_zeta_offset) : (base | 1u);
        g_cur_ds = gsurf_get(zb, g_cur_rt->w, g_cur_rt->h, 1, 1);
        if (g_cur_ds) g_cur_ds->wr = ++g_wr_clock;
    }
    if (g_cur_ds && (g_cur_rt->mtex || g_cur_ds->mtex)
        && g_cur_rt->ms_samples != g_cur_ds->ms_samples) {
        gsurf_ms_drop(g_cur_rt);
        gsurf_ms_drop(g_cur_ds);
    }
    if (g_cur_rt->mtex) gsurf_push(g_cur_rt);
    gpu_apply_draw_targets();
    return 1;
}

/* D3D11 nulls a shader view overlapping an output view. Capture a copy
 * before the draw so feedback uses the previous contents of that surface.
 * A multisampled surface already has a separate resolved resource. */
static ID3D11ShaderResourceView *gpu_feedback_view(const GSurf *s)
{
    typedef struct {
        ID3D11Texture2D *tex;
        ID3D11ShaderResourceView *srv;
        UINT w, h;
    } GFeedback;
    static GFeedback copies[2];
    GFeedback *copy = &copies[s->is_depth != 0];
    if (!s->tex || !s->srv || s->mtex) return s->srv;
    if (!copy->srv || copy->w != s->pw || copy->h != s->ph) {
        ID3D11Texture2D *tex;
        ID3D11ShaderResourceView *srv;
        D3D11_TEXTURE2D_DESC td;
        D3D11_SHADER_RESOURCE_VIEW_DESC sd;
        ID3D11Texture2D_GetDesc(s->tex, &td);
        ID3D11ShaderResourceView_GetDesc(s->srv, &sd);
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &tex))) return NULL;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)tex, &sd, &srv))) {
            ID3D11Texture2D_Release(tex);
            return NULL;
        }
        if (copy->srv) ID3D11ShaderResourceView_Release(copy->srv);
        if (copy->tex) ID3D11Texture2D_Release(copy->tex);
        *copy = (GFeedback){ tex, srv, s->pw, s->ph };
    }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)copy->tex, (ID3D11Resource *)s->tex);
    return copy->srv;
}

/* A surface the GPU did not draw but the CPU did (a movie frame written into
 * guest memory, a loading screen) is re-adopted from memory. */
static GSurf *gpu_surface_for_texture(const Texture *t, int *is_depth)
{
    /* An old BGRA/depth view at this address is not a BC texture. Guest
     * memory can be reused for a block-compressed allocation. */
    if (d3d8_format_dxt_block_bytes(t->color)) return NULL;
    uint32_t off = t->offset, tw = t->width, th = t->height;
    /* One piece of memory can be both: the shadow pass draws a 256x256
     * colour target, then uses the same memory as the zeta of the next pass
     * and samples it as a texture -- reading the depth it just wrote (as
     * A8R8G8B8: the shadow's silhouette). The one drawn into last is what
     * memory holds. */
    GSurf *s = NULL;
    /* Which was last WRITTEN, not last bound: a pass that binds this memory
     * as its zeta with depth writes off (or as a colour target it then only
     * clears the depth of) leaves what the memory holds alone. Choosing by
     * binding sampled the wrong one of the two: the character shadows came
     * out as broken wedges and stripes much of the time. */
    static int old = -1;
    static int typed_depth = -1;
    if (old < 0) old = getenv("RECOMP_SURF_OLDWR") ? 1 : 0;
    if (typed_depth < 0) typed_depth = xbox_RecompFix("SHADOW_DEPTH_VIEW");
    int depth_format = typed_depth && !old && nvdepth_format(t->color);
    uint64_t slots = *gsurf_bucket(off);
    while (slots) {
        GSurf *c = gsurf_next(&slots);
        if (c->base == off) {
            /* the main depth buffer (640x480) and the shadow pass's zeta
             * (256x256) share one address: a texture of the one's size reads
             * that one, whichever was written last */
            int cm = tw && c->w == tw && c->h == th, sm = s && tw && s->w == tw && s->h == th;
            int cz = depth_format && cm && c->is_depth, sz = depth_format && sm && s->is_depth;
            if (!s) s = c;
            else if (cz != sz) { if (cz) s = c; }
            else if (old ? c->wr > s->wr : (cm != sm ? cm : (c->rw > s->rw || (c->rw == s->rw && c->wr > s->wr)))) s = c;
        }
    }
    if (!s) return NULL;
    if (gpu_cached_option(8)) {   /* testing: where the old choice (by binding) differs */
        GSurf *o = NULL;
        slots = *gsurf_bucket(off);
        while (slots) {
            GSurf *c = gsurf_next(&slots);
            if (c->base == off && (!o || c->wr > o->wr)) o = c;
        }
        if (o != s) {
            static uint32_t bases[16], cnt[16]; int q;
            for (q = 0; q < 16 && bases[q] && bases[q] != off; q++) {}
            if (q < 16 && !bases[q]) bases[q] = off;
            if (q < 16 && (cnt[q]++ % 500) == 0) fprintf(stderr, "  [SURF2] %08X: sampled %s %ux%u (written %llu), by binding it was %s %ux%u (written %llu)\n", off,
                                   s->is_depth ? "zeta" : "colour", s->w, s->h, (unsigned long long)s->rw,
                                   o->is_depth ? "zeta" : "colour", o->w, o->h, (unsigned long long)o->rw);
        }
    }
    *is_depth = (int)s->is_depth;
    return s;
}

/* The combiner program of the batch, for the specialized pixel shaders
 * (nv2a_d3d11_ps.inc): every integer that decides the shader's code. */
typedef struct {
    int st[8][20];                    /* cin ain f1 f2 f3 per stage (first misc[0]) */
    int fin0[4], fin1[4], misc[4];
    int fogmode, fogen;
    int smode[4], sflags[4], depth_format[4];
    int at_en, at_func, at_s0;
    int sdot[4], sinp[4];
    int flat, flat_pad[3];   /* (0.5.5 A2) RECOMP_FIX_FLAT_SHADE: colours not interpolated */
} PsKey;
static PsKey g_pskey;
/* (g_ps_bound: now g_sh.ps) */

static int g_stg_feedback;
static int g_stg_dyn;   /* (1.9.5) the last binding sampled a drawn surface or a pack picture */
static int g_stg_native;
static unsigned g_stg_native_frame;
static int g_stg_lin;   /* (1.9.5) ... or a texture checked again at every pushbuffer run (linear) */

/* (Claude completo-9) RECOMP_FIX_VOLUME_TEX: volume textures. FORMAT bits 4-7
 * are the dimensionality and bits 28-31 log2 of the depth. Obi-Wan binds a
 * 16x16x16 X8R8G8B8 volume (format 4441073A) on stage 2 or 3 in
 * TEXTURE_3D_PROJECTIVE for its dynamic lights (the saber, blaster bolts,
 * fires): the world's combiner adds it over the lightmap, R12 = t2 + (1 - t2) * R12.
 * Everything here sampled it as a 16x16 2D texture at t.xy / t.w -- the first
 * 256 texels of a 3D Z-order layout decoded as a 2D one, a scrambled mix of
 * slices -- so the light spots came out as blotches and floods of colour.
 * This uploads it as a Texture3D (the NV2A volume swizzle: x, y and z take the
 * address bits in turn, as xemu's generate_swizzle_masks) and the specialized
 * pixel shader samples it at t.xyz / t.w (sflags 16). ps_main, until that
 * shader is ready, keeps the old 2D view (hwps_lookup puts it back).
 * A8R8G8B8 / X8R8G8B8 only; any other volume keeps the old path, with a line in
 * the log. The W axis clamps (the sampler has no third address mode here).
 * RECOMP_FIX_VOLUME_TEX=0: the old 2D sampling. */
typedef struct {
    uint32_t off, fmt, hash, frame, w, h, d;
    ID3D11Texture3D *tex;
    ID3D11ShaderResourceView *srv;
    uint64_t used;
} GVol;
#define GVOL_MAX 16
static GVol g_vol[GVOL_MAX];
static uint64_t g_vol_clock;
static ID3D11ShaderResourceView *g_vol_fb[4];   /* each volume stage's old 2D view, for ps_main */
static int g_vol_on = -1;
static uint32_t gvol_swz(uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h, uint32_t d)
{
    uint32_t bit = 1, pos = 0;
    while (w > 1 || h > 1 || d > 1) {
        if (w > 1) { if (x & 1) pos |= bit; x >>= 1; bit <<= 1; w >>= 1; }
        if (h > 1) { if (y & 1) pos |= bit; y >>= 1; bit <<= 1; h >>= 1; }
        if (d > 1) { if (z & 1) pos |= bit; z >>= 1; bit <<= 1; d >>= 1; }
    }
    return pos;
}
static ID3D11ShaderResourceView *gvol_get(const Texture *t, uint32_t fmt)
{
    uint32_t c = (fmt >> 8) & 0xFF;
    uint32_t w = 1u << ((fmt >> 20) & 15), h = 1u << ((fmt >> 24) & 15), d = 1u << ((fmt >> 28) & 15);
    uint32_t n, hsh = 2166136261u, i, x, y, z;
    const uint8_t *m;
    const uint32_t *src;
    uint32_t *buf;
    GVol *e = NULL, *victim = NULL;
    if (c != 0x06 && c != 0x07) {
        static uint32_t seen[8]; static int ns; int q;
        for (q = 0; q < ns && seen[q] != fmt; q++) {}
        if (q == ns && ns < 8) { seen[ns++] = fmt; fprintf(stderr, "  [VOLTEX] volume format %08X (colour %02X) not handled: 2D sampling as before\n", fmt, c); }
        return NULL;
    }
    if (w > 256 || h > 256 || d > 256 || (uint64_t)w * h * d > (1u << 20)) return NULL;
    n = w * h * d;
    if (!t->offset || !tt_guest_span_valid(t->offset, (size_t)n * 4)) return NULL;
    for (i = 0; i < GVOL_MAX; i++) {
        GVol *g = &g_vol[i];
        if (g->tex && g->off == t->offset && g->fmt == fmt) { e = g; break; }
        if (!victim || (!g->tex && victim->tex) || (g->tex && victim->tex && g->used < victim->used)) victim = g;
    }
    if (e && s_texc_frame && e->frame == s_texc_frame) { e->used = ++g_vol_clock; return e->srv; }
    m = (const uint8_t *)xbox_GetMemoryOffset() + t->offset;
    src = (const uint32_t *)m;
    for (i = 0; i < n; i++) hsh = (hsh ^ src[i]) * 16777619u;
    if (e && e->hash == hsh) { e->frame = s_texc_frame; e->used = ++g_vol_clock; return e->srv; }
    buf = (uint32_t *)malloc((size_t)n * 4);
    if (!buf) return NULL;
    for (z = 0; z < d; z++)
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                uint32_t v = src[gvol_swz(x, y, z, w, h, d)];
                buf[(z * h + y) * w + x] = c == 0x07 ? (v | 0xFF000000u) : v;
            }
    if (e) ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)e->tex, 0, NULL, buf, w * 4, w * h * 4);
    else {
        D3D11_TEXTURE3D_DESC td;
        D3D11_SUBRESOURCE_DATA sd;
        e = victim;
        if (e->srv) ID3D11ShaderResourceView_Release(e->srv);
        if (e->tex) ID3D11Texture3D_Release(e->tex);
        memset(e, 0, sizeof *e);
        memset(&td, 0, sizeof td);
        td.Width = w; td.Height = h; td.Depth = d; td.MipLevels = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sd.pSysMem = buf; sd.SysMemPitch = w * 4; sd.SysMemSlicePitch = w * h * 4;
        if (FAILED(ID3D11Device_CreateTexture3D(g_dev, &td, &sd, &e->tex))
            || FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)e->tex, NULL, &e->srv))) {
            static int said;
            if (!said++) fprintf(stderr, "  [VOLTEX] the graphics card took no 3D texture: 2D sampling as before\n");
            if (e->tex) ID3D11Texture3D_Release(e->tex);
            memset(e, 0, sizeof *e);
            free(buf);
            return NULL;
        }
        e->off = t->offset; e->fmt = fmt; e->w = w; e->h = h; e->d = d;
        {
            static int told;
            if (told++ < 4) fprintf(stderr, "  [VOLTEX] volume %ux%ux%u fmt %08X at %08X as a 3D texture\n", w, h, d, fmt, t->offset);
        }
    }
    free(buf);
    e->hash = hsh; e->frame = s_texc_frame; e->used = ++g_vol_clock;
    return e->srv;
}

/* (Claude completo-9) RECOMP_FIX_CUBE_REFLECT: cube maps. FORMAT bit 2 marks a
 * cube map: six square faces (+X -X +Y -Y +Z -Z, the D3D order), each its whole
 * mip chain, each face's start aligned to 128 bytes. Obi-Wan's water binds a
 * 128x128 DXT1 cube (format 07780C2E) on stage 3 in DOT_REFLECT_SPECULAR (mode
 * 12): stages 1 and 2 are DOTPRODUCT, the three dots are the normal N in eye
 * space, E is (t1.w, t2.w, t3.w), and the texel is the cube read along the
 * reflection 2N(N.E)/(N.N) - E. Everything here read the first face as a 2D
 * texture at t3.xy -- the reflection a smear of one face that slid with the
 * camera. This uploads the six faces as a TextureCube (DXT1/3/5 as they are,
 * A8R8G8B8 / X8R8G8B8 unswizzled) and the specialized pixel shader samples it
 * (sflags 8192). ps_main, until that shader is ready, keeps the old 2D view
 * (hwps_lookup puts it back). Any other cube format keeps the old path, with a
 * line in the log. RECOMP_FIX_CUBE_REFLECT=0: the old 2D sampling. */
typedef struct {
    uint32_t off, fmt, frame;
    uint64_t hash, used;
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
} GCube;
#define GCUBE_MAX 16
static GCube g_cube[GCUBE_MAX];
static uint64_t g_cube_clock;
static ID3D11ShaderResourceView *g_cube_fb[4];   /* each cube stage's old 2D view, for ps_main */
static int g_cube_on = -1;
static ID3D11ShaderResourceView *gcube_get(const Texture *t, uint32_t fmt)
{
    uint32_t c = (fmt >> 8) & 0xFF;
    uint32_t w = 1u << ((fmt >> 20) & 15), h = 1u << ((fmt >> 24) & 15);
    uint32_t levels = (fmt >> 16) & 15, maxl = 1, face = 0, total, l, f, x, y;
    uint32_t loff[12], lpitch[12], lbytes[12];
    UINT block = 0;
    DXGI_FORMAT dx = DXGI_FORMAT_UNKNOWN;
    D3D11_SUBRESOURCE_DATA sd[6 * 12];
    const uint8_t *m, *data;
    uint8_t *buf = NULL;
    uint64_t hsh;
    GCube *e = NULL, *victim = NULL;
    int i;
    if (c == 0x0C) { dx = DXGI_FORMAT_BC1_UNORM; block = 8; }
    else if (c == 0x0E) { dx = DXGI_FORMAT_BC2_UNORM; block = 16; }
    else if (c == 0x0F) { dx = DXGI_FORMAT_BC3_UNORM; block = 16; }
    else if (c == 0x06 || c == 0x07) dx = DXGI_FORMAT_B8G8R8A8_UNORM;
    if (dx == DXGI_FORMAT_UNKNOWN || w != h || w > 2048 || (block && w < 4)) {
        static uint32_t seen[8]; static int ns; int q;
        for (q = 0; q < ns && seen[q] != fmt; q++) {}
        if (q == ns && ns < 8) { seen[ns++] = fmt; fprintf(stderr, "  [CUBETEX] cube format %08X (colour %02X, %ux%u) not handled: 2D sampling as before\n", fmt, c, w, h); }
        return NULL;
    }
    while ((1u << maxl) <= w) maxl++;
    if (!levels) levels = 1;
    if (levels > maxl) levels = maxl;
    if (levels > 12) levels = 12;
    for (l = 0; l < levels; l++) {
        uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1;
        if (block) { lpitch[l] = ((lw + 3) / 4) * block; lbytes[l] = lpitch[l] * ((lh + 3) / 4); }
        else { lpitch[l] = lw * 4; lbytes[l] = lw * lh * 4; }
        loff[l] = face; face += lbytes[l];
    }
    face = (face + 127u) & ~127u;
    total = face * 6;
    if (!t->offset || !tt_guest_span_valid(t->offset, total)) return NULL;
    for (i = 0; i < GCUBE_MAX; i++) {
        GCube *g = &g_cube[i];
        if (g->tex && g->off == t->offset && g->fmt == fmt) { e = g; break; }
        if (!victim || (!g->tex && victim->tex) || (g->tex && victim->tex && g->used < victim->used)) victim = g;
    }
    if (e && s_texc_frame && e->frame == s_texc_frame) { e->used = ++g_cube_clock; return e->srv; }
    m = (const uint8_t *)xbox_GetMemoryOffset() + t->offset;
    hsh = gpu_bc_hash(m, total);
    if (e && e->hash == hsh) { e->frame = s_texc_frame; e->used = ++g_cube_clock; return e->srv; }
    data = m;
    if (!block) {   /* each face level is a swizzled 2D picture: unswizzle it */
        buf = (uint8_t *)malloc(total);
        if (!buf) return NULL;
        for (f = 0; f < 6; f++)
            for (l = 0; l < levels; l++) {
                uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1;
                const uint32_t *s = (const uint32_t *)(m + f * face + loff[l]);
                uint32_t *d = (uint32_t *)(buf + f * face + loff[l]);
                for (y = 0; y < lh; y++)
                    for (x = 0; x < lw; x++) {
                        uint32_t v = s[gvol_swz(x, y, 0, lw, lh, 1)];
                        d[y * lw + x] = c == 0x07 ? (v | 0xFF000000u) : v;
                    }
            }
        data = buf;
    }
    for (f = 0; f < 6; f++)
        for (l = 0; l < levels; l++) {
            sd[f * levels + l].pSysMem = data + f * face + loff[l];
            sd[f * levels + l].SysMemPitch = lpitch[l];
            sd[f * levels + l].SysMemSlicePitch = lbytes[l];
        }
    if (e) {
        for (f = 0; f < 6 * levels; f++)
            ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)e->tex, f, NULL,
                                                  sd[f].pSysMem, sd[f].SysMemPitch, sd[f].SysMemSlicePitch);
    } else {
        D3D11_TEXTURE2D_DESC td;
        D3D11_SHADER_RESOURCE_VIEW_DESC vd;
        e = victim;
        if (e->srv) ID3D11ShaderResourceView_Release(e->srv);
        if (e->tex) ID3D11Texture2D_Release(e->tex);
        memset(e, 0, sizeof *e);
        memset(&td, 0, sizeof td);
        td.Width = w; td.Height = h; td.MipLevels = levels; td.ArraySize = 6;
        td.Format = dx; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
        memset(&vd, 0, sizeof vd);
        vd.Format = dx; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
        vd.TextureCube.MostDetailedMip = 0; vd.TextureCube.MipLevels = levels;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, sd, &e->tex))
            || FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)e->tex, &vd, &e->srv))) {
            static int said;
            if (!said++) fprintf(stderr, "  [CUBETEX] the graphics card took no cube texture: 2D sampling as before\n");
            if (e->tex) ID3D11Texture2D_Release(e->tex);
            memset(e, 0, sizeof *e);
            free(buf);
            return NULL;
        }
        e->off = t->offset; e->fmt = fmt;
        {
            static int told;
            if (told++ < 4) fprintf(stderr, "  [CUBETEX] cube %ux%u, %u levels, fmt %08X at %08X (face %u bytes) as a cube texture\n",
                                    w, h, levels, fmt, t->offset, face);
        }
    }
    free(buf);
    e->hash = hsh; e->frame = s_texc_frame; e->used = ++g_cube_clock;
    return e->srv;
}

static void gpu_bind_stages(void)
{
    struct {
        int cin[4], ain[4], f1[4], f2[4], f3[4]; float c0[4], c1[4];
    } st[8];
    struct {
        int fin0[4], fin1[4], misc[4];
        float ff0[4], ff1[4], fogc[4], fogp[4];
        int smode[4], sflags[4];
        float sscale[4][4];
        int atest[4];
        int sdot[4];      /* per stage: dot-product normal mapping (SET_DOT_RGBMAPPING) */
        int sinp[4];      /* per stage: which earlier stage supplies the normal */
        float reflect_eye[4];
        float bumpm[4][4];   /* (0.5.5 A3) BUMPENVMAP matrix m00 m01 m10 m11 per stage */
        float bumps[4], bumpo[4];   /* its luminance scale and offset */
    } tail;
    char cb[sizeof st + sizeof tail];
    _Static_assert(sizeof st + sizeof tail == sizeof g_sh.cbps, "PS cbuffer shadow size (0.5.5 A3)");
    ID3D11ShaderResourceView *srv[4] = { 0 };
    ID3D11SamplerState *smp[4] = { 0 };
    ID3D11ShaderResourceView *feedback[2] = { 0 };   /* this draw's feedback copies (FEEDBACK_REUSE) */
    int k, i;
    /* (Codex completo-9, 2026-11-29) Modes 11 and 18 used 2D sampling.
     * Mode 11 looks ahead to stage 3, whose input must already be available. */
    static int s_fix_cube_reflect2 = -1;
    int dot_stage1 = s_stage[1].mode == 17;
    int reflect_input2 = (s_other_in >> 16) & 0xF;
    int reflect_input3 = (s_other_in >> 20) & 0xF;
    int diffuse_dots = s_stage[2].mode == 11 && reflect_input3 < 2;
    int diffuse_cube = dot_stage1 && reflect_input2 < 2 && diffuse_dots
                       && s_stage[2].enabled && (s_tex_reg[0x21] & 4);
    int const_cube = dot_stage1 && reflect_input2 < 2 && reflect_input3 < 3
                     && (s_stage[2].mode == 17 || diffuse_dots)
                     && s_stage[3].mode == 18 && s_stage[3].enabled && (s_tex_reg[0x31] & 4);

    if (diffuse_cube || const_cube) {
        if (s_fix_cube_reflect2 < 0) s_fix_cube_reflect2 = xbox_RecompFix("CUBE_REFLECT2");
        if (!s_fix_cube_reflect2) diffuse_cube = const_cube = 0;
    }

    memset(st, 0, sizeof st);
    memset(&tail, 0, sizeof tail);
    for (i = 0; i < s_cp.n; i++) {
        const CStage *S = &s_cp.st[i];
        for (k = 0; k < 4; k++) {
            st[i].cin[k] = S->c[k].reg | (S->c[k].alpha << 4) | (S->c[k].map << 8);
            st[i].ain[k] = S->a[k].reg | (S->a[k].alpha << 4) | (S->a[k].map << 8);
        }
        st[i].f1[1] = (S->abdot << 1) | S->cddot | (S->mux << 2) | (S->amux << 3);
        st[i].f1[2] = S->op; st[i].f1[3] = S->aop;
        st[i].f2[0] = S->dab; st[i].f2[1] = S->dcd; st[i].f2[2] = S->dsum;
        st[i].f3[0] = S->aab; st[i].f3[1] = S->acd; st[i].f3[2] = S->asum;
        st[i].f3[3] = (S->ab_b2a << 1) | S->cd_b2a;
        memcpy(st[i].c0, s_cf0[i], 16); memcpy(st[i].c1, s_cf1[i], 16);
    }
#define PACK(c) ((c).reg | ((c).alpha << 4) | ((c).map << 8))
    tail.fin0[0] = PACK(s_cp.fA); tail.fin0[1] = PACK(s_cp.fB); tail.fin0[2] = PACK(s_cp.fC); tail.fin0[3] = PACK(s_cp.fD);
    tail.fin1[0] = PACK(s_cp.fE); tail.fin1[1] = PACK(s_cp.fF); tail.fin1[2] = PACK(s_cp.fG); tail.fin1[3] = s_cp.has_final;
#undef PACK
    tail.misc[0] = s_cp.n; tail.misc[1] = s_cp.muxmsb; tail.misc[2] = s_cp.clamp_sum; tail.misc[3] = s_3d.comb_seen;
    memcpy(tail.ff0, s_ff0, 16); memcpy(tail.ff1, s_ff1, 16);
    memcpy(tail.fogc, s_fogc, 16);
    tail.fogp[0] = s_3d.fog_params[0]; tail.fogp[1] = s_3d.fog_params[1];
    tail.fogp[2] = (float)s_3d.fog_mode; tail.fogp[3] = s_3d.fog_enable ? 1.0f : 0.0f;
    {   /* (Claude, 0.5.5 report A6, 2026-12-13) RECOMP_FIX_FOG_INF_GENERIC: fogp.w = 2
         * tells the generic ps_main to treat an infinite fog distance as the
         * specialised PS does (#343): 0 for 0x801-0x803, 1 for the others. */
        static int finf = -1;
        if (finf < 0) finf = xbox_RecompFix("FOG_INF_GENERIC");
        if (finf && s_3d.fog_enable) tail.fogp[3] = 2.0f;
    }
    tail.atest[0] = s_3d.alpha_test; tail.atest[1] = (int)s_3d.alpha_func; tail.atest[2] = (int)s_3d.alpha_ref;
    tail.atest[3] = s_stage[0].enabled;
    g_stg_feedback = 0;

    for (k = 0; k < 4; k++) {
        const SwStage *S = &s_stage[k];
        int fl = 0, isd = 0;
        GSurf *gs;
        tail.smode[k] = (int)S->mode;
        tail.sdot[k] = k ? (int)((s_dot_map >> (4 * (k - 1))) & 0xF) : 0;
        tail.sinp[k] = k == 2 ? (int)((s_other_in >> 20) & 1) : k == 3 ? (int)((s_other_in >> 21) & 3) : 0;
        if (gpu_cached_option(9) && S->enabled) {
            /* testing: each distinct stage program / texture format once */
            static uint32_t seen[256]; static int ns;
            uint32_t key = (S->mode << 24) | (k << 20) | (s_tex_reg[k * 0x10 + 1] & 0xFFFFF), q;
            for (q = 0; q < (uint32_t)ns && seen[q] != key; q++) {}
            if (q == (uint32_t)ns && ns < 256) {
                seen[ns++] = key;
                fprintf(stderr, "  [STAGE] stage %d mode %u fmt %08X (cube %u) %ux%u batch %u\n", k, S->mode,
                        s_tex_reg[k * 0x10 + 1], (s_tex_reg[k * 0x10 + 1] >> 2) & 1, S->t.width, S->t.height, s_3d.batches);
            }
        }
        if (S->enabled) fl |= 1;
        if (s_tex_used[k] || (S->mode && S->mode != 1 && S->mode != 2)
                || (k == 0 && (diffuse_cube || const_cube))) fl |= 2;
        if (S->normalized) fl |= 4;
        tail.sscale[k][0] = S->t.width ? 1.0f / (float)S->t.width : 1.0f;
        tail.sscale[k][1] = S->t.height ? 1.0f / (float)S->t.height : 1.0f;
        if ((fl & 1) && (fl & 2)) {
            const uint32_t *reg = &s_tex_reg[k * 0x10];
            gpu_filter_opts();
            unsigned levels = gpu_texture_levels(&S->t, reg[1], reg[3]);
            gs = gpu_surface_for_texture(&S->t, &isd);
            if (gpu_cached_option(0) && (gs || (S->t.width <= 256 && S->t.height <= 256 && S->t.offset < 0x04000000u
                                                     && gsurf_near(S->t.offset)))) {
                static uint32_t seen[64]; static int ns; int q;
                uint32_t key = S->t.offset ^ (s_tex_reg[k * 0x10 + 1] << 4);
                for (q = 0; q < ns && seen[q] != key; q++) {}
                if (q == ns && ns < 64) {
                    seen[ns++] = key;
                    fprintf(stderr, "  [SURF] stage %d samples %08X %ux%u fmt %08X mode %u -> %s\n", k, S->t.offset,
                            S->t.width, S->t.height, s_tex_reg[k * 0x10 + 1], S->mode,
                            gs ? (isd ? "zeta surface" : "colour surface") : "memory (near a surface!)");
                }
            }
            if (gs) g_stg_dyn = 1;
            if (gs && !isd) gsurf_sync_from_mem(gs);
            if (gs) {
                if (isd && stage_probe_enabled()) stage_probe_zeta(gs);
                gsurf_resolve(gs);
                if (gs == g_cur_rt || gs == g_cur_ds) {
                    /* 2026-11-29 (Claude completo-9, from Codex T17 P3,
                     * RECOMP_FIX_FEEDBACK_REUSE): gpu_feedback_view keeps one
                     * copy per kind (colour/zeta), so a second stage reading
                     * the same bound target in this draw only repeated the
                     * full-size CopyResource. Take the copy once per draw. */
                    static int s_fix_feedback_reuse = -1;
                    int fbk = gs->is_depth != 0;
                    if (s_fix_feedback_reuse < 0) s_fix_feedback_reuse = xbox_RecompFix("FEEDBACK_REUSE");
                    g_stg_feedback = 1;
                    if (s_fix_feedback_reuse && feedback[fbk]) srv[k] = feedback[fbk];
                    else {
                        srv[k] = gpu_feedback_view(gs);
                        if (s_fix_feedback_reuse) feedback[fbk] = srv[k];
                    }
                } else srv[k] = gs->srv;
                if (isd) { fl |= 8; tail.sscale[k][2] = gs->depth_scale; }
                if (!S->normalized) { tail.sscale[k][0] = 1.0f / (float)gs->w; tail.sscale[k][1] = 1.0f / (float)gs->h; }
            } else {
                PT_T0(pt_t0);
                srv[k] = gpu_bc_get(&S->t, reg[1], levels);
                if (srv[k]) { s_ultra_used = 0; g_stg_native = 1; }
                else srv[k] = gtex_get(&S->t, levels);
                PT_ADD(PT_TEX, pt_t0);
                if ((texc_epoch(&S->t) & 0xC0000000u) == 0) g_stg_lin = 1;   /* (checked again every run: see gpu_stages) */
                /* (Claude completo-9) a volume in TEXTURE_3D_PROJECTIVE: a Texture3D (gvol_get) */
                if (((reg[1] >> 4) & 0xF) == 3 && S->mode == 2) {
                    ID3D11ShaderResourceView *v;
                    if (g_vol_on < 0) g_vol_on = xbox_RecompFix("VOLUME_TEX");
                    if (g_vol_on && (v = gvol_get(&S->t, reg[1]))) {
                        g_vol_fb[k] = srv[k]; srv[k] = v; fl |= 16;
                        g_stg_lin = 1;   /* (its content is checked once a frame) */
                    }
                }
                /* (Claude completo-9) a cube map in TEXTURE_CUBE_MAP, or on stage 3 in
                 * DOT_REFLECT_SPECULAR after two DOTPRODUCT stages: a TextureCube (gcube_get) */
                if ((reg[1] & 4) && srv[k]) {
                    int cube_on = (k == 2 && diffuse_cube) || (k == 3 && const_cube);
                    ID3D11ShaderResourceView *v;
                    if (S->mode == 3 || (S->mode == 12 && k == 3 && tail.smode[1] == 17
                            && (tail.smode[2] == 17 || (diffuse_cube && (tail.sflags[2] & 8192))))) {
                        if (g_cube_on < 0) g_cube_on = xbox_RecompFix("CUBE_REFLECT");
                        cube_on = g_cube_on;
                    }
                    if (cube_on && (v = gcube_get(&S->t, reg[1]))) {
                        g_cube_fb[k] = srv[k]; srv[k] = v; fl |= 8192;
                        g_stg_lin = 1;   /* (its content is checked once a frame) */
                        if (k == 3 && const_cube)
                            memcpy(tail.reflect_eye, &s_ffr[0x181C / 4], 3 * sizeof(float)); /* SET_EYE_VECTOR */
                    }
                }
            }
            if (g_present_n == g_inspect_frame)
                fprintf(stderr, "  [FSTAGE] draw %u stage %d mode %u fmt %02X va %08X %ux%u source %s%s\n",
                        s_3d.batches - g_frame_b0, k, S->mode, S->t.color, S->t.offset, S->t.width, S->t.height,
                        gs ? (isd ? "depth surface" : "colour surface") : "texture memory",
                        gs == g_cur_rt || (gs && gs == g_cur_ds) ? " (feedback)" : "");
            if (g_present_n == g_inspect_frame) {   /* (Claude completo-4) the stage's registers, for RECOMP_CAPTURA_FRAME */
                const uint32_t *rr = &s_tex_reg[k * 0x10];
                fprintf(stderr, "  [FSTAGE]   regs fmt %08X addr %08X ctl0 %08X ctl1 %08X filter %08X rect %08X palette %08X border %08X\n",
                        rr[1], rr[2], rr[3], rr[4], rr[5], rr[7], rr[8], rr[9]);
            }
            if (!srv[k]) fl &= ~1;
            {   /* (Obi-Wan port) a depth-format texture: compared, not filtered (sdepth in
                 * nv2a_d3d11_shaders.h). RECOMP_GPU_DEPTHTEX=0: read as a colour, as before */
                static int on = -1;
                uint32_t c = S->t.color;
                if (on < 0) { const char *e = getenv("RECOMP_GPU_DEPTHTEX"); on = !(e && e[0] == '0'); }
                if (on && (fl & 1) && (S->mode == 1 || S->mode == 2) && nvdepth_format(c) && (!gs || isd)) {
                    static uint32_t seen[16]; static int ns; int q;
                    uint32_t key = (c << 8) | (S->mode << 4) | s_3d.shadow_func;
                    fl |= 32 | ((c == 0x2A || c == 0x2B || c == 0x2E || c == 0x2F) ? 64 : 0)
                             | ((c == 0x2B || c == 0x2D || c == 0x2F || c == 0x31) ? 128 : 0) | (int)((s_3d.shadow_func & 7) << 8);
                    if (gs && gs->w == 256 && gs->h == 256 && gpu_render_trace()) {
                        unsigned i = 0;
                        while (i < g_render_nmaps && g_render_maps[i] != gs->base) i++;
                        if (i == g_render_nmaps && g_render_nmaps < ARRAYSIZE(g_render_maps))
                            g_render_maps[g_render_nmaps++] = gs->base;
                    }
                    for (q = 0; q < ns && seen[q] != key; q++) {}
                    if (q == ns && ns < 16) {
                        seen[ns++] = key;
                        fprintf(stderr, "  [DEPTHTEX] stage %d fmt %02X %ux%u at %08X mode %u compare %u addr %X/%X border %08X%s\n", k, c,
                                S->t.width, S->t.height, S->t.offset, S->mode, s_3d.shadow_func,
                                S->t.addr_u, S->t.addr_v, s_tex_reg[k * 0x10 + 9], gs ? " (drawn zeta)" : "");
                    }
                }
            }
            /* (a pack picture: always through its levels -- it is many times the size it is drawn at) */
            /* FORMAT bit 3 selects the constant border, at TEX + 0x24.
             * Memory depth uses unnormalized R32 values; a normalized D3D11
             * border only represents the right units for colour and drawn zeta. */
            uint32_t border = (reg[1] & 8) && (!(fl & 32) || isd) ? reg[9] : 0;
            int ultra = !gs && s_ultra_used;
            D3D11_FILTER filter = ultra ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : gpu_texture_filter(reg[5]);
            {   /* (Claude completo) a shadow map with a linear min or mag filter: the NV2A
                 * filters the four comparison results, not the depths (sdepth, flag 2048).
                 * RECOMP_FIX_SHADOW_PCF=0: filter the depths, as before */
                static int pcf = -1;
                if (pcf < 0) pcf = xbox_RecompFix("SHADOW_PCF");
                if (pcf && (fl & 32) && ((unsigned)filter & 0x14u)) {
                    static int told;
                    fl |= 2048;
                    {   /* (Claude completo-7) RECOMP_FIX_SHADOW_SOFT: the title's shadow map is 256x256,
                         * and the NV2A's 2x2 PCF over it is one blocky texel step on a 1440p screen (the
                         * 'artificial' hard-edged shadow). Run that same PCF at a 3x3 tent of texel offsets:
                         * the edge widens to about three map texels and loses its stair steps. An
                         * enhancement, not hardware behaviour; =0 is the exact NV2A 2x2 filter. */
                        static int soft = -1;
                        if (soft < 0) soft = xbox_RecompFix("SHADOW_SOFT");
                        if (soft) {
                            /* 2026-11-29 (Claude completo-9, from Codex T17 P1): the same tent in
                             * four gathers instead of nine (sdepth, flag 16384). =0: nine. */
                            static int pcf4 = -1;
                            if (pcf4 < 0) pcf4 = xbox_RecompFix("SHADOW_PCF4");
                            fl |= 4096;
                            if (pcf4) fl |= 16384;
                        }
                    }
                    if (!told) {
                        told = 1;
                        fprintf(stderr, "[FIX] SHADOW_PCF in use: stage %d depth fmt %02X %ux%u filter %08X\n",
                                k, S->t.color, S->t.width, S->t.height, reg[5]);
                    }
                }
            }
            g_smp_ctl0 = ultra ? 0 : reg[3]; g_smp_filt = reg[5];   /* (Claude completo-4) TEX_LOD */
            if (fl & 16) {   /* (Claude, 0.5.5 report A4) RECOMP_FIX_TEX_ADDRESS_P */
                static int fixp = -1;
                if (fixp < 0) fixp = xbox_RecompFix("TEX_ADDRESS_P");
                if (fixp) {
                    static int toldp;
                    g_smp_addrw = (reg[2] >> 16) & 0xF;
                    if (g_smp_addrw > 5) g_smp_addrw = 3;
                    if (toldp < 4) { toldp++; fprintf(stderr, "  [TEXADDR] volume stage %d address %08X: P mode %u\n", k, reg[2], g_smp_addrw); }
                }
            }
            smp[k] = gpu_sampler_ex(S->t.addr_u, S->t.addr_v, filter,
                                    !gs && ((S->mip && levels > 1) || ultra), border);
            g_smp_ctl0 = g_smp_filt = 0; g_smp_addrw = 0;
        }
        /* (Claude, 0.5.5 report A3, 2026-12-13) RECOMP_FIX_TEX_CLIPPLANE: a mode-5
         * stage gets its four compare bits from SHADER_CLIP_PLANE_MODE (0x17F8,
         * bits 4k..4k+3, s t r q) and the shader discards per component.
         * RECOMP_FIX_TEX_BUMPENV: a mode 6/7 stage (1-3) on a plain 2D texture
         * gets its matrix TEX+28/2C/30/34 (00 01 11 10, as the method orders
         * them) and luminance scale/offset TEX+38/3C. Before, mode 5 sampled
         * the stage and 6/7 sampled without the offset or the luminance. */
        {
            static int fclip = -1, fbump = -1;
            if (fclip < 0) { fclip = xbox_RecompFix("TEX_CLIPPLANE"); fbump = xbox_RecompFix("TEX_BUMPENV"); }
            if (fclip && S->mode == 5)
                fl |= 0x100000 | (int)(((s_ffr[0x17F8 / 4] >> (4 * k)) & 15u) << 16);
            if (fbump && k && (S->mode == 6 || S->mode == 7) && !(fl & (8 | 16 | 32 | 8192))) {
                const uint32_t *b = &s_ffr[(0x1B28 + 0x40 * k) / 4];
                memcpy(&tail.bumpm[k][0], &b[0], 4); memcpy(&tail.bumpm[k][1], &b[1], 4);
                memcpy(&tail.bumpm[k][2], &b[3], 4); memcpy(&tail.bumpm[k][3], &b[2], 4);
                memcpy(&tail.bumps[k], &b[4], 4); memcpy(&tail.bumpo[k], &b[5], 4);
                fl |= 0x200000;
            }
            /* the stage-program inventory the report asks for: each (stage, mode,
             * dot map, other input, format) tuple of the less common programs, once */
            if (S->mode >= 3 && S->mode != 4) {
                static uint32_t seen[64]; static int ns; int q;
                uint32_t key = (S->mode << 24) | ((uint32_t)k << 20) | ((s_tex_reg[k * 0x10 + 1] >> 8) & 0xFF) << 8
                             | (tail.sdot[k] << 4) | (uint32_t)tail.sinp[k];
                for (q = 0; q < ns && seen[q] != key; q++) {}
                if (q == ns && ns < 64) {
                    seen[ns++] = key;
                    fprintf(stderr, "  [TEXMODE] stage %d mode %u fmt %08X dot %d in %d clip %X bump %08X %08X %08X %08X l %08X %08X fl %X\n",
                            k, S->mode, s_tex_reg[k * 0x10 + 1], tail.sdot[k], tail.sinp[k],
                            (unsigned)((s_ffr[0x17F8 / 4] >> (4 * k)) & 15u),
                            s_ffr[(0x1B28 + 0x40 * k) / 4], s_ffr[(0x1B2C + 0x40 * k) / 4],
                            s_ffr[(0x1B30 + 0x40 * k) / 4], s_ffr[(0x1B34 + 0x40 * k) / 4],
                            s_ffr[(0x1B38 + 0x40 * k) / 4], s_ffr[(0x1B3C + 0x40 * k) / 4], fl);
                }
            }
        }
        tail.sflags[k] = fl;
    }
    {
        PsKey *K = &g_pskey;
        memset(K, 0, sizeof *K);
        K->misc[0] = tail.misc[0]; K->misc[1] = tail.misc[1]; K->misc[2] = tail.misc[2]; K->misc[3] = tail.misc[3];
        if (K->misc[3]) {
            for (i = 0; i < s_cp.n && i < 8; i++) {
                memcpy(&K->st[i][0], st[i].cin, 16); memcpy(&K->st[i][4], st[i].ain, 16);
                memcpy(&K->st[i][8], st[i].f1, 16); memcpy(&K->st[i][12], st[i].f2, 16);
                memcpy(&K->st[i][16], st[i].f3, 16);
            }
            memcpy(K->fin0, tail.fin0, 16); memcpy(K->fin1, tail.fin1, 16);
        } else {
            K->misc[0] = K->misc[1] = K->misc[2] = 0;
            K->at_s0 = tail.atest[3] != 0;
        }
        K->fogen = s_3d.fog_enable ? 1 : 0;
        K->fogmode = K->fogen ? (int)s_3d.fog_mode : 0;
        memcpy(K->smode, tail.smode, 16); memcpy(K->sflags, tail.sflags, 16);
        for (k = 0; k < 4; k++) K->depth_format[k] = (tail.sflags[k] & 32) ? (int)s_stage[k].t.color : 0;
        K->at_en = tail.atest[0] ? 1 : 0;
        K->at_func = K->at_en ? tail.atest[1] : 0;
        memcpy(K->sdot, tail.sdot, 16); memcpy(K->sinp, tail.sinp, 16);
        K->flat = nv2a_flat_pv() >= 0;   /* (0.5.5 A2) the nointerpolation variant */
        /* Decode the hardware selector fields for the new variants only. */
        if ((diffuse_cube && (K->sflags[2] & 8192)) || (const_cube && (K->sflags[3] & 8192))) {
            K->sinp[2] = reflect_input2;
            K->sinp[3] = reflect_input3;
        }
    }
    /* A helper draw may have changed the output and raster state. Restore
     * it before binding the real shader resources. */
    if (!g_sh.tg) gpu_apply_draw_targets();
    if (!g_sh.rs) gpu_set_raster();
    memcpy(cb, st, sizeof st);
    memcpy(cb + sizeof st, &tail, sizeof tail);
    if (!g_sh.cbps_ok || memcmp(g_sh.cbps, cb, sizeof cb)) {
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_ps, 0, NULL, cb, 0, 0); g_cnt_cbps++;
        memcpy(g_sh.cbps, cb, sizeof cb); g_sh.cbps_ok = 1;
    }
    /* (1.9.5) textures and samplers each only when they changed, and only
     * the stages from the first changed to the last changed */
    {
        int lo = 4, hi = -1, slo = 4, shi = -1;
        for (k = 0; k < 4; k++) {
            if (!g_sh.tex_ok || g_sh.srv[k] != srv[k]) { if (k < lo) lo = k; hi = k; }
            if (!g_sh.tex_ok || g_sh.smp[k] != smp[k]) { if (k < slo) slo = k; shi = k; }
        }
        if (hi >= lo) { ID3D11DeviceContext_PSSetShaderResources(g_ctx, (UINT)lo, (UINT)(hi - lo + 1), srv + lo); g_cnt_srv++; }
        if (shi >= slo) ID3D11DeviceContext_PSSetSamplers(g_ctx, (UINT)slo, (UINT)(shi - slo + 1), smp + slo);
        memcpy(g_sh.srv, srv, sizeof srv); memcpy(g_sh.smp, smp, sizeof smp); g_sh.tex_ok = 1;
    }
}

/* (1.9.5) Textures and combiners for a draw: kept as the last draw bound them
 * when nothing they depend on has changed since (no texture, combiner or
 * other state register written with a new value, no clear, flip, fence or
 * new pushbuffer run), the last binding sampled no drawn surface or pack
 * picture, and nothing has unbound them. Returns 1 when kept (the pixel
 * shader is then the one bound already). RECOMP_STAGES_ALWAYS=1: every draw. */
static unsigned g_stg_kept, g_stg_made;
static int gpu_stages(void)
{
    static int always = -1, valid; static long trev, grev; static int uon, zt, zw;
    if (always < 0) always = getenv("RECOMP_STAGES_ALWAYS") != NULL;
    if (valid && !always && !(s_grp & (GRP_TEX | GRP_COMB | GRP_OTHER)) && !((s_grp & GRP_RUN) && g_stg_lin)
        && (!g_stg_native || g_stg_native_frame == s_texc_frame)
        && g_sh.tex_ok && g_sh.cbps_ok && g_sh.pipe == 1
        && trev == xbox_tex_rev && uon == g_ultra_on && grev == xbox_gfx_rev
        && zt == s_3d.depth_test && zw == s_3d.depth_mask) { g_stg_kept++; return 1; }   /* (a pack picture's choice reads the depth state) */
    s_grp &= ~(GRP_TEX | GRP_COMB | GRP_OTHER | GRP_RUN);
    g_stg_dyn = 0; g_stg_lin = 0; g_stg_native = 0; s_ultra_pend = 0;
    gpu_bind_stages();
    g_stg_native_frame = s_texc_frame;
    valid = !g_stg_dyn && !s_ultra_pend; trev = xbox_tex_rev; uon = g_ultra_on; grev = xbox_gfx_rev;
    zt = s_3d.depth_test; zw = s_3d.depth_mask;
    g_stg_made++;
    return 0;
}

/* Vertices of a batch: assembled first (index -> slot), then transformed
 * all together -- on several cores when the batch is big, since running the
 * title's vertex programs on the CPU is most of the emulated GPU's cost. */
static uint32_t *g_vidx, g_vidx_cap;      /* guest index of each slot */
static uint8_t  *g_vok;                   /* slot transformed to a usable vertex */

static int gpu_reserve_vertex_slots(uint32_t count)
{
    uint32_t cap = g_vidx_cap ? g_vidx_cap : 4096;
    while (cap < count) cap *= 2;
    uint32_t *indices = (uint32_t *)realloc(g_vidx, cap * sizeof *g_vidx);
    uint8_t *valid = (uint8_t *)realloc(g_vok, cap * sizeof *g_vok);
    if (indices) g_vidx = indices;
    if (valid) g_vok = valid;
    if (!indices || !valid) return 0;
    g_vidx_cap = cap;
    return 1;
}

static uint32_t gpu_vertex_slot(uint32_t index, uint32_t *nverts)
{
    uint32_t slot = index & (SW3D_CACHE - 1);
    if (g_slot_gen[slot] == g_gen && g_slot[slot * 2] == index) return g_slot[slot * 2 + 1];
    if (*nverts == g_vidx_cap && !gpu_reserve_vertex_slots(*nverts + 1)) return UINT32_MAX;
    g_vidx[*nverts] = index;
    g_slot_gen[slot] = g_gen;
    g_slot[slot * 2] = index;
    g_slot[slot * 2 + 1] = *nverts;
    return (*nverts)++;
}

static void gpu_xform_store(uint32_t k, int ok, SwVert *v)
{
    GVert *g = &g_verts[k];
    if (!ok) { g_vok[k] = 0; memset(g, 0, sizeof *g); return; }
    if (v->p[3] == 0.0f) v->p[3] = 1e-30f;
    else if (isinf(v->p[3]) && v->p[3] > 0.0f) v->p[3] = 1.0f;   /* (0.5.5) RHW 0, PR 343 */
    g_vok[k] = 1;
    memcpy(g->p, v->p, 16);
    memcpy(g->d0, &v->a[SA_D0], 16);
    memcpy(g->d1, &v->a[SA_D1], 16);
    g->fog[0] = v->a[SA_FOG]; g->fog[1] = g->fog[2] = g->fog[3] = 0;
    memcpy(g->t, &v->a[SA_T0], 64);
}

/* (Claude, 2026-12-21) RECOMP_FIX_FF_FAST_XFORM, on unless =0. The slow
 * scenes (L03_8a and L05_7, about 600 fixed-function draws a frame)
 * spend most of the render thread here: sw3d_transform asked, for each
 * vertex, which of its nine inputs exist, which fetch plan serves each one
 * and through which decoder, and which stages generate coordinates or have
 * a texture matrix -- the same answers for the whole draw. ffx_prepare asks
 * once per draw (on the caller, before the workers) and ffx_transform does
 * sw3d_transform_loaded's fixed-function work with those answers: the same
 * float operations in the same order, so the vertices are identical to the
 * bit (perf_offline --ff N --digest checks the image, --selftest-ffx each
 * vertex on random state). Offline bench, 600 fixed-function draws a frame
 * in the L03_8a mix: transform 5.0 -> 3.3 ms, walk 9.6 -> 7.9 ms a frame.
 * Anything else -- a vertex
 * program, inline arrays, a present input without a validated fetch plan,
 * RECOMP_FF_FULL_FETCH, an index outside the plan's range -- keeps the
 * generic path. =0: the generic path always, as before. */
#define FFX_N 9
typedef struct {
    const uint8_t *base;
    const VertexAttr *va;
    VertexFetchDecode dec;
    uint32_t stride, bytes, n, kind;   /* kind: 1 float, 2 D3DCOLOR, 0 the plan's decoder */
    uint32_t attr;
} FfxIn;
static struct {
    int on, snap, rcc, lit, have3, have4, tm[4];
    int fog;          /* 0 the fog input, 1 specular alpha, 2 radial, 3 planar, 4 abs planar */
    int eye;          /* the eye position is needed (fog or generated coordinates) */
    int tg[4];        /* 0 none, 1 linear modes alone (inline), 2 sw3d_texgen */
    uint32_t tgk[4][4];
    uint32_t nin;
    float M[16], mv[16], fogpl[4], tgpl[4][4][4], T[4][16];
    FfxIn in[FFX_N];
} g_ffx;
static int g_ffx_fix = -1, g_ffx_rcc = -1;
static unsigned g_ffx_draws, g_ffx_generic;   /* RECOMP_PERFRT counts */

static void ffx_prepare(void)
{
    static const uint8_t ins[FFX_N] = { 0, 2, 3, 4, 5, 9, 10, 11, 12 };
    static int full = -1;
    uint32_t k;
    g_ffx.on = 0;
    if (g_ffx_fix < 0) g_ffx_fix = xbox_RecompFix("FF_FAST_XFORM");
    if (!g_ffx_fix || s_3d.mode == 2) return;
    if (full < 0) full = getenv("RECOMP_FF_FULL_FETCH") != NULL;
    if (g_ffx_rcc < 0) g_ffx_rcc = xbox_RecompFix("FF_RCC");
    if (full || !s_fetch_active || s_gpu.inline_active) { g_ffx_generic++; return; }
    if (s_fix_texgen < 0) sw3d_texgen_init();
    g_ffx.nin = 0;
    for (k = 0; k < FFX_N; k++) {
        uint32_t a = ins[k];
        const VertexAttr *at = &s_gpu.attr[a];
        const VertexFetchPlan *d = &s_fetch_plan[a];
        FfxIn *f;
        if (!at->size || !at->stride) continue;          /* the defaults alone */
        if (!d->valid) { g_ffx_generic++; return; }      /* per-vertex bounds checks */
        f = &g_ffx.in[g_ffx.nin++];
        f->attr = a;
        f->base = d->base;
        f->va = &d->attr;
        f->dec = d->decode;
        f->stride = d->attr.stride;
        f->bytes = d->bytes;
        f->n = d->attr.size < 4 ? d->attr.size : 4;
        f->kind = d->attr.type == 2 ? 1 : d->attr.type == 0 ? 2 : 0;
    }
    g_ffx.snap = s_snapshot_reading;
    g_ffx.rcc = g_ffx_rcc;
    g_ffx.lit = s_ffr[0x0314 / 4] && s_gpu.attr[2].size && s_gpu.attr[2].stride;
    g_ffx.have3 = s_gpu.attr[3].size != 0;
    g_ffx.have4 = s_gpu.attr[4].size != 0;
    /* Copies of the matrices and planes (memcpy: the same bits). */
    memcpy(g_ffx.M, s_3d.composite, sizeof g_ffx.M);
    memcpy(g_ffx.mv, &s_ffr[0x0480 / 4], sizeof g_ffx.mv);
    g_ffx.eye = 0;
    for (k = 0; k < 4; k++) {
        uint32_t j, lin = 1, any = 0;
        for (j = 0; j < 4; j++) {
            uint32_t g = s_ffr[(0x03C0 + 0x10 * k) / 4 + j];
            g_ffx.tgk[k][j] = g;
            any |= g;
            if (g && g != 0x2400 && g != 0x2401) lin = 0;
            memcpy(g_ffx.tgpl[k][j], &s_ffr[(0x0840 + 0x40 * k + 0x10 * j) / 4], sizeof g_ffx.tgpl[k][j]);
        }
        g_ffx.tg[k] = !s_fix_texgen || !any ? 0 : lin ? 1 : 2;
        if (g_ffx.tg[k]) g_ffx.eye = 1;
        g_ffx.tm[k] = s_ffr[0x0420 / 4 + k] != 0;
        if (g_ffx.tm[k]) memcpy(g_ffx.T[k], &s_ffr[(0x06C0 + 0x40 * k) / 4], sizeof g_ffx.T[k]);
    }
    /* sw3d_ff_fog_dist's choice, and its one [FOGGEN] line */
    if (s_fix_foggen < 0) s_fix_foggen = xbox_RecompFix("FF_FOGGEN");
    g_ffx.fog = 0;
    if (s_fix_foggen && s_3d.fog_enable) {
        uint32_t gm = s_ffr[0x02A0 / 4];
        if (!s_foggen_said && InterlockedExchange(&s_foggen_said, 1) == 0)
            fprintf(stderr, "[FOGGEN] first fogged FF draw: gen mode %u, fog mode 0x%X\n",
                    (unsigned)gm, (unsigned)s_ffr[0x029C / 4]);
        g_ffx.fog = gm == 0 ? 1 : gm == 1 ? 2 : gm == 2 ? 3 : gm == 3 ? 4 : 0;
        if (g_ffx.fog >= 2) g_ffx.eye = 1;
        memcpy(g_ffx.fogpl, &s_ffr[0x09D0 / 4], sizeof g_ffx.fogpl);
    }
    g_ffx.on = 1;
    g_ffx_draws++;
}

/* sw3d_transform + sw3d_transform_loaded (fixed function) for one vertex. */
static int ffx_transform(uint32_t index, SwVert *v)
{
    static const uint8_t ins[FFX_N] = { 0, 2, 3, 4, 5, 9, 10, 11, 12 };
    float in[16][4], c[4], w, sx, sy, sz, eye[4];
    const float *M = g_ffx.M, *P = in[0];
    uint32_t k, a;
    int i, lit, have_eye = 0;
    for (k = 0; k < FFX_N; k++) {
        float *o = in[ins[k]];
        o[0] = o[1] = o[2] = 0.0f; o[3] = 1.0f;
    }
    for (k = 0; k < g_ffx.nin; k++) {
        const FfxIn *f = &g_ffx.in[k];
        const uint8_t *p = f->base + (size_t)((uint64_t)index * f->stride);
        float *o = in[f->attr];
        uint32_t snapshot[4];
        if (g_ffx.snap) p = blockres_snapshot_vertex(p, f->bytes, snapshot);
        if (f->kind == 1) {
            uint32_t j;
            for (j = 0; j < f->n; j++) o[j] = ((const float *)p)[j];
        } else if (f->kind == 2) {
            o[0] = (float)p[2] / 255.0f;
            o[1] = (float)p[1] / 255.0f;
            o[2] = (float)p[0] / 255.0f;
            o[3] = (float)p[3] / 255.0f;
        } else
            f->dec(f->va, p, o);
    }
    for (i = 0; i < 4; i++)
        c[i] = M[4*i+0]*P[0] + M[4*i+1]*P[1] + M[4*i+2]*P[2] + M[4*i+3]*P[3];
    w = c[3];
    if (w == 0.0f) w = 1.0f;
    if (g_ffx.rcc) {
        const float r = sw3d_rcc(w);
        sx = c[0] * r + s_3d.vp_off[0]; sy = c[1] * r + s_3d.vp_off[1]; sz = c[2] * r + s_3d.vp_off[2];
    } else {
        sx = c[0] / w + s_3d.vp_off[0]; sy = c[1] / w + s_3d.vp_off[1]; sz = c[2] / w + s_3d.vp_off[2];
    }
    lit = g_ffx.lit ? sw3d_lit_color((const float (*)[4])in, &v->a[SA_D0], &v->a[SA_D1]) : 0;
    if (lit) {}
    else if (g_ffx.have3) memcpy(&v->a[SA_D0], in[3], 4 * sizeof(float));
    else v->a[SA_D0] = v->a[SA_D0 + 1] = v->a[SA_D0 + 2] = v->a[SA_D0 + 3] = 1.0f;
    if (lit != 2) {
        memcpy(&v->a[SA_D1], in[4], 4 * sizeof(float));
        if (!g_ffx.have4) v->a[SA_D1] = v->a[SA_D1 + 1] = v->a[SA_D1 + 2] = v->a[SA_D1 + 3] = 0.0f;
    }
    /* The eye position as sw3d_texgen and sw3d_ff_fog_dist both compute it. */
    if (g_ffx.eye) {
        const float *mv = g_ffx.mv;
        for (i = 0; i < 4; i++) eye[i] = mv[4*i] * P[0] + mv[4*i+1] * P[1] + mv[4*i+2] * P[2] + mv[4*i+3] * P[3];
        have_eye = 1;
    }
    switch (g_ffx.fog) {
    case 0: v->a[SA_FOG] = in[5][0]; break;
    case 1: {
        float s = v->a[SA_D1 + 3];
        v->a[SA_FOG] = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
        break;
    }
    default: {
        float e[3];
        e[0] = eye[0]; e[1] = eye[1]; e[2] = eye[2];
        if (eye[3] != 0.0f && eye[3] != 1.0f) { e[0] /= eye[3]; e[1] /= eye[3]; e[2] /= eye[3]; }
        if (g_ffx.fog == 2) v->a[SA_FOG] = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
        else {
            const float *pl = g_ffx.fogpl;
            float d = pl[0] * e[0] + pl[1] * e[1] + pl[2] * e[2] + pl[3];
            v->a[SA_FOG] = g_ffx.fog == 4 ? fabsf(d) : d;
        }
    }
    }
    for (a = 0; a < 4; a++) {
        if (g_ffx.tg[a] == 1) {        /* EYE_LINEAR / OBJECT_LINEAR, sw3d_texgen's sums */
            float *tc = in[9 + a];
            uint32_t j;
            for (j = 0; j < 4; j++) {
                const float *pl = g_ffx.tgpl[a][j];
                if (g_ffx.tgk[a][j] == 0x2400) tc[j] = pl[0] * eye[0] + pl[1] * eye[1] + pl[2] * eye[2] + pl[3] * eye[3];
                else if (g_ffx.tgk[a][j] == 0x2401) tc[j] = pl[0] * P[0] + pl[1] * P[1] + pl[2] * P[2] + pl[3] * P[3];
            }
        } else if (g_ffx.tg[a]) {
            float tg[4];
            memcpy(tg, in[9 + a], sizeof tg);
            sw3d_texgen(a, (const float (*)[4])in, eye, &have_eye, tg);
            memcpy(in[9 + a], tg, sizeof tg);
        }
        if (g_ffx.tm[a]) {
            const float *T = g_ffx.T[a], *t = in[9 + a];
            int r;
            for (r = 0; r < 4; r++)
                v->a[SA_T0 + 4 * a + r] = T[4*r] * t[0] + T[4*r+1] * t[1] + T[4*r+2] * t[2] + T[4*r+3] * t[3];
        } else
            memcpy(&v->a[SA_T0 + 4 * a], in[9 + a], 4 * sizeof(float));
    }
    for (a = 0; a < 8; a++) {
        if (v->a[a] < 0.0f) v->a[a] = 0.0f;
        if (v->a[a] > 1.0f) v->a[a] = 1.0f;
    }
    if (!isfinite(w) || !isfinite(sx) || !isfinite(sy)) return 0;
    v->p[0] = sx * w; v->p[1] = sy * w; v->p[2] = sz * w; v->p[3] = w;
    return 1;
}

static void gpu_xform_range(uint32_t lo, uint32_t hi)
{
    uint32_t k;
    if (g_ffx.on) {
        for (k = lo; k < hi; k++) {
            SwVert v;
            uint32_t index = g_vidx[k];
            int ok = index >= s_fetch_min && index <= s_fetch_max
                ? ffx_transform(index, &v) : sw3d_transform(index, &v);
            gpu_xform_store(k, ok, &v);
        }
        return;
    }
    for (k = lo; k < hi; k++) {
        SwVert v;
        gpu_xform_store(k, sw3d_transform(g_vidx[k], &v), &v);
    }
}

/* Transform workers. Each claims 64-vertex chunks of the current job until
 * none are left; the batch's own thread works too. They sit on the cores
 * other than CPU 0 (the title's threads live there). RECOMP_VTX_THREADS=n
 * (0 = off) overrides the count. */
#define VX_MAX 8
#define VX_CHUNK 64
static int g_vx_n = -1;
static volatile LONG g_vx_gen, g_vx_next, g_vx_busy;
static volatile uint32_t g_vx_total;
static HANDLE g_vx_wake[VX_MAX];
static volatile LONG g_vx_sleeping[VX_MAX];
static int g_vx_chunk_wait;
static HANDLE g_vx_done;
DECLSPEC_ALIGN(8) static volatile LONG64 g_vx_claim;

/* A delayed worker must not be required to acknowledge a job if its
 * chunks are already done. Put the generation and next chunk in one
 * atomic claim so a worker waking late cannot use a later job's arrays. */
static void gpu_vx_work_chunks(LONG generation, int worker)
{
    for (;;) {
        LONG64 claim = InterlockedCompareExchange64(&g_vx_claim, 0, 0);
        uint32_t lo = (uint32_t)claim, total, hi;
        if ((uint32_t)((uint64_t)claim >> 32) != (uint32_t)generation) return;
        total = g_vx_total;
        if (lo >= total) return;
        hi = total - lo < VX_CHUNK ? total : lo + VX_CHUNK;
        if (InterlockedCompareExchange64(&g_vx_claim, claim + (hi - lo), claim) != claim)
            continue;
        gpu_xform_range(lo, hi);
        if (InterlockedDecrement(&g_vx_busy) == 0 && worker) SetEvent(g_vx_done);
    }
}

static void gpu_vx_work_legacy(void)
{
    for (;;) {
        LONG c = InterlockedIncrement(&g_vx_next) - 1;
        uint32_t lo = (uint32_t)c * VX_CHUNK, hi;
        if (lo >= g_vx_total) break;
        hi = lo + VX_CHUNK; if (hi > g_vx_total) hi = g_vx_total;
        gpu_xform_range(lo, hi);
    }
}
static DWORD WINAPI gpu_vx_thread(LPVOID arg)
{
    int idx = (int)(intptr_t)arg;
    LONG seen = 0;
    DWORD_PTR pm = 0, sm = 0;
    { extern void xbox_DiagNameSelf(const char *); xbox_DiagNameSelf("vertices"); }   /* (Claude, 0.5.0) RECOMP_DIAG */
    if (GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm) && (pm & ~(DWORD_PTR)1))
        SetThreadAffinityMask(GetCurrentThread(), pm & ~(DWORD_PTR)1);
    for (;;) {
        int spins = 0;
        while (g_vx_gen == seen) {
            if (++spins < 20000) { YieldProcessor(); continue; }
            InterlockedExchange(&g_vx_sleeping[idx], 1);
            if (g_vx_gen == seen) WaitForSingleObject(g_vx_wake[idx], 20);
            InterlockedExchange(&g_vx_sleeping[idx], 0);
            spins = 0;
        }
        seen = g_vx_gen;
        if (g_vx_chunk_wait) {
            gpu_vx_work_chunks(seen, 1);
        } else {
            gpu_vx_work_legacy();
            InterlockedDecrement(&g_vx_busy);
        }
    }
    return 0;
}
static void gpu_vx_init(void)
{
    DWORD_PTR pm = 0, sm = 0;
    int i, cpus = 0;
    const char *e = getenv("RECOMP_VTX_THREADS");
    g_vx_n = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm))
        for (i = 1; i < (int)(8 * sizeof(DWORD_PTR)); i++) if (pm & ((DWORD_PTR)1 << i)) cpus++;
    g_vx_n = cpus > 4 ? 4 : cpus;           /* leave room for the title's other threads */
    if (cpus >= 2 && g_vx_n > cpus - 1) g_vx_n = cpus - 1;
    if (e) { g_vx_n = atoi(e); if (g_vx_n < 0) g_vx_n = 0; if (g_vx_n > VX_MAX) g_vx_n = VX_MAX; }
    if (g_vx_n && xbox_RecompFix("VERTEX_CHUNK_WAIT")) {
        g_vx_done = CreateEventW(NULL, FALSE, FALSE, NULL);
        g_vx_chunk_wait = g_vx_done != NULL;
    }
    for (i = 0; i < g_vx_n; i++) {
        HANDLE h;
        g_vx_wake[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
        if (!g_vx_wake[i]) { g_vx_n = i; break; }
        h = CreateThread(NULL, 0, gpu_vx_thread, (LPVOID)(intptr_t)i, 0, NULL);
        if (!h) {
            CloseHandle(g_vx_wake[i]);
            g_vx_wake[i] = NULL;
            g_vx_n = i;
            break;
        }
        SetThreadPriority(h, THREAD_PRIORITY_ABOVE_NORMAL);
        CloseHandle(h);
    }
    fprintf(stderr, "  [GPU3D] %d vertex transform thread(s) besides the caller\n", g_vx_n);
}

/* RECOMP_PERFRT=1: what the CPU transforms (see [PORTPERF-XFORM]) */
static unsigned g_tf_calls, g_tf_verts, g_tf_scalls, g_tf_sverts, g_tf_lit, g_tf_size[4];
static unsigned long long g_tf_ticks, g_tf_sticks;
static int gpu_transform_all(uint32_t nverts)
{
    int i;
    PT_T0(transform_started);
    if (g_pt_on > 0) {
        g_tf_calls++; g_tf_verts += nverts;
        if (s_3d.mode != 2 && s_ffr[0x0314 / 4]) g_tf_lit += nverts;
        g_tf_size[nverts < 8 ? 0 : nverts < 32 ? 1 : nverts < 128 ? 2 : 3]++;
    }
    if (nverts > g_verts_cap) {
        uint32_t nc = g_verts_cap ? g_verts_cap : 4096;
        GVert *nv;
        while (nc < nverts) nc *= 2;
        nv = (GVert *)realloc(g_verts, nc * sizeof(GVert));
        if (!nv) return 0;
        g_verts = nv;
        g_verts_cap = nc;
    }
    s_3d.verts += nverts;
    if (s_fix_texgen < 0) sw3d_texgen_init();   /* (Claude completo-5) here, before the workers */
    ffx_prepare();
    if (g_vx_n < 0) gpu_vx_init();
    /* Serial when small, or when the program writes constants (the
     * vertices would then depend on each other's order).
     * (Claude, 2026-12-21) RECOMP_FIX_FF_PAR_MIN: a fixed-function draw on
     * the fast transform above (about 50 ns a vertex) stays serial below 512
     * vertices instead of 128. Waking the workers for a 400-vertex draw cost
     * more than it saved, and between scattered jobs the workers spin beside
     * the render thread (the round C log: the "vertices" threads at about
     * 350 % CPU in L03_8a). Offline bench, 600 fixed-function draws a frame
     * in the L03_8a mix: walk 7.8 -> 6.0 ms a frame; draws of 600 vertices
     * and up are still shared. Each vertex is computed alone, so the result
     * is the same either way. RECOMP_FIX_FF_PAR_MIN=0: the old threshold. */
    static int ff_par = -1;
    if (ff_par < 0) ff_par = xbox_RecompFix("FF_PAR_MIN");
    if (g_vx_n <= 0 || nverts < (g_ffx.on && ff_par ? 8u * VX_CHUNK : 2u * VX_CHUNK) || (s_3d.mode == 2 && (s_vp_slow || s_vpd_cwrite))) {
        gpu_xform_range(0, nverts);
        if (g_pt_on > 0) {
            unsigned long long d = __rdtsc() - transform_started;
            g_tf_scalls++; g_tf_sverts += nverts; g_tf_sticks += d; g_tf_ticks += d;
        }
        PT_ADD(PT_TRANSFORM, transform_started);
        return 1;
    }
    LONG generation;
    if (g_vx_chunk_wait) {
        generation = (LONG)((uint32_t)g_vx_gen + 1u);
        LONG64 token = (LONG64)((uint64_t)(uint32_t)generation << 32);
        /* Invalidate the exhausted old token before publishing a possibly
         * larger total. A late old worker may still be about to claim. */
        InterlockedExchange64(&g_vx_claim, token | UINT32_MAX);
        g_vx_total = nverts;
        g_vx_busy = (LONG)((nverts - 1u) / VX_CHUNK + 1u);
        InterlockedExchange64(&g_vx_claim, token);
        InterlockedExchange(&g_vx_gen, generation);
    } else {
        g_vx_total = nverts;
        g_vx_next = 0;
        g_vx_busy = g_vx_n;
        MemoryBarrier();
        generation = InterlockedIncrement(&g_vx_gen);
    }
    for (i = 0; i < g_vx_n; i++)
        if (g_vx_sleeping[i]) SetEvent(g_vx_wake[i]);
    if (g_vx_chunk_wait) gpu_vx_work_chunks(generation, 0);
    else gpu_vx_work_legacy();
    if (g_vx_busy > 0) {
        long long start = tt_stall_clock();
        while (g_vx_busy > 0) {
            if (g_vx_chunk_wait) WaitForSingleObject(g_vx_done, INFINITE);
            else YieldProcessor();
        }
        if (start) g_stall_vertex_wait_ticks += tt_stall_clock() - start;
    }
    if (g_pt_on > 0) g_tf_ticks += __rdtsc() - transform_started;
    PT_ADD(PT_TRANSFORM, transform_started);
    return 1;
}

static uint32_t g_nidx;
static int gpu_reserve_indices(uint32_t count)
{
    uint32_t cap = g_idx_cap ? g_idx_cap : 16384;
    while (cap < count) cap *= 2;
    uint32_t *indices = (uint32_t *)realloc(g_idx, cap * sizeof *g_idx);
    if (!indices) return 0;
    g_idx = indices;
    g_idx_cap = cap;
    return 1;
}

static void gpu_tri(uint32_t a, uint32_t b, uint32_t c, uint32_t *nverts)
{
    uint32_t sa = gpu_vertex_slot(a, nverts), sb, sc;
    if (sa == 0xFFFFFFFFu) return;
    sb = gpu_vertex_slot(b, nverts); if (sb == 0xFFFFFFFFu) return;
    sc = gpu_vertex_slot(c, nverts); if (sc == 0xFFFFFFFFu) return;
    if (g_nidx + 3 > g_idx_cap && !gpu_reserve_indices(g_nidx + 3)) return;
    g_idx[g_nidx++] = sa; g_idx[g_nidx++] = sb; g_idx[g_nidx++] = sc;
}
static void gpu_tri_cb(uint32_t a, uint32_t b, uint32_t c, void *ctx) { gpu_tri(a, b, c, (uint32_t *)ctx); }

/* Drop the triangles that use a vertex the transform rejected (non-finite). */
static uint32_t g_badtri_stat;
volatile uint32_t xbox_gpu_cpu_lo, xbox_gpu_cpu_hi;   /* see gpu_batch */   /* triangles dropped for a non-finite vertex (diagnostics) */
static void gpu_drop_bad_tris(uint32_t nverts)
{
    uint32_t k, o = 0, bad = 0;
    for (k = 0; k < nverts; k++) if (!g_vok[k]) { bad = 1; break; }
    if (!bad) return;
    for (k = 0; k + 2 < g_nidx; k += 3) {
        if (!g_vok[g_idx[k]] || !g_vok[g_idx[k + 1]] || !g_vok[g_idx[k + 2]]) { g_badtri_stat++; continue; }
        g_idx[o++] = g_idx[k]; g_idx[o++] = g_idx[k + 1]; g_idx[o++] = g_idx[k + 2];
    }
    g_nidx = o;
}

#include <stdarg.h>
#include "nv2a_d3d11_vp.inc"
#include "nv2a_d3d11_ps.inc"
/* (Claude completo-7) RECOMP_GPU_FRAME_LOG / F12: the draw's
 * combiner program as HLSL, printed once per program, and its hash per draw. */
static void gpu_ps_log(void)
{
    if (gpu_frame_log_on()) {
        static uint32_t seen[256]; static int ns; int q;
        uint32_t h = hwps_hash(&g_pskey);
        fprintf(stderr, "  [FPS] draw %u ps %08X\n", s_3d.batches - g_frame_b0, h);
        /* 2026-11-29 (Codex completo-9): FPSSRC can describe a shader still compiling. */
        if (g_pskey.smode[3] == 12) {
            static int s_fix_draw_diag = -1;
            if (s_fix_draw_diag < 0) s_fix_draw_diag = xbox_RecompFix("T16_WATER_DIAG");
            if (s_fix_draw_diag)
                fprintf(stderr, "  [FPIX] draw %u ps %08X specialized %d cube_active %d\n",
                        s_3d.batches - g_frame_b0, h, g_ps_cur != g_ps,
                        g_ps_cur != g_ps && (g_pskey.sflags[3] & 8192) != 0);
        }
        for (q = 0; q < ns && seen[q] != h; q++) {}
        if (q == ns && ns < 256) {
            char *src = hwps_translate(&g_pskey);
            seen[ns++] = h;
            if (src) { fprintf(stderr, "  [FPSSRC] %08X begin\n%s\n  [FPSSRC] %08X end\n", h, src, h); free(src); }
        }
    }
}

#include "nv2a_d3d11_ff.inc" /* (Claude completo-9) opt-in fixed function */

/* Draw the assembled batch with the program's GPU vertex shader. */
/* (1.9.3) The vertex-program path's vertices and indices share one ring
 * buffer (bound as both): one Map a draw instead of two, the vertices
 * packed straight into it rather than into a copy first. */
/* The vertex program's 192 constants, sent when they changed. */
static void gpu_vp_constants(void)
{
    /* (1.9.5) sent when one of them changed (the constant methods say so):
     * comparing all 192 every draw was itself a visible cost */
    if (!g_vpc_ok || s_vpc_dirty) {
        s_vpc_dirty = 0;
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_vpc, 0, NULL, s_3d.c, 0, 0); g_cnt_vpc++;
        g_vpc_ok = 1;
    }
}
static ID3D11Buffer *g_vix; static UINT g_vix_cap, g_vix_pos;
/* (Claude completo-8) RECOMP_VIX_MB=N, a measure: the vertex ring at N MB, not 16, so it
 * starts over (WRITE_DISCARD) N times as often. Unset: 16 MB, as before. */
static UINT vix_ring_min(void)
{
    static UINT m;
    if (!m) { const char *e = getenv("RECOMP_VIX_MB"); int v = e ? atoi(e) : 16; m = (UINT)(v < 1 || v > 256 ? 16 : v) << 20; }
    return m;
}
static int g_cpool_on = -1, g_cpool_ok;   /* (1.9.5: see g_cp_sets) */
static int cpool_enabled(void);
static int gpu_batch_hw(HwVp *hv, uint32_t nverts)
{
    UINT stride = 16 * hv->nin, vb_at = 0, ib_at, vbytes = nverts * stride, ibytes = g_nidx * 4, need;
    D3D11_MAPPED_SUBRESOURCE ms;
    D3D11_MAP mode = D3D11_MAP_WRITE_NO_OVERWRITE;
    uint32_t k, base = 0;
    INT draw_base = 0;
    static int split = -1;
    if (split < 0) split = getenv("RECOMP_GPU_SPLIT_VI") != NULL;
    if (split) {   /* the old way: two rings */
        if (hv->nin) {
            size_t nf = (size_t)nverts * 4 * hv->nin;
            if (nf > g_xin_cap) {
                float *n = (float *)realloc(g_xin, nf * sizeof(float) * 2);
                if (!n) return 0;
                g_xin = n; g_xin_cap = (uint32_t)(nf * 2);
            }
            hwvp_pack_range(hv, 0, nverts);
            vb_at = gpu_upload(&g_vbx, &g_vbx_cap, &g_vbx_pos, D3D11_BIND_VERTEX_BUFFER, g_xin, (UINT)(nf * sizeof(float)), stride);
            if (vb_at == 0xFFFFFFFFu) return 0;
            draw_base = (INT)(vb_at / stride);
        }
        ib_at = gpu_upload(&g_ib, &g_ib_cap, &g_ib_pos, D3D11_BIND_INDEX_BUFFER, g_idx, g_nidx * 4, 4);
        if (!g_ib || ib_at == 0xFFFFFFFFu) return 0;
        goto drawn_uploaded;
    }
    need = vbytes + ibytes + 64;
    if (!g_vix || g_vix_cap < need) {
        D3D11_BUFFER_DESC d;
        if (g_vix) ID3D11Buffer_Release(g_vix);
        g_vix_cap = need < vix_ring_min() ? vix_ring_min() : need * 2;
        memset(&d, 0, sizeof d);
        d.ByteWidth = g_vix_cap; d.Usage = D3D11_USAGE_DYNAMIC;
        d.BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER | (cpool_enabled() ? D3D11_BIND_SHADER_RESOURCE : 0);
        g_vix_cap = (g_vix_cap + 15) & ~15u; d.ByteWidth = g_vix_cap;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_vix = NULL;
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &d, NULL, &g_vix))) { g_vix_cap = 0; return 0; }
        g_sh.pipe = 0;
        g_vix_pos = g_vix_cap;
    }
    vb_at = stride ? (g_vix_pos + stride - 1) / stride * stride : (g_vix_pos + 3) & ~3u;
    if (vb_at + vbytes + ibytes > g_vix_cap) { vb_at = 0; mode = D3D11_MAP_WRITE_DISCARD; }
    {   static int wl = -1;   /* (Claude completo-8) RECOMP_FLIP_LOG=1, as in gpu_mb_begin */
        if (wl < 0) wl = getenv("RECOMP_FLIP_LOG") != NULL;
        if (wl && mode == D3D11_MAP_WRITE_DISCARD) fprintf(stderr, "  [WRAPLOG] draws %u old path\n", s_gpu.draws); }
    ib_at = vb_at + vbytes;            /* (a multiple of 16: 4-aligned) */
    PT_T0(pt_f0);
    if (FAILED(gpu_map((ID3D11Resource *)g_vix, mode, 0, &ms))) return 0;
    if (hv->nin) {
        float *dst = (float *)((char *)ms.pData + vb_at);
        uint32_t i;
        for (k = 0; k < nverts; k++, dst += 4 * hv->nin)
            for (i = 0; i < hv->nin; i++) fetch_attr_any(hv->inreg[i], g_vidx[k], dst + 4 * i);
        base = vb_at / stride;         /* (the indices carry the ring offset: see below) */
    }
    {
        uint32_t *di = (uint32_t *)((char *)ms.pData + ib_at);
        for (k = 0; k < g_nidx; k++) di[k] = g_idx[k] + base;
    }
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_vix, 0);
    PT_ADD(PT_FETCH, pt_f0);
    g_vix_pos = ib_at + ibytes;
drawn_uploaded:
    {   PT_T0(pt_c0); gpu_vp_constants(); PT_ADD(PT_VPC, pt_c0); }
    if (shadow_hook()) return 1;
    { PT_T0(pt_s0); gpu_bind_stages(); PT_ADD(PT_STAGES, pt_s0); }
    PT_T0(pt_d0);
    gpu_set_blend(0);
    gpu_set_depth(g_cur_ds != NULL);
    g_ps_cur = hwps_lookup(&g_pskey);
    gpu_ps_log();
    if (split) gpu_bind_pipe(hv->il, hv->nin ? g_vbx : NULL, stride, hv->vs, g_ps_cur);
    else gpu_bind_pipe2(hv->il, hv->nin ? g_vix : NULL, stride, hv->vs, g_ps_cur, g_vix);
    ID3D11DeviceContext_DrawIndexed(g_ctx, g_nidx, ib_at / 4, draw_base);
    gpu_record_draw_writes();
    PT_ADD(PT_SUBMIT, pt_d0);
    s_gpu.tris_drawn += g_nidx / 3;
    s_gpu.drawn_offset = s_gpu.color_offset;
    s_3d.verts += nverts;
    g_hwvp_stat_hw++;
    return 1;
}

/* (1.9.5) The raw-vertex path: a draw whose vertex program runs on the
 * graphics card hands the card the title's own vertex data, as a PC game
 * hands Direct3D its vertex buffer, and the input assembler converts each
 * attribute (floats, D3DCOLOR, normalised bytes and shorts) as the NV2A did.
 * Before, the CPU walked every index, gave each vertex a slot, and turned
 * every attribute of every vertex into four floats -- most of the render
 * thread's own work at a few thousand draws a frame. Strips are drawn as
 * strips; only fans and quads are turned into triangle lists (indices only).
 * Packed 11:11:10 normals use a typed shader variant. Unnormalised shorts,
 * three-byte inputs, forced CPU draws and the widened HUD use the fallback.
 * RECOMP_RAW_VERTS=0: the old path for everything. */
static ID3D11Buffer *g_vconst;       /* float4(0,0,0,1): inputs the draw has no data for */
static int g_raw_on = -1, g_raw_bgra;
static int raw_format(const VertexAttr *a, DXGI_FORMAT *f, uint32_t *bytes)
{
    switch (a->type) {
    case 0: if (a->size != 4 || !g_raw_bgra) return 0; *f = DXGI_FORMAT_B8G8R8A8_UNORM; *bytes = 4; return 1;   /* D3DCOLOR */
    case 2: {                                                                                                   /* float */
        static const DXGI_FORMAT ff[5] = { 0, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT };
        if (a->size < 1 || a->size > 4) return 0;
        *f = ff[a->size]; *bytes = 4 * a->size; return 1;
    }
    case 4:                                                                                                     /* unsigned byte, normalised */
        if (a->size == 1) { *f = DXGI_FORMAT_R8_UNORM; *bytes = 1; return 1; }
        if (a->size == 2) { *f = DXGI_FORMAT_R8G8_UNORM; *bytes = 2; return 1; }
        if (a->size == 4) { *f = DXGI_FORMAT_R8G8B8A8_UNORM; *bytes = 4; return 1; }
        return 0;
    case 6:                                                                                                     /* CMP 11:11:10 */
        *f = DXGI_FORMAT_R32_UINT; *bytes = 4; return 1;
    case 1:                                                                                                     /* signed short, normalised */
        if (a->size == 1) { *f = DXGI_FORMAT_R16_SNORM; *bytes = 2; return 1; }
        if (a->size == 2) { *f = DXGI_FORMAT_R16G16_SNORM; *bytes = 4; return 1; }
        if (a->size == 4) { *f = DXGI_FORMAT_R16G16B16A16_SNORM; *bytes = 8; return 1; }
        return 0;
    default: return 0;
    }
}
static ID3D11InputLayout *raw_layout(HwVp *hv, const uint32_t *sig)
{
    D3D11_INPUT_ELEMENT_DESC el[16];
    uint32_t i;
    int k;
    for (k = 0; k < hv->nlay; k++)
        if (!memcmp(hv->lay[k].sig, sig, hv->nin * 4)) return hv->lay[k].il;
    if (!hv->blob) return NULL;
    for (i = 0; i < hv->nin; i++) {
        el[i].SemanticName = "TEXCOORD"; el[i].SemanticIndex = i;
        el[i].Format = (DXGI_FORMAT)(sig[i] & 0xFF);
        el[i].InputSlot = sig[i] >> 31;
        el[i].AlignedByteOffset = (sig[i] >> 8) & 0xFFF;
        el[i].InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA; el[i].InstanceDataStepRate = 0;
    }
    k = hv->nlay < 8 ? hv->nlay++ : (hv->laynext++ & 7);
    if (hv->lay[k].il) ID3D11InputLayout_Release(hv->lay[k].il);
    hv->lay[k].il = NULL;
    memcpy(hv->lay[k].sig, sig, hv->nin * 4);
    if (FAILED(ID3D11Device_CreateInputLayout(g_dev, el, hv->nin, ID3D10Blob_GetBufferPointer(hv->blob),
                                              ID3D10Blob_GetBufferSize(hv->blob), &hv->lay[k].il))) {
        hv->lay[k].il = NULL;
        memset(hv->lay[k].sig, 0xFF, sizeof hv->lay[k].sig);
    }
    return hv->lay[k].il;
}
/* (1.9.5) the same for the program's ring-constant variant: one more
 * input, where the batch's per-vertex list starts (an instance attribute) */
static ID3D11InputLayout *raw_layout_p(HwVp *hv, const uint32_t *sig)
{
    D3D11_INPUT_ELEMENT_DESC el[17];
    uint32_t i;
    int k;
    for (k = 0; k < hv->nlayp; k++)
        if (!memcmp(hv->layp[k].sig, sig, hv->nin * 4)) return hv->layp[k].il;
    if (!hv->blobp) return NULL;
    for (i = 0; i < hv->nin; i++) {
        el[i].SemanticName = "TEXCOORD"; el[i].SemanticIndex = i;
        el[i].Format = (DXGI_FORMAT)(sig[i] & 0xFF);
        el[i].InputSlot = sig[i] >> 31;
        el[i].AlignedByteOffset = (sig[i] >> 8) & 0xFFF;
        el[i].InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA; el[i].InstanceDataStepRate = 0;
    }
    el[i].SemanticName = "CBASE"; el[i].SemanticIndex = 0; el[i].Format = DXGI_FORMAT_R32_UINT;
    el[i].InputSlot = 2; el[i].AlignedByteOffset = 0;
    el[i].InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA; el[i].InstanceDataStepRate = 1;
    k = hv->nlayp < 8 ? hv->nlayp++ : (hv->laynextp++ & 7);
    if (hv->layp[k].il) ID3D11InputLayout_Release(hv->layp[k].il);
    hv->layp[k].il = NULL;
    memcpy(hv->layp[k].sig, sig, hv->nin * 4);
    if (FAILED(ID3D11Device_CreateInputLayout(g_dev, el, hv->nin + 1, ID3D10Blob_GetBufferPointer(hv->blobp),
                                              ID3D10Blob_GetBufferSize(hv->blobp), &hv->layp[k].il))) {
        hv->layp[k].il = NULL;
        memset(hv->layp[k].sig, 0xFF, sizeof hv->layp[k].sig);
    }
    return hv->layp[k].il;
}
/* (1.9.5) the batch being gathered (see gpu_batch_raw): written straight
 * into the vertex ring and an index ring of its own, both kept mapped while
 * the batch grows (no Direct3D call touches them meanwhile: every other
 * path sends the batch first) */
static struct {
    int on; HwVp *hv; ID3D11InputLayout *il; UINT stride; int absent;
    uint8_t *vb; uint32_t vbytes, vcap, vb_at;
    uint32_t *ib; uint32_t nidx, icap, ib_at;
    uint32_t draws;
    int pooled; uint32_t ncon;   /* constants from the ring (see g_cp_sets): how many a set */
} g_mb;
static ID3D11Buffer *g_ixr;
static uint32_t g_ixr_cap, g_ixr_pos;   /* in indices */
static int g_mb_skip_targets;
static unsigned g_mb_joined, g_mb_sent;
/* (Claude completo-9, offline audit) Why gathered draws went out, why a draw
 * began a new batch, and why a program draw took the CPU path. Counted only
 * with RECOMP_PERFRT=1 (g_pt_on), and shown in the [PORTPERF-WHY] line. */
enum { PTF_OTHER, PTF_METHOD, PTF_NOTE, PTF_DRAW, PTF_NOJOIN, PTF_PRESENT, PTF_N };
enum { PTJ_MERGE_OFF, PTJ_EMPTY, PTJ_FEEDBACK, PTJ_HV, PTJ_IL, PTJ_STRIDE, PTJ_ABSENT, PTJ_POOLED,
       PTJ_ACTION, PTJ_STATE, PTJ_CONST, PTJ_ICAP, PTJ_VCAP, PTJ_N };
enum { PTO_MODE, PTO_RAW_OFF, PTO_DBG, PTO_HUD, PTO_CPU_RANGE, PTO_NO_HV, PTO_RAW_REJECT, PTO_N };
static unsigned g_ptf_why = PTF_OTHER, g_ptf_n[PTF_N], g_ptf_method[0x800];
static unsigned g_ptj_n[PTJ_N], g_pto_n[PTO_N];
#define PTF_WHY(w) ((void)(g_pt_on > 0 ? (g_ptf_why = (w)) : 0))
#define PTO_COUNT(r) ((void)(g_pt_on > 0 ? g_pto_n[r]++ : 0))
/* (Claude, offline audit 2026-12-07) Why gpu_batch_raw refused a program
 * draw (old path "raw_reject"), and the attribute formats it could not
 * take. Counted only with RECOMP_PERFRT=1, shown in [PORTPERF-RAWREJ]. */
enum { PRR_OTHER, PRR_NIN, PRR_PRIM, PRR_STRIDE_MIX, PRR_NO_OFFSET, PRR_STRIDE, PRR_FORMAT, PRR_ALIGN,
       PRR_RANGE, PRR_SPARSE, PRR_SPAN, PRR_CMP, PRR_LAYOUT, PRR_N };
static unsigned g_prr_why, g_prr_n[PRR_N], g_prr_fmt[8][16];
/* For the "stride" refusals: the stride values, the formats and offset
 * alignment of their inputs, and how many were inline batches. */
static unsigned g_prr_sv[258], g_prr_sfmt[8][16], g_prr_soff[4], g_prr_sinl;
static unsigned g_rrp_draws, g_rrp_verts;   /* repacked raw draws (see RawField) */
#define RAW_REJ(r) do { g_prr_why = (r); return 0; } while (0)
/* One line with the counts since the last call, then zeroes them: the five
 * methods that most often sent the gathered draws. */
static void pt_why_report(FILE *f)
{
    unsigned top[5] = {0}, n = 0;
    char buf[160];
    int at = 0;
    for (unsigned m = 0; m < 0x800; m++) {
        unsigned k;
        if (!g_ptf_method[m]) continue;
        if (n < 5) k = n++;
        else if (g_ptf_method[m] > g_ptf_method[top[4]]) k = 4;
        else continue;
        top[k] = m;
        while (k && g_ptf_method[top[k - 1]] < g_ptf_method[top[k]]) { unsigned t = top[k]; top[k] = top[k - 1]; top[k - 1] = t; k--; }
    }
    buf[0] = 0;
    for (unsigned i = 0; i < n && at < (int)sizeof buf - 24; i++)
        at += snprintf(buf + at, sizeof buf - at, " %04X:%u", top[i] << 2, g_ptf_method[top[i]]);
    fprintf(f, "  [PORTPERF-WHY] flush: method %u note %u draw %u nojoin %u present %u other %u;"
               " nojoin: off %u empty %u feedback %u vp %u layout %u stride %u absent %u pooled %u action %u state %u const %u icap %u vcap %u;"
               " old path: mode %u raw_off %u dbg %u hud %u cpu_range %u no_vp %u raw_reject %u; top methods%s\n",
            g_ptf_n[PTF_METHOD], g_ptf_n[PTF_NOTE], g_ptf_n[PTF_DRAW], g_ptf_n[PTF_NOJOIN], g_ptf_n[PTF_PRESENT], g_ptf_n[PTF_OTHER],
            g_ptj_n[PTJ_MERGE_OFF], g_ptj_n[PTJ_EMPTY], g_ptj_n[PTJ_FEEDBACK], g_ptj_n[PTJ_HV], g_ptj_n[PTJ_IL], g_ptj_n[PTJ_STRIDE],
            g_ptj_n[PTJ_ABSENT], g_ptj_n[PTJ_POOLED], g_ptj_n[PTJ_ACTION], g_ptj_n[PTJ_STATE], g_ptj_n[PTJ_CONST], g_ptj_n[PTJ_ICAP], g_ptj_n[PTJ_VCAP],
            g_pto_n[PTO_MODE], g_pto_n[PTO_RAW_OFF], g_pto_n[PTO_DBG], g_pto_n[PTO_HUD], g_pto_n[PTO_CPU_RANGE], g_pto_n[PTO_NO_HV], g_pto_n[PTO_RAW_REJECT],
            buf[0] ? buf : " -");
    if (g_pto_n[PTO_RAW_REJECT] || g_rff_n[RFF_REJECT]) {
        char fb[256];
        int fa = 0;
        fb[0] = 0;
        for (unsigned t = 0; t < 8; t++)
            for (unsigned s = 0; s < 16; s++)
                if (g_prr_fmt[t][s] && fa < (int)sizeof fb - 24)
                    fa += snprintf(fb + fa, sizeof fb - fa, " t%u/s%u:%u", t, s, g_prr_fmt[t][s]);
        fprintf(f, "  [PORTPERF-RAWREJ] other %u nin %u prim %u stride_mix %u no_offset %u stride %u format %u align %u"
                   " range %u sparse %u span %u cmp %u layout %u; formats%s\n",
                g_prr_n[PRR_OTHER], g_prr_n[PRR_NIN], g_prr_n[PRR_PRIM], g_prr_n[PRR_STRIDE_MIX], g_prr_n[PRR_NO_OFFSET],
                g_prr_n[PRR_STRIDE], g_prr_n[PRR_FORMAT], g_prr_n[PRR_ALIGN], g_prr_n[PRR_RANGE], g_prr_n[PRR_SPARSE],
                g_prr_n[PRR_SPAN], g_prr_n[PRR_CMP], g_prr_n[PRR_LAYOUT], fb[0] ? fb : " -");
        if (g_prr_n[PRR_STRIDE]) {
            char sb[384];
            int sa = 0;
            sb[0] = 0;
            for (unsigned v = 0; v < 258; v++)
                if (g_prr_sv[v] && sa < (int)sizeof sb - 24)
                    sa += snprintf(sb + sa, sizeof sb - sa, " %u:%u", v, g_prr_sv[v]);
            fa = 0; fb[0] = 0;
            for (unsigned t = 0; t < 8; t++)
                for (unsigned s = 0; s < 16; s++)
                    if (g_prr_sfmt[t][s] && fa < (int)sizeof fb - 24)
                        fa += snprintf(fb + fa, sizeof fb - fa, " t%u/s%u:%u", t, s, g_prr_sfmt[t][s]);
            fprintf(f, "  [PORTPERF-RAWSTRIDE] strides%s; formats%s; off&3 %u/%u/%u/%u; inline %u\n",
                    sb[0] ? sb : " -", fb[0] ? fb : " -", g_prr_soff[0], g_prr_soff[1], g_prr_soff[2], g_prr_soff[3], g_prr_sinl);
        }
    }
    if (g_tf_calls) {
        fprintf(f, "  [PORTPERF-XFORM] calls %u verts %u (lit %u); serial calls %u verts %u = %.0f%% of the transform time,"
                   " %.0f ticks/vertex; sizes <8 %u <32 %u <128 %u more %u; fast FF draws %u, generic %u\n",
                g_tf_calls, g_tf_verts, g_tf_lit, g_tf_scalls, g_tf_sverts,
                g_tf_ticks ? 100.0 * g_tf_sticks / g_tf_ticks : 0.0, g_tf_sverts ? (double)g_tf_sticks / g_tf_sverts : 0.0,
                g_tf_size[0], g_tf_size[1], g_tf_size[2], g_tf_size[3], g_ffx_draws, g_ffx_generic);
        g_ffx_draws = g_ffx_generic = 0;
        g_tf_calls = g_tf_verts = g_tf_scalls = g_tf_sverts = g_tf_lit = 0;
        memset(g_tf_size, 0, sizeof g_tf_size); g_tf_ticks = g_tf_sticks = 0;
    }
    {   /* fixed-function draws: read by the card (RAW_FF), or why not */
        unsigned k, t = 0;
        for (k = 0; k < RFF_N; k++) t += g_rff_n[k];
        if (t)
            fprintf(f, "  [PORTPERF-RAWFF] done %u (constants %u); cpu: off %u mode %u lit %u skin %u texgen %u hook %u hud %u"
                       " pending %u failed %u resource %u reject %u; cpu with depth EQUAL %u; shaders %ld\n",
                    g_rff_n[RFF_DONE], g_rff_uploads, g_rff_n[RFF_OFF], g_rff_n[RFF_MODE], g_rff_n[RFF_LIT], g_rff_n[RFF_SKIN],
                    g_rff_n[RFF_TEXGEN], g_rff_n[RFF_HOOK], g_rff_n[RFF_HUD], g_rff_n[RFF_PENDING], g_rff_n[RFF_FAILED],
                    g_rff_n[RFF_RESOURCE], g_rff_n[RFF_REJECT], g_rff_equal, (long)g_ff_n);
        memset(g_rff_n, 0, sizeof g_rff_n); g_rff_uploads = g_rff_equal = 0;
    }
    if (g_rrp_draws) {
        static unsigned last_d, last_v;
        fprintf(f, "  [PORTPERF-REPACK] draws %u verts %u (this window)\n", g_rrp_draws - last_d, g_rrp_verts - last_v);
        last_d = g_rrp_draws; last_v = g_rrp_verts;
    }
    memset(g_prr_n, 0, sizeof g_prr_n); memset(g_prr_fmt, 0, sizeof g_prr_fmt);
    memset(g_prr_sv, 0, sizeof g_prr_sv); memset(g_prr_sfmt, 0, sizeof g_prr_sfmt);
    memset(g_prr_soff, 0, sizeof g_prr_soff); g_prr_sinl = 0;
    memset(g_ptf_n, 0, sizeof g_ptf_n); memset(g_ptf_method, 0, sizeof g_ptf_method);
    memset(g_ptj_n, 0, sizeof g_ptj_n); memset(g_pto_n, 0, sizeof g_pto_n);
}
static UINT g_mb_stride_next;   /* the vertex size of the batch about to begin */
/* (1.9.5) Draws that differ only in their vertex-program constants drawn as
 * one. Each set of constants the batch uses is written into the vertex ring
 * after its vertices, and then, for every vertex, where its draw's set
 * starts; the program's ring variant (HwVp.vsp) reads its constants from
 * there (RING4 / RING1, two views of the vertex ring) instead of the
 * constant buffer. One word after the list holds its base index. The
 * single instance reads that word in slot 2 of the same ring.
 * RECOMP_CONST_JOIN=0: off. */
#define CPOOL_SETS 256
#define CPOOL_RANGES 1024
static float g_cp_sets[CPOOL_SETS * VP_CONSTS][4];   /* set k at k * the program's ncon */
static struct { uint32_t v0, n, set; } g_cp_rng[CPOOL_RANGES];
static uint32_t g_cp_nsets, g_cp_nrng, g_cp_verts;
static ID3D11Buffer *g_cp_views_for;
static ID3D11ShaderResourceView *g_vix_srv4, *g_vix_srv1;
static unsigned g_cp_joined;
static int cpool_enabled(void)
{
    if (g_cpool_on < 0) {
        const char *e = getenv("RECOMP_CONST_JOIN");
        g_cpool_on = !(e && *e == '0');
        D3D11_FEATURE_DATA_D3D11_OPTIONS options = {0};
        g_cpool_ok = g_cpool_on &&
            SUCCEEDED(ID3D11Device_CheckFeatureSupport(g_dev, D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof options)) &&
            options.MapNoOverwriteOnDynamicBufferSRV;
        fprintf(stderr, "  [D3D11] draws differing only in vertex constants drawn as one: %s\n", g_cpool_ok ? "on" : "off");
    }
    return g_cpool_ok;
}
/* The ring's two typed views, made before recording a batch into it. */
static int cpool_views(void)
{
    if (!g_cpool_ok || !g_vix) return 0;
    if (g_cp_views_for == g_vix && g_vix_srv4 && g_vix_srv1) return 1;
    if (g_vix_srv4) { ID3D11ShaderResourceView_Release(g_vix_srv4); g_vix_srv4 = NULL; }
    if (g_vix_srv1) { ID3D11ShaderResourceView_Release(g_vix_srv1); g_vix_srv1 = NULL; }
    g_cp_views_for = NULL;
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC v;
        memset(&v, 0, sizeof v);
        v.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        v.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; v.Buffer.FirstElement = 0; v.Buffer.NumElements = g_vix_cap / 16;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_vix, &v, &g_vix_srv4))) { g_vix_srv4 = NULL; g_cpool_ok = 0; return 0; }
        v.Format = DXGI_FORMAT_R32_UINT; v.Buffer.NumElements = g_vix_cap / 4;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_vix, &v, &g_vix_srv1))) {
            ID3D11ShaderResourceView_Release(g_vix_srv4);
            g_vix_srv4 = g_vix_srv1 = NULL;
            g_cpool_ok = 0;
            return 0;
        }
    }
    {
        ID3D11ShaderResourceView *sv[2] = { g_vix_srv4, g_vix_srv1 };
        ID3D11DeviceContext_VSSetShaderResources(g_ctx, 14, 2, sv);
    }
    g_cp_views_for = g_vix;
    return 1;
}
/* Space for alignment, constant sets, the per-vertex list and its address. */
static uint32_t cpool_extra(uint32_t ncon, uint32_t nsets, uint32_t nverts)
{
    return 16u + nsets * ncon * 16u + (nverts + 1u) * 4u;
}
/* (1.9.5) RECOMP_BASE_VERTEX=1: batches drawn with a base vertex, the ring
 * bound once. Off by default: on an NVIDIA card it made the driver's share
 * of the render thread larger, not smaller. */
static int g_mb_basev = -1;
static int mb_basev(void) { if (g_mb_basev < 0) { const char *e = getenv("RECOMP_BASE_VERTEX"); g_mb_basev = e && *e == '1'; } return g_mb_basev; }
static int gpu_vix_ensure(uint32_t need)
{
    if (!g_vix || g_vix_cap < need) {
        D3D11_BUFFER_DESC d;
        if (g_vix) ID3D11Buffer_Release(g_vix);
        g_vix_cap = need < vix_ring_min() ? vix_ring_min() : need * 2;
        memset(&d, 0, sizeof d);
        d.ByteWidth = g_vix_cap; d.Usage = D3D11_USAGE_DYNAMIC;
        d.BindFlags = D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER | (cpool_enabled() ? D3D11_BIND_SHADER_RESOURCE : 0);
        g_vix_cap = (g_vix_cap + 15) & ~15u; d.ByteWidth = g_vix_cap;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_vix = NULL;
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &d, NULL, &g_vix))) { g_vix_cap = 0; return 0; }
        g_sh.vb = NULL; g_sh.ib = NULL;
        g_vix_pos = g_vix_cap;
    }
    return 1;
}
static int gpu_ixr_ensure(uint32_t need)   /* (indices) */
{
    if (!g_ixr || g_ixr_cap < need) {
        D3D11_BUFFER_DESC d;
        if (g_ixr) ID3D11Buffer_Release(g_ixr);
        g_ixr_cap = need < (2u << 20) ? (2u << 20) : need * 2;
        memset(&d, 0, sizeof d);
        d.ByteWidth = g_ixr_cap * 4; d.Usage = D3D11_USAGE_DYNAMIC;
        d.BindFlags = D3D11_BIND_INDEX_BUFFER;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_ixr = NULL;
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &d, NULL, &g_ixr))) { g_ixr_cap = 0; return 0; }
        g_sh.ib = NULL;
        g_ixr_pos = g_ixr_cap;
    }
    return 1;
}
/* A new batch, with room for at least vneed bytes of vertices and inum
 * indices: both rings mapped at their next free place (from the start,
 * discarded, when the rest is too small). */
static int gpu_mb_begin(uint32_t vneed, uint32_t inum)
{
    D3D11_MAPPED_SUBRESOURCE mv, mi;
    D3D11_MAP md = D3D11_MAP_WRITE_NO_OVERWRITE, mdi = D3D11_MAP_WRITE_NO_OVERWRITE;
    uint32_t vb_at, ib_at;
    if (!gpu_vix_ensure(vneed + 64) || !gpu_ixr_ensure(inum)) return 0;
    /* (1.9.5) at a whole vertex: the batch is drawn with a base vertex, the
     * ring bound once (not at a new offset for every batch) */
    vb_at = (g_mb_stride_next && mb_basev()) ? (g_vix_pos + g_mb_stride_next - 1) / g_mb_stride_next * g_mb_stride_next : (g_vix_pos + 15) & ~15u;
    if (vb_at > g_vix_cap || g_vix_cap - vb_at < vneed + (1u << 20) / 8) { vb_at = 0; md = D3D11_MAP_WRITE_DISCARD; }
    ib_at = g_ixr_pos;
    if (ib_at > g_ixr_cap || g_ixr_cap - ib_at < inum + 4096) { ib_at = 0; mdi = D3D11_MAP_WRITE_DISCARD; }
    {   /* (Claude completo-8) RECOMP_FLIP_LOG=1: where the rings start over (a measure) */
        static int wl = -1;
        if (wl < 0) wl = getenv("RECOMP_FLIP_LOG") != NULL;
        if (wl && (md == D3D11_MAP_WRITE_DISCARD || mdi == D3D11_MAP_WRITE_DISCARD))
            fprintf(stderr, "  [WRAPLOG] draws %u vring %d (pos %u) iring %d (pos %u)\n", s_gpu.draws,
                    md == D3D11_MAP_WRITE_DISCARD, g_vix_pos, mdi == D3D11_MAP_WRITE_DISCARD, g_ixr_pos);
    }
    if (FAILED(gpu_map((ID3D11Resource *)g_vix, md, 0, &mv))) return 0;
    if (FAILED(gpu_map((ID3D11Resource *)g_ixr, mdi, 0, &mi))) {
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_vix, 0);
        return 0;
    }
    g_mb.vb = (uint8_t *)mv.pData + vb_at; g_mb.vb_at = vb_at; g_mb.vcap = g_vix_cap - vb_at;
    g_mb.ib = (uint32_t *)mi.pData + ib_at; g_mb.ib_at = ib_at; g_mb.icap = g_ixr_cap - ib_at;
    g_mb.vbytes = 0; g_mb.nidx = 0; g_mb.draws = 0;
    g_mb.on = 1;
    return 1;
}
static void gpu_mb_flush(void)
{
    UINT stride;
    if (g_pt_on > 0) {
        unsigned why = g_ptf_why;
        g_ptf_why = PTF_OTHER;
        if (g_mb.on) g_ptf_n[why]++;
    }
    if (!g_mb.on) return;
    g_mb.on = 0;
    g_mb_skip_targets = 0;
    PT_T0(pt_f0);
    if (g_mb.pooled && g_mb.nidx) {   /* (1.9.5) the constant sets and the per-vertex list, after the vertices */
        uint32_t off = (g_mb.vbytes + 15) & ~15u, k, j, sb;
        uint8_t *d = g_mb.vb + off;
        rt_copy_wc(d, g_cp_sets, (size_t)g_cp_nsets * g_mb.ncon * 16u);
        sb = (g_mb.vb_at + off) / 16;
        d += (size_t)g_cp_nsets * g_mb.ncon * 16u;
        uint32_t cbase = (g_mb.vb_at + (uint32_t)(d - g_mb.vb)) / 4;
        {
            uint32_t *u = (uint32_t *)d, at = 0;
            for (k = 0; k < g_cp_nrng; k++) {
                uint32_t v = sb + g_cp_rng[k].set * g_mb.ncon;
                for (j = 0; j < g_cp_rng[k].n; j++) _mm_stream_si32((int *)&u[at + j], (int)v);
                at += g_cp_rng[k].n;
            }
            for (; at < g_cp_verts; at++) _mm_stream_si32((int *)&u[at], (int)sb);
            _mm_stream_si32((int *)&u[g_cp_verts], (int)cbase);
            g_mb.vbytes = (uint32_t)((uint8_t *)(u + g_cp_verts + 1) - g_mb.vb);
        }
    }
    _mm_sfence();   /* (the streaming stores of rt_copy_wc, before the card reads them) */
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_vix, 0);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_ixr, 0);
    g_vix_pos = g_mb.vb_at + g_mb.vbytes;
    g_ixr_pos = g_mb.ib_at + g_mb.nidx;
    if (!g_mb.nidx) return;
    if (g_sh.topo != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) {
        ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); g_sh.topo = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    }
    if (g_sh.ib != g_ixr || g_sh.ibfmt != DXGI_FORMAT_R32_UINT) {
        ID3D11DeviceContext_IASetIndexBuffer(g_ctx, g_ixr, DXGI_FORMAT_R32_UINT, 0); g_sh.ib = g_ixr; g_sh.ibfmt = DXGI_FORMAT_R32_UINT;
    }
    stride = g_mb.stride;
    if (g_mb.pooled) {
        ID3D11Buffer *streams[3] = { g_vix, g_mb.absent ? g_vconst : NULL, g_vix };
        UINT strides[3] = { stride, 0, sizeof(uint32_t) };
        UINT offsets[3] = { g_mb.vb_at, 0, g_vix_pos - sizeof(uint32_t) };
        ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 3, streams, strides, offsets);
        g_sh.vb = g_vix; g_sh.vbs = stride; g_sh.vboff = g_mb.vb_at; g_sh.vb1 = streams[1];
        ID3D11DeviceContext_DrawIndexedInstanced(g_ctx, g_mb.nidx, 1, g_mb.ib_at, 0, 0);
    } else {
        int base_vertex = mb_basev() && !(g_mb.vb_at % stride);
        UINT off = base_vertex ? 0 : g_mb.vb_at;
        if (g_sh.vb != g_vix || g_sh.vbs != stride || g_sh.vboff != off) {
            ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &g_vix, &stride, &off);
            g_sh.vb = g_vix; g_sh.vbs = stride; g_sh.vboff = off;
        }
        if (g_mb.absent && g_sh.vb1 != g_vconst) {
            UINT st0 = 0, off0 = 0;
            ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 1, 1, &g_vconst, &st0, &off0);
            g_sh.vb1 = g_vconst;
        }
        ID3D11DeviceContext_DrawIndexed(g_ctx, g_mb.nidx, g_mb.ib_at, base_vertex ? (INT)(g_mb.vb_at / stride) : 0);
    }
    gpu_record_draw_writes();
    g_mb_sent++;
    PT_ADD(PT_FLUSH, pt_f0);
}
/* Offsets can change between draws because each vertex span has already
 * been copied into the host ring. Pooled shaders also own their constants. */
static int gpu_mb_state_compatible(uint32_t changes, int pooled)
{
    const uint32_t allowed = CHG_VERTEX_OFFSETS | (pooled ? CHG_CONST : 0u);
    return (changes & ~allowed) == 0;
}


/* The host renderer submits triangle lists. Inline vertices and raw
 * uploads can use the translated indices without remapping each vertex. */
static uint32_t gpu_expanded_index_count(uint32_t count)
{
    if (count < 3) return 0;
    switch (s_gpu.prim) {
    case NV_PRIM_TRIANGLES: return count - count % 3;
    case NV_PRIM_QUADS: return (count / 4) * 6;
    case NV_PRIM_QUAD_STRIP: return ((count - 2) / 2) * 6;
    case NV_PRIM_TRIANGLE_STRIP:
    case NV_PRIM_TRIANGLE_FAN:
    case NV_PRIM_POLYGON: return (count - 2) * 3;
    default: return 0;
    }
}

/* (0.5.0) RECOMP_FIX_EXPAND_SIMD. Strips, quads and quad strips turned into
 * a triangle list one index at a time. Each step reads four source indices
 * and writes the same six the scalar loop below writes (a shuffle each for the
 * first four and the last two), so the index buffer is identical. Fans and
 * polygons keep the scalar loop. Returns 0 when it did not expand. =0 uses
 * the scalar loops for every primitive again. */
static int gpu_expand_indices_simd(uint32_t *d, uint32_t delta)
{
    const uint32_t *x = s_gpu.idx;
    const uint32_t n = s_gpu.idx_count;
    const __m128i offset = _mm_set1_epi32((int)delta);
    uint32_t i, k = 0;
#define EXPAND6(head, tail) do { \
        __m128i v = _mm_add_epi32(_mm_loadu_si128((const __m128i *)(x + i)), offset); \
        _mm_storeu_si128((__m128i *)(d + k), _mm_shuffle_epi32(v, head)); \
        _mm_storel_epi64((__m128i *)(d + k + 4), _mm_shuffle_epi32(v, tail)); \
        k += 6; \
    } while (0)
    switch (s_gpu.prim) {
    case NV_PRIM_TRIANGLE_STRIP:
        /* triangles i (even) and i+1 (odd): a b c, then c b d */
        for (i = 0; i + 3 < n; i += 2) EXPAND6(_MM_SHUFFLE(2, 2, 1, 0), _MM_SHUFFLE(3, 3, 3, 1));
        if (i + 2 < n) { d[k] = x[i] + delta; d[k + 1] = x[i + 1] + delta; d[k + 2] = x[i + 2] + delta; }
        return 1;
    case NV_PRIM_QUADS:   /* a b c, a c d */
        for (i = 0; i + 3 < n; i += 4) EXPAND6(_MM_SHUFFLE(0, 2, 1, 0), _MM_SHUFFLE(3, 3, 3, 2));
        return 1;
    case NV_PRIM_QUAD_STRIP:   /* a b d, a d c */
        for (i = 0; i + 3 < n; i += 2) EXPAND6(_MM_SHUFFLE(0, 3, 1, 0), _MM_SHUFFLE(3, 3, 2, 3));
        return 1;
    default:
        return 0;
    }
#undef EXPAND6
}

static void gpu_expand_indices_scalar(uint32_t *d, uint32_t nidx, uint32_t delta);

/* (0.5.5 A2) RECOMP_FIX_FLAT_SHADE: a flat draw's triangles with the
 * provoking vertex first (nv2a_flat_tris), the vertex Direct3D 11 takes a
 * nointerpolation colour from. */
typedef struct { uint32_t *d, k, delta; } GpuFlatOut;
static void gpu_flat_put(uint32_t a, uint32_t b, uint32_t c, void *ctx)
{
    GpuFlatOut *o = (GpuFlatOut *)ctx;
    o->d[o->k++] = a + o->delta; o->d[o->k++] = b + o->delta; o->d[o->k++] = c + o->delta;
}

static void gpu_expand_indices(uint32_t *d, uint32_t nidx, uint32_t delta)
{
    static int simd = -1;
    int pv = nv2a_flat_pv();
    if (pv >= 0) {
        GpuFlatOut o;
        o.d = d; o.k = 0; o.delta = delta;
        if (nv2a_flat_tris(s_gpu.idx, s_gpu.idx_count, s_gpu.prim, pv, gpu_flat_put, &o)) return;
    }
    if (simd < 0) simd = xbox_RecompFix("EXPAND_SIMD");
    if (simd && gpu_expand_indices_simd(d, delta)) return;
    gpu_expand_indices_scalar(d, nidx, delta);
}

static void gpu_expand_indices_scalar(uint32_t *d, uint32_t nidx, uint32_t delta)
{
    const uint32_t *x = s_gpu.idx;
    uint32_t n = s_gpu.idx_count, i, k = 0;
#define PUTI(v) (d[k++] = (v) + delta)
    switch (s_gpu.prim) {
    case NV_PRIM_TRIANGLES: {
        const __m128i offset = _mm_set1_epi32((int)delta);
        for (i = 0; nidx - i >= 4; i += 4) {
            __m128i indices = _mm_loadu_si128((const __m128i *)(x + i));
            _mm_storeu_si128((__m128i *)(d + k), _mm_add_epi32(indices, offset));
            k += 4;
        }
        for (; i < nidx; i++) PUTI(x[i]);
        break;
    }
    case NV_PRIM_TRIANGLE_STRIP:
        for (i = 0; i + 2 < n; i++) {
            if (i & 1) { PUTI(x[i+1]); PUTI(x[i]); PUTI(x[i+2]); }
            else       { PUTI(x[i]); PUTI(x[i+1]); PUTI(x[i+2]); }
        }
        break;
    case NV_PRIM_QUADS:
        for (i = 0; i + 3 < n; i += 4) { PUTI(x[i]); PUTI(x[i+1]); PUTI(x[i+2]); PUTI(x[i]); PUTI(x[i+2]); PUTI(x[i+3]); }
        break;
    case NV_PRIM_QUAD_STRIP:
        for (i = 0; i + 3 < n; i += 2) { PUTI(x[i]); PUTI(x[i+1]); PUTI(x[i+3]); PUTI(x[i]); PUTI(x[i+3]); PUTI(x[i+2]); }
        break;
    default:
        for (i = 1; i + 1 < n; i++) { PUTI(x[0]); PUTI(x[i]); PUTI(x[i+1]); }
        break;
    }
#undef PUTI
}

/* INLINE_ARRAY and immediate vertices number their slots consecutively.
 * These topologies reference new indices in order. Quad strips first use
 * vertex 3 before vertex 2, so keep their original slot order. */
static int gpu_try_inline_indices(uint32_t *nverts)
{
    uint32_t count = s_gpu.idx_count;
    if (!s_gpu.inline_active || count > SW3D_CACHE || s_gpu.prim == NV_PRIM_QUAD_STRIP) return 0;
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("RECOMP_INLINE_INDEX_MAP");
        enabled = !(e && strcmp(e, "0") == 0);
    }
    if (!enabled) return 0;
    uint32_t index_count = gpu_expanded_index_count(count);
    if (!index_count) return 0;
    if (s_gpu.prim == NV_PRIM_TRIANGLES) count = index_count;
    if (s_gpu.prim == NV_PRIM_QUADS) count &= ~3u;
    if ((count > g_vidx_cap && !gpu_reserve_vertex_slots(count)) ||
        (index_count > g_idx_cap && !gpu_reserve_indices(index_count))) return 0;
    rt_copy(g_vidx, s_gpu.idx, count * sizeof *g_vidx);
    gpu_expand_indices(g_idx, index_count, 0);
    *nverts = count;
    g_nidx = index_count;
    return 1;
}

/* (Claude, offline audit 2026-12-08) Repacked raw vertices. Obi-Wan's
 * skinned meshes (characters and enemies) use 19- and 47-byte vertices with
 * a three-byte input at an odd offset. Direct3D 11 reads neither in place, so
 * every one of those draws fell to the CPU path (each index hashed to a slot,
 * each attribute of each vertex converted to floats): about ten thousand
 * draws a second in combat, measured with RECOMP_PERFRT=1. Here each distinct
 * input is copied to a four-byte-aligned place of a vertex padded to whole
 * dwords, and a three-component byte or short input gets the fourth
 * component the NV2A supplies (1.0, as fetch_attr returns); the card then
 * converts the formats as for any raw draw.
 * RECOMP_RAW_REPACK=0: the old path for them.
 * RECOMP_RAW_REPACK_CHECK=1 (a test): the first draws are compared, input by
 * input, with what the CPU path would read; see [RAWREPACK-CHECK]. */
typedef struct { uint16_t so, sb, d; uint8_t pad, type, size; } RawField;
static int g_rrp_on = -1, g_rrp_check;
static unsigned g_rrp_bad, g_rrp_checked;
static int raw_repack_on(void)
{
    if (g_rrp_on < 0) {
        const char *e = getenv("RECOMP_RAW_REPACK");
        g_rrp_on = !(e && *e == '0');
        e = getenv("RECOMP_RAW_REPACK_CHECK");
        g_rrp_check = e && *e == '1';
        if (g_rrp_check) fprintf(stderr, "  [RAWREPACK-CHECK] on (repack %s)\n", g_rrp_on ? "on" : "off");
    }
    return g_rrp_on;
}
/* Three-component inputs Direct3D 11 has no format for, read as four. */
static int raw_format3(const VertexAttr *a, DXGI_FORMAT *f, uint32_t *sb, uint32_t *db, uint8_t *pad)
{
    if (a->size != 3) return 0;
    if (a->type == 4) { *f = DXGI_FORMAT_R8G8B8A8_UNORM; *sb = 3; *db = 4; *pad = 1; return 1; }
    if (a->type == 1) { *f = DXGI_FORMAT_R16G16B16A16_SNORM; *sb = 6; *db = 8; *pad = 2; return 1; }
    return 0;
}
static void raw_repack_rows(uint8_t *out, const uint8_t *src, uint32_t k, uint32_t ss, uint32_t ds,
                            const RawField *fl, uint32_t nf)
{
    uint32_t v, j;
    memset(out, 0, (size_t)k * ds);
    for (v = 0; v < k; v++, out += ds, src += ss)
        for (j = 0; j < nf; j++) {
            memcpy(out + fl[j].d, src + fl[j].so, fl[j].sb);
            if (fl[j].pad == 1) out[fl[j].d + 3] = 0xFF;
            else if (fl[j].pad == 2) { out[fl[j].d + 6] = 0xFF; out[fl[j].d + 7] = 0x7F; }
        }
}
/* The same, one output dword at a time: dword j of a vertex is
 * (the four source bytes at s[j] & m[j]) | o[j]. Every output dword of a
 * field starts at a source byte of it (the fields are dword-aligned in the
 * output); m keeps the bytes that are the field's and o is what
 * raw_repack_rows puts in the others (0, or the fourth component). A load
 * can read up to three bytes past a field, still inside the next vertex,
 * so the draw's last vertex goes through raw_repack_rows. */
typedef struct { uint32_t n; uint16_t s[64]; uint32_t m[64], o[64]; } RawOps;
static void raw_ops_build(RawOps *op, uint32_t ds, const RawField *fl, uint32_t nf)
{
    static const uint8_t zero[2048 + 64];   /* (a source vertex: up to 2048 bytes, a field past it) */
    uint8_t c[256];
    uint32_t j, k, n = ds / 4;
    raw_repack_rows(c, zero, 1, 0, ds, fl, nf);
    op->n = n;
    for (k = 0; k < n; k++) { op->s[k] = 0; op->m[k] = 0; memcpy(&op->o[k], c + 4 * k, 4); }
    for (j = 0; j < nf; j++)
        for (k = 0; 4 * k < fl[j].sb; k++) {
            uint32_t valid = fl[j].sb - 4 * k, w = fl[j].d / 4 + k;
            if (valid > 4) valid = 4;
            op->s[w] = (uint16_t)(fl[j].so + 4 * k);
            op->m[w] = valid == 4 ? 0xFFFFFFFFu : (1u << (8 * valid)) - 1u;
            op->o[w] &= ~op->m[w];
        }
}
static void raw_repack_fast(uint8_t *out, const uint8_t *src, uint32_t k, uint32_t ss, uint32_t ds,
                            const RawOps *op)
{
    const uint32_t n = op->n;
    uint32_t v, j;
    for (v = 0; v < k; v++, out += ds, src += ss) {
        uint32_t *d = (uint32_t *)out;
        for (j = 0; j < n; j++) {
            uint32_t x;
            memcpy(&x, src + op->s[j], 4);
            d[j] = (x & op->m[j]) | op->o[j];
        }
    }
}
/* nvert vertices into out (aligned to 4): all but the last fast */
static void raw_repack_any(uint8_t *out, const uint8_t *src, uint32_t nvert, int has_last, uint32_t ss, uint32_t ds,
                           const RawOps *op, const RawField *fl, uint32_t nf)
{
    uint32_t fast;
    if (!nvert) return;
    fast = ss < 4 ? 0 : has_last ? nvert - 1 : nvert;
    raw_repack_fast(out, src, fast, ss, ds, op);
    if (fast + 1 < nvert)   /* (only when ss < 4) */
        raw_repack_rows(out + (size_t)fast * ds, src + (size_t)fast * ss, nvert - fast - 1, ss, ds, fl, nf), fast = nvert - 1;
    if (fast < nvert) raw_repack_rows(out + (size_t)fast * ds, src + (size_t)fast * ss, 1, ss, ds, fl, nf);
}
/* Into the mapped vertex ring (write-combined): built in pieces here first. */
static void raw_repack_wc(uint8_t *dst, const uint8_t *src, uint32_t nvert, uint32_t ss, uint32_t ds,
                          const RawOps *op, const RawField *fl, uint32_t nf)
{
    static __declspec(align(16)) uint8_t buf[16384];
    uint32_t per = (uint32_t)sizeof buf / ds;
    while (nvert) {
        uint32_t k = nvert < per ? nvert : per;
        raw_repack_any(buf, src, k, k == nvert, ss, ds, op, fl, nf);
        rt_copy_wc(dst, buf, (size_t)k * ds);
        dst += (size_t)k * ds; src += (size_t)k * ss; nvert -= k;
    }
}
/* What the input assembler makes of one input of a repacked vertex. */
static void raw_decode(DXGI_FORMAT f, const uint8_t *p, float o[4])
{
    uint32_t i, n = 0;
    o[0] = o[1] = o[2] = 0.0f; o[3] = 1.0f;
    switch (f) {
    case DXGI_FORMAT_R32_FLOAT: n = 1; goto fl;
    case DXGI_FORMAT_R32G32_FLOAT: n = 2; goto fl;
    case DXGI_FORMAT_R32G32B32_FLOAT: n = 3; goto fl;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: n = 4;
    fl: for (i = 0; i < n; i++) memcpy(&o[i], p + 4 * i, 4); break;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
        o[0] = p[2] / 255.0f; o[1] = p[1] / 255.0f; o[2] = p[0] / 255.0f; o[3] = p[3] / 255.0f; break;
    case DXGI_FORMAT_R8_UNORM: n = 1; goto ub;
    case DXGI_FORMAT_R8G8_UNORM: n = 2; goto ub;
    case DXGI_FORMAT_R8G8B8A8_UNORM: n = 4;
    ub: for (i = 0; i < n; i++) o[i] = p[i] / 255.0f; break;
    case DXGI_FORMAT_R16_SNORM: n = 1; goto sn;
    case DXGI_FORMAT_R16G16_SNORM: n = 2; goto sn;
    case DXGI_FORMAT_R16G16B16A16_SNORM: n = 4;
    sn: for (i = 0; i < n; i++) { int16_t s; memcpy(&s, p + 2 * i, 2); o[i] = s < -32767 ? -1.0f : s / 32767.0f; } break;
    case DXGI_FORMAT_R32_UINT: {   /* CMP, as the typed shader variant reads it */
        uint32_t v; memcpy(&v, p, 4);
        int32_t x = (int32_t)(v << 21) >> 21, y = (int32_t)(v << 10) >> 21, z = (int32_t)v >> 22;
        o[0] = (float)x / 1023.0f; o[1] = (float)y / 1023.0f; o[2] = (float)z / 511.0f; break;
    }
    default: o[0] = o[1] = o[2] = o[3] = -12345.0f; break;
    }
}
static void raw_repack_check(const uint8_t *regs, uint32_t nin, const uint32_t *sig, const uint8_t *rsrc,
                             uint32_t mn, uint32_t nvert, uint32_t ss, uint32_t ds, const RawOps *op,
                             const RawField *fl, uint32_t nf)
{
    static uint8_t *row;
    uint32_t k = nvert < 256 ? nvert : 256, v, i, c;
    if (!row && !(row = (uint8_t *)malloc(256 * 256))) return;
    if (ds > 256 || !k) return;
    raw_repack_any(row, rsrc, k, k == nvert, ss, ds, op, fl, nf);   /* (what the draw got) */
    vertex_fetch_prepare();
    for (v = 0; v < k; v++)
        for (i = 0; i < nin; i++) {
            float ref[4], got[4];
            if (sig[i] >> 31) continue;
            fetch_attr_any(regs[i], mn + v, ref);
            raw_decode((DXGI_FORMAT)(sig[i] & 0xFF), row + (size_t)v * ds + ((sig[i] >> 8) & 0xFFF), got);
            g_rrp_checked++;
            for (c = 0; c < 4; c++) {
                float d = ref[c] - got[c];
                if (d < 0) d = -d;
                if (d > 1e-4f * (1.0f + (ref[c] < 0 ? -ref[c] : ref[c]))) {
                    if (g_rrp_bad++ < 8)
                        fprintf(stderr, "  [RAWREPACK-CHECK] MISMATCH reg %u vertex %u comp %u: cpu %g repack %g (fmt %u off %u stride %u->%u)\n",
                                regs[i], mn + v, c, ref[c], got[c], sig[i] & 0xFF, (sig[i] >> 8) & 0xFFF, ss, ds);
                    break;
                }
            }
        }
    if (g_rrp_draws % 500 == 0)
        fprintf(stderr, "  [RAWREPACK-CHECK] draws %u verts %u inputs compared %u mismatches %u\n",
                g_rrp_draws, g_rrp_verts, g_rrp_checked, g_rrp_bad);
}

static int gpu_batch_raw(HwVp *hv)
{
    static const uint8_t *mem;
    uint32_t n = s_gpu.idx_count, i, lo = UINT32_MAX, stride = 0, span = 0;
    uint32_t sig[16], nvert, vbytes, nidx = 0, packed_inputs = 0;
    const uint8_t *src;
    int absent = 0, pooled;
    const uint32_t skip = hv->skip;   /* inputs its shader never reads */
    ID3D11InputLayout *il;
    g_prr_why = PRR_OTHER;
    if (!hv->nin || !hv->blob || n < 3) RAW_REJ(PRR_NIN);
    if (s_gpu.prim < NV_PRIM_TRIANGLES || s_gpu.prim > NV_PRIM_POLYGON) RAW_REJ(PRR_PRIM);
    /* the inputs: one stream (the title's interleaved vertex), plus the constant one */
    for (i = 0; i < hv->nin; i++) {
        const VertexAttr *a = &s_gpu.attr[hv->inreg[i]];
        if (!a->size || !a->stride || (skip >> i & 1)) { absent = 1; continue; }
        if (!stride) stride = a->stride; else if (a->stride != stride) RAW_REJ(PRR_STRIDE_MIX);
        if (s_gpu.inline_active ? 0 : !a->offset) RAW_REJ(PRR_NO_OFFSET);
        if (a->offset < lo) lo = a->offset;
    }
    /* (a vertex Direct3D 11 cannot read in place: repacked, see RawField) */
    int repack = stride && stride <= 2048 && (stride & 3) && raw_repack_on();
    if (!stride || ((stride & 3) && !repack) || stride > 2048) {
        if (g_pt_on > 0) {
            g_prr_sv[stride > 256 ? 257 : stride]++;
            if (s_gpu.inline_active) g_prr_sinl++;
            for (i = 0; i < hv->nin; i++) {
                const VertexAttr *a = &s_gpu.attr[hv->inreg[i]];
                if (!a->size || !a->stride || (skip >> i & 1)) continue;
                g_prr_sfmt[a->type & 7][a->size & 15]++;
                g_prr_soff[(a->offset - lo) & 3]++;
            }
        }
        RAW_REJ(PRR_STRIDE);
    }
    RawField fl[16];
    uint32_t nf = 0, ds = 0, fi[16];
    uint8_t regs[16];
    const uint32_t nin0 = hv->nin;
    if (nin0 > 16) RAW_REJ(PRR_NIN);
    for (i = 0; i < hv->nin; i++) {
        const VertexAttr *a = &s_gpu.attr[hv->inreg[i]];
        DXGI_FORMAT f; uint32_t b, db, o, j; uint8_t pad = 0;
        regs[i] = (uint8_t)hv->inreg[i];
        fi[i] = 0;
        if (!a->size || !a->stride || (skip >> i & 1)) { sig[i] = (1u << 31) | DXGI_FORMAT_R32G32B32A32_FLOAT; continue; }
        if (raw_format(a, &f, &b)) db = b;
        else if (raw_repack_on() && raw_format3(a, &f, &b, &db, &pad)) repack = 1;
        else {
            if (g_pt_on > 0) g_prr_fmt[a->type & 7][a->size & 15]++;
            RAW_REJ(PRR_FORMAT);
        }
        if (a->type == 6) packed_inputs |= 1u << hv->inreg[i];
        o = a->offset - lo;
        if (o >= stride || b > stride - o) RAW_REJ(PRR_ALIGN);
        if (o & 3) { if (!raw_repack_on()) RAW_REJ(PRR_ALIGN); repack = 1; }
        if (o + b > span) span = o + b;
        sig[i] = (o << 8) | (uint32_t)f;
        /* its repacked place: one for each distinct input */
        for (j = 0; j < nf; j++)
            if (fl[j].so == o && fl[j].type == a->type && fl[j].size == a->size) break;
        if (j == nf) {
            fl[nf].so = (uint16_t)o; fl[nf].sb = (uint16_t)b; fl[nf].d = (uint16_t)ds; fl[nf].pad = pad;
            fl[nf].type = (uint8_t)a->type; fl[nf].size = (uint8_t)a->size;
            ds += (db + 3) & ~3u; nf++;
        }
        fi[i] = j;
    }
    if (repack)
        for (i = 0; i < hv->nin; i++)
            if (!(sig[i] >> 31)) sig[i] = ((uint32_t)fl[fi[i]].d << 8) | (sig[i] & 0xFF);
    /* the vertices the draw uses */
    DrawIndexRange range = draw_index_range();
    uint32_t mn = range.min, mx = range.max;
    if (mx - mn >= 65536 * 4) RAW_REJ(PRR_RANGE);
    nvert = mx - mn + 1;
    if (nvert > 4 * n + 256) RAW_REJ(PRR_SPARSE);  /* sparse indices: pack only the vertices used */
    vbytes = (nvert - 1) * stride + span;
    uint64_t at = (uint64_t)lo + (uint64_t)mn * stride;
    if (s_gpu.inline_active) {
        if (at + vbytes > (uint64_t)s_gpu.inline_count * 4) RAW_REJ(PRR_SPAN);
        src = (const uint8_t *)s_gpu.inline_buf + (size_t)at;
    } else {
        if (!tt_guest_span_valid(at, vbytes)) RAW_REJ(PRR_SPAN);
        if (!mem) mem = (const uint8_t *)xbox_GetMemoryOffset();
        src = mem + (size_t)at;
    }
    /* A repacked draw reads its vertices here, not through rt_copy_wc: the
     * BLOCKRES copy of them when the title has one (as rt_copy_wc would). */
    uint32_t sstride = stride;
    const uint8_t *rsrc = src;
    if (repack) {
        if (!ds || ds > 256) RAW_REJ(PRR_STRIDE);
        if (s_snapshot_reading && !s_gpu.inline_active) {
            size_t cnt = vbytes;
            const uint8_t *piece = blockres_snapshot_piece(src, &cnt);
            if (cnt == vbytes) rsrc = piece;
            else {
                static uint8_t *tmp;
                static size_t tmpcap;
                if (vbytes > tmpcap) {
                    free(tmp);
                    tmpcap = vbytes < 65536 ? 65536 : (size_t)vbytes * 2;
                    if (!(tmp = (uint8_t *)malloc(tmpcap))) { tmpcap = 0; RAW_REJ(PRR_STRIDE); }
                }
                blockres_snapshot_copy(tmp, src, vbytes);
                rsrc = tmp;
            }
        }
        stride = ds;   /* from here on, the vertex the card reads */
    }
    if (packed_inputs) {
        static int packed_on = -1;
        if (packed_on < 0) packed_on = xbox_RecompFix("RAW_CMP");
        if (!packed_on || hv->ff) RAW_REJ(PRR_CMP);
        hv = hwvp_lookup(packed_inputs);
        if (!hv) RAW_REJ(PRR_CMP);
    }
    pooled = cpool_enabled() && hv->vsp && hv->blobp;
    il = pooled ? raw_layout_p(hv, sig) : NULL;
    if (!il) { pooled = 0; il = raw_layout(hv, sig); }
    if (!il) RAW_REJ(PRR_LAYOUT);
    nidx = gpu_expanded_index_count(n);
    if (!nidx) return 1;
    /* Combine compatible draws as a triangle list. Strips and fans are
     * expanded with their original order and winding. The batch goes out
     * before a draw that needs another pipeline or an ordering operation. */
    {
        static int merge = -1;
        int join;
        if (merge < 0) merge = !getenv("RECOMP_NO_MERGE");
        join = merge && g_mb.on && !g_stg_feedback && g_mb.hv == hv && g_mb.il == il && g_mb.stride == stride
            && g_mb.absent == absent && g_mb.pooled == pooled && g_mb.nidx + nidx <= g_mb.icap
            && gpu_mb_state_compatible(s_last_chg, pooled);
        if (join && !pooled)
            join = g_mb.vbytes + nvert * stride <= g_mb.vcap;
        else if (join) {
            join = g_cp_nsets < CPOOL_SETS && g_cp_nrng < CPOOL_RANGES
                && g_mb.vbytes + nvert * stride + cpool_extra(g_mb.ncon, g_cp_nsets + 1, g_cp_verts + nvert) <= g_mb.vcap;
            if (join && (s_last_chg & CHG_CONST) && !g_cp_joined++) {
                static int once;
                if (!once++) fprintf(stderr, "  [D3D11] first draw joined across a constant change\n");
            }
        }
        static int dbg = -1;   /* testing: RECOMP_MB_DBG=1 -- why unchanged draws did not join */
        if (dbg < 0) dbg = getenv("RECOMP_MB_DBG") != NULL;
        if (!join && dbg && gpu_mb_state_compatible(s_last_chg, pooled)) {
            static unsigned r[8], c;
            r[!g_mb.on ? 0 : g_mb.hv != hv ? 1 : g_mb.il != il ? 2 : g_mb.stride != stride ? 3 : g_mb.absent != absent ? 4 : s_3d.stencil_test ? 5 : 6]++;
            if (++c % 200 == 0) fprintf(stderr, "  [MBDBG] joined %u off %u hv %u il %u stride %u absent %u stencil %u size %u\n", g_mb_joined, r[0], r[1], r[2], r[3], r[4], r[5], r[6]);
        }
        if (!join && g_pt_on > 0) {
            uint32_t bad = s_last_chg & ~(CHG_VERTEX_OFFSETS | (pooled ? CHG_CONST : 0u));
            g_ptj_n[!merge ? PTJ_MERGE_OFF : !g_mb.on ? PTJ_EMPTY : g_stg_feedback ? PTJ_FEEDBACK
                : g_mb.hv != hv ? PTJ_HV : g_mb.il != il ? PTJ_IL : g_mb.stride != stride ? PTJ_STRIDE
                : g_mb.absent != absent ? PTJ_ABSENT : g_mb.pooled != pooled ? PTJ_POOLED
                : (bad & CHG_ACTION) ? PTJ_ACTION : (bad & CHG_STATE) ? PTJ_STATE : bad ? PTJ_CONST
                : g_mb.nidx + nidx > g_mb.icap ? PTJ_ICAP : PTJ_VCAP]++;
            g_ptf_why = PTF_NOJOIN;
        }
        if (!join) {
            int kept, deferred_targets = g_mb_skip_targets;
            gpu_mb_flush();
            if (deferred_targets) {
                int need_depth = s_3d.depth_test || s_3d.stencil_test;
                if (!gpu_bind_targets(need_depth) || !gpu_set_raster()) return 1;
            }
            /* A buffered draw cannot fall back after it has consumed guest
             * vertices and joined other draws. Acquire the pooled views first. */
            if (pooled && (!gpu_vix_ensure(nvert * stride +
                    cpool_extra(hv->ncon ? hv->ncon : 1, 1, nvert) + 64) || !cpool_views())) {
                pooled = 0;
                il = raw_layout(hv, sig);
                if (!il) return 0;
            }
            if (!pooled) {
                PT_T0(pt_c0);
                if (!hv->ff) gpu_vp_constants();
                else if (!rawff_constants()) return 0;
                PT_ADD(PT_VPC, pt_c0);
            }
            if (shadow_hook()) return 1;
            { PT_T0(pt_s0); kept = gpu_stages(); PT_ADD(PT_STAGES, pt_s0); }
            {
                PT_T0(pt_d0);
                gpu_set_blend(0);
                gpu_set_depth(g_cur_ds != NULL);
                if (!kept || !g_ps_cur) g_ps_cur = hwps_lookup(&g_pskey);
                gpu_ps_log();
                gpu_bind_pipe2(il, NULL, 0, pooled ? hv->vsp : hv->vs, g_ps_cur, NULL);   /* (shaders, layout, constant buffers) */
                PT_ADD(PT_SUBMIT, pt_d0);
            }
            g_mb_stride_next = stride;
            if (!gpu_mb_begin(nvert * stride + (pooled ? cpool_extra(hv->ncon ? hv->ncon : 1, 1, nvert) : 0), nidx)) return 0;
            g_mb.hv = hv; g_mb.il = il; g_mb.stride = stride; g_mb.absent = absent;
            g_mb.pooled = pooled; g_cp_nsets = g_cp_nrng = g_cp_verts = 0;
            g_mb.ncon = hv->ncon ? hv->ncon : 1;
        } else g_mb_joined++;
    }
    {   PT_T0(pt_r0);
        uint32_t base = g_mb.vbytes / stride, add = nvert * stride;
        if (repack) {
            static RawOps op;   /* (kept while the layout repeats) */
            static RawField ofl[16];
            static uint32_t onf, ods;
            uint32_t q = nf == onf && stride == ods;
            for (i = 0; q && i < nf; i++)
                q = fl[i].so == ofl[i].so && fl[i].sb == ofl[i].sb && fl[i].d == ofl[i].d && fl[i].pad == ofl[i].pad;
            if (!q) {
                raw_ops_build(&op, stride, fl, nf);
                for (i = 0; i < nf; i++) ofl[i] = fl[i];
                onf = nf; ods = stride;
            }
            raw_repack_wc(g_mb.vb + g_mb.vbytes, rsrc, nvert, sstride, stride, &op, fl, nf);
            g_rrp_draws++; g_rrp_verts += nvert;
            if (g_rrp_check && g_rrp_draws <= 5000)
                raw_repack_check(regs, nin0, sig, rsrc, mn, nvert, sstride, stride, &op, fl, nf);
        } else {
            rt_copy_wc(g_mb.vb + g_mb.vbytes, src, vbytes);
            if (add > vbytes) memset(g_mb.vb + g_mb.vbytes + vbytes, 0, add - vbytes);
        }
        g_mb.vbytes += add;
        gpu_expand_indices(g_mb.ib + g_mb.nidx, nidx, base - mn);
        g_mb.nidx += nidx;
        g_mb.draws++;
        if (g_mb.pooled) {   /* (1.9.5) this draw's constants: a new set when they changed */
            uint32_t nv = add / stride;
            if (!g_cp_nsets || (s_last_chg & CHG_CONST)) { rt_copy(g_cp_sets[g_cp_nsets * g_mb.ncon], s_3d.c, (size_t)g_mb.ncon * 16u); g_cp_nsets++; }
            if (g_cp_nrng && g_cp_rng[g_cp_nrng - 1].set == g_cp_nsets - 1) g_cp_rng[g_cp_nrng - 1].n += nv;
            else { g_cp_rng[g_cp_nrng].v0 = g_cp_verts; g_cp_rng[g_cp_nrng].n = nv; g_cp_rng[g_cp_nrng].set = g_cp_nsets - 1; g_cp_nrng++; }
            g_cp_verts += nv;
        }
        PT_ADD(PT_RAW, pt_r0);
    }
    s_gpu.tris_drawn += nidx / 3;
    s_gpu.drawn_offset = s_gpu.color_offset;
    s_3d.verts += nvert;
    if (!hv->ff) g_hwvp_stat_hw++;
    if (packed_inputs) g_hwvp_stat_packed++;
    g_pt_raw_n++;
    return 1;
}
static int raw_enabled(void)
{
    if (g_raw_on < 0) {
        const char *e = getenv("RECOMP_RAW_VERTS");
        UINT fs = 0;
        static const float one[4] = { 0, 0, 0, 1 };
        D3D11_BUFFER_DESC d; D3D11_SUBRESOURCE_DATA sd;
        g_raw_on = !(e && atoi(e) == 0);
        if (g_raw_on) {
            g_raw_bgra = SUCCEEDED(ID3D11Device_CheckFormatSupport(g_dev, DXGI_FORMAT_B8G8R8A8_UNORM, &fs))
                         && (fs & D3D11_FORMAT_SUPPORT_IA_VERTEX_BUFFER);
            memset(&d, 0, sizeof d); memset(&sd, 0, sizeof sd);
            d.ByteWidth = 16; d.Usage = D3D11_USAGE_IMMUTABLE; d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            sd.pSysMem = one;
            if (FAILED(ID3D11Device_CreateBuffer(g_dev, &d, &sd, &g_vconst))) g_raw_on = 0;
        }
        fprintf(stderr, "  [D3D11] vertex data straight to the graphics card: %s (D3DCOLOR inputs %s)\n",
                g_raw_on ? "on" : "off", g_raw_bgra ? "too" : "on the old path");
    }
    return g_raw_on;
}

static int gpu_hud_piece_bounds(float left, float right, float top, float bottom)
{
    float width = right - left, height = bottom - top;
    /* A full-height strip can be narrow enough to fit the HUD area test.
     * The strips of a screen effect have to stay adjacent in widescreen. */
    if (top <= 2.0f && bottom >= 478.0f) return 0;
    return width > 0 && height > 0 && width < 400.0f && width * height < 0.2f * 640.0f * 480.0f;
}

static int gpu_hud_control_hint_icon(float left, float right, float top, float bottom)
{
    /* The tutorial draws the control icon on a 64x64 quad at (64, 48)
     * in the Xbox viewport. The visible ring occupies only part of it.
     * Keep its authored X relative to the caption and narrow the quad
     * about that center. Edge grouping slides the ring onto the border. */
    return fabsf(left - 64.0f) < 1.0f && fabsf(right - 128.0f) < 1.0f &&
           fabsf(top - 48.0f) < 1.0f && fabsf(bottom - 112.0f) < 1.0f;
}

static int gpu_wide_hud(void)
{
    extern volatile int xbox_frontend_hint;
    return g_aspect > 1.34f && !xbox_opening_crawl && xbox_frontend_hint != 1 &&
           (g_wide_prev || (g_frame_3d && g_ws_cam_tick != 0));
}

static int gpu_dialogue_hud_piece(float left, float right, float top, float bottom)
{
    /* The radio starts with the left half of its icon. Its panel then grows
     * across the centre as text is revealed. All parts share the 4:3 centre
     * anchor from the first draw, including the wide panel background. */
    if (!g_dialogue_hud && fabsf(left - 35.4f) < 1.0f && fabsf(right - 93.0f) < 1.0f &&
        fabsf(top - 65.0f) < 1.0f && fabsf(bottom - 129.0f) < 1.0f)
        g_dialogue_hud = 1;
    return g_dialogue_hud && left >= 34.0f && right <= 592.0f &&
           top >= 60.0f && bottom <= 135.0f;
}

static int gpu_hash_indices(uint32_t *nverts)
{
    uint32_t i, n = s_gpu.idx_count;
    if (!g_slot) {
        uint32_t *slots = (uint32_t *)calloc(SW3D_CACHE * 2, sizeof *slots);
        uint32_t *generations = (uint32_t *)calloc(SW3D_CACHE, sizeof *generations);
        if (!slots || !generations) {
            free(slots);
            free(generations);
            return 0;
        }
        g_slot = slots;
        g_slot_gen = generations;
    }
    /* Only the legacy CPU-side index pass uses this cache. Clear the
     * stamps on wrap instead of reusing a previous draw's slots. */
    if (!++g_gen) {
        memset(g_slot_gen, 0, SW3D_CACHE * sizeof *g_slot_gen);
        g_gen = 1;
    }
    {   /* (0.5.5 A2) RECOMP_FIX_FLAT_SHADE: provoking vertex first */
        int pv = nv2a_flat_pv();
        if (pv >= 0) return nv2a_flat_tris(s_gpu.idx, n, s_gpu.prim, pv, gpu_tri_cb, nverts);
    }
    switch (s_gpu.prim) {
    case NV_PRIM_TRIANGLES:
        for (i = 0; i + 2 < n; i += 3) gpu_tri(s_gpu.idx[i], s_gpu.idx[i+1], s_gpu.idx[i+2], nverts);
        break;
    case NV_PRIM_TRIANGLE_STRIP:
        for (i = 0; i + 2 < n; i++) {
            if (i & 1) gpu_tri(s_gpu.idx[i+1], s_gpu.idx[i], s_gpu.idx[i+2], nverts);
            else       gpu_tri(s_gpu.idx[i], s_gpu.idx[i+1], s_gpu.idx[i+2], nverts);
        }
        break;
    case NV_PRIM_TRIANGLE_FAN:
    case NV_PRIM_POLYGON:
        for (i = 1; i + 1 < n; i++) gpu_tri(s_gpu.idx[0], s_gpu.idx[i], s_gpu.idx[i+1], nverts);
        break;
    case NV_PRIM_QUADS:
        for (i = 0; i + 3 < n; i += 4) {
            gpu_tri(s_gpu.idx[i], s_gpu.idx[i+1], s_gpu.idx[i+2], nverts);
            gpu_tri(s_gpu.idx[i], s_gpu.idx[i+2], s_gpu.idx[i+3], nverts);
        }
        break;
    case NV_PRIM_QUAD_STRIP:
        for (i = 0; i + 3 < n; i += 2) {
            gpu_tri(s_gpu.idx[i], s_gpu.idx[i+1], s_gpu.idx[i+3], nverts);
            gpu_tri(s_gpu.idx[i], s_gpu.idx[i+3], s_gpu.idx[i+2], nverts);
        }
        break;
    default:
        return 0;
    }
    return 1;
}

/* Claude completo-9 (2026-12-12), issue #16: points, as square sprites.
 * Jin'ha's rain is one fixed-function batch of 10000 points (position only,
 * POINT_PARAMS_ENABLE and POINT_SMOOTH_ENABLE = point sprites on), its streak
 * texture on stage 3 -- the stage that gets the sprite's coordinates on the
 * NV2A; the combiner reads t3 alone. No backend drew points, so the rain was
 * heard and never seen. The size is what the title's D3D (sub_0036D5A0)
 * programs: POINT_PARAMS p0..p2 = A, B, C times k^2 with
 * k = (max - min) / (height * POINTSIZE), p3..p5 = max - min,
 * p6 = -min / (max - min), p7 = min; so
 *   size = clamp(1 / sqrt(p0 + p1 d + p2 d^2) + p6, 0, 1) * p3 + p7
 * is D3D's POINTSIZE * height * sqrt(1 / (A + B d + C d^2)) clamped to
 * [min, max], d the eye distance (model-view 0x0480). Without scaling the size
 * is POINT_SIZE (0x043C) in 1/8 pixels (D3D writes POINTSIZE * 8). Pixels are
 * the guest surface's, which the render scale then scales. Vertex-program
 * points (their size is the program's oPts) are still not drawn.
 * RECOMP_FIX_POINTS=0 drops points again. */
static float *g_psz;
static uint32_t g_psz_cap;
static int gpu_points(uint32_t *nverts_out)
{
    const uint32_t n = s_gpu.idx_count;
    const float *mv = (const float *)&s_ffr[0x0480 / 4];
    const float *pp = (const float *)&s_ffr[0x0A30 / 4];
    const int scaled = s_ffr[0x0318 / 4] != 0, sprite = s_ffr[0x031C / 4] != 0;
    const float fixed = (float)(s_ffr[0x043C / 4] & 0x1FF) / 8.0f;
    /* Points are never culled: gpu_set_raster binds no culling for them, so
     * one quad each (both windings drew them twice with RECOMP_GPU_NOCULL). */
    const int both = 0;
    uint32_t k, nv = 0, j;
    {   /* each kind of point batch once in the log (mode, stage 3 texture) */
        static uint32_t seen[32]; static int ns;
        uint32_t key = (s_3d.mode << 30) ^ (s_stage[3].enabled ? s_stage[3].t.offset : 0) ^ (sprite << 29) ^ (scaled << 28);
        int q;
        for (q = 0; q < ns && seen[q] != key; q++) {}
        if (q == ns && ns < 32) {
            seen[ns++] = key;
            fprintf(stderr, "  [POINTS] frame %u: %u points, %s, sprite %d scaled %d size %u/8 t3 %08X%s\n",
                    g_present_n, n, s_3d.mode ? "vertex program" : "fixed function", sprite, scaled,
                    s_ffr[0x043C / 4] & 0x1FF, s_stage[3].enabled ? s_stage[3].t.offset : 0,
                    s_3d.mode ? " (not drawn)" : "");
        }
    }
    if (s_3d.mode != 0 || !n) return 0;
    if (n > g_vidx_cap && !gpu_reserve_vertex_slots(n)) return 0;
    rt_copy(g_vidx, s_gpu.idx, n * sizeof *g_vidx);
    if (!gpu_transform_all(n)) return 0;
    if (4 * n > g_verts_cap) {
        uint32_t nc = g_verts_cap ? g_verts_cap : 4096;
        GVert *nvp;
        while (nc < 4 * n) nc *= 2;
        nvp = (GVert *)realloc(g_verts, nc * sizeof(GVert));
        if (!nvp) return 0;
        g_verts = nvp; g_verts_cap = nc;
    }
    if (n > g_psz_cap) {
        float *ns = (float *)realloc(g_psz, n * sizeof *g_psz);
        if (!ns) return 0;
        g_psz = ns; g_psz_cap = n;
    }
    if (n * (both ? 12u : 6u) > g_idx_cap && !gpu_reserve_indices(n * (both ? 12u : 6u))) return 0;
    for (k = 0; k < n; k++) {
        float size = fixed;
        if (!g_vok[k] || !(g_verts[k].p[3] > 0.0f)) continue;   /* behind the eye */
        if (scaled) {
            float P[4], e[4], d, q, f;
            int i;
            fetch_attr_any(0, g_vidx[k], P);
            for (i = 0; i < 4; i++) e[i] = mv[4*i] * P[0] + mv[4*i+1] * P[1] + mv[4*i+2] * P[2] + mv[4*i+3] * P[3];
            if (e[3] != 0.0f && e[3] != 1.0f) { e[0] /= e[3]; e[1] /= e[3]; e[2] /= e[3]; }
            d = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
            q = pp[0] + pp[1] * d + pp[2] * d * d;
            f = (q > 0.0f ? 1.0f / sqrtf(q) : 1.0f) + pp[6];
            if (!(f > 0.0f)) f = 0.0f; else if (f > 1.0f) f = 1.0f;
            size = f * pp[3] + pp[7];
            /* (0.5.5) the hardware's largest point is 63.875 px (9.3 fixed
             * point; xemu #2529): a raindrop next to the camera stays a drop */
            if (size > 63.875f) size = 63.875f;
        }
        if (!(size > 0.0f)) continue;
        if (nv != k) g_verts[nv] = g_verts[k];
        g_psz[nv++] = size;
    }
    /* Spread each point into its four corners, from the last so nothing
     * not yet read is overwritten (point j goes to 4j..4j+3, 4j >= j). */
    g_nidx = 0;
    for (j = nv; j-- > 0; ) {
        const GVert c = g_verts[j];
        const float h = g_psz[j] * 0.5f * c.p[3];
        int q;
        for (q = 0; q < 4; q++) {
            GVert *g = &g_verts[4 * j + q];
            *g = c;
            g->p[0] += (q & 1) ? h : -h;
            g->p[1] += (q & 2) ? h : -h;   /* window y grows downwards: v 0 at the top */
            if (sprite) {
                g->t[3][0] = (q & 1) ? 1.0f : 0.0f; g->t[3][1] = (q & 2) ? 1.0f : 0.0f;
                g->t[3][2] = 0.0f; g->t[3][3] = 1.0f;
            }
        }
    }
    for (j = 0; j < nv; j++) {
        const uint32_t b = 4 * j;
        g_idx[g_nidx++] = b; g_idx[g_nidx++] = b + 1; g_idx[g_nidx++] = b + 2;
        g_idx[g_nidx++] = b + 2; g_idx[g_nidx++] = b + 1; g_idx[g_nidx++] = b + 3;
        if (both) {
            g_idx[g_nidx++] = b; g_idx[g_nidx++] = b + 2; g_idx[g_nidx++] = b + 1;
            g_idx[g_nidx++] = b + 2; g_idx[g_nidx++] = b + 3; g_idx[g_nidx++] = b + 1;
        }
    }
    *nverts_out = 4 * nv;
    return nv != 0;
}

/* Obi-Wan's HUD also uses the fixed-function screen-space matrix: its basis
 * and the depth state, checked before touching any 2D vertices. */
static int gpu_ff_screen_space(int need_depth)
{
    const float *m = s_3d.composite;
    return s_3d.mode == 0 && !need_depth && !s_ffr[0x0314 / 4] &&
           m[0] == 1.0f && m[5] == 1.0f && m[1] == 0.0f && m[2] == 0.0f && m[4] == 0.0f && m[6] == 0.0f &&
           m[12] == 0.0f && m[13] == 0.0f && m[14] == 0.0f && m[15] == 1.0f;
}

#include "nv2a_d3d11_light.inc" /* (Claude completo-9, 2026-12-22) optional lighting */

/* (Claude completo-9, 2026-12-21) RECOMP_FIX_RAW_FF: fixed-function draws by
 * the route of the vertex programs. The card reads the title's own vertices
 * with a generated shader (rawff_lookup) and equal neighbours are joined,
 * instead of fetching, transforming and re-uploading each vertex here
 * (~13 us a draw in mission 19, ~2 us by this route). What it does not
 * cover -- lit draws, skinning, normal/reflection/sphere texgen, the widened
 * HUD, the test hooks -- keeps the CPU path. =0: every one of them does.
 * Returns 1 when the draw is done. */
static int rawff_wanted(void)
{
    if (g_rff_on < 0) g_rff_on = xbox_RecompFix("RAW_FF");
    return g_rff_on;
}
static int gpu_batch_rawff(int need_depth)
{
    static int hud = -1, hook = -1;
    int why = RFF_DONE;
    HwVp *hv = NULL;
    uint32_t va0 = s_gpu.attr[0].offset | 0x80000000u;
    if (hud < 0) hud = getenv("RECOMP_HUD_STRETCH") == NULL;
    if (hook < 0) hook = getenv("RECOMP_BIGTRI") || getenv("RECOMP_GPU_MARK") || getenv("RECOMP_GPU_NULL") ||
                         getenv("RECOMP_REPLAY") || getenv("RECOMP_GPU_SPLIT_VI") || gpu_cached_option(10) || gpu_overlay_trace();
    if (!rawff_wanted()) why = RFF_OFF;
    else if (s_3d.mode != 0) why = RFF_MODE;
    else if (hook || (xbox_gpu_cpu_hi && va0 >= xbox_gpu_cpu_lo && va0 < xbox_gpu_cpu_hi)) why = RFF_HOOK;
    else if (hud && gpu_ff_screen_space(need_depth) && gpu_wide_hud()) why = RFF_HUD;
    else hv = rawff_lookup(&why);
    if (hv) {
        if (gpu_batch_raw(hv)) { if (g_pt_on > 0) g_rff_n[RFF_DONE]++; return 1; }
        why = RFF_REJECT;
        if (g_pt_on > 0) g_prr_n[g_prr_why < PRR_N ? g_prr_why : PRR_OTHER]++;
    }
    if (g_pt_on > 0) { g_rff_n[why]++; if (s_3d.depth_test && (s_3d.depth_func & 0xF) == 2) g_rff_equal++; }
    return 0;
}

static void gpu_batch(void)
{
    uint32_t i, n = s_gpu.idx_count, nverts = 0;
    UINT stride = sizeof(GVert), off = 0, vb_at, ib_at;
    int need_depth = s_3d.depth_test || s_3d.stencil_test;

    {
        static int lo = -2, hi;
        if (lo == -2) { const char *e = getenv("RECOMP_GPU_SKIP"); lo = -1; if (e) sscanf(e, "%d,%d", &lo, &hi); }
        if (lo >= 0 && (int)s_3d.batches >= lo && (int)s_3d.batches <= hi) return;
    }
    {   /* (Obi-Wan port, testing, off by default) RECOMP_GPU_SKIP_TFMT=0x31: leave out
         * the draws whose stage 0 texture has this colour format (bits 8-15) */
        static int sf = -2;
        if (sf == -2) { const char *e = getenv("RECOMP_GPU_SKIP_TFMT"); sf = e ? (int)strtol(e, NULL, 0) : -1; }
        if (sf >= 0 && (int)((s_tex_reg[1] >> 8) & 0xFF) == sf) return;
    }
    {   /* (Obi-Wan port, testing, off by default) RECOMP_GPU_SKIP_FRAME=lo,hi:
         * leave out the draws with these numbers counted from each frame's
         * start; RECOMP_GPU_FRAME_LOG=n: list the draws of present n */
        static int lo = -2, hi;
        uint32_t fb = s_3d.batches - g_frame_b0;
        if (lo == -2) {
            const char *e = getenv("RECOMP_GPU_SKIP_FRAME"); lo = -1; if (e) sscanf(e, "%d,%d", &lo, &hi);
        }
        if (gpu_frame_log_on()) {
            const uint32_t *r0 = &s_tex_reg[0], *r1 = &s_tex_reg[0x10];
            fprintf(stderr, "  [FDRAW] %u mode %u len %u prim %u n %u prevrt %ux%u prog %05X t0 %08X@%08X a%04X t1 %08X@%08X bl %u %03X/%03X eq %X zt %u/%X zw %u st %u at %u cm %08X fog %u\n",
                    fb, s_3d.mode, s_vpd_len, s_gpu.prim, n, g_cur_rt ? g_cur_rt->w : 0, g_cur_rt ? g_cur_rt->h : 0,
                    s_3d.shader_prog, r0[1], r0[0], r0[2] & 0xFFFF, r1[1], r1[0], s_gpu.blend_enable, s_gpu.blend_sfactor & 0xFFF,
                    s_gpu.blend_dfactor & 0xFFF, s_3d.blend_eq, s_3d.depth_test, s_3d.depth_func & 0xF, s_3d.depth_mask, s_3d.stencil_test, s_3d.alpha_test,
                    s_3d.color_mask, s_3d.fog_enable);
            if (n <= 64) {   /* (2026-12-22) a small draw's corners: index, position, first texture */
                fprintf(stderr, "  [FVERT]");
                for (i = 0; i < n; i++) {
                    float p[4], t[4];
                    fetch_attr(&s_gpu.attr[0], s_gpu.idx[i], p); fetch_attr(&s_gpu.attr[9], s_gpu.idx[i], t);
                    fprintf(stderr, " %u(%.6g %.6g %.6g|%.4g %.4g)", s_gpu.idx[i], p[0], p[1], p[2], t[0], t[1]);
                }
                fprintf(stderr, "\n");
            }
            /* 2026-11-29 (Codex completo-9): identify fog, cutouts and geometry in the captured frame. */
            {
                static int s_fix_state_diag = -1;
                if (s_fix_state_diag < 0) s_fix_state_diag = xbox_RecompFix("T16_SWAMP_DIAG");
                if (s_fix_state_diag) {
                    uint32_t vp = s_3d.mode == 2 && s_vpd_len ? hwvp_hash((const uint32_t (*)[4])s_vpd_src, s_vpd_len) : 0;
                    fprintf(stderr, "  [FSTATE] frame %u draw %u batch %u vp %08X@%u fog %u mode %X gen %u color %08X p %g %g alpha %u func %X ref %u cull %u/%X/%X zclip %g..%g window %X\n",
                            g_present_n, fb, s_3d.batches, vp, s_3d.start, s_3d.fog_enable, s_3d.fog_mode,
                            s_ffr[0x02A0 / 4], s_3d.fog_color, s_3d.fog_params[0], s_3d.fog_params[1],
                            s_3d.alpha_test, s_3d.alpha_func, s_3d.alpha_ref, s_3d.cull_enable,
                            s_3d.cull_face, s_3d.front_face, s_clip_min, s_clip_max, s_ffr[0x02B4 / 4]);
                }
            }
            fprintf(stderr, "  [FDRAW]   target %08X zeta %08X fmt %X clip %ux%u zmax %.9g inline %u dwords\n",
                    s_gpu.color_offset, s_zeta_offset, s_gpu.format, s_gpu.clip_w, s_gpu.clip_h,
                    s_clip_max, s_gpu.inline_active ? s_gpu.inline_count : 0);
            if (!s_3d.mode)
                fprintf(stderr, "  [FDRAW]   light %u mask %X colmat %X alpha %.3f attr2 %u attr3 %u texmat %u %u\n",
                        s_ffr[0x0314 / 4], s_ffr[0x03BC / 4], s_ffr[0x0298 / 4], ffr_f(0x03B4), s_gpu.attr[2].size,
                        s_gpu.attr[3].size, s_ffr[0x0420 / 4], s_ffr[0x0424 / 4]);
            if (!s_3d.mode && s_ffr[0x0420 / 4]) {
                const float *T = (const float *)&s_ffr[0x06C0 / 4];
                fprintf(stderr, "  [FDRAW]   tm0 %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f gen %X %X %X %X t0sz %u\n",
                        T[0], T[1], T[2], T[3], T[4], T[5], T[6], T[7], T[8], T[9], T[10], T[11], T[12], T[13], T[14], T[15],
                        s_ffr[0x03C0 / 4], s_ffr[0x03C4 / 4], s_ffr[0x03C8 / 4], s_ffr[0x03CC / 4], s_gpu.attr[9].size);
            }
            { const float *M = s_3d.mode ? &s_3d.c[96][0] : s_3d.composite;
              fprintf(stderr, "  [FDRAW]   mat %.9g %.9g %.9g %.9g | %.9g %.9g %.9g %.9g | %.9g %.9g %.9g %.9g | %.9g %.9g %.9g %.9g off %.9g %.9g %.9g sc %.9g %.9g %.9g\n",
                      M[0],M[1],M[2],M[3],M[4],M[5],M[6],M[7],M[8],M[9],M[10],M[11],M[12],M[13],M[14],M[15],
                      s_3d.c[59][0], s_3d.c[59][1], s_3d.c[59][2], s_3d.c[58][0], s_3d.c[58][1], s_3d.c[58][2]); }
            fprintf(stderr, "  [FDRAW]   polyoffset fill %u scale %g bias %g ctl0 %X zminmax %X\n", s_ffr[0x0338 / 4], ffr_f(0x0384), ffr_f(0x0388), s_ffr[0x0290 / 4], s_ffr[0x1D78 / 4]);
            {   /* (Obi-Wan port) the combiner constants: the shadow
                 * receive pass picks c0 or t3.rgb by t3.a */
                uint32_t k, ns = s_3d.comb_ctl & 0xFF;
                fprintf(stderr, "  [FDRAW]   comb ctl %08X cw %08X/%08X f0", s_3d.comb_ctl, s_3d.spec_fog0, s_3d.spec_fog1);
                for (k = 0; k < 8 && k < ns; k++) fprintf(stderr, " %08X", s_3d.factor0[k]);
                fprintf(stderr, " f1");
                for (k = 0; k < 8 && k < ns; k++) fprintf(stderr, " %08X", s_3d.factor1[k]);
                fprintf(stderr, "\n");
            }
        }
        if (lo >= 0 && (int)fb >= lo && (int)fb <= hi) return;
    }
    if (g_mb.on && gpu_mb_state_compatible(s_last_chg, g_mb.pooled) &&
        (s_3d.mode == 2 || (s_3d.mode == 0 && rawff_wanted()))) {
        g_mb_skip_targets = 1;   /* this draw may join without rebinding targets */
    }
    else {
        PT_T0(pt_tg0);
        PTF_WHY(PTF_DRAW);
        gpu_mb_flush();
        if (!gpu_bind_targets(need_depth)) return;
        /* (Claude completo-9, 2026-12-22) optional lighting, see nv2a_d3d11_light.inc */
        if (light_draw(need_depth) && !gpu_bind_targets(need_depth)) return;
        if (!gpu_set_raster()) return;
        PT_ADD(PT_TARGETS, pt_tg0);
    }
    if (s_3d.mode == 2 && raw_enabled()) {
        static int hud = -1, dbg = -1, nul = -1;
        if (hud < 0) hud = getenv("RECOMP_HUD_STRETCH") == NULL;
        if (dbg < 0) dbg = gpu_cached_option(10) || getenv("RECOMP_BIGTRI") || getenv("RECOMP_GPU_SPLIT_VI");
        if (nul < 0) nul = getenv("RECOMP_GPU_NULL") != NULL;
        if (!dbg && !nul && !(hud && s_vpd_len <= 3 && gpu_wide_hud())) {
            uint32_t va0 = s_gpu.attr[0].offset | 0x80000000u;
            int cpu_range = xbox_gpu_cpu_hi && va0 >= xbox_gpu_cpu_lo && va0 < xbox_gpu_cpu_hi;
            HwVp *hv = cpu_range ? NULL : hwvp_lookup(0);
            if (hv) {
                if (s_vpd_len > 3) g_frame_3d = 1;
                if (gpu_batch_raw(hv)) return;
                PTO_COUNT(PTO_RAW_REJECT);
                if (g_pt_on > 0) g_prr_n[g_prr_why < PRR_N ? g_prr_why : PRR_OTHER]++;
            } else PTO_COUNT(cpu_range ? PTO_CPU_RANGE : PTO_NO_HV);
        } else PTO_COUNT(dbg || nul ? PTO_DBG : PTO_HUD);
    } else if (s_3d.mode != 2 && raw_enabled() && gpu_batch_rawff(need_depth)) return;
    else PTO_COUNT(s_3d.mode != 2 ? PTO_MODE : PTO_RAW_OFF);
    if (g_mb.on || g_mb_skip_targets) {   /* (not one for the gathered draws after all) */
        int st = g_mb_skip_targets;
        PTF_WHY(PTF_DRAW);
        gpu_mb_flush();
        if (st && (!gpu_bind_targets(need_depth) || !gpu_set_raster())) return;
    }
    /* The raw path validates the span it uploads. Only the fallback below
     * reads individual guest attributes through the CPU fetch plan. */
    vertex_fetch_prepare();
    g_nidx = 0;
    if (s_gpu.prim == NV_PRIM_POINTS) {   /* issue #16: see gpu_points */
        static int pts = -1;
        if (pts < 0) pts = xbox_RecompFix("POINTS");
        if (!pts || !gpu_points(&nverts)) return;
        goto cpu_verts_ready;
    }
    PT_T0(pt_w0);
    if (!gpu_try_inline_indices(&nverts) && !gpu_hash_indices(&nverts)) return;
    PT_ADD(PT_WALK, pt_w0);
    g_pt_old_n++;
    if (!g_nidx) return;
    if (s_3d.mode == 2 && s_vpd_len > 3) g_frame_3d = 1;
    if (((s_3d.mode == 2 && s_vpd_len <= 3) || gpu_ff_screen_space(need_depth)) && gpu_wide_hud()) {
        static int hud = -1;
        if (hud < 0) hud = getenv("RECOMP_HUD_STRETCH") == NULL;
        if (hud) {
            uint32_t k; float mnx = 1e9f, mxx = -1e9f, mny = 1e9f, mxy = -1e9f, kk = g_aspect / (4.0f / 3.0f);
            if (!gpu_transform_all(nverts)) return;
            gpu_drop_bad_tris(nverts);
            if (!g_nidx) return;
            for (k = 0; k < nverts; k++) if (g_vok[k]) {
                float x = g_verts[k].p[0] / g_verts[k].p[3], y = g_verts[k].p[1] / g_verts[k].p[3];
                if (x < mnx) mnx = x; if (x > mxx) mxx = x;
                if (y < mny) mny = y; if (y > mxy) mxy = y;
            }
            /* HUD-sized pieces only: big screen-space quads are effects
             * (fog, blur, fades, often drawn in strips) and must keep
             * covering the frame they were made for. */
            int dialogue = g_cur_rt && g_cur_rt->w >= 640 &&
                           gpu_dialogue_hud_piece(mnx, mxx, mny, mxy);
            int move_piece = g_cur_rt && g_cur_rt->w >= 640 &&
                             (dialogue || gpu_hud_piece_bounds(mnx, mxx, mny, mxy));
            /* ...and not screen-space effects that sample a rendered frame
             * at their own position (lava heat haze): moving those would
             * show the wrong part of the picture.
             * Claude completo-9 (2026-12-12), issue #13: only a frame-sized
             * surface counts. In Jin'ha's swamp the game leaves stage 2
             * bound to the water reflection's 128x128 target while drawing
             * the HUD (stage 2 is unused by the HUD's combiner); that alone
             * kept the life ring at 4:3 width on a 16:9 screen -- stretched
             * whenever the reflection was in view. The heat haze reads a
             * frame-wide back-buffer copy (see the CopyRects path), which
             * still vetoes. RECOMP_FIX_HUD_SMALL_RT=0 restores the old test. */
            static int small_rt_ok = -1;
            if (small_rt_ok < 0) small_rt_ok = xbox_RecompFix("HUD_SMALL_RT");
            for (int st = 0; move_piece && st < 4; st++) {
                int isd;
                GSurf *gs = s_stage[st].enabled ? gpu_surface_for_texture(&s_stage[st].t, &isd) : NULL;
                if (gs && (!small_rt_ok || GS_SCALED(gs->w, gs->h)))
                    move_piece = 0;
            }
            if (move_piece) {
                const int control_icon = gpu_hud_control_hint_icon(mnx, mxx, mny, mxy);
                const float cx = (mnx + mxx) * 0.5f, cy = (mny + mxy) * 0.5f;
                if (gpu_cached_option(10) && g_present_n % 300 == 150)
                    fprintf(stderr, "  [HUD-SHAPE] frame %u draw %u x %.2f..%.2f y %.2f..%.2f hint %d\n",
                            g_present_n, s_3d.batches, mnx, mxx, mny, mxy, control_icon);
                if (!dialogue && !control_icon) {
                    s_hud_own = n > 0 && hud_own_piece(vertex_color(s_gpu.idx[0]), mnx, mxx, mny, mxy);
                    hud_note(mnx, mxx, mny, mxy);
                }
                for (k = 0; k < nverts; k++) if (g_vok[k]) {
                    float w = g_verts[k].p[3], x = g_verts[k].p[0] / w;
                    float hud_x = dialogue ? 320.0f + (x - 320.0f) / kk :
                                  control_icon ? cx + (x - cx) / kk : hud_wide_x(x, cx, cy, kk);
                    g_verts[k].p[0] = hud_x * w;
                }
                s_hud_own = 0;   /* (the overlay's quads use hud_wide_x too) */
            }
            goto cpu_verts_ready;
        }
    }
    if (gpu_cached_option(10)) {
        /* testing: program length and window-space bounds of each batch */
        static int shown;
        uint32_t k; float mnx = 1e9f, mxx = -1e9f, mny = 1e9f, mxy = -1e9f;
        if (!gpu_transform_all(nverts)) return;
        for (k = 0; k < nverts; k++) if (g_vok[k]) {
            float x = g_verts[k].p[0] / g_verts[k].p[3], y = g_verts[k].p[1] / g_verts[k].p[3];
            if (x < mnx) mnx = x; if (x > mxx) mxx = x; if (y < mny) mny = y; if (y > mxy) mxy = y;
        }
        if (g_present_n % 300 == 150 && shown++ < 20000)
            fprintf(stderr, "  [SHAPE] surf %ux%u clip %u,%u %ux%u ", g_cur_rt ? g_cur_rt->w : 0, g_cur_rt ? g_cur_rt->h : 0,
                    s_gpu.clip_x, s_gpu.clip_y, s_gpu.clip_w, s_gpu.clip_h),
            fprintf(stderr, "  [SHAPE] batch %u mode %u len %u verts %u x %.0f..%.0f y %.0f..%.0f w0 %.3f\n", s_3d.batches, s_3d.mode,
                    s_vpd_len, nverts, mnx, mxx, mny, mxy, nverts ? g_verts[0].p[3] : 0.0f);
    }
    {
        HwVp *hv;
        static int nul = -1;
        /* the title may ask for some models to be transformed on the CPU
         * (xbox_gpu_cpu_lo/hi: guest addresses of their vertex data) */
        uint32_t va0 = s_gpu.attr[0].offset | 0x80000000u;
        hv = (xbox_gpu_cpu_hi && va0 >= xbox_gpu_cpu_lo && va0 < xbox_gpu_cpu_hi) ? NULL : hwvp_lookup(0);
        if (hv) {
            if (nul < 0) nul = getenv("RECOMP_GPU_NULL") != NULL;
            if (nul) {                  /* CPU side only: the input fetch */
                if (hv->nin) {
                    size_t need = (size_t)nverts * 4 * hv->nin;
                    if (need > g_xin_cap) { float *n2 = (float *)realloc(g_xin, need * 8); if (!n2) return; g_xin = n2; g_xin_cap = (uint32_t)(need * 2); }
                    hwvp_pack_range(hv, 0, nverts);
                }
                return;
            }
            if (gpu_batch_hw(hv, nverts)) return;
        }
        if (s_3d.mode == 2) g_hwvp_stat_cpu++;
    }
    if (gpu_batch_ff(nverts)) return;
    if (!gpu_transform_all(nverts)) return;
    gpu_drop_bad_tris(nverts);
    if (!g_nidx) return;
    {   /* testing: RECOMP_BIGTRI=1 logs batches with screen-spanning triangles, 2 also skips them */
        static int bt = -1; static uint32_t seen[256]; static int nseen;
        if (bt < 0) { const char *e = getenv("RECOMP_BIGTRI"); bt = e ? atoi(e) : 0; }
        if (bt == 4 && s_vpd_len == 13 && !s_gpu.attr[0].offset) return;
        if (bt == 5 && s_vpd_len == 13 && !s_gpu.attr[0].offset) {
            static int shown;
            uint32_t k; float mn[3] = {1e30f,1e30f,1e30f}, mx[3] = {-1e30f,-1e30f,-1e30f}, f[4]; int a2;
            for (k = 0; k < nverts; k++) { fetch_attr_any(0, g_vidx[k], f); for (a2 = 0; a2 < 3; a2++) { if (f[a2] < mn[a2]) mn[a2] = f[a2]; if (f[a2] > mx[a2]) mx[a2] = f[a2]; } }
            if (shown++ < 400 && (shown % 4) == 0) fprintf(stderr, "  [SHADOWIN] n %u x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f\n", nverts, mn[0], mx[0], mn[1], mx[1], mn[2], mx[2]);
        }
        if (bt == 3 && s_vpd_len == 13 && !s_gpu.attr[0].offset) {
            static uint32_t mx, n;
            if (nverts > mx) mx = nverts;
            if ((++n & 255) == 0) { fprintf(stderr, "  [VOL] %u draws, max verts %u, now %u idx %u\n", n, mx, nverts, g_nidx); mx = 0; }
        }
        if (bt && bt < 3 && s_3d.mode == 2) {
            uint32_t k, big = 0;
            for (k = 0; k + 2 < g_nidx && !big; k += 3) {
                float mn = 1e30f, mx = -1e30f, mny = 1e30f, mxy = -1e30f; int j;
                for (j = 0; j < 3; j++) {
                    const float *P = g_verts[g_idx[k + j]].p; float x, y;
                    if (P[3] <= 0) { mn = 0; mx = 0; break; }
                    x = P[0] / P[3]; y = P[1] / P[3];
                    if (x < mn) mn = x; if (x > mx) mx = x; if (y < mny) mny = y; if (y > mxy) mxy = y;
                }
                if (mx - mn > 1200.0f || mxy - mny > 1200.0f) big = 1;
            }
            if (big) {
                uint32_t va = s_gpu.attr[0].offset | 0x80000000u, key = va ^ (nverts << 20) ^ s_vpd_len, i;
                for (i = 0; i < (uint32_t)nseen && seen[i] != key; i++) ;
                if (i == (uint32_t)nseen && nseen < 256) {
                    seen[nseen++] = key;
                    fprintf(stderr, "  [BIGTRI] attr0 %08X stride %u verts %u idx %u vplen %u tex0 %08X frame %u\n", va,
                            s_gpu.attr[0].stride, nverts, g_nidx, s_vpd_len, s_stage[0].enabled ? s_stage[0].t.offset : 0, g_present_n);
                }
                if (bt == 2) return;
            }
        }
    }
cpu_verts_ready:
    if (gpu_overlay_trace() && s_3d.color_mask && s_gpu.clip_w >= 320 &&
        s_gpu.clip_h >= 200 && g_nidx <= 24) {
        float xmin = INFINITY, xmax = -INFINITY, ymin = INFINITY, ymax = -INFINITY;
        float amin = INFINITY, amax = -INFINITY;
        for (i = 0; i < g_nidx; ++i) {
            const GVert *v = &g_verts[g_idx[i]];
            if (v->p[3] <= 0.0f) continue;
            float x = v->p[0] / v->p[3], y = v->p[1] / v->p[3];
            xmin = fminf(xmin, x); xmax = fmaxf(xmax, x);
            ymin = fminf(ymin, y); ymax = fmaxf(ymax, y);
            amin = fminf(amin, v->d0[3]); amax = fmaxf(amax, v->d0[3]);
        }
        if (xmin <= s_gpu.clip_x + 2.0f && xmax >= s_gpu.clip_x + s_gpu.clip_w - 2.0f &&
            ymin <= s_gpu.clip_y + 2.0f && ymax >= s_gpu.clip_y + s_gpu.clip_h - 2.0f)
            fprintf(stderr, "  [FOVERLAY] frame %u draw %u target %08X bounds %g,%g-%g,%g vertex_alpha %g..%g blend %u %04X/%04X constant %08X depth %u stencil %u\n",
                    g_present_n, s_3d.batches - g_frame_b0, g_cur_rt->base,
                    xmin, ymin, xmax, ymax, amin, amax, s_gpu.blend_enable,
                    s_gpu.blend_sfactor, s_gpu.blend_dfactor, s_3d.blend_color,
                    s_3d.depth_test, s_3d.stencil_test);
    }
    {
        static int nul = -1;   /* RECOMP_GPU_NULL: measure the CPU side alone */
        if (nul < 0) nul = getenv("RECOMP_GPU_NULL") != NULL;
        if (nul) { return; }
    }
    /* CPU-transformed draws already have both arrays. Share one dynamic
     * allocation and one Map while retaining the original base-vertex offset. */
    static int packed_mesh = -1;
    ID3D11Buffer *vertex_buffer = NULL, *index_buffer = NULL;
    UINT vbytes = nverts * sizeof(GVert);
    PT_T0(upload_started);
    if (packed_mesh < 0) {
        const char *split = getenv("RECOMP_GPU_SPLIT_CPU_MESH");
        packed_mesh = !split || split[0] != '1';
    }
    if (packed_mesh) {
        vb_at = gpu_upload_ranges(&g_cpu_mesh, &g_cpu_mesh_cap, &g_cpu_mesh_pos,
                                  D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER,
                                  g_verts, vbytes, g_idx, g_nidx * 4, sizeof(GVert));
        if (vb_at != 0xFFFFFFFFu) {
            ib_at = vb_at + vbytes;
            vertex_buffer = index_buffer = g_cpu_mesh;
        }
    }
    if (!vertex_buffer) {
        vb_at = gpu_upload(&g_vb, &g_vb_cap, &g_vb_pos, D3D11_BIND_VERTEX_BUFFER, g_verts, vbytes, sizeof(GVert));
        ib_at = gpu_upload(&g_ib, &g_ib_cap, &g_ib_pos, D3D11_BIND_INDEX_BUFFER, g_idx, g_nidx * 4, 4);
        if (!g_vb || !g_ib || vb_at == 0xFFFFFFFFu || ib_at == 0xFFFFFFFFu) return;
        vertex_buffer = g_vb;
        index_buffer = g_ib;
    }
    PT_ADD(PT_FETCH, upload_started);
    (void)off;
    if (shadow_hook()) return;
    PT_T0(stages_started);
    gpu_bind_stages();
    PT_ADD(PT_STAGES, stages_started);
    PT_T0(submit_started);
    gpu_set_blend(0);
    gpu_set_depth(g_cur_ds != NULL);
    g_ps_cur = hwps_lookup(&g_pskey);
    gpu_bind_pipe2(g_il, vertex_buffer, stride, g_vs, g_ps_cur, index_buffer);
    gpu_ps_log();
    {
        static int lo = -2, hi, mode;
        if (lo == -2) { const char *e = getenv("RECOMP_GPU_MARK"); lo = -1; if (e) sscanf(e, "%d,%d,%d", &lo, &hi, &mode); }
        if (lo >= 0 && (int)s_3d.batches >= lo && (int)s_3d.batches <= hi) {
            float mag[4] = { 1, 0, 1, 1 };
            ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, mag, 0, 0);
            ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_clear, NULL, 0);
            ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
            ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
            if (mode & 1) ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
            if (mode & 1) ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_cur_rt->rtv, NULL);
            ID3D11DeviceContext_DrawIndexed(g_ctx, g_nidx, ib_at / 4, (INT)(vb_at / sizeof(GVert)));
            gpu_sh_reset();
            return;
        }
    }
    ID3D11DeviceContext_DrawIndexed(g_ctx, g_nidx, ib_at / 4, (INT)(vb_at / sizeof(GVert)));
    s_gpu.tris_drawn += g_nidx / 3;
    s_gpu.drawn_offset = s_gpu.color_offset;
    gpu_record_draw_writes();
    PT_ADD(PT_SUBMIT, submit_started);
}

/* NV2A rectangle bounds are inclusive; D3D scissors are half-open. An
 * unprogrammed axis keeps the surface extent used by the old renderer. */
static int gpu_clear_bounds(D3D11_RECT *rect, const GSurf *s, unsigned axes,
                            uint32_t horiz, uint32_t vert)
{
    uint32_t l = (axes & 1) ? horiz & 0xFFFu : 0;
    uint32_t t = (axes & 2) ? vert & 0xFFFu : 0;
    uint32_t r = (axes & 1) ? ((horiz >> 16) & 0xFFFu) + 1 : s->w;
    uint32_t b = (axes & 2) ? ((vert >> 16) & 0xFFFu) + 1 : s->h;
    if (r > s->w) r = s->w;
    if (b > s->h) b = s->h;
    if (l >= r || t >= b) return 0;
    rect->left = (LONG)SX(s, l); rect->top = (LONG)SY(s, t);
    rect->right = (LONG)SX(s, r); rect->bottom = (LONG)SY(s, b);
    return rect->left < rect->right && rect->top < rect->bottom;
}

static int gpu_clear_quad(const D3D11_RECT *rect, UINT zflags, uint32_t color_flags,
                          float z, UINT8 stencil, const float col[4])
{
    uint64_t dk[3] = { UINT64_MAX, 0, zflags };
    uint64_t rk[3] = { UINT64_MAX, 1, 0 };
    ID3D11DepthStencilState *ds = (ID3D11DepthStencilState *)gstate_find(&g_ds_c, dk);
    ID3D11RasterizerState *rs = (ID3D11RasterizerState *)gstate_find(&g_rs_c, rk);
    if (!ds) {
        D3D11_DEPTH_STENCIL_DESC d = {0};
        d.DepthEnable = (zflags & D3D11_CLEAR_DEPTH) != 0;
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        d.DepthFunc = D3D11_COMPARISON_ALWAYS;
        d.StencilEnable = (zflags & D3D11_CLEAR_STENCIL) != 0;
        d.StencilReadMask = d.StencilWriteMask = 0xFF;
        d.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
        d.FrontFace.StencilFailOp = d.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
        d.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
        d.BackFace = d.FrontFace;
        if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &d, &ds))) return 0;
        gstate_put(&g_ds_c, dk, ds);
    }
    if (!rs) {
        D3D11_RASTERIZER_DESC d = {0};
        d.FillMode = D3D11_FILL_SOLID;
        d.CullMode = D3D11_CULL_NONE;
        d.ScissorEnable = TRUE;
        if (FAILED(ID3D11Device_CreateRasterizerState(g_dev, &d, &rs))) return 0;
        gstate_put(&g_rs_c, rk, rs);
    }
    /* The existing full-screen triangle has clip z=0. Map it to the
     * clear value, and use the same scissor for colour, depth and stencil. */
    D3D11_VIEWPORT vp = { 0, 0, (float)g_cur_rt->pw, (float)g_cur_rt->ph, z, z };
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, color_flags ? 1 : 0,
        color_flags ? &g_cur_rt->rtv : NULL, zflags ? g_cur_ds->dsv : NULL);
    if (color_flags) {
        uint32_t saved_mask = s_3d.color_mask;
        s_3d.color_mask = ((color_flags & 0x10) ? 0x00010000u : 0) | ((color_flags & 0x20) ? 0x00000100u : 0)
                        | ((color_flags & 0x40) ? 0x00000001u : 0) | ((color_flags & 0x80) ? 0x01000000u : 0);
        gpu_set_blend(1);
        s_3d.color_mask = saved_mask;
    }
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, ds, stencil);
    ID3D11DeviceContext_RSSetState(g_ctx, rs);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, rect);
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, col, 0, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_quad, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_clear, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    gpu_sh_reset();
    return 1;
}

static void gpu_clear(uint32_t param)
{
    UINT zflags = ((param & 1) ? D3D11_CLEAR_DEPTH : 0) | ((param & 2) ? D3D11_CLEAR_STENCIL : 0);
    uint32_t color_flags = param & 0xF0;
    int bound;
    /* (Claude completo-6, RECOMP_FIX_ZONLY_CLEAR) The character shadows'
     * 256x256 shadow map is a zeta with no colour target (colour offset 0).
     * Its clear came with the colour mask the previous draw left on
     * (01010101), so the bind refused it and the clear was dropped without a
     * word: the map kept its first contents, no caster's depth ever passed
     * the depth test against them, and every receiver pixel compared as
     * shadowed -- v7's uniform dark square under Obi-Wan, in place of his
     * silhouette (the capture of frame 233 has one clear, the main one).
     * RECOMP_FIX_ZONLY_CLEAR=0: as before. */
    static int zonly = -1;
    if (zonly < 0) zonly = xbox_RecompFix("ZONLY_CLEAR");
    if (!zflags && !color_flags) return;
    s_bind_zonly_clear = zonly && zflags && !color_flags && !s_gpu.color_offset;
    bound = gpu_bind_targets(zflags != 0);
    if (s_bind_zonly_clear && bound && s_3d.color_mask) {
        static int told;
        if (told++ < 3)
            fprintf(stderr, "[FIX] ZONLY_CLEAR: depth-only clear of zeta %08X with no colour target (colour mask %08X)\n",
                    s_zeta_offset, s_3d.color_mask);
    }
    s_bind_zonly_clear = 0;
    if (!bound) return;
    if (!g_cur_ds || !g_cur_ds->dsv) zflags = 0;

    D3D11_RECT rect;
    if (s_clear_axes) {
        if (!gpu_clear_bounds(&rect, g_cur_rt, s_clear_axes, s_ffr[0x1D98 / 4], s_ffr[0x1D9C / 4]))
            return;
    } else {
        rect.left = (LONG)SX(g_cur_rt, s_gpu.clip_x);
        rect.top = (LONG)SY(g_cur_rt, s_gpu.clip_y);
        rect.right = (LONG)SX(g_cur_rt, s_gpu.clip_x + s_gpu.clip_w);
        rect.bottom = (LONG)SY(g_cur_rt, s_gpu.clip_y + s_gpu.clip_h);
    }
    int full = !rect.left && !rect.top && rect.right == (LONG)g_cur_rt->pw && rect.bottom == (LONG)g_cur_rt->ph;
    float z = 0.0f;
    UINT8 stencil = 0;
    if (zflags) {
        if (full || !s_clear_axes) {
            if ((zflags & D3D11_CLEAR_STENCIL) && shadow_repair_scope_enabled() &&
                g_cur_ds->allocation_id == g_sh_zeta_id && g_rgb_epoch == g_sh_frame)
                g_sh_pending = g_sh_skipping = 0;
            z = gpu_clear_zeta(g_cur_ds, zflags);
            if (zflags & D3D11_CLEAR_DEPTH) g_cur_ds->depth_scale = gpu_depth_scale();
            gsurf_mark_written(g_cur_ds);
            zflags = 0;
        } else {
            uint32_t word = s_cb_scratch[0];
            z = nvdepth_clear_value(word, gpu_zeta_is_16(), gpu_zeta_is_float(), gpu_depth_scale());
            stencil = gpu_zeta_is_16() ? 0 : (UINT8)(word & 0xFF);
        }
        if (gpu_frame_log_on())
            fprintf(stderr, "  [FDRAW] clear at %u param %X zv %08X z %.6f fmt %X ds %ux%u rect %ld,%ld-%ld,%ld\n",
                    s_3d.batches - g_frame_b0, param, s_cb_scratch[0], z, s_gpu.format,
                    g_cur_ds->w, g_cur_ds->h, rect.left, rect.top, rect.right, rect.bottom);
    }
    if (zflags || color_flags) {
        uint32_t c = s_gpu.clear_color;
        if (color_flags && gpu_overlay_trace())
            fprintf(stderr, "  [FCOLORCLEAR] frame %u draw %u target %08X color %08X mask %02X full %d rect %ld,%ld-%ld,%ld\n",
                    g_present_n, s_3d.batches - g_frame_b0, g_cur_rt->base, c, color_flags,
                    full, rect.left, rect.top, rect.right, rect.bottom);
        float col[4] = { ((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f,
                         (c & 0xFF) / 255.0f, (c >> 24) / 255.0f };
        int color_written = 0;
        /* (0.5.5) The clear value is in the surface's own format: a 16-bit
         * colour surface gets it packed (xemu pgraph_get_clear_color, upstream
         * PR 346). Read as A8R8G8B8, white 0xFFFF came out cyan. */
        {
            static int packed = -1;
            uint32_t cf = s_gpu.format & 0xFu;
            if (packed < 0) packed = xbox_RecompFix("CLEAR16_PACKED");
            if (packed && cf == 3) {                       /* R5G6B5 */
                col[0] = ((c >> 11) & 0x1F) / 31.0f; col[1] = ((c >> 5) & 0x3F) / 63.0f;
                col[2] = (c & 0x1F) / 31.0f;         col[3] = 1.0f;
            } else if (packed && (cf == 1 || cf == 2)) {   /* X1R5G5B5 */
                col[0] = ((c >> 10) & 0x1F) / 31.0f; col[1] = ((c >> 5) & 0x1F) / 31.0f;
                col[2] = (c & 0x1F) / 31.0f;         col[3] = 1.0f;
            }
        }
        if (color_flags == 0xF0 && full) {
            ID3D11DeviceContext_ClearRenderTargetView(g_ctx, g_cur_rt->rtv, col);
            color_written = 1;
        } else if (gpu_clear_quad(&rect, zflags, color_flags, z, stencil, col)) {
            color_written = color_flags != 0;
            if (zflags) {
                if (zflags & D3D11_CLEAR_DEPTH) g_cur_ds->depth_scale = gpu_depth_scale();
                if ((zflags & D3D11_CLEAR_STENCIL) && g_cur_ds->stencil_value != stencil)
                    g_cur_ds->stencil_value = GSURF_STENCIL_VARYING;
                gsurf_mark_written(g_cur_ds);
            }
        }
        if (color_written) {
            gsurf_mark_written(g_cur_rt);
            if (color_flags & 0x70u) {
                gsurf_mark_rgb(g_cur_rt, s_gpu.pitch & 0xFFFFu);
                if (stage_probe_enabled()) stage_probe_count(g_cur_rt, 0);
            }
            if (gpu_render_trace()) {
                RenderSurfaceTrace *t = gpu_render_trace_surface(g_cur_rt);
                t->clears++;
                t->last_clear = c;
            }
        }
    }
}

/* CopyRects between surfaces the GPU owns (the heat-haze copy of the back
 * buffer). Returns 0 when the source is not a GPU surface, so the caller does
 * the copy in guest memory as before. */
static GSurf *gsurf_blit_source(uint32_t base, uint32_t pitch, uint32_t right, uint32_t bottom)
{
    GSurf *best = NULL;
    uint64_t slots = *gsurf_bucket(base);
    while (slots) {
        GSurf *s = gsurf_next(&slots);
        if (s->is_depth || s->base != base || s->pitch != pitch || s->w < right || s->h < bottom)
            continue;
        if (!best || s->rw > best->rw) best = s;
    }
    return best;
}

static int gpu_blit(uint32_t sb, uint32_t db, uint32_t ix, uint32_t iy, uint32_t ox, uint32_t oy,
                    uint32_t w, uint32_t h, uint32_t sp, uint32_t dp, uint32_t bpp)
{
    static int prefer_written = -1;
    GSurf *src, *dst;
    D3D11_BOX box;
    uint32_t dw;
    if (bpp != 4) return 0;
    if (prefer_written < 0) prefer_written = xbox_RecompFix("BLIT_SURFACE_WRITE_ORDER");
    src = prefer_written ? gsurf_blit_source(sb, sp, ix + w, iy + h) : gsurf_find(sb, 0);
    if (!src) return 0;
    dw = dp / bpp;
    if (dw < ox + w) return 0;
    /* A copy of the exact same guest rectangle already has its destination contents. */
    if (sb == db && sp == dp && ix == ox && iy == oy) return 1;
    /* The target lookup can evict a colour surface when the cache is full.
     * Keep this source live until the copy has been queued. */
    src->used = ++g_clock;
    gsurf_sync_from_mem(src);
    {
        /* A copy of part of a frame into a buffer of the frame's own pitch
         * (the heat haze's back-buffer copy): the buffer is frame sized, so
         * make it so at once -- one surface at the frame's scale -- rather
         * than as tall as the first patch. */
        uint32_t dh = oy + h;
        if (dw == src->w && dh < src->h) dh = src->h;
        dst = gsurf_get(db, dw, dh, 0, 0);
    }
    if (!dst) return 0;
    if (ix + w > src->w) w = src->w > ix ? src->w - ix : 0;
    if (iy + h > src->h) h = src->h > iy ? src->h - iy : 0;
    if (!w || !h) return 1;
    gsurf_resolve(src); gsurf_resolve(dst);   /* (MSAA: copies are between the plain textures) */
    if (src->pw * dst->w == dst->pw * src->w && src->ph * dst->h == dst->ph * src->h) {
        box.left = SX(src, ix); box.top = SY(src, iy); box.front = 0; box.right = SX(src, ix + w); box.bottom = SY(src, iy + h); box.back = 1;
        if (box.right > src->pw) box.right = src->pw;
        if (box.bottom > src->ph) box.bottom = src->ph;
        if (SX(dst, ox) + (box.right - box.left) > dst->pw || SY(dst, oy) + (box.bottom - box.top) > dst->ph) return 1;
        if (src == dst) {
            D3D11_TEXTURE2D_DESC td;
            ID3D11Texture2D *copy;
            ID3D11Texture2D_GetDesc(src->tex, &td);
            td.Width = box.right - box.left;
            td.Height = box.bottom - box.top;
            td.BindFlags = 0;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &copy))) return 0;
            ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)copy, 0, 0, 0, 0,
                                                      (ID3D11Resource *)src->tex, 0, &box);
            ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)dst->tex, 0, SX(dst, ox), SY(dst, oy), 0,
                                                      (ID3D11Resource *)copy, 0, NULL);
            ID3D11Texture2D_Release(copy);
        } else {
            ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)dst->tex, 0, SX(dst, ox), SY(dst, oy), 0,
                                                      (ID3D11Resource *)src->tex, 0, &box);
        }
    } else if (dst->rtv1) {
        /* Different scales (a frame-sized source into a small target): draw
         * the region instead of copying texels. */
        D3D11_VIEWPORT vp;
        float c[4];
        ID3D11ShaderResourceView *none = NULL;
        vp.TopLeftX = (float)SX(dst, ox); vp.TopLeftY = (float)SY(dst, oy);
        vp.Width = (float)SX(dst, ox + w) - vp.TopLeftX; vp.Height = (float)SY(dst, oy + h) - vp.TopLeftY;
        vp.MinDepth = 0; vp.MaxDepth = 1;
        c[0] = (float)w / (float)src->w; c[1] = (float)h / (float)src->h;
        c[2] = (float)ix / (float)src->w; c[3] = (float)iy / (float)src->h;
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &dst->rtv1, NULL);
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
        ID3D11DeviceContext_RSSetState(g_ctx, NULL);
        ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, c, 0, 0);
        ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
        ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_blit, NULL, 0);
        ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
        ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_copy, NULL, 0);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &src->srv);
        ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &g_copy_smp);
        ID3D11DeviceContext_Draw(g_ctx, 3, 0);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &none);
        gpu_sh_reset();
    } else return 0;
    if (dst->mtex) dst->ss_new = 1;
    dst->rw = ++g_wr_clock;
    gsurf_mark_rgb(dst, dp);
    return 1;
}

/* Copy a GPU surface back into guest memory (frame dumps, replay, captures). */
static void gpu_readback(uint32_t base, uint32_t pitch, GSurf *view)
{
    gpu_mb_flush();
    g_slow_rb_n++;
    GSurf *s = view ? view : gsurf_find(base, 0);
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D *st = NULL;
    D3D11_MAPPED_SUBRESOURCE ms;
    uint32_t y, w;
    if (!s) return;
    if (!pitch) pitch = s->w * 4;
    w = s->w * 4 < pitch ? s->w * 4 : pitch;
    if (!gpu_surface_copy_fits("readback", base, pitch, s->h, w)) return;
    gsurf_resolve(s);
    memset(&td, 0, sizeof td);
    td.Width = s->w; td.Height = s->h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &st))) return;
    if (s->pw == s->w && s->ph == s->h) ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)st, (ID3D11Resource *)s->tex);
    else {
        /* Down to the title's size first. */
        D3D11_BOX b = { 0, 0, 0, s->w, s->h, 1 };
        if (!gpu_one(s->w, s->h)) { ID3D11Texture2D_Release(st); return; }
        gpu_copy_scaled(s->srv, s->pw, s->ph, s->pw, s->ph, g_one_rtv, s->w, s->h);
        ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)st, 0, 0, 0, 0, (ID3D11Resource *)g_one_tex, 0, &b);
    }
    if (SUCCEEDED(gpu_map((ID3D11Resource *)st, D3D11_MAP_READ, 0, &ms))) {
        uint8_t *m = (uint8_t *)xbox_GetMemoryOffset() + base;
        for (y = 0; y < s->h; y++)
            memcpy(m + (size_t)y * pitch, (uint8_t *)ms.pData + (size_t)y * ms.RowPitch, w);
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)st, 0);
        s->mem_sum = gpu_mem_sum(base, (s->pitch ? s->pitch : s->w * 4) * s->h);
    }
    ID3D11Texture2D_Release(st);
}

/* ---------------- graphics settings overlay ---------------- */

/* The panel (src/video/gfx_menu.c draws it with GDI) over the finished frame,
 * centred, at one texel per screen pixel. */
/* (1.9.7) two overlays: 0 the F10 panel, 1 the toast (each its own texture) */
static int g_ov;
static ID3D11Texture2D *g_menu_tex_a[3];
static ID3D11ShaderResourceView *g_menu_srv_a[3];
#define g_menu_tex g_menu_tex_a[g_ov]
#define g_menu_srv g_menu_srv_a[g_ov]
static ID3D11BlendState *g_menu_bs;
static int g_menu_w_a[3], g_menu_h_a[3];
static unsigned g_menu_ver_a[3];
#define g_menu_w g_menu_w_a[g_ov]
#define g_menu_h g_menu_h_a[g_ov]
#define g_menu_ver g_menu_ver_a[g_ov]
static void gpu_draw_menu_at(int slot, const uint32_t *px, int w, int h, unsigned ver, int ox, int oy)
{
    g_ov = slot % 3;
    D3D11_VIEWPORT vp;
    float cb[4] = { 1, 1, 0, 0 };
    if (!g_menu_tex || g_menu_w != w || g_menu_h != h) {
        D3D11_TEXTURE2D_DESC td;
        if (g_menu_srv) { ID3D11ShaderResourceView_Release(g_menu_srv); g_menu_srv = NULL; }
        if (g_menu_tex) { ID3D11Texture2D_Release(g_menu_tex); g_menu_tex = NULL; }
        memset(&td, 0, sizeof td);
        td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_menu_tex))) { g_menu_tex = NULL; return; }
        ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_menu_tex, NULL, &g_menu_srv);
        g_menu_w = w; g_menu_h = h; g_menu_ver = 0;
    }
    if (!g_menu_bs) {
        D3D11_BLEND_DESC bd;
        memset(&bd, 0, sizeof bd);
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA; bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bd, &g_menu_bs))) return;
    }
    if (g_menu_ver != ver) {
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_menu_tex, 0, NULL, px, (UINT)w * 4, 0);
        g_menu_ver = ver;
    }
    vp.TopLeftX = (float)(ox >= 0 ? ox : ((int)g_sc_w - w) / 2); vp.TopLeftY = (float)(oy >= 0 ? oy : ((int)g_sc_h - h) / 2);
    vp.Width = (float)w; vp.Height = (float)h; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, cb, 0, 0);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, g_menu_bs, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_present, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_menu ? g_ps_menu : g_ps_copy, NULL, 0);
    if (g_cb_post) ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 3, 1, &g_cb_post);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &g_menu_srv);
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &g_present_smp);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    {
        ID3D11ShaderResourceView *none = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &none);
    }
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    gpu_sh_reset();
}

/* A setting changed in the overlay: take the new values. Runs after a
 * Present, between frames, so dropping every surface (a new internal
 * resolution) loses nothing the next frame does not redraw. */
static void gpu_apply_settings(void)
{
    int i, aniso, mips;
    float asp, rsf;
    g_gfx_seen = xbox_gfx_rev;
    g_aa_on = xbox_GfxFxaa();
    g_vsync_on = xbox_GfxGet(GFX_VSYNC);
    g_stretch_on = xbox_GfxGet(GFX_STRETCH);
    g_hwvp_user = xbox_GfxGet(GFX_VP);
    post_fill();
    if (g_cb_post) ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_post, 0, NULL, g_post, 0, 0);
    if (g_hdr_want >= 0 && (xbox_GfxGet(GFX_HDR) != 0) != g_hdr_want) g_sc_recreate = 1;   /* (HDR on or off: a new swap chain) */
    gpu_filter_opts();
    aniso = xbox_GfxGet(GFX_ANISO);
    mips = xbox_GfxGet(GFX_MIPS);
    if (aniso != g_aniso || mips != g_mips || xbox_GfxGetF(GFX_LOD) != g_lod_bias) {
        g_lod_bias = xbox_GfxGetF(GFX_LOD);
        /* samplers are rebuilt on demand; textures too when mipmaps changed */
        for (i = 0; i < GSTATE_MAX; i++)
            if (g_smp_c.entries[i].obj)
                ID3D11SamplerState_Release((ID3D11SamplerState *)g_smp_c.entries[i].obj);
        memset(&g_smp_c, 0, sizeof g_smp_c);
        if (mips != g_mips) {
            for (i = 0; i < TEX_INDEX_CAPACITY; i++) gtex_drop(&g_tex[i]);
            memset(&g_tex_index, 0, sizeof g_tex_index);
        }
        g_aniso = aniso; g_mips = mips;
        gpu_update_present_sampler();
    }
    rsf = xbox_GfxScaleF();
    asp = xbox_GfxAspect();
    if (asp < 1.34f) asp = 4.0f / 3.0f;
    {
        int ms = g_msaa_bad ? 1 : xbox_GfxMsaa();
        if (ms != g_msaa) {   /* (MSAA on, off or other samples: every surface made again) */
            g_msaa = ms; g_rsf = -1.0f;
        }
    }
    if (rsf != g_rsf || asp != g_aspect) {
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
        for (i = 0; i < GSURF_MAX; i++)
            if (g_surf[i].tex) gsurf_free(&g_surf[i]);
        g_cur_rt = g_cur_ds = NULL;
        gpu_set_resolution(rsf, asp);
    }
    gpu_sh_reset();
    fprintf(stderr, "  [D3D11] settings: scale %g (%.2f x %.2f), picture %.3f:1, aniso x%d, mipmaps %s, %s, vsync %s, %s, vertex programs on the %s\n",
            (double)g_rsf, g_rsx, g_rsy, g_aspect, g_aniso, g_mips ? "on" : "off", g_msaa > 1 ? (g_aa_on ? "MSAA + FXAA" : "MSAA") : g_aa_on ? "FXAA" : "no AA",
            g_vsync_on ? "on" : "off", g_stretch_on ? "stretched" : "shape kept", g_hwvp_user ? "GPU" : "CPU");
    fflush(stderr);
}

/* ---------------- title overlays (HUD mods) ---------------- */

/* The title can draw images over its own picture (src/twotowers e3hud.c):
 * each frame the callback fills up to OVL_MAX quads in the game's 640x480
 * screen space; they are drawn onto the finished frame before it is shown,
 * so they scale, are widescreen-adjusted and anti-aliased like the HUD. */
typedef struct {
    const uint32_t *px;          /* BGRA, straight alpha, w*h; NULL = slot unused */
    int w, h;
    unsigned ver;                /* change when px changes */
    float x, y, dw, dh;          /* 640x480 game coordinates */
} XboxOverlayQuad;
#define OVL_MAX 8
int (*volatile xbox_overlay_cb)(XboxOverlayQuad *q, int max);
static struct { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; int w, h; unsigned ver; } g_ovl[OVL_MAX];

static void gpu_draw_overlays(GSurf *s, int wide)
{
    XboxOverlayQuad q[OVL_MAX];
    int n, i;
    float k = wide ? g_aspect / (4.0f / 3.0f) : 1.0f;
    if (!xbox_overlay_cb || !s || !s->rtv1) return;
    memset(q, 0, sizeof q);
    n = xbox_overlay_cb(q, OVL_MAX);
    if (n <= 0) return;
    if (!g_menu_bs) {
        D3D11_BLEND_DESC bd;
        memset(&bd, 0, sizeof bd);
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA; bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bd, &g_menu_bs))) return;
    }
    gpu_sh_reset();
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &s->rtv1, NULL);
    {
        D3D11_RECT sc = { 0, 0, (LONG)s->pw, (LONG)s->ph };
        ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, &sc);
        ID3D11DeviceContext_RSSetState(g_ctx, NULL);
    }
    ID3D11DeviceContext_OMSetBlendState(g_ctx, g_menu_bs, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_present, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_copy, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &g_present_smp);
    for (i = 0; i < n && i < OVL_MAX; i++) {
        D3D11_VIEWPORT vp;
        float cb[4] = { 1, 1, 0, 0 }, x0, x1;
        if (!q[i].px || q[i].w <= 0 || q[i].h <= 0) continue;
        if (!g_ovl[i].tex || g_ovl[i].w != q[i].w || g_ovl[i].h != q[i].h) {
            D3D11_TEXTURE2D_DESC td;
            if (g_ovl[i].srv) ID3D11ShaderResourceView_Release(g_ovl[i].srv);
            if (g_ovl[i].tex) ID3D11Texture2D_Release(g_ovl[i].tex);
            memset(&g_ovl[i], 0, sizeof g_ovl[i]);
            memset(&td, 0, sizeof td);
            td.Width = (UINT)q[i].w; td.Height = (UINT)q[i].h; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_ovl[i].tex))) { g_ovl[i].tex = NULL; continue; }
            ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_ovl[i].tex, NULL, &g_ovl[i].srv);
            g_ovl[i].w = q[i].w; g_ovl[i].h = q[i].h; g_ovl[i].ver = q[i].ver - 1;
        }
        if (g_ovl[i].ver != q[i].ver) {
            ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_ovl[i].tex, 0, NULL, q[i].px, (UINT)q[i].w * 4, 0);
            g_ovl[i].ver = q[i].ver;
        }
        /* HUD art keeps its 4:3 shape in a widened frame (as the game's own) */
        x0 = ovl_wide_x(q[i].x, q[i].x + q[i].dw * 0.5f, q[i].y + q[i].dh * 0.5f, k, q[i].ver);
        x1 = ovl_wide_x(q[i].x + q[i].dw, q[i].x + q[i].dw * 0.5f, q[i].y + q[i].dh * 0.5f, k, q[i].ver);
        vp.TopLeftX = x0 * (float)s->pw / (float)s->w;
        vp.TopLeftY = q[i].y * (float)s->ph / (float)s->h;
        vp.Width = (x1 - x0) * (float)s->pw / (float)s->w;
        vp.Height = q[i].dh * (float)s->ph / (float)s->h;
        vp.MinDepth = 0; vp.MaxDepth = 1;
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, cb, 0, 0);
        ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &g_ovl[i].srv);
        ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    }
    {
        ID3D11ShaderResourceView *none = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &none);
    }
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    gpu_sh_reset();
}

/* A one-off back-buffer dump requested by the title (testing). */
static volatile char g_dump_req[260];
void xbox_PresentDumpRequest(const char *path)
{
    if (path && strlen(path) < sizeof g_dump_req - 1) { memcpy((char *)g_dump_req, path, strlen(path) + 1); }
}

/* Depth probes (a title's HUD mods: twotowers' co-op head markers): up to four points in the game's 640x480 frame,
 * set by the game thread each frame; at the flip the depth the frame's zeta surface holds there is read on the GPU
 * (ps_zprobe into a 4x1 float target), copied to a staging ring and read two flips later without waiting. The
 * results are the 24-bit depth as 0..1 (1 = nothing drawn), with xbox_zprobe_seq counting results. */
volatile float xbox_zprobe_req[4][2];
volatile int xbox_zprobe_n;
volatile float xbox_zprobe_res[4];
volatile unsigned xbox_zprobe_seq;
static ID3D11Texture2D *g_zp_rt, *g_zp_st[3];
static ID3D11RenderTargetView *g_zp_rtv;
static ID3D11Buffer *g_zp_cb;
static unsigned g_zp_k;
static void gpu_zprobe(GSurf *c)
{
    GSurf *z = NULL;
    int i, n = xbox_zprobe_n;
    float pts[8], cl[4] = { 1, 1, 0, 0 };
    D3D11_VIEWPORT vp;
    ID3D11ShaderResourceView *none = NULL;
    if (n <= 0 || !c || !g_ps_zprobe) return;
    for (i = 0; i < GSURF_MAX; i++) {   /* the frame's zeta: the depth surface of its size last bound as a target */
        GSurf *t = &g_surf[i];
        if (t->tex && t->is_depth && t->srv && t->w == c->w && t->h == c->h && (!z || t->wr > z->wr)) z = t;
    }
    if (!z) return;
    gsurf_resolve(z);   /* (MSAA: the plain texture from its samples) */
    if (!g_zp_rt) {
        D3D11_TEXTURE2D_DESC td;
        D3D11_BUFFER_DESC bd;
        memset(&td, 0, sizeof td);
        td.Width = 4; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R32_FLOAT; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_zp_rt))) { g_zp_rt = NULL; return; }
        ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_zp_rt, NULL, &g_zp_rtv);
        td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        for (i = 0; i < 3; i++) ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_zp_st[i]);
        memset(&bd, 0, sizeof bd);
        bd.ByteWidth = 32; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_zp_cb);
    }
    if (!g_zp_rtv || !g_zp_cb || !g_zp_st[0] || !g_zp_st[1] || !g_zp_st[2]) return;
    memset(pts, 0, sizeof pts);
    for (i = 0; i < n && i < 4; i++) {
        float px = xbox_zprobe_req[i][0] * (float)z->pw / (float)z->w, py = xbox_zprobe_req[i][1] * (float)z->ph / (float)z->h;
        if (px < 0) px = 0;
        if (py < 0) py = 0;
        if (px > (float)z->pw - 1) px = (float)z->pw - 1;
        if (py > (float)z->ph - 1) py = (float)z->ph - 1;
        pts[2 * i] = px; pts[2 * i + 1] = py;
    }
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_zp_cb, 0, NULL, pts, 0, 0);
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, cl, 0, 0);
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = 4; vp.Height = 1; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_zp_rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(g_ctx, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_present, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_zprobe, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 4, 1, &g_zp_cb);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 6, 1, &z->srv);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 6, 1, &none);
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)g_zp_st[g_zp_k % 3], (ID3D11Resource *)g_zp_rt);
    if (g_zp_k >= 2) {
        D3D11_MAPPED_SUBRESOURCE m;
        ID3D11Resource *r = (ID3D11Resource *)g_zp_st[(g_zp_k - 2) % 3];
        if (SUCCEEDED(gpu_map(r, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) {
            const float *f = (const float *)m.pData;
            for (i = 0; i < 4; i++) xbox_zprobe_res[i] = f[i];
            xbox_zprobe_seq++;
            ID3D11DeviceContext_Unmap(g_ctx, r, 0);
        }
    }
    g_zp_k++;
    gpu_sh_reset();
}

/* The flip: put the finished surface on the window. */
#include "nv2a_d3d11_pass_timing.inc"

/* HDR swap chains store linear FP16 RGBA. Export a conventional SDR
 * screenshot at the configured paper white, with clipped HDR highlights. */
static const uint8_t *capture_hdr_srgb(float paper)
{
    static uint8_t table[0x10000];
    static float last_paper;
    unsigned i;
    if (last_paper == paper) return table;
    last_paper = paper;
    for (i = 0; i < 0x8000; ++i) {
        unsigned exponent = i >> 10, mantissa = i & 1023;
        float value, srgb;
        if (exponent == 31) {
            table[i] = mantissa ? 0 : 255;
            continue;
        }
        value = exponent ? ldexpf(1.0f + mantissa / 1024.0f, (int)exponent - 15)
                         : ldexpf((float)mantissa, -24);
        value = fminf(1.0f, value / paper);
        srgb = value <= 0.0031308f ? value * 12.92f : 1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
        table[i] = (uint8_t)(srgb * 255.0f + 0.5f);
    }
    return table;
}

static void gpu_memory_report(unsigned frame)
{
    static int enabled = -1;
    static ULONGLONG next;
    if (enabled < 0) {
        const char *opt = getenv("RECOMP_RENDER_MEMORY_LOG");
        enabled = opt && *opt == '1';
    }
    if (!enabled) return;
    ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 1000;

    PROCESS_MEMORY_COUNTERS_EX proc = {0};
    int have_proc = K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&proc, sizeof proc);
    DXGI_QUERY_VIDEO_MEMORY_INFO local = {0}, shared = {0};
    IDXGIDevice *device = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIAdapter3 *adapter3 = NULL;
    int have_local = 0, have_shared = 0;
    if (SUCCEEDED(ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&device))) {
        if (SUCCEEDED(IDXGIDevice_GetAdapter(device, &adapter))) {
            if (SUCCEEDED(IDXGIAdapter_QueryInterface(adapter, &IID_IDXGIAdapter3, (void **)&adapter3))) {
                have_local = SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter3, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local));
                have_shared = SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter3, 0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared));
                IDXGIAdapter3_Release(adapter3);
            }
            IDXGIAdapter_Release(adapter);
        }
        IDXGIDevice_Release(device);
    }
    uint64_t plain = 0;
    for (unsigned i = 0; i < GSURF_MAX; ++i)
        if (g_surf[i].tex) plain += (uint64_t)g_surf[i].pw * g_surf[i].ph * 4;
    double mib = 1.0 / (1u << 20);
    fprintf(stderr, "  [GPUMEM] pid %lu frame %u MiB private %.1f working %.1f local %.1f/%.1f shared %.1f/%.1f surfaces %.1f msaa %.1f decoded %.1f bgra %.1f bc %.1f\n",
            GetCurrentProcessId(), frame, have_proc ? proc.PrivateUsage * mib : -1.0, have_proc ? proc.WorkingSetSize * mib : -1.0,
            have_local ? local.CurrentUsage * mib : -1.0, have_local ? local.Budget * mib : -1.0,
            have_shared ? shared.CurrentUsage * mib : -1.0, have_shared ? shared.Budget * mib : -1.0,
            plain * mib, g_surf_ms_bytes * mib, s_texc_bytes * mib, g_tex_bytes * mib, g_bc_bytes * mib);
}

static void gpu_present(uint32_t base, uint32_t pitch, GSurf *view)
{
    unsigned frame = g_present_n;
    gpu_memory_report(frame);
    int inspect = frame == g_inspect_frame;
    int movie = xbox_MoviePlaying();
    int crawl = xbox_opening_crawl != 0;
    extern volatile int xbox_frontend_hint;
    int menu2d = !movie && (crawl || xbox_frontend_hint == 1 || !g_frame_3d);
    int wide = g_aspect > 1.34f && !menu2d && !movie && g_ws_cam_tick != 0;
    PTF_WHY(PTF_PRESENT);
    gpu_mb_flush();
    hud_frame_end();   /* this frame's HUD pieces, grouped (hud_wide_x) */
    g_dialogue_hud = 0;
    HWND hwnd = xbox_FramebufferHwnd();
    GSurf *s = view ? view : gsurf_present_view(base);
    D3D11_VIEWPORT vp;
    RECT rc;
    /* Frame dumps read the GPU's picture back into guest memory; only on
     * the frames the dumper will look at (a readback every frame halves the
     * frame rate). */
    if (gpu_cached_option(11)) {
        static unsigned every, k;
        if (!every) {
            const char *e = getenv("RECOMP_FB_WINDOW_DUMP_EVERY");
            every = (e && atoi(e) > 0) ? (unsigned)atoi(e) / 4 : 15;
            if (!every) every = 1;
        }
        if (k++ % every == 0) gpu_readback(base, pitch, s);
    }
    if (!hwnd || !s) return;
    if (gpu_overlay_trace()) {
        for (int i = 0; i < GSURF_MAX; ++i) {
            const GSurf *candidate = &g_surf[i];
            if (candidate->tex && candidate->base == base && !candidate->is_depth)
                fprintf(stderr, "  [FPRESENTSURF] frame %u base %08X slot %d selected %d fmt %X %ux%u write %llu\n",
                        frame, base, i, candidate == s, candidate->format, candidate->w,
                        candidate->h, (unsigned long long)candidate->rw);
        }
    }
    StageProbeFrame *probe = NULL;
    if (stage_probe_enabled()) {
        probe = stage_probe_begin(s, pitch, g_nv2a_flips, frame);
        stage_probe_surface(probe, STAGE_BEFORE_SYNC, s);
    }
    gsurf_sync_from_mem(s);
    light_present(s);
    gsurf_resolve(s);   /* (MSAA: the picture from its samples) */
    if (probe) stage_probe_surface(probe, STAGE_AFTER_RESOLVE, s);
    gpu_zprobe(s);
    gpu_draw_overlays(s, wide);
    /* this frame's texture set becomes "last frame" */
    g_fhash_cur ^= 1;
    g_fhash_n[g_fhash_cur] = 0;
    memset(g_fhash_index, 0, sizeof g_fhash_index);
    if (!GetClientRect(hwnd, &rc)) return; /* La ventana puede cerrarse entre frames. */
    if (rc.right - rc.left < 8 || rc.bottom - rc.top < 8) return;   /* minimised */
    if (g_sc_recreate) { g_sc_recreate = 0; g_sc_hwnd = NULL; }   /* (1.9.7: HDR switched) */
    if (!g_sc || g_sc_hwnd != hwnd) {
        IDXGIDevice *dd = NULL; IDXGIAdapter *ad = NULL; IDXGIFactory *fa = NULL;
        DXGI_SWAP_CHAIN_DESC d;
        if (g_sc_rtv) { ID3D11RenderTargetView_Release(g_sc_rtv); g_sc_rtv = NULL; }
        if (g_sc) { IDXGISwapChain_Release(g_sc); g_sc = NULL; }
        ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&dd);
        if (!dd) return;
        IDXGIDevice_GetAdapter(dd, &ad);
        if (ad) IDXGIAdapter_GetParent(ad, &IID_IDXGIFactory, (void **)&fa);
        memset(&d, 0, sizeof d);
        d.BufferDesc.Width = rc.right - rc.left; d.BufferDesc.Height = rc.bottom - rc.top;
        d.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        {   /* (1.9.7) HDR: asked for and the window's screen shows HDR (Windows HDR on): an FP16 scRGB swap chain */
            g_hdr_want = xbox_GfxGet(GFX_HDR) != 0; g_hdr_on = 0;
            if (g_hdr_want && ad) {
                HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST); UINT oi; IDXGIOutput *o = NULL;
                for (oi = 0; IDXGIAdapter_EnumOutputs(ad, oi, &o) == S_OK; oi++) {
                    DXGI_OUTPUT_DESC od; IDXGIOutput6 *o6 = NULL;
                    if (SUCCEEDED(IDXGIOutput_GetDesc(o, &od)) && od.Monitor == mon
                        && SUCCEEDED(IDXGIOutput_QueryInterface(o, &IID_IDXGIOutput6, (void **)&o6)) && o6) {
                        DXGI_OUTPUT_DESC1 d1;
                        if (SUCCEEDED(IDXGIOutput6_GetDesc1(o6, &d1)) && d1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) {
                            g_hdr_on = 1; g_hdr_peak = d1.MaxLuminance > 100.0f ? d1.MaxLuminance : 600.0f;
                        }
                        IDXGIOutput6_Release(o6);
                    }
                    IDXGIOutput_Release(o); o = NULL;
                }
                fprintf(stderr, "  [D3D11] HDR %s\n", g_hdr_on ? "on (an FP16 scRGB picture)" : "asked for, but this screen has Windows HDR off (or none): the normal picture");
                if (g_hdr_on) { fprintf(stderr, "  [D3D11] HDR: the screen's peak %.0f nits\n", g_hdr_peak); }
            }
            if (g_hdr_on) d.BufferDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        }
        d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 2;
        d.OutputWindow = hwnd; d.Windowed = TRUE;
        if (fa) {
            HRESULT hr;
            /* Flip model first (Windows 10+): lower latency, and a borderless
             * full-screen window gets the display to itself (independent
             * flip) the way exclusive full screen would. */
            d.SwapEffect = (DXGI_SWAP_EFFECT)4 /* DXGI_SWAP_EFFECT_FLIP_DISCARD */;
            /* (1.9.3) Tearing allowed (Windows 10 with a WDDM 2 driver):
             * with vsync off, a flip-model window otherwise still waits for
             * the display's next refresh -- the frame rate stopped at the
             * refresh rate (165 on a 165 Hz screen) at any resolution, and
             * the graphics card sat partly idle. RECOMP_NO_TEARING: as before. */
            g_tear = 0;
            {
                IDXGIFactory5 *f5 = NULL;
                BOOL ok = FALSE;
                if (!getenv("RECOMP_NO_TEARING")
                    && SUCCEEDED(IDXGIFactory_QueryInterface(fa, &IID_IDXGIFactory5, (void **)&f5)) && f5) {
                    if (FAILED(IDXGIFactory5_CheckFeatureSupport(f5, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &ok, sizeof ok))) ok = FALSE;
                    IDXGIFactory5_Release(f5);
                }
                g_tear = ok ? 1 : 0;
            }
            d.Flags = g_tear ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
            hr = getenv("RECOMP_BLT_MODEL") ? E_FAIL : IDXGIFactory_CreateSwapChain(fa, (IUnknown *)g_dev, &d, &g_sc);
            if (FAILED(hr) && g_tear) {
                g_tear = 0; d.Flags = 0;
                hr = IDXGIFactory_CreateSwapChain(fa, (IUnknown *)g_dev, &d, &g_sc);
            }
            if (FAILED(hr)) {
                g_tear = 0; d.Flags = 0;
                d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD; d.BufferCount = 1;
                if (g_hdr_on) { g_hdr_on = 0; d.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; }   /* (no flip model: no HDR) */
                hr = IDXGIFactory_CreateSwapChain(fa, (IUnknown *)g_dev, &d, &g_sc);
            }
            if (SUCCEEDED(hr) && g_hdr_on) {   /* scRGB: linear, 1.0 = 80 nits */
                IDXGISwapChain3 *s3 = NULL; UINT sup = 0;
                if (SUCCEEDED(IDXGISwapChain_QueryInterface(g_sc, &IID_IDXGISwapChain3, (void **)&s3)) && s3) {
                    if (FAILED(IDXGISwapChain3_CheckColorSpaceSupport(s3, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709, &sup)) || !(sup & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)
                        || FAILED(IDXGISwapChain3_SetColorSpace1(s3, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709))) {
                        fprintf(stderr, "  [D3D11] HDR: the screen won't take scRGB: the normal picture\n");
                        g_hdr_on = 0;
                    }
                    IDXGISwapChain3_Release(s3);
                } else g_hdr_on = 0;
                if (!g_hdr_on) { IDXGISwapChain_Release(g_sc); g_sc = NULL; d.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; hr = IDXGIFactory_CreateSwapChain(fa, (IUnknown *)g_dev, &d, &g_sc); }
            }
            if (FAILED(hr)) { fprintf(stderr, "  [D3D11] CreateSwapChain failed: 0x%08lX\n", (unsigned long)hr); fflush(stderr); }
            else fprintf(stderr, "  [D3D11] presenting to the game window (%s)\n",
                         d.SwapEffect == DXGI_SWAP_EFFECT_DISCARD ? "blt model" : g_tear ? "flip model; with vsync off, frames go out at once" : "flip model");
            /* The window thread handles Alt+Enter itself (borderless full
             * screen), so DXGI must not switch modes behind its back. */
            IDXGIFactory_MakeWindowAssociation(fa, hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
        }
        if (fa) IDXGIFactory_Release(fa);
        if (ad) IDXGIAdapter_Release(ad);
        IDXGIDevice_Release(dd);
        if (!g_sc) return;
        g_sc_w = 0; g_sc_h = 0;
        g_sc_hwnd = hwnd;
        fflush(stderr);
    }
    if (!g_sc_rtv || g_sc_w != (UINT)(rc.right - rc.left) || g_sc_h != (UINT)(rc.bottom - rc.top)) {
        ID3D11Texture2D *bb = NULL;
        if (g_sc_rtv) { ID3D11RenderTargetView_Release(g_sc_rtv); g_sc_rtv = NULL; }
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
        UINT want_w = rc.right - rc.left, want_h = rc.bottom - rc.top;
        /* 2026-12-13: the size is kept only once the buffers have it. Kept
         * on failure, the next frames took the old buffers for the new size
         * (a stretched or cut picture) and never tried again. */
        if (FAILED(IDXGISwapChain_ResizeBuffers(g_sc, 0, want_w, want_h, DXGI_FORMAT_UNKNOWN, g_tear ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0))) {
            static int resize_fail_said;
            if (resize_fail_said++ < 8) { fprintf(stderr, "  [D3D11] ResizeBuffers %ux%u failed\n", want_w, want_h); fflush(stderr); }
            g_sc_w = 0; g_sc_h = 0;
            /* (0.5.5) A removed device fails here before Present ever runs
             * (a resize or Alt+Enter right after a driver reset), so the
             * Present path's fallback never came and the window stayed
             * black for good. Same fallback: the CPU renderer. */
            if (FAILED(ID3D11Device_GetDeviceRemovedReason(g_dev))) {
                fprintf(stderr, "  [D3D11] graphics device lost; switching to the software renderer\n");
                fflush(stderr);
                s_gpu_mode = 0;
                xbox_FramebufferSetGpuOwned(0);
                xbox_GfxMenuSetAvailable(0);
            }
            return;
        }
        g_sc_w = want_w; g_sc_h = want_h;
        IDXGISwapChain_GetBuffer(g_sc, 0, &IID_ID3D11Texture2D, (void **)&bb);
        if (bb) { ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)bb, NULL, &g_sc_rtv); ID3D11Texture2D_Release(bb); }
    }
    if (!g_sc_rtv) return;
    GpuPassSample *sample = gpu_pass_begin(frame);
    gpu_sh_reset();
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_sc_rtv, NULL);
    float menu_full_width = 0, uvs[4];
    {
        /* Fit the picture: its shape is g_aspect (4:3 unless widescreen),
         * movies stay 4:3; black bars fill the rest. RECOMP_PRESENT_STRETCH
         * fills the window instead. */
        const float black[4] = { 0, 0, 0, 1 };
        /* (Obi-Wan port 2026-11-29) RECOMP_MENU_STRETCH=1: with a wide picture,
         * the 2D frames (menus, loading screens, the opening crawl) are
         * stretched to its width too instead of kept at 4:3 in the middle.
         * Each player chooses; off is the console's shape. */
        static int menus_wide = -1;
        float a, ww = (float)g_sc_w, wh = (float)g_sc_h, pw, ph;
        if (menus_wide < 0) { const char *e = getenv("RECOMP_MENU_STRETCH"); menus_wide = e && e[0] == '1'; }
        int legacy_wide = 0;
        if (!movie && !wide && !menu2d && g_aspect > 1.34f) {
            static int camera_off = -1;
            if (camera_off < 0) {
                const char *camera = getenv("RECOMP_FIX_PANORAMICA");
                camera_off = camera && camera[0] == '0';
            }
            legacy_wide = camera_off;
        }
        a = (wide || legacy_wide || (menu2d && menus_wide)) ? g_aspect : 4.0f / 3.0f;
        /* Los menús en 4:3 conservan el encuadre completo, incluso si
         * el usuario estira el juego en 3D o cambia la forma de ventana. */
        float mz = menu_fill_zoom(menu2d && menus_wide && !crawl);
        /* 2026-11-29 (Codex completo-9): record how the presenter classified the intro and HUD. */
        int present_diag = 0;
        if (inspect) {
            static int s_fix_present_diag = -1;
            if (s_fix_present_diag < 0) s_fix_present_diag = xbox_RecompFix("T16_PRESENT_DIAG");
            present_diag = s_fix_present_diag;
            if (present_diag)
                fprintf(stderr, "  [FPRES] frame %u mode movie %d movie_fill %d 3d %d camera %d wide %d wide_prev %d menus_wide %d frontend %d aspect %g zoom %g\n",
                        frame, movie, xbox_GfxGet(GFX_MOVIEFILL), g_frame_3d, g_ws_cam_tick != 0,
                        wide, g_wide_prev, menus_wide, xbox_frontend_hint, a, mz);
        }
        g_wide_prev = wide; g_frame_3d = 0; g_present_n++; g_frame_b0 = s_3d.batches;
        if (gpu_diag_timers()) {   /* (1.9.3) [SLOWFRAME]: a frame the render thread took over 25 ms
             * over, with where that time went (at most one line a second) */
            static LARGE_INTEGER sq, sf; static DWORD said; LARGE_INTEGER sn;
            extern volatile long long g_perf_rt_ticks;
            static long long rt0;
            if (!sf.QuadPart) QueryPerformanceFrequency(&sf);
            QueryPerformanceCounter(&sn);
            if (sq.QuadPart) {
                double ms = (double)(sn.QuadPart - sq.QuadPart) * 1000.0 / sf.QuadPart, k = 1000.0 / sf.QuadPart;
                double busy = (double)(g_perf_rt_ticks - rt0) * k;
                if (ms > 25.0 && busy > 20.0 && GetTickCount() - said > 1000) {
                    said = GetTickCount();
                    fprintf(stderr, "  [SLOWFRAME] %.1f ms (render thread busy %.1f): %u textures decoded %.1f ms (biggest %ux%u fmt %02X at %08X, %s), "
                                    "%u uploads %.1f ms, %u new textures, %u surface syncs %.1f ms, %u shadow repairs %.1f ms, %u readbacks, %u draws, %u vertices, %u triangles\n",
                            ms, busy, g_slow_dec_n, g_slow_dec_t * k, g_slow_big_w, g_slow_big_h, g_slow_big_fmt & 0xFF, g_slow_big_off,
                            g_slow_big_why == 0 ? "new" : g_slow_big_why == 1 ? "changed" : g_slow_big_why == 2 ? "GPU wrote near it" : "settings",
                            g_slow_up_n, g_slow_up_t * k, g_slow_new_n, g_slow_sync_n, g_slow_sync_t * k, g_slow_sh_n, g_slow_sh_t * k, g_slow_rb_n,
                            s_3d.batches - g_slow_b0, (unsigned)(s_3d.verts - g_slow_v0), (unsigned)(s_gpu.tris_drawn - g_slow_t0));
                    fflush(stderr);
                }
            }
            sq = sn; rt0 = g_perf_rt_ticks; g_slow_b0 = s_3d.batches; g_slow_v0 = s_3d.verts; g_slow_t0 = s_gpu.tris_drawn;
            g_slow_dec_t = g_slow_up_t = g_slow_sync_t = g_slow_sh_t = 0;
            g_slow_dec_n = g_slow_up_n = g_slow_sync_n = g_slow_sh_n = g_slow_rb_n = g_slow_new_n = 0;
            g_slow_big_px = 0; g_slow_big_w = g_slow_big_h = g_slow_big_fmt = g_slow_big_off = 0;
        }
        {   /* the swizzled textures' check tick (nv2a_sw3d.inc): at most every 8 ms */
            static LARGE_INTEGER tq, tf; LARGE_INTEGER tn;
            if (!tf.QuadPart) QueryPerformanceFrequency(&tf);
            QueryPerformanceCounter(&tn);
            if (tn.QuadPart - tq.QuadPart >= tf.QuadPart / 60) { s_texc_frame++; tq = tn; }   /* (1.9.5: 16 ms, was 8) */
        }
        if (g_stretch_on < 0) g_stretch_on = xbox_GfxGet(GFX_STRETCH);
        if (g_stretch_on && (!menu2d || menus_wide)) { pw = ww; ph = wh; }
        else if (ww / wh > a) { ph = wh; pw = wh * a; }
        else { pw = ww; ph = ww / a; }
        pw *= mz; ph *= mz;
        movie_fill(movie, ww, wh, &pw, &ph);
        vp.TopLeftX = (float)(int)((ww - pw) * 0.5f); vp.TopLeftY = (float)(int)((wh - ph) * 0.5f);
        if (vp.TopLeftX > 0 || vp.TopLeftY > 0 ||
            vp.TopLeftX + pw < ww || vp.TopLeftY + ph < wh)
            ID3D11DeviceContext_ClearRenderTargetView(g_ctx, g_sc_rtv, black);
        vp.Width = pw; vp.Height = ph; vp.MinDepth = 0; vp.MaxDepth = 1;
        /* (Claude completo-9, 2026-12-12, issue #9) the LucasArts logo
         * (xbox_boot_logo: first boot, before the front end) keeps plain black
         * sides: the panels' light copied the purple LUCAS bar into the right
         * one. The menus keep theirs. RECOMP_FIX_LOGO_PLAIN=0: panels on it too. */
        static int logo_plain = -1;
        extern volatile int xbox_boot_logo;
        if (logo_plain < 0) logo_plain = xbox_RecompFix("LOGO_PLAIN");
        if (g_menu_adapt && menu2d && !crawl && !menus_wide && !(logo_plain && xbox_boot_logo))
            menu_full_width = fminf(ww, ph * g_aspect);
        if (present_diag)
            fprintf(stderr, "  [FPRES] frame %u viewport %g,%g %gx%g client %gx%g stretch %d\n",
                    frame, vp.TopLeftX, vp.TopLeftY, pw, ph, ww, wh, g_stretch_on);
        present_map_set(vp.TopLeftX / ww, vp.TopLeftY / wh, pw / ww, ph / wh, wide ? g_aspect / (4.0f / 3.0f) : 1.0f);
    }
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    {
        D3D11_RECT sc = { 0, 0, (LONG)g_sc_w, (LONG)g_sc_h };
        uint64_t k[3] = { 0xFFFFFFFFFFFFFFFFull, 1, 0 };
        ID3D11RasterizerState *rs = (ID3D11RasterizerState *)gstate_find(&g_rs_c, k);
        ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, &sc);
        if (rs) ID3D11DeviceContext_RSSetState(g_ctx, rs);
        else ID3D11DeviceContext_RSSetState(g_ctx, NULL);
        ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
        /* uv scale: the visible 640x480 of a possibly larger surface */
        uvs[0] = 640.0f / (float)s->w; uvs[1] = 480.0f / (float)s->h;
        uvs[2] = 1.0f / (float)s->pw; uvs[3] = 1.0f / (float)s->ph;
        ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, uvs, 0, 0);
    }
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_present, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
    {
        if (g_aa_on < 0) g_aa_on = xbox_GfxFxaa();
        ID3D11DeviceContext_PSSetShader(g_ctx, (g_aa_on && g_ps_fxaa) ? g_ps_fxaa : g_ps_present, NULL, 0);
        ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
        {   /* (1.9.7) a movie's own sharpening while one plays: the adjustments each frame */
            static float last[24];
            post_fill();
            if (g_cb_post && memcmp(last, g_post, sizeof last)) { memcpy(last, g_post, sizeof last); ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_post, 0, NULL, g_post, 0, 0); }
        }
        ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 3, 1, &g_cb_post);
    }
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &s->srv);
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &g_present_smp);
    if (menu_full_width > vp.Width + 2.0f) {
        D3D11_VIEWPORT edge = vp;
        if (crawl) {
            /* A negative texel height marks a crawl extension in the edge shader. */
            float side_uv[] = { uvs[0], uvs[1], uvs[2], -uvs[3] };
            ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, side_uv, 0, 0);
        }
        if (!crawl) {
            /* The light, once per row and side, into the 2x480 strip the
             * panels read at t1 (see ps_menu_glow). */
            D3D11_VIEWPORT strip = { 0, 0, 2, 480, 0, 1 };
            D3D11_RECT strip_sc = { 0, 0, 2, 480 }, full_sc = { 0, 0, (LONG)g_sc_w, (LONG)g_sc_h };
            ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_menu_glow_rtv, NULL);
            ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &strip);
            ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, &strip_sc);
            ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_menu_glow, NULL, 0);
            ID3D11DeviceContext_Draw(g_ctx, 3, 0);
            ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_sc_rtv, NULL);
            ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, &full_sc);
            ID3D11DeviceContext_PSSetShaderResources(g_ctx, 1, 1, &g_menu_glow_srv);
        }
        float left = fmaxf(0, floorf((g_sc_w - menu_full_width) * 0.5f));
        edge.TopLeftX = left;
        edge.Width = vp.TopLeftX - left;
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &edge);
        ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_menu_left, NULL, 0);
        ID3D11DeviceContext_Draw(g_ctx, 3, 0);
        edge.TopLeftX = vp.TopLeftX + vp.Width;
        edge.Width = (float)g_sc_w - left - edge.TopLeftX;
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &edge);
        ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_menu_right, NULL, 0);
        ID3D11DeviceContext_Draw(g_ctx, 3, 0);
        if (crawl) ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, uvs, 0, 0);
        ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
        ID3D11DeviceContext_PSSetShader(g_ctx, (g_aa_on && g_ps_fxaa) ? g_ps_fxaa : g_ps_present, NULL, 0);
    }
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    {
        ID3D11ShaderResourceView *none[2] = { NULL, NULL };
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, none);   /* t1: the menus' light strip */
    }
    {
        const uint32_t *mpx; int mw, mh; unsigned mver;
        xbox_GfxMenuSetAvailable(1);
        if (xbox_GfxMenuRender((int)g_sc_w, (int)g_sc_h, &mpx, &mw, &mh, &mver)) gpu_draw_menu_at(0, mpx, mw, mh, mver, -1, -1);
        { int tx, ty; if (xbox_ToastRender((int)g_sc_w, (int)g_sc_h, &mpx, &mw, &mh, &mver, &tx, &ty)) gpu_draw_menu_at(1, mpx, mw, mh, mver, tx, ty); }
        { int tx, ty; if (xbox_BannerRender((int)g_sc_w, (int)g_sc_h, &mpx, &mw, &mh, &mver, &tx, &ty)) gpu_draw_menu_at(2, mpx, mw, mh, mver, tx, ty); }
    }
    gpu_pass_end(sample);
    {
        HRESULT hr;
        {
            /* RECOMP_PRESENT_DUMP=prefix: every 300th presented frame as a
             * BMP of the window's back buffer (testing the final picture). */
            static const char *pd = (const char *)1; static unsigned pk, seq;
            if (pd == (const char *)1) pd = getenv("RECOMP_PRESENT_DUMP");
            static int pevery;
            int req = g_dump_req[0] != 0;
            if (!pevery) { const char *e = getenv("RECOMP_PRESENT_DUMP_EVERY"); pevery = e && atoi(e) > 0 ? atoi(e) : 300; }
            /* (Claude completo-8) RECOMP_PRESENT_DUMP_FROM=f and
             * RECOMP_PRESENT_DUMP_N=n: only presents f .. f+n-1 (a run of
             * consecutive frames, to find the one that flickers). A measure,
             * off by default. */
            static int pinit; static long long pfrom, pnum;
            if (!pinit) {
                const char *e = getenv("RECOMP_PRESENT_DUMP_FROM");
                pinit = 1;
                pfrom = e && atol(e) >= 0 ? atol(e) : -1;
                e = getenv("RECOMP_PRESENT_DUMP_N");
                pnum = e && atol(e) > 0 ? atol(e) : 600;
            }
            int pwin = pfrom < 0 || ((long long)frame >= pfrom && (long long)frame < pfrom + pnum);
            if (inspect || req || (pd && pwin && pk++ % pevery == (unsigned)pevery / 2)) {
                ID3D11Texture2D *bb = NULL, *st = NULL;
                IDXGISwapChain_GetBuffer(g_sc, 0, &IID_ID3D11Texture2D, (void **)&bb);
                if (bb) {
                    D3D11_TEXTURE2D_DESC td; D3D11_MAPPED_SUBRESOURCE ms;
                    ID3D11Texture2D_GetDesc(bb, &td);
                    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
                    if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &st))) {
                        ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)st, (ID3D11Resource *)bb);
                        if (SUCCEEDED(gpu_map((ID3D11Resource *)st, D3D11_MAP_READ, 0, &ms))) {
                            char nm[260]; FILE *o; uint32_t y;
                            int len;
                            if (inspect) {
                                const char *dir = getenv("RECOMP_GPU_INSPECT_DIR");
                                len = dir ? snprintf(nm, sizeof nm, "%s\\inspect-%lu-%u.bmp", dir,
                                                     (unsigned long)GetCurrentProcessId(), frame) : -1;
                            } else if (req) {
                                len = snprintf(nm, sizeof nm, "%s", (const char *)g_dump_req);
                                g_dump_req[0] = 0;
                            } else {
                                len = snprintf(nm, sizeof nm, "%s%03u.bmp", pd, seq++);
                            }
                            if (len >= 0 && len < (int)sizeof nm && (o = fopen(nm, "wb"))) {
                                uint8_t h[54] = { 'B', 'M' }; uint32_t row = td.Width * 4, img = row * td.Height, tot = img + 54;
                                int32_t hh = -(int32_t)td.Height;
                                memcpy(h + 2, &tot, 4); h[10] = 54; h[14] = 40; memcpy(h + 18, &td.Width, 4); memcpy(h + 22, &hh, 4);
                                h[26] = 1; h[28] = 32; memcpy(h + 34, &img, 4);
                                int hdr_capture = td.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
                                uint8_t *converted = hdr_capture ? (uint8_t *)malloc(row) : NULL;
                                int complete = (!hdr_capture || converted) && fwrite(h, 1, 54, o) == 54;
                                const uint8_t *srgb = converted ? capture_hdr_srgb(g_post[21]) : NULL;
                                for (y = 0; y < td.Height && complete; y++) {
                                    const uint8_t *line = (const uint8_t *)ms.pData + (size_t)y * ms.RowPitch;
                                    if (srgb) {
                                        const uint16_t *rgba = (const uint16_t *)line;
                                        for (uint32_t x = 0; x < td.Width; ++x) {
                                            converted[4 * x] = srgb[rgba[4 * x + 2]];
                                            converted[4 * x + 1] = srgb[rgba[4 * x + 1]];
                                            converted[4 * x + 2] = srgb[rgba[4 * x]];
                                            converted[4 * x + 3] = 255;
                                        }
                                        line = converted;
                                    }
                                    complete = fwrite(line, 1, row, o) == row;
                                }
                                free(converted);
                                if (fclose(o) != 0) complete = 0;
                                if (inspect && complete) fprintf(stderr, "  [INSPECT] image frame %u %s\n", frame, nm);
                            }
                            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)st, 0);
                        }
                        ID3D11Texture2D_Release(st);
                    }
                    ID3D11Texture2D_Release(bb);
                }
            }
        }
        if (g_vsync_on < 0) { const char *v = getenv("RECOMP_VSYNC"); g_vsync_on = v && v[0] == '1'; }
        {
            /* (1.8) On Vulkan (DXVK) the picture went out on the display's
             * refresh even with vsync off: presenting at once (immediate mode)
             * left the window black on some laptops (a GeForce drawing for a
             * display on the other graphics chip). (1.9.3) Now at once, but
             * through DXVK's mailbox mode (DXVK_CONFIG, d3d11_dyn.h), which
             * does not tear: the frame rate is no longer held to the
             * display's. RECOMP_VULKAN_SYNC=1: on the refresh, as before. */
            static int vk_sync = -1;
            if (vk_sync < 0) {
                vk_sync = s_d3d11_vulkan && getenv("RECOMP_VULKAN_SYNC") != NULL;
                if (vk_sync && !g_vsync_on) { fprintf(stderr, "  [D3D11] Vulkan: presenting on the display's refresh\n"); fflush(stderr); }
            }
            {
                UINT iv = (g_vsync_on || vk_sync) ? 1 : 0;
                LARGE_INTEGER pa, pb;
                LONG stage;
                int measure_present = gpu_diag_timers() || tt_stall_trace_on();
                if (measure_present) QueryPerformanceCounter(&pa);
                diag_gpu_end();   /* (Claude, 0.5.0) RECOMP_DIAG: the frame's last GPU command */
                frame_limit();
                if (measure_present) {   /* (Claude, 0.5.0) the limiter's share, for RECOMP_DIAG */
                    LARGE_INTEGER pc;
                    QueryPerformanceCounter(&pc);
                    g_perf_cap_ticks += pc.QuadPart - pa.QuadPart;
                }
                if (xbox_FramebufferHwnd() != hwnd) return;
                stage = xbox_FramebufferRelaunchPresentStage();
                if (probe) stage_probe_backbuffer(probe, g_sc, &vp, g_post[21]);
                hr = IDXGISwapChain_Present(g_sc, iv, (!iv && g_tear) ? DXGI_PRESENT_ALLOW_TEARING : 0);
                if (probe) probe->presented = hr == S_OK;
                if (measure_present) { QueryPerformanceCounter(&pb); g_perf_present_ticks += pb.QuadPart - pa.QuadPart; }
                diag_gpu_begin();   /* (Claude, 0.5.0) RECOMP_DIAG: the next frame's first GPU command */
                if (stage) xbox_FramebufferRelaunchPresented(hwnd, stage, hr);
            }
        }
        static int said;
        if (FAILED(hr)) {
            HRESULT why = ID3D11Device_GetDeviceRemovedReason(g_dev);
            if (said++ < 5)
                fprintf(stderr, "  [D3D11] Present failed: 0x%08lX (device state 0x%08lX)\n",
                        (unsigned long)hr, (unsigned long)why);
            if (FAILED(why)) {
                /* The graphics card dropped the device (driver reset, crash
                 * in the driver): carry on with the CPU renderer. */
                fprintf(stderr, "  [D3D11] graphics device lost; switching to the software renderer\n");
                if (probe) stage_probe_release();
                s_gpu_mode = 0;
                xbox_FramebufferSetGpuOwned(0);
                xbox_GfxMenuSetAvailable(0);
            }
            fflush(stderr);
        }
    }
    if (g_msaa_bad && g_msaa > 1) {
        fprintf(stderr, "  [D3D11] MSAA: a multisampled surface could not be made (video memory?): MSAA off\n"); fflush(stderr);
        gpu_apply_settings();
    }
    if (xbox_gfx_rev != g_gfx_seen) gpu_apply_settings();
}
