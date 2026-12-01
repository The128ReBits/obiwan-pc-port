/* Included after GSurf and the surface pool. All state belongs to the
 * render thread. A frame's three slots are polled only on ring reuse. */
enum { STAGE_PROBE_DEPTH = 8, STAGE_PROBE_SIDE = 8, STAGE_PROBE_PATCHES = 3 };
enum { STAGE_BEFORE_SYNC, STAGE_AFTER_RESOLVE, STAGE_BACKBUFFER, STAGE_COUNT };
typedef enum {
    STAGE_NO_SAMPLE, STAGE_OK, STAGE_BLACK, STAGE_BLUE, STAGE_UNIFORM
} StageProbeClass;

typedef struct {
    double luma, deviation, r, g, b, hud_left, hud_right;
    StageProbeClass classification;
} StageProbeSample;

typedef struct {
    ID3D11Texture2D *staging;
    DXGI_FORMAT format;
    float paper_white;
    int pending, submitted;
} StageProbeReadback;

typedef struct {
    StageProbeReadback readback[STAGE_COUNT];
    unsigned flip, frame, rgb_frame, draws, clears;
    uint32_t base, pitch, present_pitch;
    uint64_t allocation_id;
    LARGE_INTEGER qpc;
    int presented;
} StageProbeFrame;

typedef struct {
    uint64_t allocation_id;
    unsigned rgb_epoch, zeta_epoch, draws, clears;
} StageProbeCoverage;

static StageProbeFrame g_stage_probe_ring[STAGE_PROBE_DEPTH];
static StageProbeCoverage g_stage_probe_coverage[GSURF_MAX];
static unsigned g_stage_probe_next, g_stage_probe_flip_epoch;
static unsigned g_stage_probe_evictions;
static uint64_t g_stage_probe_holes, g_stage_probe_busy;
static StageProbeClass g_stage_probe_last[STAGE_COUNT];
static ID3D11Texture2D *g_stage_probe_resolved;
static UINT g_stage_probe_w, g_stage_probe_h;

static int stage_probe_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *opt = getenv("RECOMP_STAGE_PROBE");
        enabled = opt && opt[0] == '1' && opt[1] == '\0';
    }
    return enabled;
}

static unsigned stage_probe_epoch(void)
{
    return g_stage_probe_flip_epoch ? g_stage_probe_flip_epoch : g_rgb_epoch;
}

static StageProbeCoverage *stage_probe_coverage(const GSurf *s)
{
    StageProbeCoverage *coverage = &g_stage_probe_coverage[s - g_surf];
    if (coverage->allocation_id != s->allocation_id)
        *coverage = (StageProbeCoverage){ .allocation_id = s->allocation_id };
    return coverage;
}

static void stage_probe_count(const GSurf *s, int draw)
{
    if (!s || !s->tex) return; /* depth-only binds have a temporary colour view */
    StageProbeCoverage *coverage = stage_probe_coverage(s);
    unsigned epoch = stage_probe_epoch();
    if (coverage->rgb_epoch != epoch) {
        coverage->rgb_epoch = epoch;
        coverage->draws = coverage->clears = 0;
    }
    coverage->draws += draw != 0;
    coverage->clears += draw == 0;
}

static void stage_probe_zeta(const GSurf *s)
{
    stage_probe_coverage(s)->zeta_epoch = stage_probe_epoch();
}

static void stage_probe_evict(const GSurf *s)
{
    if (g_stage_probe_evictions >= 200 || !s->tex) return;
    unsigned epoch = stage_probe_epoch();
    if (s->rgb_frame != g_rgb_epoch && s->rgb_frame != epoch &&
        (!s->is_depth || stage_probe_coverage(s)->zeta_epoch != epoch))
        return;

    unsigned live = 0;
    for (unsigned i = 0; i < GSURF_MAX; ++i) live += g_surf[i].tex != NULL;
    ++g_stage_probe_evictions;
    fprintf(stderr,
        "  [GSURFEVICT] pid=%lu epoch=%u base=%08X size=%ux%u is_depth=%u age=%llu live=%u allocation_id=%llu rgb_frame=%u\n",
        (unsigned long)GetCurrentProcessId(), epoch, s->base, s->w, s->h, s->is_depth,
        (unsigned long long)(g_clock - s->used), live,
        (unsigned long long)s->allocation_id, s->rgb_frame);
}

static double stage_probe_half(uint16_t bits)
{
    unsigned exponent = (bits >> 10) & 31u, mantissa = bits & 1023u;
    if (bits & 0x8000u) return 0; /* classify the visible, non-negative channels */
    if (exponent == 31u) return mantissa ? 0 : 65504;
    return exponent ? ldexp(1.0 + mantissa / 1024.0, (int)exponent - 15)
                    : ldexp((double)mantissa, -24);
}

static double stage_probe_srgb(uint8_t value)
{
    static double linear[256];
    static int initialized;
    if (!initialized) {
        for (unsigned i = 0; i < 256; ++i) {
            double code = i / 255.0;
            linear[i] = code <= 0.04045 ? code / 12.92 : pow((code + 0.055) / 1.055, 2.4);
        }
        initialized = 1;
    }
    return linear[value];
}

static StageProbeSample stage_probe_measure(const StageProbeReadback *rb,
                                            const D3D11_MAPPED_SUBRESOURCE *map)
{
    StageProbeSample sample = {0};
    double square_sum = 0;
    const unsigned pixels = STAGE_PROBE_SIDE * STAGE_PROBE_SIDE;
    int hdr = rb->format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    for (unsigned y = 0; y < STAGE_PROBE_SIDE; ++y) {
        const uint8_t *row = (const uint8_t *)map->pData + (size_t)y * map->RowPitch;
        for (unsigned region = 0; region < STAGE_PROBE_PATCHES; ++region) {
            for (unsigned x = 0; x < STAGE_PROBE_SIDE; ++x) {
                unsigned i = (region * STAGE_PROBE_SIDE + x) * 4;
                double r, g, b;
                if (hdr) {
                    const uint16_t *rgba = (const uint16_t *)row + i;
                    r = stage_probe_half(rgba[0]) / rb->paper_white;
                    g = stage_probe_half(rgba[1]) / rb->paper_white;
                    b = stage_probe_half(rgba[2]) / rb->paper_white;
                } else {
                    r = stage_probe_srgb(row[i + 2]);
                    g = stage_probe_srgb(row[i + 1]);
                    b = stage_probe_srgb(row[i]);
                }
                double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
                if (region == 1) sample.hud_left += luma;
                else if (region == 2) sample.hud_right += luma;
                else {
                    sample.r += r;
                    sample.g += g;
                    sample.b += b;
                    sample.luma += luma;
                    square_sum += r * r + g * g + b * b;
                }
            }
        }
    }
    sample.r /= pixels;
    sample.g /= pixels;
    sample.b /= pixels;
    sample.luma /= pixels;
    sample.hud_left /= pixels;
    sample.hud_right /= pixels;
    double variance = square_sum / pixels - sample.r * sample.r -
                      sample.g * sample.g - sample.b * sample.b;
    sample.deviation = sqrt(fmax(0, variance / 3.0));
    if (fmax(sample.r, fmax(sample.g, sample.b)) < 0.004 && sample.deviation < 0.015)
        sample.classification = STAGE_BLACK;
    else if (sample.deviation >= 0.015)
        sample.classification = STAGE_OK;
    else if (sample.b >= 0.015 && sample.b > 1.5 * fmax(sample.r, sample.g))
        sample.classification = STAGE_BLUE;
    else
        sample.classification = STAGE_UNIFORM;
    return sample;
}

static void stage_probe_collect(StageProbeFrame *frame, StageProbeSample samples[STAGE_COUNT])
{
    for (unsigned i = 0; i < STAGE_COUNT; ++i) {
        StageProbeReadback *rb = &frame->readback[i];
        samples[i] = (StageProbeSample){0};
        if (rb->pending) {
            D3D11_MAPPED_SUBRESOURCE map;
            HRESULT hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)rb->staging, 0,
                D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING) {
                /* Leave the destination alone until a later turn of the ring.
                 * The missed frame will still be reported as a hole. */
                ++g_stage_probe_busy;
            } else {
                rb->pending = 0;
                if (SUCCEEDED(hr)) {
                    if (frame->presented && rb->submitted)
                        samples[i] = stage_probe_measure(rb, &map);
                    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)rb->staging, 0);
                }
            }
        }
        if (frame->presented && samples[i].classification == STAGE_NO_SAMPLE)
            ++g_stage_probe_holes;
        rb->submitted = 0;
    }
}

static void stage_probe_report(StageProbeFrame *frame)
{
    static const char *const classes[] = { "-", "ok", "negro", "azul", "uniforme" };
    StageProbeSample samples[STAGE_COUNT];
    int changed = 0;
    stage_probe_collect(frame, samples);
    if (!frame->presented) return;
    for (unsigned i = 0; i < STAGE_COUNT; ++i) {
        StageProbeClass classification = samples[i].classification;
        if (classification && classification != g_stage_probe_last[i]) {
            g_stage_probe_last[i] = classification;
            changed = 1;
        }
    }
    if (!changed && frame->frame % 60 != 0) return;

    char stages[STAGE_COUNT][160];
    for (unsigned i = 0; i < STAGE_COUNT; ++i) {
        const StageProbeSample *s = &samples[i];
        if (!s->classification) strcpy(stages[i], "hueco");
        else snprintf(stages[i], sizeof stages[i],
            "fmt=%s,clase=%s,l=%.4f,sd=%.4f,rgb=%.4f/%.4f/%.4f,hud_l=%.4f,hud_r=%.4f",
            frame->readback[i].format == DXGI_FORMAT_R16G16B16A16_FLOAT ? "scrgb" : "bgra8",
            classes[s->classification], s->luma, s->deviation, s->r, s->g, s->b,
            s->hud_left, s->hud_right);
    }
    fprintf(stderr,
        "  [STAGEPROBE] pid=%lu qpc=%lld flip=%u frame=%u base=%08X pitch=%u present_pitch=%u allocation_id=%llu rgb_frame=%u "
        "draws=%u clears=%u huecos=%llu ocupadas=%llu antes={%s} resolve={%s} dxgi={%s}\n",
        (unsigned long)GetCurrentProcessId(), (long long)frame->qpc.QuadPart,
        frame->flip, frame->frame, frame->base, frame->pitch, frame->present_pitch,
        (unsigned long long)frame->allocation_id, frame->rgb_frame,
        frame->draws, frame->clears, (unsigned long long)g_stage_probe_holes,
        (unsigned long long)g_stage_probe_busy, stages[0], stages[1], stages[2]);
}

static StageProbeFrame *stage_probe_begin(const GSurf *s, uint32_t pitch, unsigned flip, unsigned frame)
{
    StageProbeFrame *slot = &g_stage_probe_ring[g_stage_probe_next];
    g_stage_probe_next = (g_stage_probe_next + 1) % STAGE_PROBE_DEPTH;
    stage_probe_report(slot);
    slot->presented = 0;
    slot->flip = flip;
    slot->frame = frame;
    slot->base = s->base;
    slot->pitch = s->rgb_pitch ? s->rgb_pitch : s->pitch;
    slot->present_pitch = pitch;
    slot->allocation_id = s->allocation_id;
    slot->rgb_frame = s->rgb_frame;
    const StageProbeCoverage *coverage = stage_probe_coverage(s);
    slot->draws = slot->clears = 0;
    if (coverage->rgb_epoch == stage_probe_epoch()) {
        slot->draws = coverage->draws;
        slot->clears = coverage->clears;
    }
    return slot;
}

/* Clamp the patches to the source texture. At the DXGI stage use the
 * picture viewport so letterbox bars do not replace the two HUD samples. */
static UINT stage_probe_coordinate(float point, UINT limit)
{
    return (UINT)fmaxf(0, fminf(point - STAGE_PROBE_SIDE * 0.5f,
                               (float)(limit - STAGE_PROBE_SIDE)));
}

static void stage_probe_copy(StageProbeFrame *frame, unsigned stage, ID3D11Texture2D *src,
                             float x, float y, float w, float h, float paper_white)
{
    StageProbeReadback *rb = &frame->readback[stage];
    if (!src || rb->pending) return;
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(src, &desc);
    if (desc.SampleDesc.Count != 1 || desc.Width < STAGE_PROBE_SIDE || desc.Height < STAGE_PROBE_SIDE ||
        (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM && desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT))
        return;
    if (rb->staging && rb->format != desc.Format) {
        ID3D11Texture2D_Release(rb->staging);
        rb->staging = NULL;
    }
    if (!rb->staging) {
        D3D11_TEXTURE2D_DESC staging = {
            .Width = STAGE_PROBE_SIDE * STAGE_PROBE_PATCHES,
            .Height = STAGE_PROBE_SIDE, .MipLevels = 1, .ArraySize = 1,
            .Format = desc.Format, .SampleDesc = {1, 0},
            .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
        };
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &staging, NULL, &rb->staging)))
            return;
        rb->format = desc.Format;
    }
    static const float points[][2] = {{0.5f, 0.5f}, {0.125f, 0.875f}, {0.875f, 0.875f}};
    for (unsigned i = 0; i < STAGE_PROBE_PATCHES; ++i) {
        UINT left = stage_probe_coordinate(x + w * points[i][0], desc.Width);
        UINT top = stage_probe_coordinate(y + h * points[i][1], desc.Height);
        D3D11_BOX box = {left, top, 0, left + STAGE_PROBE_SIDE, top + STAGE_PROBE_SIDE, 1};
        ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)rb->staging,
            0, i * STAGE_PROBE_SIDE, 0, 0, (ID3D11Resource *)src, 0, &box);
    }
    rb->paper_white = paper_white > 0 ? paper_white : 1;
    rb->pending = rb->submitted = 1;
}

static void stage_probe_surface(StageProbeFrame *frame, unsigned stage, const GSurf *s)
{
    ID3D11Texture2D *source = s->tex;
    if (!source || frame->readback[stage].pending) return;
    if (stage == STAGE_BEFORE_SYNC && s->mtex && s->ms_new) {
        /* Observe the current samples before a guest upload could discard
         * them. A private resolve leaves ms_new and the plain view intact. */
        if (!g_stage_probe_resolved || g_stage_probe_w != s->pw || g_stage_probe_h != s->ph) {
            D3D11_TEXTURE2D_DESC desc;
            ID3D11Texture2D_GetDesc(source, &desc);
            desc.BindFlags = desc.MiscFlags = 0;
            if (g_stage_probe_resolved) ID3D11Texture2D_Release(g_stage_probe_resolved);
            g_stage_probe_resolved = NULL;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &desc, NULL, &g_stage_probe_resolved)))
                return;
            g_stage_probe_w = s->pw;
            g_stage_probe_h = s->ph;
        }
        source = g_stage_probe_resolved;
        ID3D11DeviceContext_ResolveSubresource(g_ctx, (ID3D11Resource *)source, 0,
            (ID3D11Resource *)s->mtex, 0, DXGI_FORMAT_B8G8R8A8_UNORM);
    }
    float w = s->w > 640 ? s->pw * (640.0f / s->w) : (float)s->pw;
    float h = s->h > 480 ? s->ph * (480.0f / s->h) : (float)s->ph;
    stage_probe_copy(frame, stage, source, 0, 0, w, h, 1);
}

static void stage_probe_backbuffer(StageProbeFrame *frame, IDXGISwapChain *chain,
                                  const D3D11_VIEWPORT *viewport, float paper_white)
{
    ID3D11Texture2D *buffer = NULL;
    if (!frame->readback[STAGE_BACKBUFFER].pending &&
        SUCCEEDED(IDXGISwapChain_GetBuffer(chain, 0, &IID_ID3D11Texture2D, (void **)&buffer))) {
        stage_probe_copy(frame, STAGE_BACKBUFFER, buffer, viewport->TopLeftX, viewport->TopLeftY,
            viewport->Width, viewport->Height, paper_white);
        ID3D11Texture2D_Release(buffer);
    }
    QueryPerformanceCounter(&frame->qpc);
}

static void stage_probe_release(void)
{
    for (unsigned i = 0; i < STAGE_PROBE_DEPTH; ++i) {
        StageProbeFrame *frame = &g_stage_probe_ring[i];
        for (unsigned j = 0; j < STAGE_COUNT; ++j) {
            if (frame->readback[j].staging) ID3D11Texture2D_Release(frame->readback[j].staging);
        }
        memset(frame, 0, sizeof *frame);
    }
    if (g_stage_probe_resolved) ID3D11Texture2D_Release(g_stage_probe_resolved);
    g_stage_probe_resolved = NULL;
}
