enum ProbePicture { PROBE_BLACK, PROBE_BLUE, PROBE_GREEN, PROBE_WORLD, PROBE_RAM_BLUE };

static GSurf *probe_picture(enum ProbePicture picture, unsigned samples)
{
    color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
    uint32_t color = picture == PROBE_BLUE ? BLUE : picture == PROBE_GREEN ? GREEN : BLACK;
    GSurf *view = clear_rgb(color);
    unsigned draws = 0;
    CHECK(samples == 1 ? !view->mtex : view->ms_samples == 4 && view->ms_new);
    if (picture == PROBE_WORLD || picture == PROBE_RAM_BLUE) {
        const D3D11_RECT world = {0, 0, WIDTH / 2, HEIGHT};
        const D3D11_RECT hud_left = {64, 404, 96, 436};
        const D3D11_RECT hud_right = {544, 404, 576, 436};
        draw_geometry(view, GREEN, &world);
        draw_geometry(view, RED, &hud_left);
        draw_geometry(view, WHITE, &hud_right);
        draws = 3;
    }
    if (picture == PROBE_RAM_BLUE) {
        uint32_t *ram = (uint32_t *)(guest + SCREEN);
        for (unsigned i = 0; i < WIDTH * HEIGHT; ++i) ram[i] = 0xFF000000u | BLUE;
        ++g_pb_runs; /* The replacement happens during present's guest sync. */
    }
    unsigned index = g_stage_probe_next;
    unsigned flip = g_nv2a_flips + 1;
    unsigned frame = g_present_n, epoch = g_rgb_epoch;
    expect_flip(SCREEN, 0, 0, 0);
    const StageProbeFrame *record = &g_stage_probe_ring[index];
    CHECK(record->presented && record->frame == frame && record->flip == flip && record->qpc.QuadPart);
    CHECK(record->base == view->base && record->pitch == PITCH && record->present_pitch == PITCH);
    CHECK(record->allocation_id == view->allocation_id && record->rgb_frame == epoch);
    CHECK(record->draws == draws && record->clears == 1);
    CHECK(!view->ms_new);
    return view;
}

static void test_probe_evictions(void)
{
    reset_surfaces();
    g_msaa = 1;
    color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
    clear_rgb(GREEN);
    GSurf *zeta = gsurf_get(dma_resolve(0x800000), 256, 256, 1, 1);
    CHECK(zeta && stage_probe_coverage(zeta)->zeta_epoch == g_rgb_epoch);
    unsigned evictions = g_stage_probe_evictions;
    for (unsigned i = 0; i < GSURF_MAX; ++i)
        CHECK(gsurf_get(dma_resolve(0x1000000 + i * 0x1000), 32, 32, 0, 1));
    CHECK(g_stage_probe_evictions - evictions == 2);
    printf("PASS sonda eviction: RGB actual + zeta actual, 2 eventos\n");
}

static void test_stage_probe(unsigned samples)
{
    static const enum ProbePicture pictures[] = {
        PROBE_BLACK, PROBE_BLUE, PROBE_GREEN, PROBE_WORLD,
        PROBE_RAM_BLUE, PROBE_BLACK, PROBE_BLACK, PROBE_BLACK,
    };
    static const StageProbeClass expected[] = {
        STAGE_BLACK, STAGE_BLUE, STAGE_UNIFORM, STAGE_OK,
        STAGE_BLUE, STAGE_BLACK, STAGE_BLACK, STAGE_BLACK,
    };
    CHECK(stage_probe_enabled());
    CHECK(ARRAYSIZE(pictures) == STAGE_PROBE_DEPTH);
    g_msaa = samples;
    GSurf *view = NULL;
    for (unsigned i = 0; i < STAGE_PROBE_DEPTH; ++i) {
        view = probe_picture(pictures[i], samples);
        CHECK(!test_probe_maps);
    }
    CHECK(!!g_stage_probe_resolved == (samples == 4));
    /* Fixture-only GPU completion, on a separate staging texture. The real
     * probe never uses this blocking helper, including for the forced miss. */
    (void)texture_pixel(view->tex, 0, 0);

    StageProbeFrame world = g_stage_probe_ring[3];
    StageProbeSample measured[STAGE_COUNT];
    stage_probe_collect(&world, measured);
    for (unsigned stage = 0; stage < STAGE_COUNT; ++stage) {
        const StageProbeSample *s = &measured[stage];
        /* The HDR presenter raises full-scale highlights to the configured
         * peak. The probe reports that value in units of paper white. */
        double peak = stage == STAGE_BACKBUFFER && use_float_buffer ? g_post[22] : 1.0;
        CHECK(s->classification == STAGE_OK && s->deviation > 0.25);
        CHECK(fabs(s->g - 0.5 * peak) < 0.01 && s->r == 0 && s->b == 0);
        CHECK(fabs(s->hud_left - 0.2126 * peak) < 0.01);
        CHECK(fabs(s->hud_right - peak) < 0.02);
        CHECK(world.readback[stage].format == (stage == STAGE_BACKBUFFER && use_float_buffer
            ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM));
    }
    CHECK(test_probe_maps == STAGE_COUNT);
    CHECK(!g_stage_probe_busy && !g_stage_probe_holes);

    for (unsigned i = 0; i < STAGE_PROBE_DEPTH; ++i) {
        StageProbeReadback *rb = &g_stage_probe_ring[i].readback[STAGE_BEFORE_SYNC];
        ID3D11Texture2D *staging = rb->staging;
        if (i == 5) test_busy_resource = (ID3D11Resource *)staging;
        unsigned before = test_probe_maps;
        view = probe_picture(PROBE_BLACK, samples);
        CHECK(test_probe_maps - before == STAGE_COUNT);
        CHECK(g_stage_probe_last[STAGE_AFTER_RESOLVE] == expected[i]);
        CHECK(g_stage_probe_last[STAGE_BACKBUFFER] == expected[i]);
        if (i == 5) {
            CHECK(test_busy_resource == NULL && g_stage_probe_busy == 1);
            CHECK(g_stage_probe_holes == 1);
            CHECK(rb->staging == staging && rb->pending && !rb->submitted);
            CHECK(g_stage_probe_last[STAGE_BEFORE_SYNC] == STAGE_OK);
        } else {
            CHECK(g_stage_probe_last[STAGE_BEFORE_SYNC] == (i == 4 ? STAGE_OK : expected[i]));
        }
    }

    (void)texture_pixel(view->tex, 0, 0);
    for (unsigned i = 0; i <= 5; ++i) probe_picture(PROBE_BLACK, samples);
    CHECK(g_stage_probe_ring[5].readback[STAGE_BEFORE_SYNC].submitted);
    CHECK(g_stage_probe_busy == 1 && g_stage_probe_holes == 2 && !test_probe_flushes);
    printf("PASS sonda %s %ux: negro, azul, uniforme, mundo/HUD; RAM cambia ok a azul; "
        "%u Map(DO_NOT_WAIT), 1 ocupada inyectada, 2 huecos, 0 Flush\n",
        use_float_buffer ? "scRGB FP16" : "SDR BGRA8", samples, test_probe_maps);
    test_probe_evictions();
    stage_probe_release();
}
