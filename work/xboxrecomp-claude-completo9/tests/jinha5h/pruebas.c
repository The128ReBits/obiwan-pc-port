/* Compile the production renderer in this TU so the tests call its static
 * functions directly. Only guest memory, clock and window services are
 * supplied by the harness. No game code or assets are linked. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HRESULT observe_present(IDXGISwapChain *, UINT, UINT);
static HRESULT observe_map(ID3D11DeviceContext *, ID3D11Resource *, UINT,
                           D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE *);
static void observe_flush(ID3D11DeviceContext *);
#undef IDXGISwapChain_Present
#define IDXGISwapChain_Present(chain, interval, flags) observe_present(chain, interval, flags)
#undef ID3D11DeviceContext_Map
#define ID3D11DeviceContext_Map(ctx, res, sub, type, flags, map) observe_map(ctx, res, sub, type, flags, map)
#undef ID3D11DeviceContext_Flush
#define ID3D11DeviceContext_Flush(ctx) observe_flush(ctx)
#include "../../src/kernel/nv2a_gpu_tt.c"
#undef getenv
#define recomp_cgetenv unused_runtime_getenv
#include "../../src/kernel/nv2a_gpu_tt_shims.c"
#undef recomp_cgetenv

#define CHECK(expression) do { \
    if (!(expression)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
        exit(1); \
    } \
} while (0)

static HWND test_window;
static uint8_t *guest;
static uint32_t guest_top = XBOX_CONTIG_SIZE;
static uint8_t page_names[XBOX_CONTIG_SIZE >> 12];
static int test_scanout = 1;
static int test_index_ranges;
static const char *test_stage_option;
static unsigned test_probe_maps, test_probe_flushes;
static ID3D11Resource *test_busy_resource;
uint32_t g_xbox_image_lo, g_xbox_image_hi;
long long g_perf_rt_begin;
volatile LONG64 g_input_change_qpc;
volatile uint32_t g_nv2a_last_swap;

const char *recomp_cgetenv(const char *name)
{
    if (test_index_ranges && !strcmp(name, "RECOMP_NO_3D")) return "1";
    if (!strcmp(name, "RECOMP_STAGE_PROBE")) return test_stage_option;
    if (!strcmp(name, "RECOMP_GSURF_KEEP_EPOCH")) return getenv(name);
    if (!strcmp(name, "RECOMP_SYNC_KEEP_DRAWN") || !strcmp(name, "RECOMP_SYNC_NEED_LOCK")) return getenv(name);
    if (test_stage_option && !strcmp(name, "RECOMP_SURF_SYNC_RUN")) return "1";
    return NULL;
}

/* The standalone harness has no pushbuffer scanner to report. */
void nv2a_pk_report(FILE *f, double ms_per_tick) { (void)f; (void)ms_per_tick; }

int xbox_RecompFix(const char *name)
{
    if (test_index_ranges && !strcmp(name, "VERTEX_FETCH_PLAN")) return 1;
    if (!strcmp(name, "PRESENT_SCANOUT")) return test_scanout;
    static const char *const enabled[] = {
        "PRESENT_COLOR_DRAW", "PRESENT_EXACT_VIEW", "PRESENT_SURFACE_WRITE_ORDER",
        "GPU_SURFACE_TARGET_CACHE", "GPU_SURFACE_BOUNDS", "GROW_SURFACE_COLOR",
        "BLIT_SURFACE_WRITE_ORDER", "RENDER_MEMORY_BUDGET", "ZETA_ONLY_TARGET", "ZONLY_CLEAR",
    };
    for (unsigned i = 0; i < ARRAYSIZE(enabled); ++i)
        if (!strcmp(name, enabled[i])) return 1;
    return 0;
}

ptrdiff_t xbox_GetMemoryOffset(void) { return (ptrdiff_t)guest - XBOX_CONTIG_BASE; }
volatile uint32_t *xbox_Nv2aRegPtr(uint32_t offset) { (void)offset; return NULL; }
int nv2a_pb_dma_walk(void) { return 0; }
uint32_t nv2a_pb_seg_pend_bytes(uint32_t va) { (void)va; return 0; }
size_t xbox_GetMappedSize(void) { return XBOX_CONTIG_SIZE; }
uint32_t xbox_ContiguousAllocatedBytes(void) { return guest_top; }
const volatile uint8_t *xbox_ContiguousPageMap(void) { return page_names; }
const volatile uint8_t *xbox_PhysRamNameMap(void) { return page_names; }
uint32_t xbox_VblankCount(void) { return 0; }
void xbox_Nv2aFrameCounterFlip(void) {}
void xbox_FramebufferWindowStart(void) {}
void xbox_FramebufferWindowSet(uint32_t base, uint32_t pitch) { (void)base; (void)pitch; }
void xbox_FramebufferWindowPresent(uint32_t base, uint32_t pitch) { (void)base; (void)pitch; }
void xbox_FramebufferSetGpuOwned(int on) { (void)on; }
HWND xbox_FramebufferHwnd(void) { return test_window; }
LONG xbox_FramebufferRelaunchPresentStage(void) { return 0; }
void xbox_FramebufferRelaunchPresented(HWND hwnd, LONG stage, HRESULT hr)
{ (void)hwnd; (void)stage; (void)hr; }
int xbox_FramebufferTakeGpuInspect(void) { return 0; }
void xbox_TitleClockHold(int on) { (void)on; }
long xbox_GpuWaitCount(void) { return 0; }
long long xbox_GateHeldTotalNs(void) { return -1; }
void xbox_MaxShadowsOnFlip(void) {}
void xbox_FpsClampOnFlip(void) {}

static void check_hr(HRESULT hr, const char *operation)
{
    if (SUCCEEDED(hr)) return;
    fprintf(stderr, "%s: HRESULT 0x%08lX\n", operation, (unsigned long)hr);
    exit(1);
}

static HRESULT observe_map(ID3D11DeviceContext *ctx, ID3D11Resource *resource, UINT subresource,
                           D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE *mapping)
{
    if (test_stage_option && type == D3D11_MAP_READ) {
        CHECK(flags == D3D11_MAP_FLAG_DO_NOT_WAIT);
        ++test_probe_maps;
        if (resource == test_busy_resource) {
            test_busy_resource = NULL;
            return DXGI_ERROR_WAS_STILL_DRAWING;
        }
    }
    return ctx->lpVtbl->Map(ctx, resource, subresource, type, flags, mapping);
}

static void observe_flush(ID3D11DeviceContext *ctx)
{
    if (test_stage_option) ++test_probe_flushes;
    ctx->lpVtbl->Flush(ctx);
}

static uint32_t texture_pixel(ID3D11Texture2D *texture, UINT x, UINT y)
{
    ID3D11Texture2D *staging = NULL;
    D3D11_TEXTURE2D_DESC desc;
    D3D11_MAPPED_SUBRESOURCE map;
    D3D11_BOX box = {x, y, 0, x + 1, y + 1, 1};
    uint32_t pixel;
    ID3D11Texture2D_GetDesc(texture, &desc);
    CHECK(desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM && desc.SampleDesc.Count == 1);
    CHECK(x < desc.Width && y < desc.Height);
    desc.Width = desc.Height = 1;
    desc.BindFlags = desc.MiscFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check_hr(ID3D11Device_CreateTexture2D(g_dev, &desc, NULL, &staging), "pixel staging");
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)staging,
        0, 0, 0, 0, (ID3D11Resource *)texture, 0, &box);
    check_hr(g_ctx->lpVtbl->Map(g_ctx, (ID3D11Resource *)staging, 0,
        D3D11_MAP_READ, 0, &map), "pixel Map (fixture)");
    memcpy(&pixel, map.pData, sizeof pixel);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)staging, 0);
    ID3D11Texture2D_Release(staging);
    return pixel & 0xFFFFFFu;
}

static unsigned present_count;
static uint32_t presented_center, presented_hud;
static int use_float_buffer;

static HRESULT observe_present(IDXGISwapChain *chain, UINT interval, UINT flags)
{
    if (!test_stage_option) {
        ID3D11Texture2D *bb;
        check_hr(IDXGISwapChain_GetBuffer(chain, 0, &IID_ID3D11Texture2D, (void **)&bb), "DXGI GetBuffer");
        presented_center = texture_pixel(bb, g_sc_w / 2, g_sc_h / 2);
        presented_hud = texture_pixel(bb, g_sc_w * 7 / 8, g_sc_h * 7 / 8);
        ID3D11Texture2D_Release(bb);
    }
    HRESULT hr = chain->lpVtbl->Present(chain, interval, flags);
    check_hr(hr, "DXGI Present");
    ++present_count;
    if (test_stage_option && hr == DXGI_STATUS_OCCLUDED) {
        /* There is no composition visual attached to this hidden chain.
         * Exercise the successful-present log path with its real buffer. */
        if (present_count == 1) printf("DXGI Present: 0x%08lX (hidden composition)\n", (unsigned long)hr);
        return S_OK;
    }
    return hr;
}

static ID3D11VertexShader *vertex_shader(const char *entry)
{
    ID3DBlob *code = gpu_compile(entry, "vs_5_0");
    ID3D11VertexShader *shader;
    CHECK(code);
    check_hr(ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(code),
        ID3D10Blob_GetBufferSize(code), NULL, &shader), entry);
    ID3D10Blob_Release(code);
    return shader;
}

static ID3D11PixelShader *pixel_shader(const char *entry)
{
    ID3DBlob *code = gpu_compile(entry, "ps_5_0");
    ID3D11PixelShader *shader;
    CHECK(code);
    check_hr(ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(code),
        ID3D10Blob_GetBufferSize(code), NULL, &shader), entry);
    ID3D10Blob_Release(code);
    return shader;
}

static void init_swap_chain(void)
{
    IDXGIDevice *device;
    IDXGIAdapter *adapter;
    IDXGIFactory2 *factory;
    IDXGISwapChain1 *chain;
    ID3D11Texture2D *bb;
    DXGI_ADAPTER_DESC info;
    DXGI_SWAP_CHAIN_DESC1 desc = {
        .Width = 640, .Height = 480,
        .Format = DXGI_FORMAT_B8G8R8A8_UNORM,
        .SampleDesc = {1, 0}, .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
        .BufferCount = 2, .Scaling = DXGI_SCALING_STRETCH,
        .SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL,
        .AlphaMode = DXGI_ALPHA_MODE_IGNORE,
    };
    if (use_float_buffer) desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    check_hr(ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&device), "IDXGIDevice");
    check_hr(IDXGIDevice_GetAdapter(device, &adapter), "GetAdapter");
    check_hr(IDXGIAdapter_GetDesc(adapter, &info), "GetDesc(adapter)");
    printf("adapter: %ls\n", info.Description);
    check_hr(IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&factory), "IDXGIFactory2");
    check_hr(IDXGIFactory2_CreateSwapChainForComposition(factory, (IUnknown *)g_dev,
        &desc, NULL, &chain), "CreateSwapChainForComposition");
    check_hr(IDXGISwapChain1_QueryInterface(chain, &IID_IDXGISwapChain, (void **)&g_sc), "IDXGISwapChain");
    check_hr(IDXGISwapChain_GetBuffer(g_sc, 0, &IID_ID3D11Texture2D, (void **)&bb), "initial GetBuffer");
    check_hr(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)bb, NULL, &g_sc_rtv), "initial RTV");
    ID3D11Texture2D_Release(bb);
    IDXGISwapChain1_Release(chain);
    IDXGIFactory2_Release(factory);
    IDXGIAdapter_Release(adapter);
    IDXGIDevice_Release(device);
    g_sc_hwnd = test_window;
    g_sc_w = desc.Width;
    g_sc_h = desc.Height;
    g_hdr_on = use_float_buffer;
}

static void init_device(const char *adapter)
{
    const D3D_FEATURE_LEVEL want = D3D_FEATURE_LEVEL_11_0;
    int hardware = !strcmp(adapter, "hardware");
    HRESULT hr = D3D11CreateDevice(NULL,
        hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP,
        NULL, 0, &want, 1, D3D11_SDK_VERSION, &g_dev, NULL, &g_ctx);
    if (hardware && hr == DXGI_ERROR_UNSUPPORTED) {
        printf("SKIP hardware: D3D11CreateDevice=0x%08lX\n", (unsigned long)hr);
        exit(0);
    }
    check_hr(hr, "D3D11CreateDevice");
    guest = calloc(1, XBOX_CONTIG_SIZE);
    CHECK(guest);
    test_window = CreateWindowExW(0, L"STATIC", L"Jinha D3D11 microtest", WS_POPUP,
        0, 0, 640, 480, NULL, NULL, GetModuleHandleW(NULL), NULL);
    CHECK(test_window);
    CHECK(d3dcompiler_load());
    g_vs_present = vertex_shader("vs_present");
    g_vs_quad = vertex_shader("vs_quad");
    g_ps_present = pixel_shader("ps_present");
    g_ps_copy = pixel_shader("ps_copy");
    g_ps_clear = pixel_shader("ps_clear");
    g_cb_vs = gpu_cbuf(16);
    g_cb_cl = gpu_cbuf(16);
    g_cb_post = gpu_cbuf(sizeof g_post);
    CHECK(g_cb_vs && g_cb_cl && g_cb_post);
    gpu_update_present_sampler();
    CHECK(g_present_smp);
    g_gfx_seen = xbox_gfx_rev;
    init_swap_chain();
}

enum { WIDTH = 640, HEIGHT = 480, PITCH = WIDTH * 4 };
enum { SCREEN = 0x100000, WORLD = 0x300000, COPY = 0x500000 };
enum { BLACK = 0, BLUE = 0x0000FF, RED = 0xFF0000, GREEN = 0x00FF00, WHITE = 0xFFFFFF };

static void color_state(uint32_t offset, unsigned width, unsigned height, unsigned pitch, unsigned format)
{
    s_gpu.color_offset = offset;
    s_gpu.clip_x = s_gpu.clip_y = 0;
    s_gpu.clip_w = width;
    s_gpu.clip_h = height;
    s_gpu.pitch = pitch;
    s_gpu.format = 0x120 | format;
    s_clear_axes = 0;
}

static GSurf *clear_rgb(uint32_t color)
{
    s_gpu.clear_color = 0xFF000000u | color;
    gpu_clear(0xF0);
    CHECK(g_cur_rt && g_cur_rt->rgb_frame == g_rgb_epoch);
    return g_cur_rt;
}

/* Synthetic rasterized triangle. The fixture supplies geometry and ink,
 * then uses the renderer's real draw-write bookkeeping. */
static void draw_geometry(GSurf *surface, uint32_t color, const D3D11_RECT *scissor)
{
    D3D11_RASTERIZER_DESC desc = {0};
    D3D11_VIEWPORT vp = {0, 0, (float)surface->pw, (float)surface->ph, 0, 1};
    ID3D11RasterizerState *state;
    float ink[] = {((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f,
                   (color & 255) / 255.0f, 1.0f};
    desc.FillMode = D3D11_FILL_SOLID;
    desc.CullMode = D3D11_CULL_NONE;
    desc.DepthClipEnable = TRUE;
    desc.ScissorEnable = scissor != NULL;
    desc.MultisampleEnable = TRUE;
    check_hr(ID3D11Device_CreateRasterizerState(g_dev, &desc, &state), "fixture rasterizer");
    gsurf_push(surface);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &surface->rtv, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, UINT_MAX);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_RSSetState(g_ctx, state);
    if (scissor) ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, scissor);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_cb_cl, 0, NULL, ink, 0, 0);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_quad, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_clear, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &g_cb_cl);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    ID3D11RasterizerState_Release(state);
    g_cur_rt = surface;
    g_cur_ds = NULL;
    s_3d.color_mask = 0x01010101u;
    gpu_record_draw_writes();
    gpu_sh_reset();
}

static void expect_flip(uint32_t offset, uint32_t center, uint32_t hud, int check_hud)
{
    unsigned before = present_count;
    nv2a_gpu_tt_scanout(offset);
    nv2a_gpu_tt_present();
    CHECK(present_count == before + 1);
    if (presented_center != center || (check_hud && presented_hud != hud))
        fprintf(stderr, "center=%06X expected=%06X hud=%06X expected=%06X\n",
            presented_center, center, presented_hud, hud);
    CHECK(presented_center == center);
    if (check_hud) CHECK(presented_hud == hud);
}

static void reset_surfaces(void)
{
    gpu_sh_reset();
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    for (unsigned i = 0; i < GSURF_MAX; ++i) gsurf_free(&g_surf[i]);
    g_cur_rt = g_cur_ds = NULL;
    g_present_draw_surface = NULL;
    g_present_draw_base = g_present_draw_pitch = 0;
    ++g_rgb_epoch;
    ++g_pb_runs;
}

#include "casos_medicion.inc"
#include "casos_sonda.inc"

static void check_index_range(uint32_t min, uint32_t max)
{
    tt_pb_exec_method(0, NV097_SET_BEGIN_END, 0);
    CHECK(s_draw_index_range_ready);
    CHECK(s_draw_index_range.min == min && s_draw_index_range.max == max);
    CHECK(s_fetch_min == min && s_fetch_max == max);
    CHECK(!s_fetch_active);
}

static void test_index_range_per_draw(void)
{
    tt_pb_exec_method(0, NV097_SET_BEGIN_END, NV_PRIM_TRIANGLES);
    tt_pb_exec_method(0, NV097_ARRAY_ELEMENT16, 0x00110004);
    tt_pb_exec_method(0, NV097_ARRAY_ELEMENT16, 0x000B0007);
    check_index_range(4, 17);

    /* A second draw starts a fresh range and keeps full unsigned indices. */
    tt_pb_exec_method(0, NV097_SET_BEGIN_END, NV_PRIM_TRIANGLES);
    tt_pb_exec_method(0, NV097_ARRAY_ELEMENT32, 0x80000000u);
    tt_pb_exec_method(0, NV097_ARRAY_ELEMENT32, 42);
    tt_pb_exec_method(0, NV097_ARRAY_ELEMENT32, UINT32_MAX);
    check_index_range(42, UINT32_MAX);
}

static void test_inline_slot_order(void)
{
    const uint32_t modes[] = {NV_PRIM_TRIANGLES, NV_PRIM_TRIANGLE_STRIP,
                             NV_PRIM_TRIANGLE_FAN, NV_PRIM_POLYGON, NV_PRIM_QUADS};
    uint32_t expected[60];
    s_gpu.inline_active = 1;
    for (unsigned m = 0; m < ARRAYSIZE(modes); ++m) {
        s_gpu.prim = modes[m];
        for (uint32_t count = 3; count <= 20; ++count) {
            uint32_t old_slots = 0, direct_slots = 0;
            s_gpu.idx_count = count;
            for (uint32_t i = 0; i < count; ++i) s_gpu.idx[i] = i;
            g_nidx = 0;
            CHECK(gpu_hash_indices(&old_slots));
            uint32_t old_indices = g_nidx;
            if (!old_indices) continue;
            memcpy(expected, g_idx, old_indices * sizeof *g_idx);
            g_nidx = 0;
            CHECK(gpu_try_inline_indices(&direct_slots));
            CHECK(old_slots == direct_slots && old_indices == g_nidx);
            CHECK(!memcmp(expected, g_idx, g_nidx * sizeof *g_idx));
            for (uint32_t i = 0; i < direct_slots; ++i) CHECK(g_vidx[i] == i);
        }
    }
    uint32_t slots = 0;
    s_gpu.prim = NV_PRIM_QUAD_STRIP;
    CHECK(!gpu_try_inline_indices(&slots));
    s_gpu.prim = NV_PRIM_TRIANGLES;
    s_gpu.inline_active = 0;
    CHECK(!gpu_try_inline_indices(&slots));
}

int main(int argc, char **argv)
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(argc >= 3);
    CHECK(!strcmp(argv[2], "warp") || !strcmp(argv[2], "hardware"));
    test_scanout = argc == 3 || strcmp(argv[3], "fallback");
    test_index_ranges = !strcmp(argv[1], "indices");
    if (!strcmp(argv[1], "sonda")) {
        CHECK(argc == 5 && (!strcmp(argv[3], "sdr") || !strcmp(argv[3], "scrgb")));
        test_stage_option = "1";
        use_float_buffer = !strcmp(argv[3], "scrgb");
        CHECK(!strcmp(argv[4], "1") || !strcmp(argv[4], "4"));
    }
    init_device(argv[2]);
    printf("%s %s\n", argv[1], argv[2]);
    if (!strcmp(argv[1], "scanout")) test_clear_vs_draw();
    else if (!strcmp(argv[1], "aliadas")) test_aliases();
    else if (!strcmp(argv[1], "orden")) test_order();
    else if (!strcmp(argv[1], "presion")) test_pressure();
    else if (!strcmp(argv[1], "presion_epoch")) test_pressure_keep_epoch();
    else if (!strcmp(argv[1], "sonda")) test_stage_probe((unsigned)atoi(argv[4]));
    else if (test_index_ranges) {
        test_index_range_per_draw();
        test_inline_slot_order();
    }
    else CHECK(0);
    if (!test_stage_option)
        CHECK(!g_stage_probe_next && !g_stage_probe_resolved && !g_stage_probe_evictions);
    return 0;
}
