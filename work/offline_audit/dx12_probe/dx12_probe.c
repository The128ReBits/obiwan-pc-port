/*
 * dx12_probe.c -- offline feasibility probe for a Direct3D 12 backend.
 *
 * Question: can the Direct3D 11 renderer's own HLSL (s_hlsl_src in
 * src/kernel/gpu_tt/kernel/nv2a_d3d11_shaders.h, included unchanged) and its
 * register layout (b0-b4, t0-t8, s0-s3) run on Direct3D 12 as they are, and
 * what does a pipeline cost to create there next to Direct3D 11?
 *
 * No game binary, no title, no window, no pad. On each device (WARP, and the
 * first hardware adapter if there is one) it:
 *   1. compiles every entry point of s_hlsl_src with D3DCompile (SM 5.0);
 *   2. builds one root signature for the renderer's registers;
 *   3. creates a graphics pipeline (PSO) for every vertex/pixel pair the
 *      renderer uses, with the formats it uses (validated against the root
 *      signature by the runtime);
 *   4. draws: clears a 64x64 B8G8R8A8 target to 0x203040, draws vs_quad +
 *      ps_clear (yellow from root CBV b2) into its top-left 32x32, copies it
 *      to a readback buffer, waits on a fence and checks two pixels;
 *   5. times 64 pipelines that differ only in blend state (the state a title
 *      changes most) against Direct3D 11's CreateBlendState on the same adapter.
 *
 *   dx12_probe.exe [warp|hardware|all]     exit 0 = every check passed
 */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "nv2a_d3d11_shaders.h"   /* the renderer's HLSL, unchanged (/I to the tree) */

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")

static int g_fail;
#define CHECK(c, ...) do { if (c) { printf("PASS "); } else { printf("FAIL "); g_fail = 1; } printf(__VA_ARGS__); printf("\n"); } while (0)

static double now_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* ---- shaders ---------------------------------------------------------- */
enum { VS_MAIN, VS_QUAD, VS_PRESENT, VS_BLIT,
       PS_MAIN, PS_CLEAR, PS_PRESENT, PS_COPY, PS_MENU, PS_MENU_L, PS_MENU_R, PS_ZRES, PS_SRES, PS_SRES_BIT,
       PS_ZPROBE, PS_SH_ONE, PS_SH_DIL, PS_SH_ERO, PS_SH_DOWN, PS_SH_FILL, PS_FXAA, SH_N };
static const struct { const char *entry, *target; } k_sh[SH_N] = {
    { "vs_main", "vs_5_0" }, { "vs_quad", "vs_5_0" }, { "vs_present", "vs_5_0" }, { "vs_blit", "vs_5_0" },
    { "ps_main", "ps_5_0" }, { "ps_clear", "ps_5_0" }, { "ps_present", "ps_5_0" }, { "ps_copy", "ps_5_0" },
    { "ps_menu", "ps_5_0" }, { "ps_menu_left", "ps_5_0" }, { "ps_menu_right", "ps_5_0" }, { "ps_zres", "ps_5_0" },
    { "ps_sres", "ps_5_0" }, { "ps_sres_bit", "ps_5_0" }, { "ps_zprobe", "ps_5_0" }, { "ps_sh_one", "ps_5_0" },
    { "ps_sh_dil", "ps_5_0" }, { "ps_sh_ero", "ps_5_0" }, { "ps_sh_down", "ps_5_0" }, { "ps_sh_fill", "ps_5_0" },
    { "ps_fxaa", "ps_5_0" },
};
static ID3DBlob *g_sh[SH_N];

static int compile_all(void)
{
    int ok = 1;
    double t0 = now_ms();
    for (int i = 0; i < SH_N; i++) {
        ID3DBlob *err = NULL;
        HRESULT hr = D3DCompile(s_hlsl_src, sizeof s_hlsl_src - 1, "nv2a", NULL, NULL, k_sh[i].entry, k_sh[i].target,
                                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &g_sh[i], &err);
        if (FAILED(hr)) {
            printf("FAIL compile %s: 0x%08lX %s\n", k_sh[i].entry, (unsigned long)hr,
                   err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
            ok = 0;
        }
        if (err) ID3D10Blob_Release(err);
    }
    CHECK(ok, "compile: %d entry points of the renderer's HLSL (SM 5.0) in %.1f ms", SH_N, now_ms() - t0);
    return ok;
}

static D3D12_SHADER_BYTECODE bc(int i)
{
    D3D12_SHADER_BYTECODE b = { 0 };
    if (i >= 0 && g_sh[i]) { b.pShaderBytecode = ID3D10Blob_GetBufferPointer(g_sh[i]); b.BytecodeLength = ID3D10Blob_GetBufferSize(g_sh[i]); }
    return b;
}

/* ---- root signature: the renderer's registers -------------------------- */
static ID3D12RootSignature *make_root(ID3D12Device *dev)
{
    D3D12_DESCRIPTOR_RANGE srv = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 9, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND };
    D3D12_DESCRIPTOR_RANGE smp = { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 4, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND };
    D3D12_ROOT_PARAMETER p[7];
    D3D12_ROOT_SIGNATURE_DESC rd;
    ID3DBlob *blob = NULL, *err = NULL;
    ID3D12RootSignature *rs = NULL;
    memset(p, 0, sizeof p);
    for (int i = 0; i < 5; i++) {   /* b0 VSC, b1 PSC (combiners), b2 CLC, b3 POSTC, b4 ZPC: root CBVs */
        p[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        p[i].Descriptor.ShaderRegister = (UINT)i;
        p[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }
    p[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;   /* t0-t8 */
    p[5].DescriptorTable.NumDescriptorRanges = 1; p[5].DescriptorTable.pDescriptorRanges = &srv;
    p[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;   /* s0-s3 */
    p[6].DescriptorTable.NumDescriptorRanges = 1; p[6].DescriptorTable.pDescriptorRanges = &smp;
    p[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    memset(&rd, 0, sizeof rd);
    rd.NumParameters = 7; rd.pParameters = p;
    rd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    if (FAILED(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err))) {
        printf("FAIL root signature: %s\n", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "");
        g_fail = 1;
        return NULL;
    }
    ID3D12Device_CreateRootSignature(dev, 0, ID3D10Blob_GetBufferPointer(blob), ID3D10Blob_GetBufferSize(blob),
                                     &IID_ID3D12RootSignature, (void **)&rs);
    ID3D10Blob_Release(blob);
    CHECK(rs != NULL, "root signature: 5 root CBVs (b0-b4), SRV table t0-t8, sampler table s0-s3 (%u DWORDs of 64)",
          5u * 2u + 2u);
    return rs;
}

/* ---- pipelines ---------------------------------------------------------- */
static const D3D12_INPUT_ELEMENT_DESC k_il[8] = {   /* gpu_init's layout, unchanged */
    { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0,   D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "COLOR",    1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 96,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
    { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 112, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
};

static void pso_desc(D3D12_GRAPHICS_PIPELINE_STATE_DESC *d, ID3D12RootSignature *rs, int vs, int ps,
                     DXGI_FORMAT rt, DXGI_FORMAT ds, int with_il)
{
    memset(d, 0, sizeof *d);
    d->pRootSignature = rs;
    d->VS = bc(vs); d->PS = bc(ps);
    for (int i = 0; i < 8; i++) d->BlendState.RenderTarget[i].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d->BlendState.RenderTarget[0].SrcBlend = d->BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    d->BlendState.RenderTarget[0].DestBlend = d->BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
    d->BlendState.RenderTarget[0].BlendOp = d->BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d->BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    d->SampleMask = 0xFFFFFFFFu;
    d->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d->RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d->RasterizerState.DepthClipEnable = TRUE;
    if (ds != DXGI_FORMAT_UNKNOWN) {
        d->DepthStencilState.DepthEnable = TRUE;
        d->DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        d->DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        d->DSVFormat = ds;
    }
    if (with_il) { d->InputLayout.pInputElementDescs = k_il; d->InputLayout.NumElements = 8; }
    d->PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    if (rt != DXGI_FORMAT_UNKNOWN) { d->NumRenderTargets = 1; d->RTVFormats[0] = rt; }
    d->SampleDesc.Count = 1;
}

static ID3D12PipelineState *make_pso(ID3D12Device *dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *d, double *ms)
{
    ID3D12PipelineState *p = NULL;
    double t0 = now_ms();
    HRESULT hr = ID3D12Device_CreateGraphicsPipelineState(dev, d, &IID_ID3D12PipelineState, (void **)&p);
    if (ms) *ms = now_ms() - t0;
    return SUCCEEDED(hr) ? p : NULL;
}

/* ---- one device ----------------------------------------------------------- */
static void wait_idle(ID3D12CommandQueue *q, ID3D12Fence *f, UINT64 *v, HANDLE ev)
{
    ++*v;
    ID3D12CommandQueue_Signal(q, f, *v);
    if (ID3D12Fence_GetCompletedValue(f) < *v) {
        ID3D12Fence_SetEventOnCompletion(f, *v, ev);
        WaitForSingleObject(ev, 5000);
    }
}

static void probe(IDXGIAdapter1 *ad, const char *label)
{
    DXGI_ADAPTER_DESC1 ds;
    ID3D12Device *dev = NULL;
    ID3D12RootSignature *rs;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
    ID3D12PipelineState *pso_clear = NULL;
    double ms, tot = 0, worst = 0;
    int npso = 0, nok = 0;

    IDXGIAdapter1_GetDesc1(ad, &ds);
    printf("== %s: %ls\n", label, ds.Description);
    if (FAILED(D3D12CreateDevice((IUnknown *)ad, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&dev))) {
        CHECK(0, "%s: D3D12CreateDevice at feature level 11_0", label);
        return;
    }
    CHECK(1, "%s: Direct3D 12 device at feature level 11_0 (what the Direct3D 11 renderer asks for)", label);
    {
        D3D12_FEATURE_DATA_D3D12_OPTIONS o;
        memset(&o, 0, sizeof o);
        ID3D12Device_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof o);
        printf("INFO %s: resource binding tier %d, PSSpecifiedStencilRef %d, ROVs %d\n", label,
               (int)o.ResourceBindingTier, (int)o.PSSpecifiedStencilRefSupported, (int)o.ROVsSupported);
    }
    if (!(rs = make_root(dev))) { ID3D12Device_Release(dev); return; }

    /* every pair the renderer draws with, in the formats it uses */
    {
        static const struct { int vs, ps; DXGI_FORMAT rt, ds; int il; const char *what; } k[] = {
            { VS_MAIN, PS_MAIN, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_D24_UNORM_S8_UINT, 1, "draws (combiners)" },
            { VS_QUAD, PS_CLEAR, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "clear" },
            { VS_PRESENT, PS_PRESENT, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "present" },
            { VS_PRESENT, PS_PRESENT, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_UNKNOWN, 0, "present (HDR10)" },
            { VS_PRESENT, PS_PRESENT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_UNKNOWN, 0, "present (scRGB)" },
            { VS_PRESENT, PS_COPY, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "copy" },
            { VS_PRESENT, PS_MENU, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "menu overlay" },
            { VS_PRESENT, PS_MENU_L, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "menu edge left" },
            { VS_PRESENT, PS_MENU_R, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "menu edge right" },
            { VS_PRESENT, PS_ZRES, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D24_UNORM_S8_UINT, 0, "MSAA depth resolve" },
            { VS_PRESENT, PS_SRES_BIT, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D24_UNORM_S8_UINT, 0, "MSAA stencil resolve (bit)" },
            { VS_PRESENT, PS_ZPROBE, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_UNKNOWN, 0, "depth probe" },
            { VS_QUAD, PS_SH_ONE, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "shadow repair one" },
            { VS_QUAD, PS_SH_DIL, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "shadow repair dilate" },
            { VS_QUAD, PS_SH_ERO, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "shadow repair erode" },
            { VS_QUAD, PS_SH_DOWN, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "shadow repair down" },
            { VS_QUAD, PS_SH_FILL, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "shadow repair fill" },
            { VS_BLIT, PS_FXAA, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_UNKNOWN, 0, "FXAA" },
        };
        for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
            ID3D12PipelineState *p;
            pso_desc(&d, rs, k[i].vs, k[i].ps, k[i].rt, k[i].ds, k[i].il);
            p = make_pso(dev, &d, &ms);
            npso++;
            if (p) { nok++; tot += ms; if (ms > worst) worst = ms; }
            else printf("FAIL %s: pipeline %s + %s (%s)\n", label, k_sh[k[i].vs].entry, k_sh[k[i].ps].entry, k[i].what);
            if (p && k[i].ps == PS_CLEAR) pso_clear = p;
            else if (p) ID3D12PipelineState_Release(p);
        }
        CHECK(nok == npso, "%s: %d of %d pipelines of the renderer created against one root signature; first creation %.2f ms total, worst %.2f ms",
              label, nok, npso, tot, worst);
    }
    {   /* ps_sres (SV_StencilRef) only where the hardware has it, as gpu_init checks */
        D3D12_FEATURE_DATA_D3D12_OPTIONS o;
        memset(&o, 0, sizeof o);
        ID3D12Device_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof o);
        if (o.PSSpecifiedStencilRefSupported) {
            ID3D12PipelineState *p;
            pso_desc(&d, rs, VS_PRESENT, PS_SRES, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D24_UNORM_S8_UINT, 0);
            d.DepthStencilState.StencilEnable = TRUE;
            d.DepthStencilState.StencilWriteMask = 0xFF;
            d.DepthStencilState.FrontFace.StencilFunc = d.DepthStencilState.BackFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            d.DepthStencilState.FrontFace.StencilPassOp = d.DepthStencilState.BackFace.StencilPassOp = D3D12_STENCIL_OP_REPLACE;
            d.DepthStencilState.FrontFace.StencilFailOp = d.DepthStencilState.BackFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
            d.DepthStencilState.FrontFace.StencilDepthFailOp = d.DepthStencilState.BackFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
            p = make_pso(dev, &d, NULL);
            CHECK(p != NULL, "%s: ps_sres (SV_StencilRef) pipeline", label);
            if (p) ID3D12PipelineState_Release(p);
        } else printf("INFO %s: no PSSpecifiedStencilRef; the renderer uses ps_sres_bit there, as on Direct3D 11\n", label);
    }

    /* 64 pipelines that differ only in blend, against Direct3D 11 blend states */
    {
        static const D3D12_BLEND f[8] = { D3D12_BLEND_ZERO, D3D12_BLEND_ONE, D3D12_BLEND_SRC_COLOR, D3D12_BLEND_INV_SRC_COLOR,
                                          D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_DEST_ALPHA, D3D12_BLEND_INV_DEST_ALPHA };
        double t12 = 0, w12 = 0, t11 = 0;
        int ok12 = 0;
        ID3D11Device *d11 = NULL;
        pso_desc(&d, rs, VS_MAIN, PS_MAIN, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_D24_UNORM_S8_UINT, 1);
        d.BlendState.RenderTarget[0].BlendEnable = TRUE;
        for (int i = 0; i < 64; i++) {
            ID3D12PipelineState *p;
            d.BlendState.RenderTarget[0].SrcBlend = f[i & 7];
            d.BlendState.RenderTarget[0].DestBlend = f[i >> 3];
            p = make_pso(dev, &d, &ms);
            if (p) { ok12++; t12 += ms; if (ms > w12) w12 = ms; ID3D12PipelineState_Release(p); }
        }
        if (SUCCEEDED(D3D11CreateDevice((IDXGIAdapter *)ad, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d11, NULL, NULL))) {
            for (int i = 0; i < 64; i++) {
                D3D11_BLEND_DESC b;
                ID3D11BlendState *s = NULL;
                double t0;
                memset(&b, 0, sizeof b);
                b.RenderTarget[0].BlendEnable = TRUE;
                b.RenderTarget[0].SrcBlend = (D3D11_BLEND)f[i & 7]; b.RenderTarget[0].DestBlend = (D3D11_BLEND)f[i >> 3];
                b.RenderTarget[0].BlendOp = b.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
                b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
                b.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                t0 = now_ms();
                ID3D11Device_CreateBlendState(d11, &b, &s);
                t11 += now_ms() - t0;
                if (s) ID3D11BlendState_Release(s);
            }
            ID3D11Device_Release(d11);
        }
        CHECK(ok12 == 64, "%s: 64 blend variants of the draw pipeline: Direct3D 12 %.2f ms (%.3f ms each, worst %.2f), Direct3D 11 blend states %.3f ms",
              label, t12, t12 / 64.0, w12, t11);
    }

    /* draw: clear, then vs_quad + ps_clear with clear_color from root CBV b2; read back */
    {
        ID3D12CommandQueue *q = NULL;
        ID3D12CommandAllocator *ca = NULL;
        ID3D12GraphicsCommandList *cl = NULL;
        ID3D12Fence *fence = NULL;
        ID3D12DescriptorHeap *rtvh = NULL;
        ID3D12Resource *rt = NULL, *cb = NULL, *rb = NULL;
        D3D12_COMMAND_QUEUE_DESC qd = { D3D12_COMMAND_LIST_TYPE_DIRECT, 0, D3D12_COMMAND_QUEUE_FLAG_NONE, 0 };
        D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
        D3D12_HEAP_PROPERTIES hp_def = { D3D12_HEAP_TYPE_DEFAULT }, hp_up = { D3D12_HEAP_TYPE_UPLOAD }, hp_rb = { D3D12_HEAP_TYPE_READBACK };
        D3D12_RESOURCE_DESC td, bd;
        D3D12_CLEAR_VALUE cv;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
        UINT64 fv = 0, rbsize = 0;
        HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL);
        const float bg[4] = { 0x20 / 255.f, 0x30 / 255.f, 0x40 / 255.f, 1.f };
        int ok = pso_clear != NULL;

        memset(&td, 0, sizeof td);
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = 64; td.Height = 64; td.DepthOrArraySize = 1;
        td.MipLevels = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
        td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        memset(&cv, 0, sizeof cv); cv.Format = td.Format; memcpy(cv.Color, bg, sizeof bg);
        ID3D12Device_GetCopyableFootprints(dev, &td, 0, 1, 0, &fp, NULL, NULL, &rbsize);
        memset(&bd, 0, sizeof bd);
        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 256; bd.Height = 1; bd.DepthOrArraySize = 1;
        bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        ok = ok && SUCCEEDED(ID3D12Device_CreateCommandQueue(dev, &qd, &IID_ID3D12CommandQueue, (void **)&q));
        ok = ok && SUCCEEDED(ID3D12Device_CreateCommandAllocator(dev, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&ca));
        ok = ok && SUCCEEDED(ID3D12Device_CreateCommandList(dev, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, ca, pso_clear, &IID_ID3D12GraphicsCommandList, (void **)&cl));
        ok = ok && SUCCEEDED(ID3D12Device_CreateFence(dev, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&fence));
        ok = ok && SUCCEEDED(ID3D12Device_CreateDescriptorHeap(dev, &hd, &IID_ID3D12DescriptorHeap, (void **)&rtvh));
        ok = ok && SUCCEEDED(ID3D12Device_CreateCommittedResource(dev, &hp_def, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, &IID_ID3D12Resource, (void **)&rt));
        ok = ok && SUCCEEDED(ID3D12Device_CreateCommittedResource(dev, &hp_up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void **)&cb));
        bd.Width = rbsize;
        ok = ok && SUCCEEDED(ID3D12Device_CreateCommittedResource(dev, &hp_rb, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void **)&rb));
        if (ok) {
            float *p = NULL;
            D3D12_RANGE none = { 0, 0 };
            D3D12_VIEWPORT vp = { 0, 0, 32, 32, 0, 1 };
            D3D12_RECT sc = { 0, 0, 64, 64 };
            D3D12_RESOURCE_BARRIER b;
            D3D12_TEXTURE_COPY_LOCATION dst, src;
            static const float yellow[4] = { 1, 1, 0, 1 };

            ID3D12Resource_Map(cb, 0, &none, (void **)&p);   /* the 256-byte CBV: clear_color */
            memcpy(p, yellow, sizeof yellow);
            ID3D12Resource_Unmap(cb, 0, NULL);
            ID3D12DescriptorHeap_GetCPUDescriptorHandleForHeapStart(rtvh, &rtv);
            ID3D12Device_CreateRenderTargetView(dev, rt, NULL, rtv);

            ID3D12GraphicsCommandList_ClearRenderTargetView(cl, rtv, bg, 0, NULL);
            ID3D12GraphicsCommandList_SetGraphicsRootSignature(cl, rs);
            ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(cl, 2, ID3D12Resource_GetGPUVirtualAddress(cb));
            ID3D12GraphicsCommandList_OMSetRenderTargets(cl, 1, &rtv, FALSE, NULL);
            ID3D12GraphicsCommandList_RSSetViewports(cl, 1, &vp);
            ID3D12GraphicsCommandList_RSSetScissorRects(cl, 1, &sc);
            ID3D12GraphicsCommandList_IASetPrimitiveTopology(cl, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ID3D12GraphicsCommandList_DrawInstanced(cl, 3, 1, 0, 0);

            memset(&b, 0, sizeof b);
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = rt; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
            ID3D12GraphicsCommandList_ResourceBarrier(cl, 1, &b);
            memset(&dst, 0, sizeof dst); memset(&src, 0, sizeof src);
            dst.pResource = rb; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp;
            src.pResource = rt; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
            ID3D12GraphicsCommandList_CopyTextureRegion(cl, &dst, 0, 0, 0, &src, NULL);
            ok = SUCCEEDED(ID3D12GraphicsCommandList_Close(cl));
            if (ok) {
                ID3D12CommandList *lists[1] = { (ID3D12CommandList *)cl };
                double t0 = now_ms();
                unsigned char *px = NULL;
                D3D12_RANGE all = { 0, (SIZE_T)rbsize };
                ID3D12CommandQueue_ExecuteCommandLists(q, 1, lists);
                wait_idle(q, fence, &fv, ev);
                ms = now_ms() - t0;
                ok = ID3D12Fence_GetCompletedValue(fence) >= fv && SUCCEEDED(ID3D12Device_GetDeviceRemovedReason(dev));
                if (ok && SUCCEEDED(ID3D12Resource_Map(rb, 0, &all, (void **)&px))) {
                    const UINT pitch = fp.Footprint.RowPitch;
                    uint32_t in, out;
                    memcpy(&in, px + 8 * pitch + 8 * 4, 4);
                    memcpy(&out, px + 48 * pitch + 48 * 4, 4);
                    ID3D12Resource_Unmap(rb, 0, &none);
                    in &= 0xFFFFFFu; out &= 0xFFFFFFu;
                    CHECK(in == 0xFFFF00u && out == 0x203040u,
                          "%s: clear + vs_quad/ps_clear (root CBV b2) + copy to readback + fence: pixel (8,8) %06X want FFFF00, (48,48) %06X want 203040; GPU round trip %.2f ms",
                          label, in, out, ms);
                } else CHECK(0, "%s: readback after the fence", label);
            } else CHECK(0, "%s: command list Close", label);
        } else CHECK(0, "%s: queue, allocator, list, fence, heap or resources", label);
        if (rb) ID3D12Resource_Release(rb);
        if (cb) ID3D12Resource_Release(cb);
        if (rt) ID3D12Resource_Release(rt);
        if (rtvh) ID3D12DescriptorHeap_Release(rtvh);
        if (fence) ID3D12Fence_Release(fence);
        if (cl) ID3D12GraphicsCommandList_Release(cl);
        if (ca) ID3D12CommandAllocator_Release(ca);
        if (q) ID3D12CommandQueue_Release(q);
        if (ev) CloseHandle(ev);
    }
    if (pso_clear) ID3D12PipelineState_Release(pso_clear);
    ID3D12RootSignature_Release(rs);
    ID3D12Device_Release(dev);
}

int main(int argc, char **argv)
{
    const char *which = argc > 1 ? argv[1] : "all";
    IDXGIFactory4 *f = NULL;
    int done = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&f))) { printf("FAIL no DXGI 1.4 factory\n"); return 1; }
    if (!compile_all()) return 1;
    if (!strcmp(which, "warp") || !strcmp(which, "all")) {
        IDXGIAdapter1 *a = NULL;
        if (SUCCEEDED(IDXGIFactory4_EnumWarpAdapter(f, &IID_IDXGIAdapter1, (void **)&a))) { probe(a, "warp"); IDXGIAdapter1_Release(a); done++; }
        else CHECK(0, "warp adapter");
    }
    if (!strcmp(which, "hardware") || !strcmp(which, "all")) {
        IDXGIAdapter1 *a = NULL;
        for (UINT i = 0; IDXGIFactory1_EnumAdapters1((IDXGIFactory1 *)f, i, &a) != DXGI_ERROR_NOT_FOUND; i++) {
            DXGI_ADAPTER_DESC1 ds;
            IDXGIAdapter1_GetDesc1(a, &ds);
            if (!(ds.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) { probe(a, "hardware"); IDXGIAdapter1_Release(a); done++; break; }
            IDXGIAdapter1_Release(a);
        }
    }
    IDXGIFactory4_Release(f);
    printf("DX12_PROBE %s (%d device%s)\n", g_fail ? "fail" : "pass", done, done == 1 ? "" : "s");
    return g_fail ? 1 : 0;
}
