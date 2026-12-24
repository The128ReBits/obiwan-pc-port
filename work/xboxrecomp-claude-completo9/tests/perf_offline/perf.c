/* Offline CPU profile of the production Direct3D 11 renderer.
 *
 * The renderer (nv2a_gpu_tt.c and everything it includes) is compiled into
 * this unit unchanged. No game code, game files or game executable are used:
 * guest memory is host memory laid out like the runtime's (guest_map), and a
 * synthetic frame shaped like
 * the measured L05_7 frame (about 1,900 draws) is written into a host
 * pushbuffer. The walk below repeats what the runtime's walker
 * (nv2a_pb_scan.c pb_segment_params) and outer executor
 * (nv2a_pb_exec.c nv2a_pb_exec_stream / nv2a_pb_exec_method, keep list)
 * do with those words, so the renderer sees the same calls in the same order.
 *
 * Every Direct3D 11 call the renderer makes goes through a counting wrapper
 * (category, calls, rdtsc time). The renderer's own RECOMP_PERFRT phase
 * timers and merge/flush reason counters are switched on for the run.
 *
 * Usage: perf.exe <warp|hardware> [--frames N] [--warm N] [--draws N]
 *        [--ff N] [--ff-vary] [--segs N] [--sc WxH] [--label X] [--nowait] [--menu] [--classes]
 *        [--sample] [--walk-ms X] [--digest] [--dump FILE]
 *        perf.exe same-image A.bmp B.bmp
 *        perf.exe <warp|hardware> --light   the optional lighting (cases.inc)
 * By default the frame is a gameplay frame: the widescreen camera hook has
 * fired (g_ws_cam_tick), so with RECOMP_ASPECT wider than 4:3 the HUD quads
 * take the widescreen HUD path as in a level. --menu leaves it unset.
 * --dump FILE writes the last presented image as a BMP (implies --digest):
 * for changes whose pixels may differ by rounding (compare two of them with same-image).
 * --digest prints, per frame, hashes of the presented image, the draw
 * arguments, the constant-buffer payloads, the decoded state and the
 * Direct3D call counts, and a DIGESTS line over the measured frames: an
 * optimisation behind a RECOMP_FIX_ switch must give the same DIGESTS with
 * the switch at 0 and at 1 (the timings of such a run are not meaningful).
 * Aspect, render scale and fix switches come from the environment as in the
 * game (RECOMP_ASPECT, RECOMP_RENDER_SCALE, RECOMP_FIX_*, RECOMP_CONST_JOIN...).
 */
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
#include <math.h>
#include <intrin.h>
#include "../../src/kernel/gpu_tt/platform/d3d11_dyn.h"

/* ---------------- Direct3D 11 call accounting ---------------- */

enum {
    PC_DRAW, PC_UPLOAD, PC_MAP_DISCARD, PC_MAP_NOOVER, PC_MAP_OTHER, PC_UNMAP,
    PC_COPY, PC_BIND_SHADER, PC_BIND_RES, PC_BIND_STATE, PC_BIND_RT, PC_CLEAR,
    PC_SYNC, PC_CREATE, PC_PRESENT, PC_N
};
static const char *const pc_name[PC_N] = {
    "draw", "update_subresource", "map_discard", "map_no_overwrite", "map_other", "unmap",
    "copy_resolve_mips", "bind_shader_layout", "bind_resources", "bind_state", "bind_targets", "clear",
    "flush_query", "create", "present",
};
static unsigned long long pc_ticks[PC_N], pc_calls[PC_N];
static unsigned long long pc_stack[16];
static unsigned pc_depth;

static __forceinline void pc_beg(void) { pc_stack[pc_depth++ & 15] = __rdtsc(); }
static __forceinline void pc_end(int cat)
{
    unsigned long long now = __rdtsc();
    pc_ticks[cat] += now - pc_stack[--pc_depth & 15];
    pc_calls[cat]++;
}
static __forceinline HRESULT pc_endh(int cat, HRESULT hr) { pc_end(cat); return hr; }

#define PC_V(cat, This, M, ...) (pc_beg(), (This)->lpVtbl->M(This, __VA_ARGS__), pc_end(cat))
#define PC_H(cat, This, M, ...) pc_endh(cat, (pc_beg(), (This)->lpVtbl->M(This, __VA_ARGS__)))

/* Fault injection (--fail-create, --fail-map, --fail-alloc, --lose-device;
 * cases.inc). The Nth Create* call that allocates (out pointer given), the
 * Nth Map or the Nth renderer malloc/calloc/realloc fails as an
 * out-of-memory driver or heap would: E_OUTOFMEMORY,
 * DXGI_ERROR_WAS_STILL_DRAWING for a DO_NOT_WAIT map, NULL. With "from" set
 * it fails that call and every later one. After an injected device loss
 * every Create* and Map fails with DXGI_ERROR_DEVICE_REMOVED, as on a
 * removed device. Off unless one of those options is given. The renderer
 * has worker threads: the counts are atomic. */
struct fault { volatile LONG n; LONG at; int from; };
static struct fault g_fc, g_fm, g_fa;   /* Create*, Map, malloc/calloc/realloc */
static volatile LONG g_failed;
static int g_lost, g_lose_next, g_fault_verbose;
static int fault_hit(struct fault *f)
{
    LONG n = InterlockedIncrement(&f->n);
    return f->at && (n == f->at || (f->from && n > f->at));
}
static HRESULT pf_gate(void *out, const char *what)
{
    if (!out) return S_OK;   /* a parameter check: nothing is allocated */
    if (!g_lost && !fault_hit(&g_fc)) return S_OK;
    *(void **)out = NULL;
    InterlockedIncrement(&g_failed);
    if (g_fault_verbose) printf("FAULT %s (create #%ld)\n", what, (long)g_fc.n);
    return g_lost ? DXGI_ERROR_DEVICE_REMOVED : E_OUTOFMEMORY;
}
static int pf_alloc_fails(const char *what, size_t n)
{
    if (!fault_hit(&g_fa)) return 0;
    InterlockedIncrement(&g_failed);
    if (g_fault_verbose) printf("FAULT %s %zu bytes (alloc #%ld)\n", what, n, (long)g_fa.n);
    return 1;
}
static void *pf_malloc(size_t n) { return pf_alloc_fails("malloc", n) ? NULL : malloc(n); }
static void *pf_calloc(size_t n, size_t s) { return pf_alloc_fails("calloc", n * s) ? NULL : calloc(n, s); }
/* a failed realloc leaves the block as it was */
static void *pf_realloc(void *p, size_t n) { return pf_alloc_fails("realloc", n) ? NULL : realloc(p, n); }

static HRESULT pc_map(ID3D11DeviceContext *ctx, ID3D11Resource *res, UINT sub, D3D11_MAP type,
                      UINT flags, D3D11_MAPPED_SUBRESOURCE *out)
{
    int cat = type == D3D11_MAP_WRITE_DISCARD ? PC_MAP_DISCARD :
              type == D3D11_MAP_WRITE_NO_OVERWRITE ? PC_MAP_NOOVER : PC_MAP_OTHER;
    HRESULT hr;
    if (g_lost || fault_hit(&g_fm)) {
        if (out) memset(out, 0, sizeof *out);
        InterlockedIncrement(&g_failed);
        if (g_fault_verbose) printf("FAULT Map type %d flags %u (map #%ld)\n", (int)type, flags, (long)g_fm.n);
        return g_lost ? DXGI_ERROR_DEVICE_REMOVED :
               (flags & D3D11_MAP_FLAG_DO_NOT_WAIT) ? DXGI_ERROR_WAS_STILL_DRAWING : E_OUTOFMEMORY;
    }
    pc_beg();
    hr = ctx->lpVtbl->Map(ctx, res, sub, type, flags, out);
    pc_end(cat);
    return hr;
}

/* --digest: FNV-1a hashes of what the renderer hands Direct3D, per frame, so
 * an optimisation can be shown to leave the output bit-identical (run the
 * same frames with its RECOMP_FIX_ switch on and off and compare). Pointers
 * are never hashed: they differ from run to run. */
static int g_digest;
enum { DG_IMAGE, DG_DRAWS, DG_UPLOADS, DG_STATE, DG_CALLS, DG_N };
static const char *const dg_name[DG_N] = { "image", "draws", "uploads", "state", "calls" };
static uint64_t g_dg[DG_N], g_dg_all[DG_N];   /* this frame; every measured frame */
static void dg_reset(void) { for (int i = 0; i < DG_N; ++i) g_dg[i] = 0xCBF29CE484222325ull; }
static void dg_bytes(int k, const void *p, size_t n)
{
    const uint8_t *b = p;
    uint64_t h = g_dg[k];
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 0x100000001B3ull; }
    g_dg[k] = h;
}
static void dg_u32(int k, uint32_t v) { dg_bytes(k, &v, 4); }
static void dg_backbuffer(IDXGISwapChain *chain);   /* after the renderer: needs its device */

static void pc_draw_indexed(ID3D11DeviceContext *ctx, UINT count, UINT start, INT base)
{
    if (g_digest) { dg_u32(DG_DRAWS, 1); dg_u32(DG_DRAWS, count); dg_u32(DG_DRAWS, start); dg_u32(DG_DRAWS, (uint32_t)base); }
    pc_beg(); ctx->lpVtbl->DrawIndexed(ctx, count, start, base); pc_end(PC_DRAW);
}
static void pc_draw(ID3D11DeviceContext *ctx, UINT count, UINT start)
{
    if (g_digest) { dg_u32(DG_DRAWS, 2); dg_u32(DG_DRAWS, count); dg_u32(DG_DRAWS, start); }
    pc_beg(); ctx->lpVtbl->Draw(ctx, count, start); pc_end(PC_DRAW);
}
static void pc_draw_indexed_instanced(ID3D11DeviceContext *ctx, UINT count, UINT inst, UINT start, INT base, UINT first)
{
    if (g_digest) {
        dg_u32(DG_DRAWS, 3); dg_u32(DG_DRAWS, count); dg_u32(DG_DRAWS, inst);
        dg_u32(DG_DRAWS, start); dg_u32(DG_DRAWS, (uint32_t)base); dg_u32(DG_DRAWS, first);
    }
    pc_beg(); ctx->lpVtbl->DrawIndexedInstanced(ctx, count, inst, start, base, first); pc_end(PC_DRAW);
}
static void pc_draw_instanced(ID3D11DeviceContext *ctx, UINT count, UINT inst, UINT start, UINT first)
{
    if (g_digest) { dg_u32(DG_DRAWS, 4); dg_u32(DG_DRAWS, count); dg_u32(DG_DRAWS, inst); dg_u32(DG_DRAWS, start); dg_u32(DG_DRAWS, first); }
    pc_beg(); ctx->lpVtbl->DrawInstanced(ctx, count, inst, start, first); pc_end(PC_DRAW);
}
/* Buffer payloads (constants) are hashed; texture payloads reach the image. */
static void pc_update(ID3D11DeviceContext *ctx, ID3D11Resource *res, UINT sub, const D3D11_BOX *box,
                      const void *src, UINT row, UINT depth)
{
    if (g_digest && src && res) {   /* (a NULL resource goes on to D3D11 as it is: the sweep sees what it does) */
        D3D11_RESOURCE_DIMENSION dim;
        res->lpVtbl->GetType(res, &dim);
        if (dim == D3D11_RESOURCE_DIMENSION_BUFFER) {
            D3D11_BUFFER_DESC d;
            ((ID3D11Buffer *)res)->lpVtbl->GetDesc((ID3D11Buffer *)res, &d);
            UINT lo = box ? box->left : 0, hi = box ? box->right : d.ByteWidth;
            dg_u32(DG_UPLOADS, d.ByteWidth); dg_u32(DG_UPLOADS, lo);
            if (hi > lo) dg_bytes(DG_UPLOADS, src, hi - lo);
        } else dg_u32(DG_UPLOADS, 0x7E7u);
    }
    pc_beg(); ctx->lpVtbl->UpdateSubresource(ctx, res, sub, box, src, row, depth); pc_end(PC_UPLOAD);
}

static long g_lost_presents;   /* Present calls made on the removed device */
static HRESULT pc_present(IDXGISwapChain *chain, UINT interval, UINT flags)
{
    HRESULT hr;
    if (g_digest) dg_backbuffer(chain);
    if (g_lose_next || g_lost) {   /* injected device loss: this Present reports it */
        if (g_lost) ++g_lost_presents;
        g_lose_next = 0;
        g_lost = 1;
        return DXGI_ERROR_DEVICE_REMOVED;
    }
    pc_beg();
    hr = chain->lpVtbl->Present(chain, interval, flags);
    pc_end(PC_PRESENT);
    /* The composition chain has no visual: it reports occluded. */
    return hr == DXGI_STATUS_OCCLUDED ? S_OK : hr;
}

#undef ID3D11DeviceContext_Draw
#define ID3D11DeviceContext_Draw(This, ...) pc_draw(This, __VA_ARGS__)
#undef ID3D11DeviceContext_DrawIndexed
#define ID3D11DeviceContext_DrawIndexed(This, ...) pc_draw_indexed(This, __VA_ARGS__)
#undef ID3D11DeviceContext_DrawIndexedInstanced
#define ID3D11DeviceContext_DrawIndexedInstanced(This, ...) pc_draw_indexed_instanced(This, __VA_ARGS__)
#undef ID3D11DeviceContext_DrawInstanced
#define ID3D11DeviceContext_DrawInstanced(This, ...) pc_draw_instanced(This, __VA_ARGS__)
#undef ID3D11DeviceContext_UpdateSubresource
#define ID3D11DeviceContext_UpdateSubresource(This, r, s, b, p, rp, dp) pc_update(This, (ID3D11Resource *)(r), s, b, p, rp, dp)
#undef ID3D11DeviceContext_Map
#define ID3D11DeviceContext_Map(This, r, s, t, f, m) pc_map(This, r, s, t, f, m)
#undef ID3D11DeviceContext_Unmap
#define ID3D11DeviceContext_Unmap(This, ...) PC_V(PC_UNMAP, This, Unmap, __VA_ARGS__)
#undef ID3D11DeviceContext_CopySubresourceRegion
#define ID3D11DeviceContext_CopySubresourceRegion(This, ...) PC_V(PC_COPY, This, CopySubresourceRegion, __VA_ARGS__)
#undef ID3D11DeviceContext_CopyResource
#define ID3D11DeviceContext_CopyResource(This, ...) PC_V(PC_COPY, This, CopyResource, __VA_ARGS__)
#undef ID3D11DeviceContext_ResolveSubresource
#define ID3D11DeviceContext_ResolveSubresource(This, ...) PC_V(PC_COPY, This, ResolveSubresource, __VA_ARGS__)
#undef ID3D11DeviceContext_GenerateMips
#define ID3D11DeviceContext_GenerateMips(This, ...) PC_V(PC_COPY, This, GenerateMips, __VA_ARGS__)
#undef ID3D11DeviceContext_VSSetShader
#define ID3D11DeviceContext_VSSetShader(This, ...) PC_V(PC_BIND_SHADER, This, VSSetShader, __VA_ARGS__)
#undef ID3D11DeviceContext_PSSetShader
#define ID3D11DeviceContext_PSSetShader(This, ...) PC_V(PC_BIND_SHADER, This, PSSetShader, __VA_ARGS__)
#undef ID3D11DeviceContext_GSSetShader
#define ID3D11DeviceContext_GSSetShader(This, ...) PC_V(PC_BIND_SHADER, This, GSSetShader, __VA_ARGS__)
#undef ID3D11DeviceContext_IASetInputLayout
#define ID3D11DeviceContext_IASetInputLayout(This, ...) PC_V(PC_BIND_SHADER, This, IASetInputLayout, __VA_ARGS__)
#undef ID3D11DeviceContext_PSSetShaderResources
#define ID3D11DeviceContext_PSSetShaderResources(This, ...) PC_V(PC_BIND_RES, This, PSSetShaderResources, __VA_ARGS__)
#undef ID3D11DeviceContext_VSSetShaderResources
#define ID3D11DeviceContext_VSSetShaderResources(This, ...) PC_V(PC_BIND_RES, This, VSSetShaderResources, __VA_ARGS__)
#undef ID3D11DeviceContext_PSSetSamplers
#define ID3D11DeviceContext_PSSetSamplers(This, ...) PC_V(PC_BIND_RES, This, PSSetSamplers, __VA_ARGS__)
#undef ID3D11DeviceContext_PSSetConstantBuffers
#define ID3D11DeviceContext_PSSetConstantBuffers(This, ...) PC_V(PC_BIND_RES, This, PSSetConstantBuffers, __VA_ARGS__)
#undef ID3D11DeviceContext_VSSetConstantBuffers
#define ID3D11DeviceContext_VSSetConstantBuffers(This, ...) PC_V(PC_BIND_RES, This, VSSetConstantBuffers, __VA_ARGS__)
#undef ID3D11DeviceContext_IASetVertexBuffers
#define ID3D11DeviceContext_IASetVertexBuffers(This, ...) PC_V(PC_BIND_RES, This, IASetVertexBuffers, __VA_ARGS__)
#undef ID3D11DeviceContext_IASetIndexBuffer
#define ID3D11DeviceContext_IASetIndexBuffer(This, ...) PC_V(PC_BIND_RES, This, IASetIndexBuffer, __VA_ARGS__)
#undef ID3D11DeviceContext_SOSetTargets
#define ID3D11DeviceContext_SOSetTargets(This, ...) PC_V(PC_BIND_RES, This, SOSetTargets, __VA_ARGS__)
#undef ID3D11DeviceContext_OMSetBlendState
#define ID3D11DeviceContext_OMSetBlendState(This, ...) PC_V(PC_BIND_STATE, This, OMSetBlendState, __VA_ARGS__)
#undef ID3D11DeviceContext_OMSetDepthStencilState
#define ID3D11DeviceContext_OMSetDepthStencilState(This, ...) PC_V(PC_BIND_STATE, This, OMSetDepthStencilState, __VA_ARGS__)
#undef ID3D11DeviceContext_RSSetState
#define ID3D11DeviceContext_RSSetState(This, ...) PC_V(PC_BIND_STATE, This, RSSetState, __VA_ARGS__)
#undef ID3D11DeviceContext_RSSetViewports
#define ID3D11DeviceContext_RSSetViewports(This, ...) PC_V(PC_BIND_STATE, This, RSSetViewports, __VA_ARGS__)
#undef ID3D11DeviceContext_RSSetScissorRects
#define ID3D11DeviceContext_RSSetScissorRects(This, ...) PC_V(PC_BIND_STATE, This, RSSetScissorRects, __VA_ARGS__)
#undef ID3D11DeviceContext_IASetPrimitiveTopology
#define ID3D11DeviceContext_IASetPrimitiveTopology(This, ...) PC_V(PC_BIND_STATE, This, IASetPrimitiveTopology, __VA_ARGS__)
#undef ID3D11DeviceContext_OMSetRenderTargets
#define ID3D11DeviceContext_OMSetRenderTargets(This, ...) PC_V(PC_BIND_RT, This, OMSetRenderTargets, __VA_ARGS__)
#undef ID3D11DeviceContext_ClearRenderTargetView
#define ID3D11DeviceContext_ClearRenderTargetView(This, ...) PC_V(PC_CLEAR, This, ClearRenderTargetView, __VA_ARGS__)
#undef ID3D11DeviceContext_ClearDepthStencilView
#define ID3D11DeviceContext_ClearDepthStencilView(This, ...) PC_V(PC_CLEAR, This, ClearDepthStencilView, __VA_ARGS__)
#undef ID3D11DeviceContext_Flush
#define ID3D11DeviceContext_Flush(This) (pc_beg(), (This)->lpVtbl->Flush(This), pc_end(PC_SYNC))
#undef ID3D11DeviceContext_Begin
#define ID3D11DeviceContext_Begin(This, ...) PC_V(PC_SYNC, This, Begin, __VA_ARGS__)
#undef ID3D11DeviceContext_End
#define ID3D11DeviceContext_End(This, ...) PC_V(PC_SYNC, This, End, __VA_ARGS__)
#undef ID3D11DeviceContext_GetData
#define ID3D11DeviceContext_GetData(This, ...) PC_H(PC_SYNC, This, GetData, __VA_ARGS__)
/* Device Create*: counted, and gated by the fault injection above. */
static HRESULT pf_CreateBuffer(ID3D11Device *pf_dev, const D3D11_BUFFER_DESC *a, const D3D11_SUBRESOURCE_DATA *b, ID3D11Buffer **o)
{ HRESULT pf_hr = pf_gate(o, "CreateBuffer"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateBuffer, a, b, o); }
static HRESULT pf_CreateTexture2D(ID3D11Device *pf_dev, const D3D11_TEXTURE2D_DESC *a, const D3D11_SUBRESOURCE_DATA *b, ID3D11Texture2D **o)
{ HRESULT pf_hr = pf_gate(o, "CreateTexture2D"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateTexture2D, a, b, o); }
static HRESULT pf_CreateTexture3D(ID3D11Device *pf_dev, const D3D11_TEXTURE3D_DESC *a, const D3D11_SUBRESOURCE_DATA *b, ID3D11Texture3D **o)
{ HRESULT pf_hr = pf_gate(o, "CreateTexture3D"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateTexture3D, a, b, o); }
static HRESULT pf_CreateShaderResourceView(ID3D11Device *pf_dev, ID3D11Resource *a, const D3D11_SHADER_RESOURCE_VIEW_DESC *b, ID3D11ShaderResourceView **o)
{ HRESULT pf_hr = pf_gate(o, "CreateShaderResourceView"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateShaderResourceView, a, b, o); }
static HRESULT pf_CreateRenderTargetView(ID3D11Device *pf_dev, ID3D11Resource *a, const D3D11_RENDER_TARGET_VIEW_DESC *b, ID3D11RenderTargetView **o)
{ HRESULT pf_hr = pf_gate(o, "CreateRenderTargetView"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateRenderTargetView, a, b, o); }
static HRESULT pf_CreateDepthStencilView(ID3D11Device *pf_dev, ID3D11Resource *a, const D3D11_DEPTH_STENCIL_VIEW_DESC *b, ID3D11DepthStencilView **o)
{ HRESULT pf_hr = pf_gate(o, "CreateDepthStencilView"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateDepthStencilView, a, b, o); }
static HRESULT pf_CreateVertexShader(ID3D11Device *pf_dev, const void *a, SIZE_T b, ID3D11ClassLinkage *c, ID3D11VertexShader **o)
{ HRESULT pf_hr = pf_gate(o, "CreateVertexShader"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateVertexShader, a, b, c, o); }
static HRESULT pf_CreatePixelShader(ID3D11Device *pf_dev, const void *a, SIZE_T b, ID3D11ClassLinkage *c, ID3D11PixelShader **o)
{ HRESULT pf_hr = pf_gate(o, "CreatePixelShader"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreatePixelShader, a, b, c, o); }
static HRESULT pf_CreateInputLayout(ID3D11Device *pf_dev, const D3D11_INPUT_ELEMENT_DESC *a, UINT b, const void *c, SIZE_T d, ID3D11InputLayout **o)
{ HRESULT pf_hr = pf_gate(o, "CreateInputLayout"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateInputLayout, a, b, c, d, o); }
static HRESULT pf_CreateBlendState(ID3D11Device *pf_dev, const D3D11_BLEND_DESC *a, ID3D11BlendState **o)
{ HRESULT pf_hr = pf_gate(o, "CreateBlendState"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateBlendState, a, o); }
static HRESULT pf_CreateDepthStencilState(ID3D11Device *pf_dev, const D3D11_DEPTH_STENCIL_DESC *a, ID3D11DepthStencilState **o)
{ HRESULT pf_hr = pf_gate(o, "CreateDepthStencilState"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateDepthStencilState, a, o); }
static HRESULT pf_CreateRasterizerState(ID3D11Device *pf_dev, const D3D11_RASTERIZER_DESC *a, ID3D11RasterizerState **o)
{ HRESULT pf_hr = pf_gate(o, "CreateRasterizerState"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateRasterizerState, a, o); }
static HRESULT pf_CreateSamplerState(ID3D11Device *pf_dev, const D3D11_SAMPLER_DESC *a, ID3D11SamplerState **o)
{ HRESULT pf_hr = pf_gate(o, "CreateSamplerState"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateSamplerState, a, o); }
static HRESULT pf_CreateQuery(ID3D11Device *pf_dev, const D3D11_QUERY_DESC *a, ID3D11Query **o)
{ HRESULT pf_hr = pf_gate(o, "CreateQuery"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateQuery, a, o); }
static HRESULT pf_CreateGeometryShaderWithStreamOutput(ID3D11Device *pf_dev, const void *a, SIZE_T b, const D3D11_SO_DECLARATION_ENTRY *c, UINT d, const UINT *e, UINT f, UINT g, ID3D11ClassLinkage *h, ID3D11GeometryShader **o)
{ HRESULT pf_hr = pf_gate(o, "CreateGeometryShaderWithStreamOutput"); return pf_hr != S_OK ? pf_hr : PC_H(PC_CREATE, pf_dev, CreateGeometryShaderWithStreamOutput, a, b, c, d, e, f, g, h, o); }
#undef ID3D11Device_CreateBuffer
#define ID3D11Device_CreateBuffer(This, ...) pf_CreateBuffer(This, __VA_ARGS__)
#undef ID3D11Device_CreateTexture2D
#define ID3D11Device_CreateTexture2D(This, ...) pf_CreateTexture2D(This, __VA_ARGS__)
#undef ID3D11Device_CreateTexture3D
#define ID3D11Device_CreateTexture3D(This, ...) pf_CreateTexture3D(This, __VA_ARGS__)
#undef ID3D11Device_CreateShaderResourceView
#define ID3D11Device_CreateShaderResourceView(This, ...) pf_CreateShaderResourceView(This, __VA_ARGS__)
#undef ID3D11Device_CreateRenderTargetView
#define ID3D11Device_CreateRenderTargetView(This, ...) pf_CreateRenderTargetView(This, __VA_ARGS__)
#undef ID3D11Device_CreateDepthStencilView
#define ID3D11Device_CreateDepthStencilView(This, ...) pf_CreateDepthStencilView(This, __VA_ARGS__)
#undef ID3D11Device_CreateVertexShader
#define ID3D11Device_CreateVertexShader(This, ...) pf_CreateVertexShader(This, __VA_ARGS__)
#undef ID3D11Device_CreatePixelShader
#define ID3D11Device_CreatePixelShader(This, ...) pf_CreatePixelShader(This, __VA_ARGS__)
#undef ID3D11Device_CreateInputLayout
#define ID3D11Device_CreateInputLayout(This, ...) pf_CreateInputLayout(This, __VA_ARGS__)
#undef ID3D11Device_CreateBlendState
#define ID3D11Device_CreateBlendState(This, ...) pf_CreateBlendState(This, __VA_ARGS__)
#undef ID3D11Device_CreateDepthStencilState
#define ID3D11Device_CreateDepthStencilState(This, ...) pf_CreateDepthStencilState(This, __VA_ARGS__)
#undef ID3D11Device_CreateRasterizerState
#define ID3D11Device_CreateRasterizerState(This, ...) pf_CreateRasterizerState(This, __VA_ARGS__)
#undef ID3D11Device_CreateSamplerState
#define ID3D11Device_CreateSamplerState(This, ...) pf_CreateSamplerState(This, __VA_ARGS__)
#undef ID3D11Device_CreateQuery
#define ID3D11Device_CreateQuery(This, ...) pf_CreateQuery(This, __VA_ARGS__)
#undef ID3D11Device_CreateGeometryShaderWithStreamOutput
#define ID3D11Device_CreateGeometryShaderWithStreamOutput(This, ...) pf_CreateGeometryShaderWithStreamOutput(This, __VA_ARGS__)
#undef ID3D11Device_GetDeviceRemovedReason
#define ID3D11Device_GetDeviceRemovedReason(This) \
    (g_lost ? DXGI_ERROR_DEVICE_REMOVED : (This)->lpVtbl->GetDeviceRemovedReason(This))
#undef IDXGISwapChain_Present
#define IDXGISwapChain_Present(chain, interval, flags) pc_present(chain, interval, flags)

/* The renderer asks for a hardware device; --warp swaps the driver type. */
static int perf_warp;
static HRESULT WINAPI perf_create_device(IDXGIAdapter *a, D3D_DRIVER_TYPE t, HMODULE sw, UINT fl,
    const D3D_FEATURE_LEVEL *lv, UINT nlv, UINT sdk, ID3D11Device **dev, D3D_FEATURE_LEVEL *got,
    ID3D11DeviceContext **ctx)
{
    return tt_D3D11CreateDevice(a, perf_warp ? D3D_DRIVER_TYPE_WARP : t, sw, fl, lv, nlv, sdk, dev, got, ctx);
}
#undef D3D11CreateDevice
#define D3D11CreateDevice perf_create_device

/* The renderer's heap allocations (not this harness's: undone below) */
#define malloc(n) pf_malloc(n)
#define calloc(n, s) pf_calloc(n, s)
#define realloc(p, n) pf_realloc(p, n)
#include "../../src/kernel/nv2a_gpu_tt.c"
#undef getenv
#include "../../src/kernel/nv2a_gpu_tt_shims.c"
#undef malloc
#undef calloc
#undef realloc

/* The last presented image as 0xAARRGGBB words (B8G8R8A8 back buffer), for
 * the probes of cases.inc. */
static uint32_t *g_cap;
static UINT g_cap_w, g_cap_h;
static unsigned g_cap_count;

/* --digest: the presented image, read back before Present (direct vtable
 * calls: not counted as the renderer's). */
static void dg_backbuffer(IDXGISwapChain *chain)
{
    ID3D11Texture2D *bb = NULL, *st = NULL;
    D3D11_TEXTURE2D_DESC d;
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(chain->lpVtbl->GetBuffer(chain, 0, &IID_ID3D11Texture2D, (void **)&bb))) { dg_u32(DG_IMAGE, 0xBAD0u); return; }
    bb->lpVtbl->GetDesc(bb, &d);
    d.BindFlags = d.MiscFlags = 0;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (SUCCEEDED(g_dev->lpVtbl->CreateTexture2D(g_dev, &d, NULL, &st))) {
        g_ctx->lpVtbl->CopyResource(g_ctx, (ID3D11Resource *)st, (ID3D11Resource *)bb);
        if (SUCCEEDED(g_ctx->lpVtbl->Map(g_ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) {
            UINT bpp = d.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4;
            dg_u32(DG_IMAGE, d.Width); dg_u32(DG_IMAGE, d.Height);
            for (UINT y = 0; y < d.Height; ++y) dg_bytes(DG_IMAGE, (const uint8_t *)m.pData + (size_t)y * m.RowPitch, (size_t)d.Width * bpp);
            if (bpp == 4) {
                if (g_cap_w != d.Width || g_cap_h != d.Height) {
                    free(g_cap);
                    g_cap = malloc((size_t)d.Width * d.Height * 4);
                    if (!g_cap) { fprintf(stderr, "out of memory (capture)\n"); exit(1); }
                    g_cap_w = d.Width;
                    g_cap_h = d.Height;
                }
                for (UINT y = 0; y < d.Height; ++y)
                    memcpy(g_cap + (size_t)y * d.Width, (const uint8_t *)m.pData + (size_t)y * m.RowPitch, (size_t)d.Width * 4);
                g_cap_count++;
            }
            g_ctx->lpVtbl->Unmap(g_ctx, (ID3D11Resource *)st, 0);
        } else dg_u32(DG_IMAGE, 0xBAD2u);
        st->lpVtbl->Release(st);
    } else dg_u32(DG_IMAGE, 0xBAD1u);
    bb->lpVtbl->Release(bb);
}

/* --dump FILE: the last image captured, as a 32-bit top-down BMP. */
static const char *g_dump;
static void dump_image(void)
{
    BITMAPFILEHEADER fh = {0};
    BITMAPINFOHEADER ih = {0};
    size_t bytes = (size_t)g_cap_w * g_cap_h * 4;
    FILE *f = g_cap ? fopen(g_dump, "wb") : NULL;
    if (!f) { fprintf(stderr, "--dump: nothing written\n"); return; }
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = (DWORD)(fh.bfOffBits + bytes);
    ih.biSize = sizeof ih; ih.biWidth = (LONG)g_cap_w; ih.biHeight = -(LONG)g_cap_h; ih.biPlanes = 1; ih.biBitCount = 32;
    fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f); fwrite(g_cap, 1, bytes, f);
    fclose(f);
}

/* --digest: the decoded state the walk leaves behind (statistics included:
 * they count what was transformed and drawn). */
static void dg_state(void)
{
    dg_bytes(DG_STATE, &s_3d, sizeof s_3d);
    dg_bytes(DG_STATE, s_ffr, sizeof s_ffr);
    dg_bytes(DG_STATE, &s_ff_gpu_gen, sizeof s_ff_gpu_gen);
    dg_u32(DG_STATE, s_gpu.prim); dg_u32(DG_STATE, s_gpu.idx_count);
    dg_u32(DG_STATE, s_gpu.color_offset); dg_u32(DG_STATE, s_gpu.pitch); dg_u32(DG_STATE, s_gpu.format);
    dg_u32(DG_STATE, s_gpu.clip_w); dg_u32(DG_STATE, s_gpu.clip_h); dg_u32(DG_STATE, s_gpu.draws);
    dg_u32(DG_STATE, s_gpu.tex.offset);
    /* the vertex arrays and the change tracking between draws */
    dg_bytes(DG_STATE, s_gpu.attr, sizeof s_gpu.attr);
    dg_bytes(DG_STATE, s_mlast, sizeof s_mlast);
    dg_bytes(DG_STATE, s_mseen, sizeof s_mseen);
    dg_u32(DG_STATE, s_chg); dg_u32(DG_STATE, (uint32_t)s_vpc_dirty); dg_u32(DG_STATE, s_vp_gen);
    dg_u32(DG_STATE, s_grp); dg_u32(DG_STATE, s_grp_su);
}

#define CHECK(expression) do { \
    if (!(expression)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); \
        exit(1); \
    } \
} while (0)

/* ---------------- runtime services the renderer links against ---------------- */

static HWND test_window;
static uint8_t *guest;
static uint32_t guest_top = XBOX_CONTIG_SIZE;
static uint8_t page_names[XBOX_CONTIG_SIZE >> 12];
uint32_t g_xbox_image_lo, g_xbox_image_hi;
long long g_perf_rt_begin;
volatile LONG64 g_input_change_qpc;
volatile uint32_t g_nv2a_last_swap;

/* As kernel_bridge.c: RECOMP_FIX_<NAME>, on unless it starts with 0;
 * FF_GPU only with =1. Silent here. */
int xbox_RecompFix(const char *name)
{
    char var[64];
    const char *v;
    snprintf(var, sizeof var, "RECOMP_FIX_%s", name);
    v = getenv(var);
    return !strcmp(name, "FF_GPU") ? (v && !strcmp(v, "1")) : !(v && *v == '0');
}

ptrdiff_t xbox_GetMemoryOffset(void) { return (ptrdiff_t)guest - XBOX_CONTIG_BASE; }
volatile uint32_t *xbox_Nv2aRegPtr(uint32_t offset) { (void)offset; return NULL; }
int nv2a_pb_dma_walk(void) { return 0; }
uint32_t nv2a_pb_seg_pend_bytes(uint32_t va) { (void)va; return 0; }
void nv2a_pk_report(FILE *f, double ms_per_tick) { (void)f; (void)ms_per_tick; }
size_t xbox_GetMappedSize(void) { return XBOX_CONTIG_SIZE; }
uint32_t xbox_ContiguousAllocatedBytes(void) { return guest_top; }
const volatile uint8_t *xbox_ContiguousPageMap(void) { return page_names; }
const volatile uint8_t *xbox_PhysRamNameMap(void) { return page_names; }
uint32_t xbox_VblankCount(void) { return 0; }
void xbox_Nv2aFrameCounterFlip(void) {}
void xbox_FramebufferWindowStart(void) {}
/* The window (src/video/fb_present.c) as far as --lose-device needs it: a
 * frame handed over while the renderer owns the window is ignored there. */
static int g_win_gpu_owned;
static unsigned g_win_frames;
static uint32_t g_win_base, g_win_pitch;
void xbox_FramebufferWindowSet(uint32_t base, uint32_t pitch) { (void)base; (void)pitch; }
void xbox_FramebufferWindowPresent(uint32_t base, uint32_t pitch)
{
    if (!base || !pitch || g_win_gpu_owned) return;
    ++g_win_frames;
    g_win_base = base;
    g_win_pitch = pitch;
}
void xbox_FramebufferSetGpuOwned(int on) { g_win_gpu_owned = on; }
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

/* ---------------- host pushbuffer ---------------- */

static uint32_t *pb;
static size_t pb_n, pb_cap;
static size_t seg_end[256];
static unsigned seg_n;

static void pw(uint32_t w)
{
    if (pb_n == pb_cap) {
        pb_cap = pb_cap ? pb_cap * 2 : (size_t)1 << 16;
        pb = realloc(pb, pb_cap * sizeof *pb);
        CHECK(pb);
    }
    pb[pb_n++] = w;
}
static void hdr(uint32_t subch, uint32_t method, uint32_t count, int noninc)
{
    CHECK(count && count <= 2047);
    pw((noninc ? 0x40000000u : 0u) | (count << 18) | (subch << 13) | method);
}
static void m1(uint32_t method, uint32_t v) { hdr(0, method, 1, 0); pw(v); }
static uint32_t fbits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
static void mn(uint32_t method, const uint32_t *v, uint32_t n)
{
    hdr(0, method, n, 0);
    for (uint32_t i = 0; i < n; ++i) pw(v[i]);
}
static void mni(uint32_t method, const uint32_t *v, uint32_t n)
{
    while (n) {
        uint32_t c = n > 2047 ? 2047 : n;
        hdr(0, method, c, 1);
        for (uint32_t i = 0; i < c; ++i) pw(v[i]);
        v += c;
        n -= c;
    }
}
static void kick(void)
{
    hdr(5, 0x0310, 1, 0);
    pw(0);
    CHECK(seg_n < ARRAYSIZE(seg_end));
    seg_end[seg_n++] = pb_n;
}

/* ---------------- the runtime's walk, as nv2a_pb_scan.c / nv2a_pb_exec.c ---------------- */

static uint32_t s_oreg[0x800];
static uint32_t s_ack;
static unsigned long long g_acks;
static int g_bulk = 1;
static LARGE_INTEGER g_qpf;
static long long g_present_qpc;   /* QPC ticks inside nv2a_gpu_tt_present this frame */

static void ack_tick(void) { if ((++s_ack & 0xFFu) == 0) g_acks++; }

/* --classes: inclusive time per method class (rdtsc around each call; it
 * adds its own cost, so the walk total of such a run is inflated). */
enum {
    MC_END, MC_BEGIN, MC_ARRAYS, MC_TEXTURE, MC_CONSTS, MC_PROGRAM, MC_INDEX, MC_INLINE,
    MC_STATE, MC_KEEP, MC_S_CONSTS, MC_S_INDEX, MC_S_INLINE, MC_S_REGS, MC_SAME, MC_N
};
static const char *const mc_name[MC_N] = {
    "end 0x17FC=0", "begin 0x17FC", "vertex arrays 0x1720-0x179F", "texture 0x1B00-0x1BFF",
    "const load 0x0B80/0x1EA4", "program 0x0B00/0x1E9C/0x1EA0", "index/draw-arrays 0x1800-0x1813",
    "inline 0x1818 (single)", "other state", "kept: note/scanout/flip+present",
    "stream: constants", "stream: indices", "stream: inline", "stream: registers", "dropped: same value",
};
static int g_classes;
static unsigned long long mc_ticks[MC_N], mc_calls[MC_N];
static int mc_class(uint32_t method, uint32_t param)
{
    if (method == 0x17FC) return param ? MC_BEGIN : MC_END;
    if (method >= 0x1720 && method < 0x17A0) return MC_ARRAYS;
    if (method >= 0x1B00 && method < 0x1C00) return MC_TEXTURE;
    if ((method >= 0x0B80 && method < 0x0C00) || method == 0x1EA4) return MC_CONSTS;
    if ((method >= 0x0B00 && method < 0x0B80) || method == 0x1E9C || method == 0x1EA0) return MC_PROGRAM;
    if (method >= 0x1800 && method < 0x1814) return MC_INDEX;
    if (method == 0x1818) return MC_INLINE;
    return MC_STATE;
}

/* nv2a_pb_exec_method (outer): register mirror, then the keep list. */
static void outer_method(uint32_t subch, uint32_t method, uint32_t param)
{
    if (subch == 0) s_oreg[(method & 0x1FFCu) / 4] = param;
    int keep = (subch == 5 && method == 0x0310) ||
               (subch == 0 && (method == 0x0100 || (method >= 0x0120 && method <= 0x0130) ||
                               method == 0x01A4 || method == 0x1D6C || method == 0x1D70));
    if (!keep) {
        if (g_classes) {
            unsigned long long t = __rdtsc();
            tt_pb_exec_method(subch, method, param);
            int k = mc_class(method, param);
            mc_ticks[k] += __rdtsc() - t;
            mc_calls[k]++;
        } else tt_pb_exec_method(subch, method, param);
        return;
    }
    unsigned long long kt = g_classes ? __rdtsc() : 0;
    nv2a_gpu_tt_note(subch, method, param);
    if (subch == 0 && method == 0x0100 && (param == 0x300u || param == 0x304u))
        nv2a_gpu_tt_scanout(s_oreg[0x1D8Cu / 4u]);
    if (subch == 0 && method == 0x0130) {
        LARGE_INTEGER a, b;
        QueryPerformanceCounter(&a);
        nv2a_gpu_tt_present();
        QueryPerformanceCounter(&b);
        g_present_qpc += b.QuadPart - a.QuadPart;
    }
    if (g_classes) { mc_ticks[MC_KEEP] += __rdtsc() - kt; mc_calls[MC_KEEP]++; }
}

/* nv2a_pb_exec_stream (outer) */
static int outer_stream(uint32_t method, const uint32_t *words, uint32_t count, int noninc)
{
    if (!nv2a_gpu_tt_active()) return 0;
    if (g_classes) {
        unsigned long long t = __rdtsc();
        int ok = tt_pb_exec_stream(method, words, count, noninc);
        int k = method == 0x1818 ? MC_S_INLINE : method == 0x1800 || method == 0x1808 ? MC_S_INDEX
              : method >= 0x0B80 && method < 0x0C00 ? MC_S_CONSTS : MC_S_REGS;
        mc_ticks[k] += __rdtsc() - t;
        mc_calls[k]++;
        if (!ok) return 0;
    } else if (!tt_pb_exec_stream(method, words, count, noninc)) return 0;
    if (noninc) s_oreg[method / 4] = words[count - 1];
    else memcpy(&s_oreg[method / 4], words, (size_t)count * sizeof *words);
    return 1;
}

/* pb_bulk_regs (nv2a_pb_scan.c) */
static int bulk_regs(uint32_t method, uint32_t count, int noninc)
{
    uint32_t end = noninc ? method + 4u : method + count * 4u;
    return (method >= 0x0400u && end <= 0x0800u) || (method >= 0x0A00u && end <= 0x0B80u) ||
           (method >= 0x0260u && end <= 0x0280u) || (method >= 0x1E40u && end <= 0x1E60u) ||
           (method >= 0x1720u && end <= 0x17A0u);
}

/* pb_segment_params with RECOMP_FIX_PB_LIVE_BULK / PB_DIRECT_PARAMS on */
static void segment_params(const uint32_t *data, uint32_t count, uint32_t subch, uint32_t method, int noninc)
{
    if (g_bulk && !subch && ((count >= 4 &&
        ((method >= 0x0B80u && method < 0x0C00u && (noninc || count <= (0x0C00u - method) / 4)) ||
         (noninc && (method == 0x1800u || method == 0x1808u || method == 0x1818u)))) ||
        (count >= 2 && bulk_regs(method, count, noninc)))) {
        while (count) {
            uint32_t before_ack = 255u - (s_ack & 255u);
            uint32_t chunk = before_ack < count ? before_ack : count;
            if (!chunk) {
                ack_tick();
                outer_method(subch, method, *data);
                data++;
                count--;
                if (!noninc) method += 4;
                continue;
            }
            if (!outer_stream(method, data, chunk, noninc)) break;
            s_ack += chunk;
            data += chunk;
            count -= chunk;
            if (!noninc) method += chunk * 4;
        }
    }
    uint32_t step = noninc ? 0u : 4u;
    for (uint32_t i = 0; i < count; ++i, method += step) {
        ack_tick();
        if (!subch && tt_same_ok[method >> 2] && tt_mlast[method >> 2] == data[i]) {
            if (g_classes) mc_calls[MC_SAME]++;
            continue;
        }
        outer_method(subch, method, data[i]);
    }
}

static void walk_segment(const uint32_t *w, size_t n)
{
    ++g_pb_runs;   /* nv2a_pb_exec_walk_begin */
    size_t i = 0;
    while (i < n) {
        uint32_t h = w[i++];
        uint32_t count = (h >> 18) & 0x7FFu, subch = (h >> 13) & 7u, method = h & 0x1FFCu;
        int noninc = (h & 0xE0000003u) == 0x40000000u;
        CHECK(i + count <= n);
        segment_params(w + i, count, subch, method, noninc);
        i += count;
    }
}

/* ---------------- synthetic L05_7-shaped frame ---------------- */

enum { WIDTH = 640, HEIGHT = 480, PITCH = WIDTH * 4 };
enum {
    SCREEN = 0x00100000, ZETA = 0x00300000, WORLD_VB = 0x00800000, HUD_VB = 0x00C00000,
    TEX_BASE = 0x01800000, TEX_STEP = 0x20000, TEX_N = 16,
};
enum { WORLD_STRIDE = 24, HUD_STRIDE = 28, MESH_VERTS = 64 };
enum { VP_A = 0, VP_B = 16, VP_C = 40 };

enum { T_ = 1, V_ = 2, C_ = 3 };
#define XYZW 0x1B
#define WWWW 0xFF
#define XXXX 0x00
static void vsrc(uint32_t w[4], int which, int mux, int reg, int swz)
{
    if (which == 0) { w[1] |= swz; w[2] |= ((uint32_t)mux << 26) | ((uint32_t)reg << 28); }
    else if (which == 1) { w[2] |= ((uint32_t)swz << 17) | ((uint32_t)mux << 11) | ((uint32_t)reg << 13); }
    else { w[2] |= ((uint32_t)swz << 2) | ((uint32_t)reg >> 2); w[3] |= ((uint32_t)mux << 28) | (((uint32_t)reg & 3) << 30); }
}
/* dp4 o0.<mask>, v0, c<k> */
static void vdp4(uint32_t *i, int k, int mask)
{
    memset(i, 0, 16);
    i[1] = (7u << 21) | ((uint32_t)k << 13);
    vsrc(i, 0, V_, 0, XYZW);
    vsrc(i, 1, C_, 0, XYZW);
    i[3] |= ((uint32_t)mask << 12) | (1u << 11);
}
/* mov o<out>, v<in> */
static void vmov_v(uint32_t *i, int out, int in)
{
    memset(i, 0, 16);
    i[1] = (1u << 21) | ((uint32_t)in << 9);
    vsrc(i, 0, V_, 0, XYZW);
    i[3] |= (0xFu << 12) | (1u << 11) | ((uint32_t)out << 3);
}
/* mov o<out>, c<k> */
static void vmov_c(uint32_t *i, int out, int k)
{
    memset(i, 0, 16);
    i[1] = (1u << 21) | ((uint32_t)k << 13);
    vsrc(i, 0, C_, 0, XYZW);
    i[3] |= (0xFu << 12) | (1u << 11) | ((uint32_t)out << 3);
}
/* The XDK epilogue: mul oPos.xyz, r12, c58 + rcc r1.x, r12.w; mad oPos.xyz, r12, r1.x, c59 */
static void vepilogue(uint32_t *i1, uint32_t *i2)
{
    memset(i1, 0, 16);
    memset(i2, 0, 16);
    i1[1] = (3u << 25) | (2u << 21) | (58u << 13);
    vsrc(i1, 0, T_, 12, XYZW); vsrc(i1, 1, C_, 0, XYZW); vsrc(i1, 2, T_, 12, WWWW);
    i1[3] |= (7u << 20) | (8u << 16) | (0xEu << 12) | (1u << 11);
    i2[1] = (4u << 21) | (59u << 13);
    vsrc(i2, 0, T_, 12, XYZW); vsrc(i2, 1, T_, 1, XXXX); vsrc(i2, 2, C_, 0, XYZW);
    i2[3] |= (0xEu << 12) | (1u << 11) | 1u;
}

static void load_program(uint32_t slot, const uint32_t (*ins)[4], unsigned n)
{
    m1(0x1E9C, slot);
    for (unsigned at = 0; at < n; at += 8) {
        unsigned c = n - at < 8 ? n - at : 8;
        mn(0x0B00, &ins[at][0], c * 4);
    }
}

static void load_programs(void)
{
    uint32_t a[8][4], b[9][4], c[3][4];
    vdp4(a[0], 96, 8); vdp4(a[1], 97, 4); vdp4(a[2], 98, 2); vdp4(a[3], 99, 1);
    vmov_v(a[4], 3, 3); vmov_v(a[5], 9, 9);
    vepilogue(a[6], a[7]);
    memcpy(b, a, 6 * 16);
    vmov_c(b[6], 4, 191);
    vepilogue(b[7], b[8]);
    vmov_v(c[0], 0, 0); vmov_v(c[1], 3, 3); vmov_v(c[2], 9, 9);
    c[2][3] |= 1u;
    load_program(VP_A, (const uint32_t (*)[4])a, 8);
    load_program(VP_B, (const uint32_t (*)[4])b, 9);
    load_program(VP_C, (const uint32_t (*)[4])c, 3);
}

static uint32_t rng_state = 0x12345678u;
static uint32_t rnd(void) { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; }
static float rndf(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFF) / 65535.0f; }

/* --replay FILE: a frame captured in the game (RECOMP_CAPTURE=<flip>,
 * RECOMP_CAPTURE_FILE=<prefix>, nv2a_pb_exec.c) instead of the synthetic one:
 * its state, guest memory and methods, packed again as the title sends them.
 * The file holds game data: never in the repository. The same source must
 * have built the game and this program (the state is saved as it is). */
static const char *g_replay;
static void replay_load(void)
{
    struct { uint32_t va, size; } r;
    uint32_t magic = 0, rec[3], run[2047], n = 0, subch = 0, method = 0, scanout = 0;
    uint8_t *base = guest - XBOX_CONTIG_BASE;
    int nr = 0, step = -1, more = 1;
    FILE *f = fopen(g_replay, "rb");
    if (!f) { fprintf(stderr, "--replay: cannot open %s\n", g_replay); exit(2); }
    CHECK(fread(&magic, 4, 1, f) == 1 && magic == CAP_MAGIC);
    cap_state(f, 0);
    CHECK(fread(&nr, 4, 1, f) == 1 && nr == 3);   /* (another build's state ends elsewhere) */
    for (int i = 0; i < nr; ++i) {
        uint32_t take;
        CHECK(fread(&r, sizeof r, 1, f) == 1);
        take = r.va == 0 || r.va == XBOX_CONTIG_BASE ? (r.size < XBOX_CONTIG_SIZE ? r.size : XBOX_CONTIG_SIZE) : 0;
        CHECK(!take || fread(base + r.va, 1, take, f) == take);
        CHECK(!_fseeki64(f, (long long)r.size - take, SEEK_CUR));
    }
    pb_n = 0; seg_n = 0;
    while (more) {
        more = fread(rec, sizeof rec, 1, f) == 1 && rec[0] < CAP_SHOWN;
        if (more && n && n < 2047 && rec[0] == subch) {
            uint32_t last = method + (step > 0 ? 4 * (n - 1) : 0);
            int s = rec[1] == last + 4 ? 1 : rec[1] == last ? 0 : -1;
            if (s >= 0 && (step < 0 || s == step)) { step = s; run[n++] = rec[2]; continue; }
        }
        if (n) { hdr(subch, method, n, step == 0); for (uint32_t i = 0; i < n; ++i) pw(run[i]); }
        if (more) { subch = rec[0]; method = rec[1]; run[0] = rec[2]; n = 1; step = -1; }
    }
    CHECK(rec[0] == CAP_SHOWN);   /* (cut short: the game was closed during the frame) */
    scanout = rec[1];
    fclose(f);
    if (scanout) { m1(0x1D8C, scanout); m1(0x0100, 0x304); }
    m1(0x0130, 0);
    kick();
}

static void fill_guest(void)
{
    /* World meshes: MESH_VERTS vertices each, float3 position, D3DCOLOR, float2 uv */
    for (uint32_t v = 0; v < (HUD_VB - WORLD_VB) / WORLD_STRIDE; ++v) {
        uint8_t *p = guest + WORLD_VB + v * WORLD_STRIDE;
        float pos[3] = { rndf(-0.9f, 0.9f), rndf(-0.9f, 0.9f), rndf(0.1f, 0.9f) };
        float uv[2] = { rndf(0, 1), rndf(0, 1) };
        uint32_t color = 0xFF000000u | (rnd() & 0xFFFFFFu);
        memcpy(p, pos, 12); memcpy(p + 12, &color, 4); memcpy(p + 16, uv, 8);
    }
    /* HUD quads: float4 screen position, D3DCOLOR, float2 uv */
    for (uint32_t q = 0; q < 4096; ++q) {
        float x = (float)(q % 32) * 20.0f, y = 400.0f + (float)((q / 32) % 4) * 20.0f;
        static const float cx[4] = {0, 16, 16, 0}, cy[4] = {0, 0, 16, 16};
        for (int k = 0; k < 4; ++k) {
            uint8_t *p = guest + HUD_VB + (q * 4 + k) * HUD_STRIDE;
            float pos[4] = { x + cx[k], y + cy[k], 0.0f, 1.0f };
            float uv[2] = { cx[k] / 16.0f, cy[k] / 16.0f };
            uint32_t color = 0xC0FFFFFFu;
            memcpy(p, pos, 16); memcpy(p + 16, &color, 4); memcpy(p + 20, uv, 8);
        }
    }
    /* 8 DXT1 256x256 and 8 swizzled A8R8G8B8 128x128 textures */
    for (uint32_t k = 0; k < TEX_N; ++k) {
        uint32_t *t = (uint32_t *)(guest + TEX_BASE + k * TEX_STEP);
        for (uint32_t i = 0; i < TEX_STEP / 4; ++i) t[i] = rnd() ^ (rnd() << 16);
    }
}

static uint32_t tex_format(uint32_t k)
{
    uint32_t color = k < 8 ? 0x0Cu : 0x06u, l = k < 8 ? 8u : 7u;
    return 1u | (2u << 4) | (color << 8) | (1u << 16) | (l << 20) | (l << 24);
}

static void set_texture(uint32_t k)
{
    uint32_t v[2] = { TEX_BASE + (k % TEX_N) * TEX_STEP, tex_format(k % TEX_N) };
    mn(0x1B00, v, 2);
}

static void set_streams(uint32_t base, uint32_t stride, int hud)
{
    uint32_t off[16] = {0};
    off[0] = base;
    off[3] = base + (hud ? 16u : 12u);
    off[9] = base + (hud ? 20u : 16u);
    (void)stride;
    mn(0x1720, off, 16);
}

static void set_formats(int hud)
{
    uint32_t fmt[16];
    for (int i = 0; i < 16; ++i) fmt[i] = 0x02;
    if (hud) { fmt[0] = 0x1C42; fmt[3] = 0x1C40; fmt[9] = 0x1C22; }
    else { fmt[0] = 0x1832; fmt[3] = 0x1840; fmt[9] = 0x1822; }
    mn(0x1760, fmt, 16);
}

/* Where each draw's matrix translation lives, patched every frame. */
static size_t g_mtx_at[4096];
static unsigned g_mtx_n;

static void set_matrix(void)
{
    uint32_t m[16] = {
        fbits(1), 0, 0, 0,
        0, fbits(1), 0, 0,
        0, 0, fbits(1), 0,
        0, 0, 0, fbits(1),
    };
    m1(0x1EA4, 96);
    hdr(0, 0x0B80, 16, 0);
    CHECK(g_mtx_n < ARRAYSIZE(g_mtx_at));
    g_mtx_at[g_mtx_n++] = pb_n;
    for (int i = 0; i < 16; ++i) pw(m[i]);
}

static void frame_setup(void)
{
    uint32_t vp_scale[4] = { fbits(320.0f), fbits(-240.0f), fbits(16777215.0f), 0 };
    uint32_t vp_off[4] = { fbits(320.0f), fbits(240.0f), 0, 0 };
    uint32_t c191[4] = { fbits(0.1f), fbits(0.2f), fbits(0.3f), fbits(1.0f) };
    m1(0x0200, (uint32_t)WIDTH << 16);
    m1(0x0204, (uint32_t)HEIGHT << 16);
    m1(0x0208, 0x128);
    m1(0x020C, PITCH | (PITCH << 16));
    m1(0x0210, SCREEN);
    m1(0x0214, ZETA);
    m1(0x1D98, (uint32_t)(WIDTH - 1) << 16);
    m1(0x1D9C, (uint32_t)(HEIGHT - 1) << 16);
    m1(0x1D8C, 0xFFFFFF00u);
    m1(0x1D90, 0xFF203040u);
    m1(0x1D94, 0xF3);
    m1(0x030C, 1);
    m1(0x0354, 0x203);
    m1(0x035C, 1);
    m1(0x0394, fbits(0.0f));
    m1(0x0398, fbits(16777215.0f));
    m1(0x0358, 0x01010101u);
    m1(0x0308, 0);
    m1(0x0304, 0);
    m1(0x0344, 0x302);
    m1(0x0348, 0x303);
    m1(0x0350, 0x8006);
    m1(0x0AC0, 0x08040000u);
    m1(0x1E40, 0xCu << 4);
    m1(0x0260, (0x18u << 24) | (0x14u << 16));
    m1(0x0AA0, 0xCu << 4);
    m1(0x0288, 0x0C);
    m1(0x028C, 0x1Cu << 8);
    m1(0x1E60, 1);
    m1(0x1E70, 1);
    mn(0x0AF0, vp_scale, 4);
    mn(0x0A20, vp_off, 4);
    m1(0x1E94, 2);
    m1(0x1EA4, 191);
    mn(0x0B80, c191, 4);
    load_programs();
    m1(0x1B08, 0x00010101u);
    m1(0x1B0C, 0x40000000u);
    m1(0x1B14, (2u << 24) | (1u << 16));
    set_texture(0);
    set_formats(0);
}

static uint32_t g_world_mesh;
static uint32_t world_mesh_base(void)
{
    uint32_t meshes = (HUD_VB - WORLD_VB) / (WORLD_STRIDE * MESH_VERTS);
    return WORLD_VB + (g_world_mesh++ % meshes) * WORLD_STRIDE * MESH_VERTS;
}

static void draw_list16(unsigned k, unsigned nidx)
{
    uint32_t words[256];
    if (k % 10 == 0) set_texture(k / 10);
    set_matrix();
    set_streams(world_mesh_base(), WORLD_STRIDE, 0);
    m1(0x17FC, 5);
    for (unsigned i = 0; i < nidx / 2; ++i)
        words[i] = (rnd() % MESH_VERTS) | ((rnd() % MESH_VERTS) << 16);
    mni(0x1800, words, nidx / 2);
    m1(0x17FC, 0);
}

static void draw_strip16(unsigned k)
{
    uint32_t words[32];
    if (k % 4 == 0) set_texture(3 + k / 4);
    set_matrix();
    set_streams(world_mesh_base(), WORLD_STRIDE, 0);
    m1(0x17FC, 6);
    for (unsigned i = 0; i < 32; ++i) words[i] = (2 * i) | ((2 * i + 1) << 16);
    mni(0x1800, words, 32);
    m1(0x17FC, 0);
}

static void draw_fan32_or_arrays(unsigned k)
{
    set_matrix();
    set_streams(world_mesh_base(), WORLD_STRIDE, 0);
    if (k & 1) {
        uint32_t words[16];
        m1(0x17FC, 7);
        for (unsigned i = 0; i < 16; ++i) words[i] = i;
        mni(0x1808, words, 16);
    } else {
        m1(0x17FC, 5);
        m1(0x1810, 0u | (47u << 24));
    }
    m1(0x17FC, 0);
}

static void draw_inline_quad(unsigned k)
{
    uint32_t words[24];
    if (k % 8 == 0) { m1(0x0304, (k / 8) & 1); m1(0x035C, !((k / 8) & 1)); }
    set_matrix();
    m1(0x17FC, 8);
    for (unsigned v = 0; v < 4; ++v) {
        float x = rndf(-0.9f, 0.9f), y = rndf(-0.9f, 0.9f);
        words[v * 6 + 0] = fbits(x);
        words[v * 6 + 1] = fbits(y);
        words[v * 6 + 2] = fbits(0.5f);
        words[v * 6 + 3] = 0x80FFFFFFu;
        words[v * 6 + 4] = fbits((float)(v & 1));
        words[v * 6 + 5] = fbits((float)(v >> 1));
    }
    mni(0x1818, words, 24);
    m1(0x17FC, 0);
}

static void draw_hud_quad(unsigned k)
{
    if (k % 3 == 0) set_texture(8 + k / 3);
    m1(0x17FC, 8);
    m1(0x1810, (k * 4) | (3u << 24));
    m1(0x17FC, 0);
}

/* --ff N (Claude, 2026-12-21): N fixed-function draws (SET_TRANSFORM_
 * EXECUTION_MODE 0), shaped like the ones in the slow levels (Jin'ha's
 * frame capture, private/analisis/jinha-0.5.2/h3/fdraw.txt): no lights, vertex
 * colour, planar fog (FOG_GEN_MODE 2), mostly 96-vertex strips, some 4-vertex
 * quads, and big strips that take the threaded transform. The second half
 * adds EYE_LINEAR texgen and a texture matrix on stage 1 (the character
 * shadow pass). These go through the CPU transform (gpu_transform_all ->
 * sw3d_transform), which the program draws above never touch. Default 0: the
 * frame is the same as before the option existed. */
static unsigned g_ff_draws;

static void set_composite(void)
{
    uint32_t m[16] = {
        fbits(320.0f), 0, 0, fbits(0.0f),
        0, fbits(-240.0f), 0, fbits(0.0f),
        0, 0, fbits(16777215.0f), 0,
        0, 0, fbits(0.1f), fbits(1.0f),
    };
    hdr(0, 0x0680, 16, 0);
    CHECK(g_mtx_n < ARRAYSIZE(g_mtx_at));
    g_mtx_at[g_mtx_n++] = pb_n;
    for (int i = 0; i < 16; ++i) pw(m[i]);
}

static void ff_state(int texgen)
{
    uint32_t mv[16] = { fbits(1), 0, 0, 0, 0, fbits(1), 0, 0, 0, 0, fbits(1), fbits(2.0f), 0, 0, 0, fbits(1) };
    uint32_t tm[16] = { fbits(0.5f), 0, 0, fbits(0.5f), 0, fbits(-0.5f), 0, fbits(0.5f), 0, 0, fbits(1), 0, 0, 0, 0, fbits(1) };
    uint32_t plane[4] = { 0, 0, fbits(0.01f), fbits(0.0f) };
    uint32_t gen[4], pl[16] = { fbits(1), 0, 0, 0, 0, fbits(1), 0, 0, 0, 0, fbits(1), 0, 0, 0, 0, fbits(1) };
    if (!texgen) {
        m1(0x1E94, 0);           /* fixed function */
        m1(0x0314, 0);           /* lighting off */
        m1(0x02A4, 1);           /* fog on */
        m1(0x029C, 0x2601);      /* linear */
        m1(0x02A0, 2);           /* planar fog distance */
        mn(0x09D0, plane, 4);
        mn(0x0480, mv, 16);      /* model-view, rows */
        return;
    }
    for (int k = 0; k < 4; ++k) gen[k] = 0x2400;   /* EYE_LINEAR */
    mn(0x03D0, gen, 4);
    mn(0x0880, pl, 16);
    m1(0x0424, 1);
    mn(0x0700, tm, 16);
}

static void ff_state_off(void)
{
    uint32_t zero[4] = {0};
    m1(0x0424, 0);
    mn(0x03D0, zero, 4);
    m1(0x02A4, 0);
    m1(0x1E94, 2);
}

/* --ff-vary: every fixed-function draw changes fog distance and curve, texgen,
 * texture matrices and which colours exist, and the pixel shader shows them
 * (texture 1 added, fog blended in the final combiner). With --dump, for
 * comparing the fixed function's CPU and GPU transforms. */
static int g_ff_vary;
static void ff_vary_begin(void)
{
    uint32_t t1[2] = { TEX_BASE + 9 * TEX_STEP, 0 };
    t1[1] = tex_format(9);
    mn(0x1B40, t1, 2);
    m1(0x1B48, 0x00010101u);
    m1(0x1B4C, 0x40000000u);
    m1(0x1B54, (2u << 24) | (1u << 16));
    m1(0x1E70, 1u | (1u << 5));
    m1(0x0AC0, 0x08040904u);     /* t0*diffuse + t1*diffuse */
    m1(0x1E40, 0xCu << 8);
    m1(0x0288, 0x130C0300u);     /* lerp(fog colour, r0, fog factor) */
    m1(0x02A8, 0xFF80C0FFu);
}
static void ff_vary_end(void)
{
    m1(0x1E70, 1);
    m1(0x0AC0, 0x08040000u);
    m1(0x1E40, 0xCu << 4);
    m1(0x0288, 0x0C);
    m1(0x1B4C, 0);
    m1(0x0420, 0);
    { uint32_t zero[4] = {0}; mn(0x03C0, zero, 4); }
    set_formats(0);
}
static void ff_vary(unsigned k)
{
    static const uint32_t gens[5] = { 0, 1, 2, 3, 6 };
    static const uint32_t modes[6] = { 0x2601, 0x800, 0x801, 0x802, 0x803, 0x804 };
    static const uint32_t tg[4] = { 0, 0x2400, 0x2401, 0 };
    static const float par[6][2] = { {3.6f, -0.9f}, {1.5f, -0.06f}, {1.5f, -0.1f}, {1.5f, -0.06f}, {1.5f, -0.1f}, {3.6f, -0.9f} };
    unsigned mode = (k / 5) % 6;
    uint32_t pl[4] = { fbits(0.2f), fbits(-0.1f), fbits(k & 1 ? 1.0f : -1.0f), fbits(0.1f) };
    uint32_t fp[3] = { fbits(par[mode][0]), fbits(par[mode][1]), 0 };
    m1(0x02A0, gens[k % 5]);
    m1(0x029C, modes[mode]);
    mn(0x09C0, fp, 3);
    mn(0x09D0, pl, 4);
    /* A model-view with a w other than 1 in one draw of three */
    { uint32_t w[4] = { fbits(k % 3 == 0 ? 0.1f : 0.0f), 0, 0, fbits(1.0f) }; mn(0x04B0, w, 4); }
    for (unsigned a = 0; a < 2; ++a) {
        uint32_t g[4], q[16], tm[16];
        for (unsigned c = 0; c < 4; ++c) g[c] = tg[(k + a + (k % 7 == 0 ? c : 0)) % 4];
        for (unsigned i = 0; i < 16; ++i) {
            q[i] = fbits(i % 5 == 0 ? 0.7f : 0.03f * (float)((i * 7 + k) % 5));
            tm[i] = fbits(i % 5 == 0 ? 0.6f : 0.02f * (float)((i * 3 + k) % 4));
        }
        q[15] = fbits(1.0f); tm[15] = fbits(1.0f);
        mn(0x03C0 + 16 * a, g, 4);
        mn(0x0840 + 64 * a, q, 16);
        mn(0x06C0 + 64 * a, tm, 16);
        m1(0x0420 + 4 * a, (k >> (a + 1)) & 1);
    }
    m1(0x1760 + 4 * 3, k % 11 == 0 ? 0x02 : 0x1840);
    m1(0x1760 + 4 * 4, k % 4 == 1 ? 0x1840 : 0x02);
}

static void draw_ff(unsigned k)
{
    uint32_t words[48];
    unsigned kind = k % 16;
    if (k % 6 == 0) set_texture(5 + k / 6);
    set_composite();
    {
        uint32_t base = world_mesh_base();
        set_streams(base, WORLD_STRIDE, 0);
        /* The specular colour: the diffuse's own bytes, or (one draw in eight)
         * another mesh's, which the raw path refuses. */
        if (g_ff_vary) { m1(0x1720 + 4 * 4, (k % 8 == 5 ? WORLD_VB + (k % 7) * WORLD_STRIDE : base) + 12); ff_vary(k); }
    }
    m1(0x17FC, 6);
    if (kind < 10) {             /* 96-vertex indexed strip */
        for (unsigned i = 0; i < 48; ++i) words[i] = (2 * i) | ((2 * i + 1) << 16);
        mni(0x1800, words, 48);
    } else if (kind < 13) {      /* quad as a 4-vertex strip */
        m1(0x1810, 0u | (3u << 24));
    } else if (kind < 15) {      /* 69 vertices */
        m1(0x1810, 0u | (68u << 24));
    } else {                     /* 400 vertices: the threaded transform */
        uint32_t w2[2] = { 0u | (255u << 24), 256u | (143u << 24) };
        mni(0x1810, w2, 2);
    }
    m1(0x17FC, 0);
}

struct mix { unsigned list, strip, fan, inl, hud; };

static void build_frame(unsigned draws, unsigned segs)
{
    /* L05_7's split, scaled to the requested draw count */
    struct mix m = { draws * 700 / 1900, draws * 400 / 1900, draws * 200 / 1900, draws * 300 / 1900, 0 };
    m.hud = draws - m.list - m.strip - m.fan - m.inl;
    unsigned total = 0, per_seg = (draws + segs - 1) / segs;
    pb_n = 0; seg_n = 0; g_mtx_n = 0; g_world_mesh = 0; rng_state = 0x12345678u;
#define NEXT() do { if (++total % per_seg == 0) kick(); } while (0)
    frame_setup();
    m1(0x1EA0, VP_A);
    for (unsigned k = 0; k < m.list; ++k) { draw_list16(k, 96); NEXT(); }
    m1(0x1EA0, VP_B);
    for (unsigned k = 0; k < m.strip; ++k) { draw_strip16(k); NEXT(); }
    m1(0x1EA0, VP_A);
    for (unsigned k = 0; k < m.fan; ++k) { draw_fan32_or_arrays(k); NEXT(); }
    for (unsigned k = 0; k < m.inl; ++k) { draw_inline_quad(k); NEXT(); }
    if (g_ff_draws) {
        ff_state(0);
        if (g_ff_vary) ff_vary_begin();
        for (unsigned k = 0; k < g_ff_draws; ++k) {
            if (k == g_ff_draws / 2) ff_state(1);
            draw_ff(k);
            NEXT();
        }
        if (g_ff_vary) ff_vary_end();
        ff_state_off();
    }
    m1(0x0304, 1);
    m1(0x035C, 0);
    m1(0x030C, 0);
    set_formats(1);
    {
        uint32_t off[16] = {0};
        off[0] = HUD_VB; off[3] = HUD_VB + 16; off[9] = HUD_VB + 20;
        mn(0x1720, off, 16);
    }
    m1(0x1EA0, VP_C);
    for (unsigned k = 0; k < m.hud; ++k) { draw_hud_quad(k); NEXT(); }
#undef NEXT
    /* Obi-Wan's flip: scanout address in the scratch register, display NOP, FLIP_STALL */
    m1(0x1D8C, SCREEN);
    m1(0x0100, 0x304);
    m1(0x0130, 0);
    kick();
}

static void patch_frame(unsigned frame)
{
    for (unsigned i = 0; i < g_mtx_n; ++i) {
        float tx = 0.05f * sinf(0.1f * (float)frame + (float)i);
        float ty = 0.05f * cosf(0.07f * (float)frame + (float)i);
        pb[g_mtx_at[i] + 3] = fbits(tx);
        pb[g_mtx_at[i] + 7] = fbits(ty);
    }
}

/* ---------------- swap chain like the game window's ---------------- */

static UINT sc_w = 1920, sc_h = 1080;

static void init_swap_chain(void)
{
    IDXGIDevice *device;
    IDXGIAdapter *adapter;
    IDXGIFactory2 *factory;
    IDXGISwapChain1 *chain;
    ID3D11Texture2D *bb;
    DXGI_ADAPTER_DESC info;
    DXGI_SWAP_CHAIN_DESC1 desc = {
        .Width = sc_w, .Height = sc_h,
        .Format = DXGI_FORMAT_B8G8R8A8_UNORM,
        .SampleDesc = {1, 0}, .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
        .BufferCount = 2, .Scaling = DXGI_SCALING_STRETCH,
        .SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL,
        .AlphaMode = DXGI_ALPHA_MODE_IGNORE,
    };
    check_hr(ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&device), "IDXGIDevice");
    check_hr(IDXGIDevice_GetAdapter(device, &adapter), "GetAdapter");
    check_hr(IDXGIAdapter_GetDesc(adapter, &info), "GetDesc(adapter)");
    printf("adapter: %ls\n", info.Description);
    check_hr(IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&factory), "IDXGIFactory2");
    check_hr(IDXGIFactory2_CreateSwapChainForComposition(factory, (IUnknown *)g_dev, &desc, NULL, &chain),
             "CreateSwapChainForComposition");
    check_hr(IDXGISwapChain1_QueryInterface(chain, &IID_IDXGISwapChain, (void **)&g_sc), "IDXGISwapChain");
    check_hr(IDXGISwapChain_GetBuffer(g_sc, 0, &IID_ID3D11Texture2D, (void **)&bb), "initial GetBuffer");
    /* direct: the harness's own call, not counted or failed as the renderer's */
    check_hr(g_dev->lpVtbl->CreateRenderTargetView(g_dev, (ID3D11Resource *)bb, NULL, &g_sc_rtv), "initial RTV");
    ID3D11Texture2D_Release(bb);
    IDXGISwapChain1_Release(chain);
    IDXGIFactory2_Release(factory);
    IDXGIAdapter_Release(adapter);
    IDXGIDevice_Release(device);
    g_sc_hwnd = test_window;
    g_sc_w = desc.Width;
    g_sc_h = desc.Height;
}

/* ---------------- measurement ---------------- */

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static double pct(double *v, unsigned n, double p)
{
    qsort(v, n, sizeof *v, cmp_double);
    unsigned i = (unsigned)(p * (n - 1) + 0.5);
    return v[i < n ? i : n - 1];
}

struct counters {
    unsigned batches, raw, old, joined, sent, stg_kept, stg_made, chg[3], cnt_rt, cp_joined;
    unsigned vpc, cbps, srv, ps, vs, il, om;
};
static void snap(struct counters *c)
{
    c->batches = s_3d.batches;
    c->raw = g_pt_raw_n; c->old = g_pt_old_n;
    c->joined = g_mb_joined; c->sent = g_mb_sent;
    c->stg_kept = g_stg_kept; c->stg_made = g_stg_made;
    c->chg[0] = s_chg_n[0]; c->chg[1] = s_chg_n[1]; c->chg[2] = s_chg_n[2];
    c->cnt_rt = g_cnt_rt; c->cp_joined = g_cp_joined;
    c->vpc = g_cnt_vpc; c->cbps = g_cnt_cbps; c->srv = g_cnt_srv; c->ps = g_cnt_ps;
    c->vs = g_cnt_vs; c->il = g_cnt_il; c->om = g_cnt_om;
}

/* ---------------- --sample: stack sampling of the walking thread ----------------
 * A second thread stops the main thread about every 50 microseconds while it
 * walks a measured frame, records its call stack (StackWalk64) and lets it go.
 * Report: self time per function, time with the function on the stack, and
 * time per module (the driver's and d3d11.dll's share). Build perf_prof.exe
 * (/Ob1) for function names that /O2 inlining would otherwise fold away. */
#include <dbghelp.h>
enum { SAMPLE_DEPTH = 24, SAMPLE_MAX = 1 << 18 };
static HANDLE g_walker;
static volatile LONG g_sampling, g_in_walk;
static DWORD64 (*g_stacks)[SAMPLE_DEPTH];
static unsigned char *g_depths;
static volatile LONG g_nsamples;

static DWORD WINAPI sampler(void *unused)
{
    LARGE_INTEGER hz, now, next;
    (void)unused;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&next);
    while (g_sampling) {
        do { YieldProcessor(); QueryPerformanceCounter(&now); } while (now.QuadPart < next.QuadPart && g_sampling);
        next.QuadPart = now.QuadPart + hz.QuadPart / 20000;
        if (!g_in_walk || g_nsamples >= SAMPLE_MAX) continue;
        if (SuspendThread(g_walker) == (DWORD)-1) continue;
        if (g_in_walk) {
            CONTEXT ctx;
            STACKFRAME64 sf;
            memset(&ctx, 0, sizeof ctx);
            ctx.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(g_walker, &ctx)) {
                LONG n = g_nsamples;
                unsigned d = 0;
                memset(&sf, 0, sizeof sf);
                sf.AddrPC.Offset = ctx.Rip; sf.AddrPC.Mode = AddrModeFlat;
                sf.AddrFrame.Offset = ctx.Rbp; sf.AddrFrame.Mode = AddrModeFlat;
                sf.AddrStack.Offset = ctx.Rsp; sf.AddrStack.Mode = AddrModeFlat;
                while (d < SAMPLE_DEPTH &&
                       StackWalk64(IMAGE_FILE_MACHINE_AMD64, GetCurrentProcess(), g_walker, &sf, &ctx, NULL,
                                   SymFunctionTableAccess64, SymGetModuleBase64, NULL) && sf.AddrPC.Offset)
                    g_stacks[n][d++] = sf.AddrPC.Offset;
                if (d) { g_depths[n] = (unsigned char)d; g_nsamples = n + 1; }
            }
        }
        ResumeThread(g_walker);
    }
    return 0;
}

struct symhit { DWORD64 start; char name[96]; unsigned self, incl, last; };
static struct symhit *g_syms;
static unsigned g_nsyms, g_capsyms;

static struct symhit *sym_lookup(DWORD64 addr);
enum { ADDR_CACHE = 1 << 20 };
static DWORD64 *g_addr_key;
static unsigned *g_addr_sym;
static struct symhit *sym_for(DWORD64 addr)
{
    size_t h;
    if (!g_addr_key) {
        g_addr_key = calloc(ADDR_CACHE, sizeof *g_addr_key);
        g_addr_sym = calloc(ADDR_CACHE, sizeof *g_addr_sym);
        CHECK(g_addr_key && g_addr_sym);
    }
    h = (size_t)((addr * 0x9E3779B97F4A7C15ull) >> 44) & (ADDR_CACHE - 1);
    while (g_addr_key[h] && g_addr_key[h] != addr) h = (h + 1) & (ADDR_CACHE - 1);
    if (g_addr_key[h] == addr) return &g_syms[g_addr_sym[h]];
    struct symhit *s = sym_lookup(addr);
    g_addr_key[h] = addr;
    g_addr_sym[h] = (unsigned)(s - g_syms);
    return s;
}
/* qsort moves the entries: the address cache must be rebuilt after it */
static void sym_cache_reset(void)
{
    if (g_addr_key) memset(g_addr_key, 0, ADDR_CACHE * sizeof *g_addr_key);
}

static struct symhit *sym_lookup(DWORD64 addr)
{
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *si = (SYMBOL_INFO *)buf;
    DWORD64 disp = 0, start = 0;
    char name[96];
    memset(buf, 0, sizeof buf);
    si->SizeOfStruct = sizeof(SYMBOL_INFO);
    si->MaxNameLen = 255;
    if (SymFromAddr(GetCurrentProcess(), addr, &disp, si)) {
        IMAGEHLP_MODULE64 mi;
        start = si->Address;
        memset(&mi, 0, sizeof mi);
        mi.SizeOfStruct = sizeof mi;
        if (SymGetModuleInfo64(GetCurrentProcess(), addr, &mi) && _stricmp(mi.ModuleName, "perf") && _stricmp(mi.ModuleName, "perf_prof"))
            snprintf(name, sizeof name, "%s!%s", mi.ModuleName, si->Name);
        else
            snprintf(name, sizeof name, "%s", si->Name);
    } else {
        IMAGEHLP_MODULE64 mi;
        memset(&mi, 0, sizeof mi);
        mi.SizeOfStruct = sizeof mi;
        start = SymGetModuleBase64(GetCurrentProcess(), addr);
        if (start && SymGetModuleInfo64(GetCurrentProcess(), addr, &mi)) snprintf(name, sizeof name, "%s!?", mi.ModuleName);
        else snprintf(name, sizeof name, "?");
    }
    for (unsigned i = 0; i < g_nsyms; ++i)
        if (g_syms[i].start == start && !strcmp(g_syms[i].name, name)) return &g_syms[i];
    if (g_nsyms == g_capsyms) {
        g_capsyms = g_capsyms ? g_capsyms * 2 : 1024;
        g_syms = realloc(g_syms, g_capsyms * sizeof *g_syms);
        CHECK(g_syms);
    }
    memset(&g_syms[g_nsyms], 0, sizeof *g_syms);
    g_syms[g_nsyms].start = start;
    g_syms[g_nsyms].last = UINT_MAX;
    snprintf(g_syms[g_nsyms].name, sizeof g_syms[g_nsyms].name, "%s", name);
    return &g_syms[g_nsyms++];
}

static int cmp_self(const void *a, const void *b)
{
    const struct symhit *x = a, *y = b;
    return x->self < y->self ? 1 : x->self > y->self ? -1 : 0;
}
static int cmp_incl(const void *a, const void *b)
{
    const struct symhit *x = a, *y = b;
    return x->incl < y->incl ? 1 : x->incl > y->incl ? -1 : 0;
}

static void sample_report(double walk_ms_per_frame)
{
    unsigned n = (unsigned)g_nsamples;
    struct { char name[64]; unsigned n; } mods[64];
    unsigned nmods = 0;
    if (!n) { printf("\nsampling: no samples\n"); return; }
    for (unsigned s = 0; s < n; ++s) {
        for (unsigned d = 0; d < g_depths[s]; ++d) {
            /* return addresses point after the call */
            struct symhit *h = sym_for(d ? g_stacks[s][d] - 1 : g_stacks[s][d]);
            if (!d) h->self++;
            if (h->last != s) { h->incl++; h->last = s; }
        }
        {
            IMAGEHLP_MODULE64 mi;
            unsigned k;
            memset(&mi, 0, sizeof mi);
            mi.SizeOfStruct = sizeof mi;
            const char *mn = SymGetModuleInfo64(GetCurrentProcess(), g_stacks[s][0], &mi) ? mi.ModuleName : "?";
            for (k = 0; k < nmods && strcmp(mods[k].name, mn); ++k) {}
            if (k == nmods && nmods < ARRAYSIZE(mods)) { snprintf(mods[k].name, sizeof mods[k].name, "%s", mn); mods[k].n = 0; nmods++; }
            if (k < nmods) mods[k].n++;
        }
    }
    /* Stack walks stop the thread for long stretches, so a sampled run's own
     * times mean nothing; ms below are the shares applied to the given walk. */
    double per = walk_ms_per_frame / (double)n;
    printf("\nsampling: %u samples of the walking thread; ms = share x %.3f ms (--walk-ms, an unsampled run's walk+present)\n",
           n, walk_ms_per_frame);
    printf("  by module (where the thread was):\n");
    for (unsigned k = 0; k < nmods; ++k)
        printf("    %-28s %5.1f%%  %7.3f ms/frame\n", mods[k].name, 100.0 * mods[k].n / n, mods[k].n * per);
    qsort(g_syms, g_nsyms, sizeof *g_syms, cmp_self);
    sym_cache_reset();
    printf("  self (top 40):\n");
    for (unsigned i = 0; i < g_nsyms && i < 40 && g_syms[i].self; ++i)
        printf("    %5.1f%% %7.3f ms  %s\n", 100.0 * g_syms[i].self / n, g_syms[i].self * per, g_syms[i].name);
    /* Who calls the 16 costliest: the first frame below the leaf that is this
     * program's own code and not the leaf's function. */
    {
        struct symhit top[16];
        unsigned ntop = g_nsyms < 16 ? g_nsyms : 16;
        memcpy(top, g_syms, ntop * sizeof *top);
        printf("  callers of the top self entries (renderer frame that led there):\n");
        for (unsigned t = 0; t < ntop; ++t) {
            struct { char name[96]; unsigned n; } by[8];
            unsigned nby = 0, other = 0;
            for (unsigned s = 0; s < n; ++s) {
                struct symhit *leaf = sym_for(g_stacks[s][0]);
                if (leaf->start != top[t].start || strcmp(leaf->name, top[t].name)) continue;
                const char *who = "?";
                for (unsigned d = 1; d < g_depths[s]; ++d) {
                    struct symhit *h = sym_for(g_stacks[s][d] - 1);
                    if (strchr(h->name, '!') || !strcmp(h->name, top[t].name)) continue;
                    who = h->name;
                    break;
                }
                unsigned k;
                for (k = 0; k < nby && strcmp(by[k].name, who); ++k) {}
                if (k == nby) {
                    if (nby == ARRAYSIZE(by)) { other++; continue; }
                    snprintf(by[k].name, sizeof by[k].name, "%s", who);
                    by[k].n = 0;
                    nby++;
                }
                by[k].n++;
            }
            printf("    %s (%.1f%%):", top[t].name, 100.0 * top[t].self / n);
            for (unsigned k = 0; k < nby; ++k)
                if (by[k].n * 20 >= top[t].self) printf(" %s %.0f%%", by[k].name, 100.0 * by[k].n / top[t].self);
            printf("\n");
        }
    }
    qsort(g_syms, g_nsyms, sizeof *g_syms, cmp_incl);
    printf("  on the stack (top 60):\n");
    for (unsigned i = 0; i < g_nsyms && i < 60; ++i)
        printf("    %5.1f%% %7.3f ms  %s\n", 100.0 * g_syms[i].incl / n, g_syms[i].incl * per, g_syms[i].name);
}

/* The guest address space laid out as xbox_memory_layout.c does it, so an
 * address the renderer resolves reaches what it would reach in the game:
 *   0 .. 29 x 64 MB   RAM and its 28 mirrors, views of one 64 MB mapping
 *   0x80000000        the contiguous window, 64 MB of its own (`guest`)
 *   0xF0000000        the tiled aperture, one more view of RAM
 * The rest stays reserved and inaccessible, as the gaps are in the game, so
 * an access there faults in both. (The NV2A, MCPX and flash apertures near
 * the top are left out: the renderer does not read them.) A 4 GB reservation
 * finds the hole, is released, and the pieces go into it; if something else
 * takes part of the hole in between, it is all undone and tried again. */
#define GUEST_SPACE   0x100000000ULL
#define GUEST_MIRRORS 28u
#define GUEST_TILED   0xF0000000ULL

static void guest_unmap(uint8_t *b)
{
    for (uint8_t *a = b; a < b + GUEST_SPACE;) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(a, &mbi, sizeof mbi) || !mbi.RegionSize) break;
        if (mbi.State != MEM_FREE && (uint8_t *)mbi.AllocationBase >= b) {
            if (mbi.Type == MEM_MAPPED) UnmapViewOfFile(mbi.AllocationBase);
            else VirtualFree(mbi.AllocationBase, 0, MEM_RELEASE);
        }
        a = (uint8_t *)mbi.BaseAddress + mbi.RegionSize;
    }
}

static int guest_reserve(uint8_t *at, uint64_t bytes)
{
    return VirtualAlloc(at, (SIZE_T)bytes, MEM_RESERVE, PAGE_NOACCESS) == at;
}

static int guest_map(void)
{
    const uint64_t ram = XBOX_CONTIG_SIZE, mirrors_end = ram * (1 + GUEST_MIRRORS);
    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)ram, NULL);
    if (!h) return 0;
    for (int tries = 0; tries < 8; ++tries) {
        uint8_t *b = VirtualAlloc(NULL, (SIZE_T)GUEST_SPACE, MEM_RESERVE, PAGE_NOACCESS);
        int ok = 1;
        if (!b) break;
        VirtualFree(b, 0, MEM_RELEASE);
        for (unsigned m = 0; ok && m <= GUEST_MIRRORS; ++m)
            ok = MapViewOfFileEx(h, FILE_MAP_ALL_ACCESS, 0, 0, (SIZE_T)ram, b + m * ram) == b + m * ram;
        ok = ok && guest_reserve(b + mirrors_end, XBOX_CONTIG_BASE - mirrors_end);
        ok = ok && VirtualAlloc(b + XBOX_CONTIG_BASE, XBOX_CONTIG_SIZE, MEM_RESERVE | MEM_COMMIT,
                                PAGE_READWRITE) == b + XBOX_CONTIG_BASE;
        ok = ok && guest_reserve(b + XBOX_CONTIG_BASE + ram, GUEST_TILED - XBOX_CONTIG_BASE - ram);
        ok = ok && MapViewOfFileEx(h, FILE_MAP_ALL_ACCESS, 0, 0, (SIZE_T)ram, b + GUEST_TILED) == b + GUEST_TILED;
        ok = ok && guest_reserve(b + GUEST_TILED + ram, GUEST_SPACE - GUEST_TILED - ram);
        if (ok) {
            guest = b + XBOX_CONTIG_BASE;
            CloseHandle(h);   /* (the views keep the mapping) */
            return 1;
        }
        guest_unmap(b);
    }
    CloseHandle(h);
    return 0;
}

#include "cases.inc"

/* A crash in a coverage mode: the exception, the faulting address and the
 * call stack by function name, then the exception code as the exit code. */
static LONG WINAPI crash_report(EXCEPTION_POINTERS *ep)
{
    static volatile LONG once;
    CONTEXT ctx = *ep->ContextRecord;
    STACKFRAME64 sf;
    const EXCEPTION_RECORD *er = ep->ExceptionRecord;
    HANDLE proc = GetCurrentProcess();
    if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    printf("CRASH exception 0x%08lX at %p", (unsigned long)er->ExceptionCode, er->ExceptionAddress);
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        printf(" (%s %p; guest base %p)", er->ExceptionInformation[0] == 1 ? "write" : "read",
               (void *)er->ExceptionInformation[1], (void *)guest);
    printf(" thread %lu\n", GetCurrentThreadId());
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    SymInitialize(proc, NULL, TRUE);
    memset(&sf, 0, sizeof sf);
    sf.AddrPC.Offset = ctx.Rip; sf.AddrPC.Mode = AddrModeFlat;
    sf.AddrFrame.Offset = ctx.Rbp; sf.AddrFrame.Mode = AddrModeFlat;
    sf.AddrStack.Offset = ctx.Rsp; sf.AddrStack.Mode = AddrModeFlat;
    for (int d = 0; d < 24 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, GetCurrentThread(), &sf, &ctx, NULL,
                                          SymFunctionTableAccess64, SymGetModuleBase64, NULL) && sf.AddrPC.Offset; ++d) {
        char buf[sizeof(SYMBOL_INFO) + 256];
        SYMBOL_INFO *si = (SYMBOL_INFO *)buf;
        IMAGEHLP_LINE64 line;
        DWORD64 disp = 0;
        DWORD ldisp = 0;
        DWORD64 pc = d ? sf.AddrPC.Offset - 1 : sf.AddrPC.Offset;
        memset(buf, 0, sizeof buf);
        si->SizeOfStruct = sizeof(SYMBOL_INFO);
        si->MaxNameLen = 255;
        memset(&line, 0, sizeof line);
        line.SizeOfStruct = sizeof line;
        printf("  #%02d %s", d, SymFromAddr(proc, pc, &disp, si) ? si->Name : "?");
        if (SymGetLineFromAddr64(proc, pc, &ldisp, &line)) {
            const char *f = strrchr(line.FileName, '\\');
            printf("  %s:%lu", f ? f + 1 : line.FileName, line.LineNumber);
        }
        printf("\n");
    }
    fflush(stdout);
    ExitProcess(er->ExceptionCode);
}

/* "N" or "N+" (N and every later one) */
static void fault_arg(struct fault *f, const char *s)
{
    char *end;
    unsigned long n = strtoul(s, &end, 10);
    CHECK(n >= 1 && n < 0x7FFFFFFF && (!*end || !strcmp(end, "+")));
    f->at = (LONG)n;
    f->from = *end == '+';
}

/* --selftest-opt: the 0.5.0 fast paths against the code they replace, on
 * random and edge-case data, without a device. The digests cover what reaches
 * Direct3D, but a mapped index buffer is only seen through the image; this
 * compares the index lists themselves, word for word, past their end too. */
#include <io.h>
static uint32_t st_rng = 0x2545F491u;
static uint32_t st_rand(void)
{
    st_rng ^= st_rng << 13; st_rng ^= st_rng >> 17; st_rng ^= st_rng << 5;
    return st_rng;
}
static uint32_t st_value(void)
{
    switch (st_rand() & 7) {
    case 0: return 0;
    case 1: return 0xFFFFFFFFu - (st_rand() & 3);
    case 2: return 0x80000000u + (st_rand() & 3) - 2;
    case 3: return 0x7FFFFFFFu - (st_rand() & 3);
    case 4: case 5: return st_rand() & 0xFFFF;
    default: return st_rand();
    }
}

/* --selftest-ffx: RECOMP_FIX_FF_FAST_XFORM's ffx_transform against
 * sw3d_transform, the code it stands in for, vertex by vertex on random
 * fixed-function state: lighting on and off (every register random, so both
 * lighting paths and every light kind), fog off and gen modes 0-6, texgen
 * off, linear (0x2400/0x2401) and the other modes, texture matrices on and
 * off, every input format with random sizes and strides, and vertex data
 * from plain floats to random bits (NaN, infinities). The result word and
 * the whole SwVert must match bit for bit. FF_RCC is read once per process:
 * run it with RECOMP_FIX_FF_RCC=0 as well. */
static float st_float(void)
{
    switch (st_rand() % 8) {
    case 0: return 0.0f;
    case 1: return 1.0f;
    case 2: return -1.0f;
    case 3: return (float)(int)(st_rand() % 200) - 100.0f;
    default: return (float)((int)(st_rand() % 20001) - 10000) / 997.0f;
    }
}
static int selftest_ffx(void)
{
    static const uint8_t ins[9] = { 0, 2, 3, 4, 5, 9, 10, 11, 12 };
    static const uint8_t types[] = { 0, 1, 2, 2, 2, 3, 4, 5, 6, 7 };
    static const uint32_t tgm[] = { 0, 0x2400, 0x2401, 0x2402, 0x8511, 0x8512, 0x2400, 0x2401 };
    unsigned c, i, k, j, fails = 0, cases = 0, generic = 0, verts = 0, okv = 0;
    unsigned lit = 0, fogm[5] = { 0 }, tg1 = 0, tg2 = 0, tm = 0, kinds[3] = { 0 };
    for (c = 0; c < 6000; ++c) {
        uint32_t nv = 1 + st_rand() % 64, bits = c & 1;
        for (i = 0; i < sizeof s_ffr / 4; ++i) { float f = st_float(); memcpy(&s_ffr[i], &f, 4); }
        s_ffr[0x0314 / 4] = st_rand() & 1;
        s_ffr[0x03BC / 4] = st_rand() & 0xFFFF;
        s_ffr[0x0298 / 4] = st_rand() & 0x3F;
        for (k = 0; k < 4; ++k) {
            uint32_t how = st_rand() % 4;
            for (j = 0; j < 4; ++j)
                s_ffr[(0x03C0 + 0x10 * k) / 4 + j] = how == 0 ? 0 : how == 1 ? tgm[st_rand() % 3]
                                                   : tgm[st_rand() % 8];
            s_ffr[0x0420 / 4 + k] = st_rand() & 1;
        }
        s_ffr[0x02A0 / 4] = st_rand() % 7;
        s_3d.fog_enable = st_rand() & 1;
        for (i = 0; i < 16; ++i) s_3d.composite[i] = st_float();
        for (i = 0; i < 4; ++i) s_3d.vp_off[i] = st_float();
        memset(s_gpu.attr, 0, sizeof s_gpu.attr);
        for (k = 0; k < 9; ++k) {
            VertexAttr *a = &s_gpu.attr[ins[k]];
            uint32_t bytes;
            if (k && st_rand() % 4 == 0) continue;
            a->type = types[st_rand() % sizeof types];
            a->size = a->type == 0 ? 4 : 1 + st_rand() % 4;
            bytes = vertex_attribute_bytes(a);
            if (!bytes) { a->size = 0; continue; }
            a->stride = bytes + 4 * (st_rand() % 3);
            a->offset = 0x80800000u + 0x8000u * k;
            for (i = 0; i < nv * a->stride; i += 4) {
                uint32_t w = st_rand();
                if (!bits) { float f = st_float(); memcpy(&w, &f, 4); }
                memcpy(guest + 0x00800000u + 0x8000u * k + i, &w, 4);
            }
        }
        s_3d.mode = 0;
        s_gpu.inline_active = 0;
        s_snapshot_reading = 0;
        s_gpu.idx_count = nv;
        for (i = 0; i < nv; ++i) s_gpu.idx[i] = i;
        s_draw_index_range_ready = 0;
        vertex_fetch_prepare();
        ffx_prepare();
        if (!g_ffx.on) { ++generic; continue; }
        ++cases;
        lit += g_ffx.lit;
        fogm[g_ffx.fog]++;
        for (k = 0; k < 4; ++k) { tg1 += g_ffx.tg[k] == 1; tg2 += g_ffx.tg[k] == 2; tm += g_ffx.tm[k]; }
        for (k = 0; k < g_ffx.nin; ++k) kinds[g_ffx.in[k].kind]++;
        for (i = 0; i < nv; ++i) {
            SwVert va, vb;
            int ra, rb;
            memset(&va, 0xA5, sizeof va); memset(&vb, 0xA5, sizeof vb);
            ra = sw3d_transform(i, &va);
            rb = ffx_transform(i, &vb);
            ++verts; okv += ra != 0;
            if (ra != rb || (ra && memcmp(&va, &vb, sizeof va))) {
                if (fails < 10) {
                    unsigned at = 0;
                    const uint32_t *x = (const uint32_t *)&va, *y = (const uint32_t *)&vb;
                    while (at + 1 < sizeof va / 4 && x[at] == y[at]) ++at;
                    printf("SELFTEST-FFX FAIL case %u vertex %u: ok %d/%d, word %u %08X != %08X (lit %d fog %d tg %d%d%d%d)\n",
                           c, i, ra, rb, at, x[at], y[at], g_ffx.lit, g_ffx.fog,
                           g_ffx.tg[0], g_ffx.tg[1], g_ffx.tg[2], g_ffx.tg[3]);
                }
                ++fails;
            }
        }
    }
    printf("SELFTEST-FFX %s: %u draws (%u left to the generic path), %u vertices (%u accepted); "
           "lit %u, fog modes %u/%u/%u/%u/%u, texgen linear %u other %u, texture matrices %u, "
           "inputs decoder %u float %u colour %u; %u mismatches\n",
           fails ? "FAIL" : "PASS", cases, generic, verts, okv, lit, fogm[0], fogm[1], fogm[2], fogm[3], fogm[4],
           tg1, tg2, tm, kinds[0], kinds[1], kinds[2], fails);
    return fails ? 1 : 0;
}

/* --selftest-same: RECOMP_FIX_PB_SAME_VALUE. Random orders over the whole
 * register file (no draws, clears or flips), each method with few values so that
 * most repeat one, in runs like the title's, constants and program words among
 * them. The state with the shortcut must be the state without it, bit for bit. */
#define SAME_STATE(X) X(s_gpu) X(s_3d) X(s_ffr) X(s_tex_reg) X(s_tex_set) X(s_cb_scratch) X(s_clip_min) \
    X(s_clip_max) X(s_zeta_offset) X(s_zeta_pitch) X(s_dot_map) X(s_other_in) X(s_clear_axes) X(s_mlast) \
    X(s_mseen) X(s_chg) X(s_vpc_dirty) X(s_oreg)
static size_t same_state(uint8_t *to)
{
    size_t n = 0;
    s_gpu.unhandled_total = 0;   /* a count for the log */
#define X(v) if (to) memcpy(to + n, &(v), sizeof(v)); n += sizeof(v);
    SAME_STATE(X)
#undef X
    return n;
}
static const char *same_where(size_t at)
{
    static char s[64];
#define X(v) if (at < sizeof(v)) { snprintf(s, sizeof s, #v "+0x%zX", at); return s; } at -= sizeof(v);
    SAME_STATE(X)
#undef X
    return "?";
}
static void same_load(const uint8_t *from)
{
    size_t n = 0;
#define X(v) memcpy(&(v), from + n, sizeof(v)); n += sizeof(v);
    SAME_STATE(X)
#undef X
}
static int same_order(uint32_t m)   /* a register, a constant, a program word or a load position */
{
    if (m < 0x0200 || m >= 0x2000 || m == 0x1D6C || m == 0x1D70 || m == 0x1D94) return 0;
    if ((m >= 0x1500 && m < 0x1720) || (m >= 0x17FC && m < 0x1B00)) return 0;   /* vertices and draws */
    return 1;
}
static int selftest_same(void)
{
    static uint8_t pure[0x800];
    static uint32_t words[4096][20];   /* header, words */
    const size_t size = same_state(NULL);
    uint8_t *start = malloc(size), *off = malloc(size), *on = malloc(size);
    unsigned long long orders = 0, dropped = 0;
    const char *bad = NULL;
    CHECK(start && off && on);
    outer_method(0, 0x0200, 0);          /* the first order prepares the tables */
    memcpy(pure, s_same_pure, sizeof pure);
    for (uint32_t m = 0x1720; m < 0x1760; m += 4) CHECK(!pure[m / 4]);   /* resolved through the page map */
    CHECK(!pure[0x1B00 / 4]);
    for (int round = 0; round < 300 && !bad; ++round) {
        uint32_t hot[24], n;
        for (int i = 0; i < 24; ++i) do hot[i] = (st_rand() % 0x800u) * 4u; while (!same_order(hot[i]));
        for (n = 0; n < 4096; ++n) {
            uint32_t m, len = st_rand() & 1 ? 1 : 1 + st_rand() % 16;
            switch (st_rand() % 8) {
            case 0: m = 0x0B80; len = 4 * (1 + st_rand() % 4); break;
            case 1: m = 0x1EA4; len = 1; break;
            case 2: m = 0x0A00 + (st_rand() % 64) * 4; break;    /* the copies in the constant file */
            case 3: m = 0x1B00 + (st_rand() % 64) * 4; break;
            case 4: m = 0x1720 + (st_rand() % 32) * 4; break;
            case 5: do m = (st_rand() % 0x800u) * 4u; while (!same_order(m)); break;
            default: m = hot[st_rand() % 24]; break;
            }
            for (uint32_t i = 0; i < len; ++i) if (!same_order(m + 4 * i)) { len = i; break; }
            words[n][0] = (len << 18) | m;
            for (uint32_t i = 0; i < len; ++i) {
                uint32_t k = st_rand() % 8, v = (m + 4 * i) * 2654435761u;
                words[n][1 + i] = m == 0x1EA4 ? 40 + st_rand() % 30 : k < 5 ? 0x3F800000u : k < 7 ? 0 : v;
            }
        }
        same_state(start);
        for (int v = 0; v < 2; ++v) {
            same_load(start);
            memset(tt_same_ok, 0, sizeof tt_same_ok);
            if (v) memcpy(s_same_pure, pure, sizeof pure); else memset(s_same_pure, 0, sizeof pure);
            for (n = 0; n < 4096; ++n) {
                uint32_t h = words[n][0], len = h >> 18;
                unsigned long long before = g_cnt_rt;
                if (!len) continue;
                segment_params(words[n] + 1, len, 0, h & 0x1FFCu, 0);
                if (v) { orders += len; if (g_cnt_rt - before < len) dropped += len - (g_cnt_rt - before); }
            }
            same_state(v ? on : off);
        }
        for (size_t i = 0; i < size; ++i) if (off[i] != on[i]) { bad = same_where(i); break; }
    }
    if (bad) printf("FAIL selftest-same: %s differs with the shortcut\n", bad);
    else if (dropped < orders / 20) printf("FAIL selftest-same: only %llu of %llu orders dropped\n", dropped, orders), bad = "";
    else printf("PASS selftest-same: same state after %llu orders, %llu of them dropped\n", orders, dropped);
    free(start); free(off); free(on);
    return bad != NULL;
}

static int selftest_opt(void)
{
    enum { CAP = 6 * 1024 + 16 };
    static uint32_t a[CAP], b[CAP];
    static const uint32_t prims[] = { NV_PRIM_TRIANGLE_STRIP, NV_PRIM_QUADS, NV_PRIM_QUAD_STRIP,
                                      NV_PRIM_TRIANGLES, NV_PRIM_TRIANGLE_FAN, NV_PRIM_POLYGON };
    static const uint32_t deltas[] = { 0, 1, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu, 12345 };
    unsigned fails = 0, expand_cases = 0, tex_queries = 0;

    /* EXPAND_SIMD: every length up to 300 and some long ones, each primitive. */
    for (unsigned p = 0; p < sizeof prims / sizeof prims[0]; ++p) {
        for (unsigned len = 0; len < 340; ++len) {
            uint32_t n = len < 300 ? len : 300 + (st_rand() % 700);
            uint32_t delta = deltas[st_rand() % (sizeof deltas / sizeof deltas[0])];
            if (len & 1) delta = st_rand();
            s_gpu.prim = prims[p];
            s_gpu.idx_count = n;
            for (uint32_t i = 0; i < n; ++i) s_gpu.idx[i] = st_value();
            for (unsigned i = 0; i < CAP; ++i) a[i] = b[i] = 0xCDCDCDCDu;
            gpu_expand_indices_scalar(a, gpu_expanded_index_count(n), delta);
            if (!gpu_expand_indices_simd(b, delta)) gpu_expand_indices_scalar(b, gpu_expanded_index_count(n), delta);
            if (memcmp(a, b, sizeof a)) {
                unsigned at = 0;
                while (a[at] == b[at]) ++at;
                if (fails < 10) printf("SELFTEST FAIL expand prim %u n %u delta 0x%08X: word %u %08X != %08X\n",
                                       prims[p], n, delta, at, a[at], b[at]);
                ++fails;
            }
            ++expand_cases;
        }
    }

    /* TEX_USE_INDEX: tables filled the way note_texture_use fills them (up to
     * full), keys crowded onto few values so probes collide, then present and
     * absent lookups both ways. */
    for (unsigned round = 0; round < 200; ++round) {
        uint32_t span = round % 4 == 0 ? 4 : round % 4 == 1 ? 32 : 0xFFFFFFFFu;
        unsigned want = round % 3 == 0 ? PB_EXEC_MAX_TEXTURES : 1 + st_rand() % PB_EXEC_MAX_TEXTURES;
        s_tex_use_count = 0;
        memset(s_tex_use_slot, 0, sizeof s_tex_use_slot);
        for (unsigned tries = 0; tries < 4000 && (unsigned)s_tex_use_count < want; ++tries) {
            uint32_t off = span == 0xFFFFFFFFu ? st_rand() : (st_rand() % span) << 12, col = st_rand() % 8;
            if (tex_use_find_linear(off, col) >= 0) continue;
            s_tex_use[s_tex_use_count].offset = off;
            s_tex_use[s_tex_use_count].color = col;
            tex_use_index_add(s_tex_use_count);
            s_tex_use_count++;
        }
        for (unsigned q = 0; q < 2000; ++q) {
            uint32_t off, col;
            if ((q & 1) && s_tex_use_count) {
                int e = (int)(st_rand() % (unsigned)s_tex_use_count);
                off = s_tex_use[e].offset; col = s_tex_use[e].color;
            } else {
                off = span == 0xFFFFFFFFu ? st_rand() : (st_rand() % (span + 2)) << 12;
                col = st_rand() % 9;
            }
            if (tex_use_find_linear(off, col) != tex_use_find_indexed(off, col)) {
                if (fails < 10) printf("SELFTEST FAIL texuse round %u count %d key %08X/%u: %d != %d\n",
                                       round, s_tex_use_count, off, col,
                                       tex_use_find_linear(off, col), tex_use_find_indexed(off, col));
                ++fails;
            }
            ++tex_queries;
        }
    }
    s_tex_use_count = 0;
    memset(s_tex_use_slot, 0, sizeof s_tex_use_slot);
    memset(s_tex_use, 0, sizeof s_tex_use);
    s_gpu.idx_count = 0;

    /* VP_DECODE_GEN: programs loaded through the methods the game sends,
     * then words rewritten (same value, a new value, inside and outside the
     * running program), the start moved, and a decode after each step. The
     * decoded copy must always be the program as it stands, to its final
     * instruction, as a decode from scratch finds it. */
    unsigned vp_steps = 0;
    for (unsigned step = 0; step < 30000; ++step) {
        unsigned op = st_rand() % 8;
        if (step == 0 || op == 0) {   /* a whole program somewhere */
            uint32_t at = st_rand() % VP_SLOTS, len = 1 + st_rand() % 24;
            sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, at);
            for (uint32_t w = 0; w < len * 4; ++w) {
                uint32_t word = st_rand();
                if ((w & 3) == 3) word = (word & ~1u) | (w / 4 == len - 1);
                sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * (w & 31), word);
            }
            if (step == 0 || (st_rand() & 1)) sw3d_method(NV097_SET_TRANSFORM_PROGRAM_START, at);
        } else if (op == 1) {         /* the start moves */
            sw3d_method(NV097_SET_TRANSFORM_PROGRAM_START, st_rand() % VP_SLOTS);
        } else if (op <= 4) {         /* one word of the running program: new or same value */
            uint32_t at = s_3d.start + st_rand() % (s_vpd_len ? s_vpd_len : 1), w = st_rand() % 4;
            uint32_t word = op == 2 && at < VP_SLOTS ? s_3d.prog[at][w] : st_rand();
            if (at >= VP_SLOTS) continue;
            if (w == 3 && (st_rand() & 3)) word = (word & ~1u) | (s_3d.prog[at][3] & 1u);
            sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, at);
            for (uint32_t k = 0; k < w; ++k) sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * k, s_3d.prog[at][k]);
            sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * w, word);
        } else if (op == 5) {         /* a word anywhere */
            sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, st_rand() % VP_SLOTS);
            sw3d_method(NV097_SET_TRANSFORM_PROGRAM, st_rand());
        }                             /* 6, 7: another draw, nothing loaded */
        vp_decode();
        {
            uint32_t len = 0, pc;
            for (pc = s_3d.start; pc < VP_SLOTS; pc++) { len++; if (s_3d.prog[pc][3] & 1u) break; }
            if (s_vpd_start != s_3d.start || s_vpd_len != len ||
                (len && memcmp(s_vpd_src, s_3d.prog[s_3d.start], len * 16))) {
                if (fails < 10) printf("SELFTEST FAIL vp step %u op %u: start %u/%u len %u/%u\n",
                                       step, op, s_vpd_start, s_3d.start, s_vpd_len, len);
                ++fails;
            }
        }
        ++vp_steps;
    }

    /* HWVP_MEMO: a dozen programs loaded where the title would keep them
     * (some overlapping), the start switched between them, some reloaded,
     * some rewritten in place (a word changed, or written with the same
     * value), and after each step the entry for every input arrangement
     * looked up (three fixed ones and one that shares a remembered slot with
     * one of them). It must be the one a hash and a search of the whole
     * table find, as before; when the table is full, neither finds a new one. */
    unsigned hw_lookups = 0;
    {
        enum { POOL = 12 };
        static const uint32_t packs[3] = { 0, 1u << 2, (1u << 3) | (1u << 5) };
        static uint32_t pool[POOL][24][4];
        uint32_t pool_at[POOL], pool_len[POOL];
        int saved_err = _dup(2);
        fflush(stderr);
        freopen("NUL", "w", stderr);   /* (each new program is announced on stderr) */
        g_hwvp_memo_on = 1;
        for (unsigned j = 0; j < POOL; ++j) {
            pool_at[j] = st_rand() % (VP_SLOTS - 24);
            pool_len[j] = 1 + st_rand() % 24;
            for (uint32_t i = 0; i < pool_len[j]; ++i)
                for (uint32_t w = 0; w < 4; ++w)
                    pool[j][i][w] = w == 3 ? (st_rand() & ~1u) | (i == pool_len[j] - 1) : st_rand();
        }
        for (unsigned step = 0; step < 20000; ++step) {
            unsigned op = st_rand() % 20, j = st_rand() % POOL;
            if (step == 0 || op < 2) {        /* a program (re)loaded where it lives */
                sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, pool_at[j]);
                for (uint32_t w = 0; w < pool_len[j] * 4; ++w)
                    sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * (w & 31), pool[j][w / 4][w & 3]);
                sw3d_method(NV097_SET_TRANSFORM_PROGRAM_START, pool_at[j]);
            } else if (op < 9) {              /* the title switches program */
                sw3d_method(NV097_SET_TRANSFORM_PROGRAM_START, pool_at[j]);
            } else if (op == 9) {             /* a word of the running program changes */
                uint32_t at = s_3d.start + st_rand() % (s_vpd_len ? s_vpd_len : 1), w = st_rand() % 3;
                if (at < VP_SLOTS) {
                    sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, at);
                    for (uint32_t k = 0; k < w; ++k) sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * k, s_3d.prog[at][k]);
                    sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * w, st_rand());
                }
            } else if (op == 10) {            /* ... or is written with the value it has */
                uint32_t at = s_3d.start + st_rand() % (s_vpd_len ? s_vpd_len : 1);
                if (at < VP_SLOTS) {
                    sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, at);
                    for (uint32_t k = 0; k < 4; ++k) sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * k, s_3d.prog[at][k]);
                }
            }                                 /* otherwise: another draw */
            vp_decode();
            if (!s_vpd_len) continue;
            /* a fourth arrangement that falls in the same remembered slot as
             * one of the three, so that a slot holding another arrangement's
             * entry for this program is looked up too */
            uint32_t arr[4] = { packs[0], packs[1], packs[2], 0 }, twin_of = packs[st_rand() % 3], twin;
            unsigned n_arr = 3;
            for (twin = 1; twin <= 0xFFFFu; ++twin)
                if (twin != packs[1] && twin != packs[2] && hwvp_memo_slot(twin) == hwvp_memo_slot(twin_of)) {
                    arr[n_arr++] = twin;
                    break;
                }
            for (unsigned k = 0, first = st_rand() % n_arr; k < n_arr; ++k) {
                uint32_t packed = arr[(first + k) % n_arr];
                HwVp *got = hwvp_find(packed), *want = NULL;
                uint32_t h = hwvp_hash((const uint32_t (*)[4])s_vpd_src, s_vpd_len);
                for (int i = 0; i < g_hwvp_n && !want; ++i) {
                    HwVp *e = g_hwvp[i];
                    if (e->hash == h && e->packed_inputs == packed && e->len == s_vpd_len &&
                        !memcmp(e->words, s_vpd_src, s_vpd_len * 16)) want = e;
                }
                if (got != want) {
                    if (fails < 10) printf("SELFTEST FAIL hwvp step %u op %u start %u inputs %04X: entry %p, search finds %p\n",
                                           step, op, s_vpd_start, packed, (void *)got, (void *)want);
                    ++fails;
                }
                ++hw_lookups;
            }
        }
        fflush(stderr);
        _dup2(saved_err, 2);
        _close(saved_err);
        clearerr(stderr);
    }

    printf("SELFTEST %s: expand %u cases, texture lookups %u, program steps %u, program lookups %u (%d programs), failures %u\n",
           fails ? "FAIL" : "PASS", expand_cases, tex_queries, vp_steps, hw_lookups, g_hwvp_n, fails);
    return fails ? 1 : 0;
}

/* --bench-opt: each 0.5.0 fast path against the code it replaces, timed in
 * a loop on the same data (best of 7 alternating rounds), no device. The
 * synthetic frame spends too little time in these to show them above its run
 * to run noise; this shows what each one costs per call. */
static volatile uint32_t bench_sink;
static double bench_now_ns(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1e9 / (double)f.QuadPart;
}

static void bench_pair(const char *what, unsigned calls, void (*old_fn)(unsigned), void (*new_fn)(unsigned))
{
    double best_old = 1e300, best_new = 1e300;
    for (int round = 0; round < 7; ++round) {
        double t0 = bench_now_ns();
        old_fn(calls);
        double t1 = bench_now_ns();
        new_fn(calls);
        double t2 = bench_now_ns();
        if (t1 - t0 < best_old) best_old = t1 - t0;
        if (t2 - t1 < best_new) best_new = t2 - t1;
    }
    printf("BENCH %-34s old %8.1f ns  new %8.1f ns  %5.2fx\n", what,
           best_old / calls, best_new / calls, best_old / best_new);
}

static uint32_t bench_out[6 * 4096];
static void b_expand_old(unsigned c) { for (unsigned i = 0; i < c; ++i) { gpu_expand_indices_scalar(bench_out, 0, i); bench_sink += bench_out[0]; } }
static void b_expand_new(unsigned c) { for (unsigned i = 0; i < c; ++i) { gpu_expand_indices_simd(bench_out, i); bench_sink += bench_out[0]; } }
static uint32_t bench_keys[2][1024];
static void b_tex_old(unsigned c) { for (unsigned i = 0; i < c; ++i) bench_sink += (uint32_t)tex_use_find_linear(bench_keys[0][i & 1023], bench_keys[1][i & 1023]); }
static void b_tex_new(unsigned c) { for (unsigned i = 0; i < c; ++i) bench_sink += (uint32_t)tex_use_find_indexed(bench_keys[0][i & 1023], bench_keys[1][i & 1023]); }
/* The old vp_decode compared the program on every draw: a generation bump
 * with no word changed sends the new one down that compare again. */
static void b_vp_old(unsigned c) { for (unsigned i = 0; i < c; ++i) { s_vp_prog_wgen++; vp_decode(); bench_sink += s_vpd_len; } }
static void b_vp_new(unsigned c) { for (unsigned i = 0; i < c; ++i) { vp_decode(); bench_sink += s_vpd_len; } }
/* A switch back to a program already in the table: the previous draw's
 * entry no longer matches (s_vpd_rev moved on), so the old code hashed the
 * program and searched the table; the program is the newest one, at the end. */
static void b_hwvp_old(unsigned c) { g_hwvp_memo_on = 0; for (unsigned i = 0; i < c; ++i) { s_vpd_rev++; bench_sink += (uint32_t)(uintptr_t)hwvp_find(0); } }
static void b_hwvp_new(unsigned c) { g_hwvp_memo_on = 1; for (unsigned i = 0; i < c; ++i) { s_vpd_rev++; bench_sink += (uint32_t)(uintptr_t)hwvp_find(0); } }

static int bench_opt(void)
{
    static const uint32_t prims[] = { NV_PRIM_TRIANGLE_STRIP, NV_PRIM_QUADS, NV_PRIM_QUAD_STRIP };
    static const char *const pname[] = { "strip", "quads", "quad strip" };
    static const uint32_t sizes[] = { 4, 16, 64, 512, 4096 };
    char what[64];
    if (xbox_RecompFix("VP_DECODE_GEN") == 0) { printf("BENCH needs RECOMP_FIX_VP_DECODE_GEN on\n"); return 2; }
    for (unsigned p = 0; p < 3; ++p)
        for (unsigned s = 0; s < 5; ++s) {
            s_gpu.prim = prims[p];
            s_gpu.idx_count = sizes[s];
            for (uint32_t i = 0; i < sizes[s]; ++i) s_gpu.idx[i] = st_rand() & 0xFFFF;
            snprintf(what, sizeof what, "expand %s, %u indices", pname[p], sizes[s]);
            bench_pair(what, 4000000u / sizes[s] + 1000, b_expand_old, b_expand_new);
        }
    for (unsigned t = 0; t < 3; ++t) {
        unsigned entries = t == 0 ? 8 : PB_EXEC_MAX_TEXTURES;
        s_tex_use_count = 0;
        memset(s_tex_use_slot, 0, sizeof s_tex_use_slot);
        while ((unsigned)s_tex_use_count < entries) {
            uint32_t off = (st_rand() & 0xFFFF) << 12, col = st_rand() % 8;
            if (tex_use_find_linear(off, col) >= 0) continue;
            s_tex_use[s_tex_use_count].offset = off; s_tex_use[s_tex_use_count].color = col;
            tex_use_index_add(s_tex_use_count);
            s_tex_use_count++;
        }
        for (unsigned k = 0; k < 1024; ++k) {
            int hit = t == 2 ? 0 : (int)(st_rand() & 1);
            int e = (int)(st_rand() % (unsigned)s_tex_use_count);
            bench_keys[0][k] = hit ? s_tex_use[e].offset : ((st_rand() & 0xFFFF) << 12) | 0x800;
            bench_keys[1][k] = hit ? s_tex_use[e].color : st_rand() % 8;
        }
        snprintf(what, sizeof what, "texture lookup, %u entries%s", entries, t == 2 ? ", misses" : "");
        bench_pair(what, 2000000u, b_tex_old, b_tex_new);
    }
    s_tex_use_count = 0;
    memset(s_tex_use_slot, 0, sizeof s_tex_use_slot);
    for (unsigned len = 4; len <= 64; len *= 4) {
        sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, 0);
        for (uint32_t w = 0; w < len * 4; ++w)
            sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * (w & 31), (w & 3) == 3 ? (st_rand() & ~1u) | (w / 4 == len - 1) : st_rand());
        sw3d_method(NV097_SET_TRANSFORM_PROGRAM_START, 0);
        vp_decode();
        snprintf(what, sizeof what, "program check, %u instructions", len);
        bench_pair(what, 2000000u, b_vp_old, b_vp_new);
    }
    {
        static const uint32_t upto[] = { 8, 64, 256, 264 };
        int saved_err = _dup(2);
        fflush(stderr);
        freopen("NUL", "w", stderr);   /* (each new program is announced on stderr) */
        g_hwvp_memo_on = 1;
        for (unsigned s = 0; s < 4; ++s) {
            uint32_t len = s < 3 ? 16 : 64;
            while ((uint32_t)g_hwvp_n < upto[s]) {   /* one more program in the table */
                sw3d_method(NV097_SET_TRANSFORM_PROGRAM_LOAD, 0);
                for (uint32_t w = 0; w < len * 4; ++w)
                    sw3d_method(NV097_SET_TRANSFORM_PROGRAM + 4 * (w & 31), (w & 3) == 3 ? (st_rand() & ~1u) | (w / 4 == len - 1) : st_rand());
                sw3d_method(NV097_SET_TRANSFORM_PROGRAM_START, 0);
                vp_decode();
                hwvp_find(0);
            }
            snprintf(what, sizeof what, "program switch, %u in table, %u ins", upto[s], len);
            bench_pair(what, 1000000u, b_hwvp_old, b_hwvp_new);
        }
        fflush(stderr);
        _dup2(saved_err, 2);
        _close(saved_err);
        clearerr(stderr);
        g_hwvp_memo_on = -1;
    }
    s_gpu.idx_count = 0;
    return 0;
}

/* perf same-image A B: two --dump files show the same picture, rounding aside:
 * at most one pixel in a thousand differs, and none by more than 8 levels. */
static int same_image(const char *a, const char *b)
{
    enum { HEAD = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) };
    uint8_t *d[2] = {0};
    long n[2] = {0};
    size_t differ = 0;
    int worst = 0;
    for (int i = 0; i < 2; ++i) {
        FILE *f = fopen(i ? b : a, "rb");
        if (!f) { printf("FAIL same-image: cannot open %s\n", i ? b : a); return 1; }
        fseek(f, 0, SEEK_END); n[i] = ftell(f); fseek(f, 0, SEEK_SET);
        d[i] = malloc((size_t)n[i] + 1);
        CHECK(d[i] && fread(d[i], 1, (size_t)n[i], f) == (size_t)n[i]);
        fclose(f);
    }
    if (n[0] != n[1] || n[0] <= HEAD || memcmp(d[0], d[1], HEAD)) { printf("FAIL same-image: sizes differ\n"); return 1; }
    for (long at = HEAD; at + 4 <= n[0]; at += 4) {
        int px = 0;
        for (int c = 0; c < 3; ++c) { int e = abs(d[0][at + c] - d[1][at + c]); if (e > px) px = e; }
        differ += px != 0;
        if (px > worst) worst = px;
    }
    printf("same-image: %zu of %ld pixels differ, by %d at most\n", differ, (n[0] - HEAD) / 4, worst);
    return worst > 8 || differ * 1000 > (size_t)(n[0] - HEAD) / 4;
}

/* The shaders compile on a below-normal thread: on a loaded computer a fixed
 * number of warm-up frames may pass before it has done them, and the measured
 * frames would then take the fallbacks. Waits until none is pending. */
static void wait_shaders(void)
{
    DWORD t0 = GetTickCount();
    for (;;) {
        int left = 0;
        for (LONG i = 0; i < g_ff_n; ++i) left += g_ff_shader[i] && !g_ff_shader[i]->state;
        for (LONG i = 0; i < g_hwps_n; ++i) left += g_hwps[i] && !g_hwps[i]->state;
        for (int i = 0; i < g_hwvp_n; ++i) left += g_hwvp[i] && !g_hwvp[i]->state;
        if (!left) return;
        if (GetTickCount() - t0 > 120000) {
            printf("shaders still pending after 120 s: %d\n", left);
            return;
        }
        if (g_hwvp_ev) SetEvent(g_hwvp_ev);
        Sleep(5);
    }
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "same-image")) return same_image(argv[2], argv[3]);
    int sample = 0;
    double walk_ms_given = 0;
    HANDLE sampler_thread = NULL;
    unsigned frames = 200, warm = 20, draws = 1900, segs = 8;
    const char *label = "";
    int wait_gpu = 1, menu = 0;
    /* coverage modes (cases.inc) */
    enum { RUN_PERF, RUN_CASES, RUN_LOSE, RUN_SCENARIO, RUN_SWEEP, RUN_LIGHT } mode = RUN_PERF;
    const char *mode_arg = NULL;
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(argc >= 2);
    CHECK(!strcmp(argv[1], "warp") || !strcmp(argv[1], "hardware"));
    perf_warp = !strcmp(argv[1], "warp");
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--cases") || !strcmp(argv[i], "--fail-sweep")) {
            mode = argv[i][2] == 'c' ? RUN_CASES : RUN_SWEEP;
            if (i + 1 < argc && strncmp(argv[i + 1], "--", 2)) mode_arg = argv[++i];
        }
        else if (!strcmp(argv[i], "--selftest-opt")) return selftest_opt();
        else if (!strcmp(argv[i], "--selftest-ffx")) { CHECK(guest_map()); return selftest_ffx(); }
        else if (!strcmp(argv[i], "--selftest-same")) { CHECK(guest_map()); return selftest_same(); }
        else if (!strcmp(argv[i], "--bench-opt")) return bench_opt();
        else if (!strcmp(argv[i], "--lose-device")) mode = RUN_LOSE;
        else if (!strcmp(argv[i], "--light")) mode = RUN_LIGHT;
        else if (!strcmp(argv[i], "--scenario")) mode = RUN_SCENARIO;
        else if (!strcmp(argv[i], "--fail-create") && i + 1 < argc) fault_arg(&g_fc, argv[++i]);
        else if (!strcmp(argv[i], "--fail-map") && i + 1 < argc) fault_arg(&g_fm, argv[++i]);
        else if (!strcmp(argv[i], "--fail-alloc") && i + 1 < argc) fault_arg(&g_fa, argv[++i]);
        else if (!strcmp(argv[i], "--fault-verbose") || !strcmp(argv[i], "-v")) g_fault_verbose = 1;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--warm") && i + 1 < argc) warm = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--draws") && i + 1 < argc) draws = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--segs") && i + 1 < argc) segs = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--ff") && i + 1 < argc) g_ff_draws = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--ff-vary")) g_ff_vary = 1;
        else if (!strcmp(argv[i], "--replay") && i + 1 < argc) g_replay = argv[++i];
        else if (!strcmp(argv[i], "--label") && i + 1 < argc) label = argv[++i];
        else if (!strcmp(argv[i], "--nowait")) wait_gpu = 0;
        else if (!strcmp(argv[i], "--menu")) menu = 1;
        else if (!strcmp(argv[i], "--classes")) g_classes = 1;
        else if (!strcmp(argv[i], "--sample")) sample = 1;
        else if (!strcmp(argv[i], "--digest")) g_digest = 1;
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) { g_dump = argv[++i]; g_digest = 1; atexit(dump_image); }
        else if (!strcmp(argv[i], "--walk-ms") && i + 1 < argc) walk_ms_given = atof(argv[++i]);
        else if (!strcmp(argv[i], "--sc") && i + 1 < argc) {
            CHECK(sscanf(argv[++i], "%ux%u", &sc_w, &sc_h) == 2 && sc_w >= 8 && sc_h >= 8);
        } else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    CHECK(frames >= 1 && draws >= 20 && segs >= 1 && segs <= 200);
    if (mode != RUN_PERF) {
        SetUnhandledExceptionFilter(crash_report);
        /* The probes read the guest picture 1:1: a 640x480 window at 4:3,
         * scale 1, no anti-aliasing, menu mode (no widescreen HUD path). */
        sc_w = 640; sc_h = 480;
        g_digest = 1;
        _putenv("RECOMP_ASPECT=4:3");
        if (mode != RUN_LIGHT || !getenv("RECOMP_RENDER_SCALE")) _putenv("RECOMP_RENDER_SCALE=1");
        _putenv("RECOMP_AA=0");
        menu = 1;
    }
    /* Before the renderer's cached getenv sees them. */
    if (!getenv("RECOMP_PERFRT")) _putenv("RECOMP_PERFRT=1");   /* RECOMP_PERFRT=0: timers' own cost */
    if (!getenv("RECOMP_HW_VP_SYNC")) _putenv("RECOMP_HW_VP_SYNC=1");
    if (!getenv("RECOMP_HW_PS_SYNC")) _putenv("RECOMP_HW_PS_SYNC=1");
    if (!getenv("RECOMP_VSYNC")) _putenv("RECOMP_VSYNC=0");
    g_bulk = xbox_RecompFix("PB_LIVE_BULK");

    CHECK(guest_map());
    test_window = CreateWindowExW(0, L"STATIC", L"perf_offline", WS_POPUP, 0, 0, (int)sc_w, (int)sc_h,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);
    CHECK(test_window);
    if (!nv2a_gpu_tt_active()) {
        if (mode == RUN_SCENARIO) { printf("SCENARIO result=software (no Direct3D 11 renderer at start)\n"); return 20; }
        printf("SKIP %s: no Direct3D 11 device\n", argv[1]);
        return 0;
    }
    init_swap_chain();
    if (mode != RUN_PERF) {
        printf("coverage mode: device %s, window %ux%u, bulk %d\n", argv[1], sc_w, sc_h, g_bulk);
        switch (mode) {
        case RUN_CASES: return cases_run_all(mode_arg);
        case RUN_LOSE: return lose_device_test();
        case RUN_LIGHT: return light_test();
        case RUN_SCENARIO: return scenario_main();
        default: return fail_sweep(argv[1], mode_arg);
        }
    }
    if (g_replay) replay_load();
    else { fill_guest(); build_frame(draws, segs); }
    if (!menu) g_ws_cam_tick = 1;   /* the game's widescreen camera hook, as in a level */
    printf("frame: %u draws (%u fixed-function) in %u segments, %zu pushbuffer words; aspect %s scale %s bulk %d %s\n",
           draws + g_ff_draws, g_ff_draws, seg_n, pb_n, getenv("RECOMP_ASPECT") ? getenv("RECOMP_ASPECT") : "4:3",
           getenv("RECOMP_RENDER_SCALE") ? getenv("RECOMP_RENDER_SCALE") : "1", g_bulk,
           menu ? "menu" : "gameplay");

    ID3D11Query *idle = NULL;
    {
        D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 };
        check_hr(g_dev->lpVtbl->CreateQuery(g_dev, &qd, &idle), "event query");
    }
    QueryPerformanceFrequency(&g_qpf);
    double *walk_ms = calloc(frames, sizeof *walk_ms), *present_ms = calloc(frames, sizeof *present_ms);
    double *gpu_ms = calloc(frames, sizeof *gpu_ms);
    CHECK(walk_ms && present_ms && gpu_ms);
    struct counters c0, c1;
    LARGE_INTEGER q0, q1;
    unsigned long long t0 = 0, t1;
    if (sample) {
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        CHECK(SymInitialize(GetCurrentProcess(), NULL, TRUE));
        CHECK(DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_walker,
                              0, FALSE, DUPLICATE_SAME_ACCESS));
        g_stacks = calloc(SAMPLE_MAX, sizeof *g_stacks);
        g_depths = calloc(SAMPLE_MAX, 1);
        CHECK(g_stacks && g_depths);
        g_sampling = 1;
        sampler_thread = CreateThread(NULL, 0, sampler, NULL, 0, NULL);
        CHECK(sampler_thread);
    }
    for (unsigned f = 0; f < warm + frames; ++f) {
        /* three quarters in, so that the rest of the warm-up already uses them */
        if (f && (f == warm - warm / 4 || f == warm)) wait_shaders();
        if (f == warm) {
            memset(g_pt, 0, sizeof g_pt);
            memset(pc_ticks, 0, sizeof pc_ticks);
            memset(pc_calls, 0, sizeof pc_calls);
            /* the warm-up's flush and no-merge reasons are not reported */
            memset(g_ptf_n, 0, sizeof g_ptf_n); memset(g_ptf_method, 0, sizeof g_ptf_method);
            memset(g_ptj_n, 0, sizeof g_ptj_n); memset(g_pto_n, 0, sizeof g_pto_n);
            g_acks = 0;
            memset(mc_ticks, 0, sizeof mc_ticks);
            memset(mc_calls, 0, sizeof mc_calls);
            snap(&c0);
            QueryPerformanceCounter(&q0);
            t0 = __rdtsc();
        }
        patch_frame(f);
        if (g_digest) dg_reset();
        LARGE_INTEGER a, b, c;
        g_present_qpc = 0;
        QueryPerformanceCounter(&a);
        g_in_walk = sample && f >= warm;
        size_t at = 0;
        for (unsigned s = 0; s < seg_n; ++s) {
            walk_segment(pb + at, seg_end[s] - at);
            at = seg_end[s];
        }
        g_in_walk = 0;
        QueryPerformanceCounter(&b);
        if (wait_gpu) {
            ID3D11DeviceContext *ctx = g_ctx;
            ctx->lpVtbl->End(ctx, (ID3D11Asynchronous *)idle);
            while (ctx->lpVtbl->GetData(ctx, (ID3D11Asynchronous *)idle, NULL, 0, 0) == S_FALSE) YieldProcessor();
        }
        QueryPerformanceCounter(&c);
        if (g_digest) {
            static unsigned long long prev[PC_N];
            dg_state();
            if (f == warm) memset(prev, 0, sizeof prev);   /* the counters were reset at this frame */
            for (int i = 0; i < PC_N; ++i) { dg_u32(DG_CALLS, (uint32_t)(pc_calls[i] - prev[i])); prev[i] = pc_calls[i]; }
            printf("DIGEST f=%u", f);
            for (int i = 0; i < DG_N; ++i) {
                printf(" %s=%016llx", dg_name[i], (unsigned long long)g_dg[i]);
                if (f >= warm) { g_dg_all[i] ^= g_dg[i]; g_dg_all[i] *= 0x100000001B3ull; }
            }
            printf("\n");
        }
        if (f >= warm) {
            double k = 1000.0 / (double)g_qpf.QuadPart;
            walk_ms[f - warm] = (double)(b.QuadPart - a.QuadPart - g_present_qpc) * k;
            present_ms[f - warm] = (double)g_present_qpc * k;
            gpu_ms[f - warm] = (double)(c.QuadPart - b.QuadPart) * k;
        }
    }
    QueryPerformanceCounter(&q1);
    t1 = __rdtsc();
    snap(&c1);
    if (sampler_thread) {
        g_sampling = 0;
        WaitForSingleObject(sampler_thread, INFINITE);
        CloseHandle(sampler_thread);
    }
    double ms_per_tick = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart / (double)(t1 - t0);
    double nf = (double)frames;
    unsigned long long total_calls = 0;
    for (int i = 0; i < PC_N; ++i) total_calls += pc_calls[i];
    double sum_walk = 0, sum_present = 0, sum_gpu = 0;
    for (unsigned i = 0; i < frames; ++i) { sum_walk += walk_ms[i]; sum_present += present_ms[i]; sum_gpu += gpu_ms[i]; }

    printf("\n== %s %s: %u frames (after %u warm-up) ==\n", argv[1], label, frames, warm);
    printf("walk ms/frame: mean %.3f median %.3f p95 %.3f\n", sum_walk / nf, pct(walk_ms, frames, 0.5), pct(walk_ms, frames, 0.95));
    printf("present ms/frame: mean %.3f median %.3f p95 %.3f\n", sum_present / nf, pct(present_ms, frames, 0.5), pct(present_ms, frames, 0.95));
    /* the median and the best 5 %: other programs on the card spoil the mean */
    printf("gpu drain after present ms/frame (not CPU work): mean %.3f median %.3f p05 %.3f\n", sum_gpu / nf,
           pct(gpu_ms, frames, 0.5), pct(gpu_ms, frames, 0.05));
    printf("\nrenderer phases (RECOMP_PERFRT timers, ms/frame; nested, see PERF_PROFILE.md):\n");
    {
        static const char *const names[PT_N] = {
            "setup", "index_map", "fetch", "stages", "tex", "submit", "batch", "raw", "vpconst",
            "targets", "flush", "consts", "inline", "index_packets", "transform",
        };
        for (int i = 0; i < PT_N; ++i)
            printf("  %-14s %8.3f\n", names[i], (double)g_pt[i] * ms_per_tick / nf);
    }
    printf("\nDirect3D 11 calls per frame (count, ms):\n");
    {
        double all = 0;
        unsigned long long calls = 0;
        for (int i = 0; i < PC_N; ++i) {
            if (!pc_calls[i]) continue;
            printf("  %-20s %9.1f %8.3f\n", pc_name[i], (double)pc_calls[i] / nf, (double)pc_ticks[i] * ms_per_tick / nf);
            all += (double)pc_ticks[i] * ms_per_tick / nf;
            calls += pc_calls[i];
        }
        printf("  %-20s %9.1f %8.3f\n", "total", (double)calls / nf, all);
    }
    printf("\ncounters per frame:\n");
    printf("  sw3d batches %.1f; raw draws %.1f, old-path draws %.1f\n",
           (c1.batches - c0.batches) / nf, (c1.raw - c0.raw) / nf, (c1.old - c0.old) / nf);
    printf("  merged into previous %.1f, submissions %.1f, const-joined %.1f\n",
           (c1.joined - c0.joined) / nf, (c1.sent - c0.sent) / nf, (c1.cp_joined - c0.cp_joined) / nf);
    printf("  stage sets kept %.1f made %.1f; state change: none %.1f consts-only %.1f more %.1f\n",
           (c1.stg_kept - c0.stg_kept) / nf, (c1.stg_made - c0.stg_made) / nf,
           (c1.chg[0] - c0.chg[0]) / nf, (c1.chg[1] - c0.chg[1]) / nf, (c1.chg[2] - c0.chg[2]) / nf);
    printf("  [PERFD3D] vertex-constant updates %.1f, pixel-constant updates %.1f, texture rebinds %.1f, "
           "pixel shader %.1f / vertex shader %.1f / layout %.1f changes, blend-depth %.1f, render-thread command words %.1f\n",
           (c1.vpc - c0.vpc) / nf, (c1.cbps - c0.cbps) / nf, (c1.srv - c0.srv) / nf, (c1.ps - c0.ps) / nf,
           (c1.vs - c0.vs) / nf, (c1.il - c0.il) / nf, (c1.om - c0.om) / nf, (c1.cnt_rt - c0.cnt_rt) / nf);
    printf("  busy-bit acks %.1f\n", (double)g_acks / nf);
    if (g_classes) {
        printf("\nmethod classes (inclusive: nested renderer work counted in the class that triggered it):\n");
        for (int i = 0; i < MC_N; ++i) {
            if (!mc_calls[i]) continue;
            double ms = (double)mc_ticks[i] * ms_per_tick / nf;
            printf("  %-34s %9.1f calls %8.3f ms %8.1f ns/call\n", mc_name[i], (double)mc_calls[i] / nf, ms,
                   ms * 1e6 / ((double)mc_calls[i] / nf));
        }
    }
    printf("\nflush and no-merge reasons (totals over the measured frames):\n");
    pt_why_report(stdout);
    if (g_digest) {
        printf("\nDIGESTS label=%s device=%s frames=%u", label, argv[1], frames);
        for (int i = 0; i < DG_N; ++i) printf(" %s=%016llx", dg_name[i], (unsigned long long)g_dg_all[i]);
        printf("\n");
    }
    if (sample) sample_report(walk_ms_given > 0 ? walk_ms_given : pct(walk_ms, frames, 0.5) + pct(present_ms, frames, 0.5));
    printf("\nRESULT label=%s device=%s draws=%u walk_ms=%.3f walk_med=%.3f present_ms=%.3f gpu_ms=%.3f d3d_calls=%.0f draw_calls=%.1f submissions=%.1f merged=%.1f\n",
           label, argv[1], draws, sum_walk / nf, pct(walk_ms, frames, 0.5), sum_present / nf, sum_gpu / nf,
           (double)total_calls / nf, (double)pc_calls[PC_DRAW] / nf, (c1.sent - c0.sent) / nf, (c1.joined - c0.joined) / nf);
    return 0;
}
