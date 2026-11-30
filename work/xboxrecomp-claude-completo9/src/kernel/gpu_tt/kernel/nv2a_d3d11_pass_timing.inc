/* Samples the GPU's final composition pass without forcing a command
 * flush or blocking the render thread. The rest of the frame is measured
 * separately by the CPU pushbuffer profiler. */
#define GPU_SAMPLE_SLOTS 4
typedef struct {
    ID3D11Query *disjoint, *begin, *end;
    unsigned frame;
    int pending;
} GpuPassSample;
static GpuPassSample g_pass_samples[GPU_SAMPLE_SLOTS];

static GpuPassSample *gpu_pass_begin(unsigned frame)
{
    static int enabled = -1;
    unsigned i;
    GpuPassSample *idle = NULL;
    if (enabled < 0) {
        const char *v = getenv("RECOMP_GPU_PASS_TIMING");
        enabled = v && v[0] == '1';
    }
    if (!enabled || frame % 60u) return NULL;
    for (i = 0; i < GPU_SAMPLE_SLOTS; ++i) {
        GpuPassSample *s = &g_pass_samples[i];
        if (s->pending) {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock;
            UINT64 begin, end;
            const UINT flags = D3D11_ASYNC_GETDATA_DONOTFLUSH;
            if (ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)s->disjoint,
                                           &clock, sizeof clock, flags) != S_OK) continue;
            s->pending = 0;
            if (!clock.Disjoint && clock.Frequency &&
                ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)s->begin, &begin, sizeof begin, flags) == S_OK &&
                ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)s->end, &end, sizeof end, flags) == S_OK &&
                end >= begin) {
                fprintf(stderr, "  [GPU-PASS] frame %u composition %.3f ms\n",
                        s->frame, (double)(end - begin) * 1000.0 / clock.Frequency);
            }
        }
        if (!idle) idle = s;
    }
    if (!idle) return NULL;
    if (!idle->disjoint) {
        D3D11_QUERY_DESC desc = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
        HRESULT hr = ID3D11Device_CreateQuery(g_dev, &desc, &idle->disjoint);
        desc.Query = D3D11_QUERY_TIMESTAMP;
        if (FAILED(hr) || FAILED(ID3D11Device_CreateQuery(g_dev, &desc, &idle->begin)) ||
            FAILED(ID3D11Device_CreateQuery(g_dev, &desc, &idle->end))) {
            if (idle->disjoint) ID3D11Query_Release(idle->disjoint);
            if (idle->begin) ID3D11Query_Release(idle->begin);
            if (idle->end) ID3D11Query_Release(idle->end);
            memset(idle, 0, sizeof *idle);
            enabled = 0;
            return NULL;
        }
    }
    idle->frame = frame;
    ID3D11DeviceContext_Begin(g_ctx, (ID3D11Asynchronous *)idle->disjoint);
    ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)idle->begin);
    return idle;
}

static void gpu_pass_end(GpuPassSample *s)
{
    if (!s) return;
    ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)s->end);
    ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)s->disjoint);
    s->pending = 1;
}
