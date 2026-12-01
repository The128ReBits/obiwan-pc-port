static void test_clear_vs_draw(void)
{
    color_state(WORLD, WIDTH, HEIGHT, PITCH, 1);
    GSurf *world = clear_rgb(BLACK);
    draw_geometry(world, GREEN, NULL);
    color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
    GSurf *clear = clear_rgb(BLUE);
    CHECK(gsurf_scanout_view(dma_resolve(SCREEN)) == clear);
    CHECK(g_present_draw_surface == world);
    expect_flip(SCREEN, test_scanout ? BLUE : GREEN, 0, 0);

    color_state(WORLD, WIDTH, HEIGHT, PITCH, 1);
    CHECK(gsurf_get(dma_resolve(WORLD), WIDTH, HEIGHT, 0, 1) == world);
    draw_geometry(world, GREEN, NULL);
    color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
    CHECK(clear_rgb(BLACK) == clear);
    expect_flip(SCREEN, test_scanout ? BLACK : GREEN, 0, 0);
    printf("PASS a: base scanout clear-only -> %06X/%06X (scanout=%d); last RGB geometry -> %06X\n",
        test_scanout ? BLUE : GREEN, test_scanout ? BLACK : GREEN, test_scanout, GREEN);
}

static void test_aliases(void)
{
    color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
    GSurf *normal = clear_rgb(BLACK);
    draw_geometry(normal, GREEN, NULL);

    const unsigned large_w = 672, large_h = 496, large_pitch = large_w * 4;
    color_state(SCREEN, large_w, large_h, large_pitch, 2);
    GSurf *large = clear_rgb(BLUE);
    CHECK(normal->base == large->base && normal->allocation_id < large->allocation_id);
    CHECK(normal->rgb_pitch == PITCH && large->rgb_pitch == large_pitch);
    CHECK(normal->w < large->w && normal->h < large->h);
    CHECK(normal->rgb_write < large->rgb_write && normal->rgb_frame == large->rgb_frame);
    CHECK(gsurf_scanout_view(normal->base) == large);
    expect_flip(SCREEN, BLUE, 0, 0);

    /* Allocation order is independent of the order of writes. */
    color_state(SCREEN, large_w, large_h, large_pitch, 2);
    CHECK(clear_rgb(RED) == large);
    color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
    CHECK(clear_rgb(GREEN) == normal);
    CHECK(normal->rgb_write > large->rgb_write && normal->allocation_id < large->allocation_id);
    CHECK(gsurf_scanout_view(normal->base) == normal);
    expect_flip(SCREEN, GREEN, 0, 0);

    /* A higher write number from the previous epoch cannot win. */
    CHECK(clear_rgb(GREEN) == normal);
    color_state(SCREEN, large_w, large_h, large_pitch, 2);
    CHECK(clear_rgb(RED) == large);
    normal->rgb_frame = g_rgb_epoch + 1;
    nv2a_gpu_tt_present(); /* no scanout, advance without changing either write number */
    CHECK(normal->rgb_frame == g_rgb_epoch && large->rgb_frame + 1 == g_rgb_epoch);
    CHECK(large->rgb_write > normal->rgb_write);
    CHECK(gsurf_scanout_view(normal->base) == normal);
    expect_flip(SCREEN, GREEN, 0, 0);
    printf("PASS b: pitch %u/%u, %ux%u/%ux%u, allocation %llu/%llu; center=%06X,%06X,%06X\n",
        PITCH, large_pitch, normal->w, normal->h, large->w, large->h,
        (unsigned long long)normal->allocation_id, (unsigned long long)large->allocation_id,
        BLUE, GREEN, GREEN);
}

static void copy_frame(void)
{
    CHECK(gpu_blit(dma_resolve(WORLD), dma_resolve(COPY), 0, 0, 0, 0,
        WIDTH, HEIGHT, PITCH, PITCH, 4));
}

static void test_order(void)
{
    static const char *const orders[] = {
        "clear draw blit resolve present",
        "clear blit draw resolve present",
        "clear draw blit clear resolve present",
        "clear draw resolve draw(dst) blit present",
        "clear draw blit draw(dst) present",
    };
    static const uint32_t expected[] = {GREEN, BLUE, RED, GREEN, RED};
    for (unsigned samples = 1; samples <= 4; samples *= 4) {
        g_msaa = samples;
        for (unsigned variant = 0; variant < ARRAYSIZE(orders); ++variant) {
            reset_surfaces();
            color_state(COPY, WIDTH, HEIGHT, PITCH, 1);
            GSurf *dst = clear_rgb(BLACK);
            color_state(WORLD, WIDTH, HEIGHT, PITCH, 1);
            GSurf *src = clear_rgb(BLUE);
            CHECK(samples == 1 ? !src->mtex && !dst->mtex
                : src->ms_samples == 4 && dst->ms_samples == 4);

            if (variant == 1) copy_frame();
            draw_geometry(src, GREEN, NULL);
            if (samples == 4) CHECK(src->ms_new);
            if (variant == 3) {
                gsurf_resolve(src);
                CHECK(!src->ms_new);
                draw_geometry(dst, RED, NULL);
            }
            if (variant != 1) copy_frame();
            if (variant == 2) {
                color_state(COPY, WIDTH, HEIGHT, PITCH, 1);
                CHECK(clear_rgb(RED) == dst);
            }
            if (variant == 4) draw_geometry(dst, RED, NULL);
            if (variant < 3) gsurf_resolve(variant == 1 ? src : dst);
            CHECK(gsurf_scanout_view(dma_resolve(COPY)) == dst);
            expect_flip(COPY, expected[variant], 0, 0);
            CHECK(!dst->ms_new);
            printf("PASS c: %ux %s -> %06X\n", samples, orders[variant], expected[variant]);
        }
    }
}

static void test_pressure(void)
{
    static const unsigned caster_counts[] = {1, 4, 16};
    const uint32_t world_base = dma_resolve(SCREEN);
    const uint32_t upload_marker = 0xFF00FFFFu;
    /* The guest has a black centre plus a cyan sentinel. If recreation only
     * initializes a black D3D texture, the sentinel will also be lost. */
    for (unsigned y = 56; y < 72; ++y)
        for (unsigned x = 56; x < 72; ++x)
            memcpy(guest + SCREEN + y * PITCH + x * 4, &upload_marker, 4);

    g_rsx = g_rsy = 2.0f;
    for (unsigned c = 0; c < ARRAYSIZE(caster_counts); ++c) {
        unsigned casters = caster_counts[c];
        reset_surfaces();
        color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
        GSurf *world = clear_rgb(BLACK);
        draw_geometry(world, GREEN, NULL);
        uint64_t world_id = world->allocation_id;
        CHECK(world->pw == 1280 && world->ph == 960 && world->rgb_frame == g_rgb_epoch);
        CHECK(texture_pixel(world->tex, 640, 480) == GREEN);
        CHECK(texture_pixel(world->tex, 128, 128) == GREEN);

        /* Repeated use of the same caster maps does not add resident views. */
        for (unsigned draw = 0; draw < casters * 3; ++draw) {
            uint32_t shadow = dma_resolve(0x800000 + (draw % casters) * 0x40000);
            GSurf *zeta = gsurf_get(shadow, 256, 256, 1, 1);
            CHECK(zeta && zeta->is_depth && zeta->pw == 256 && zeta->ph == 256);
            gsurf_mark_written(zeta);
        }
        CHECK(world->allocation_id == world_id);
        unsigned effects = 0;
        while (world->allocation_id == world_id && effects < GSURF_MAX) {
            uint32_t effect = dma_resolve(0x1000000 + effects * 0x10000);
            ++effects;
            if (casters + effects == GSURF_MAX) {
                unsigned live = 0;
                for (unsigned slot = 0; slot < GSURF_MAX; ++slot) live += g_surf[slot].tex != NULL;
                CHECK(live == GSURF_MAX && world->rgb_frame == g_rgb_epoch);
            }
            CHECK(gsurf_get(effect, 128, 128, 0, 1));
        }
        CHECK(casters + effects == GSURF_MAX);
        CHECK(!gsurf_find(world_base, 0));
        CHECK(g_present_draw_surface == world && g_present_draw_allocation == world_id);
        GSurf *restored = gsurf_get(world_base, WIDTH, HEIGHT, 0, 1);
        CHECK(restored && restored->allocation_id != world_id && restored->rgb_frame == 0);
        CHECK(texture_pixel(restored->tex, 640, 480) == BLACK);
        CHECK(texture_pixel(restored->tex, 128, 128) == (upload_marker & 0xFFFFFFu));

        s_gpu.drawn_offset = SCREEN;
        expect_flip(SCREEN, BLACK, 0, 0);
        printf("PASS d: %u casters, %u effect targets -> %u distinct incl. screen (%u live), "
            "current epoch evicted, center %06X -> %06X, guest marker=%06X\n",
            casters, effects, 1 + casters + effects, GSURF_MAX, GREEN, BLACK,
            upload_marker & 0xFFFFFFu);
    }
}

/* (Claude) The same pressure with RECOMP_GSURF_KEEP_EPOCH=1 (set by
 * probar_presion.cmd for this case): the world drawn this frame survives
 * 1 + casters + effects > GSURF_MAX, the extra targets are still made, and
 * the next epoch falls back to plain LRU. */
static void test_pressure_keep_epoch(void)
{
    static const unsigned caster_counts[] = {1, 4, 16};
    const char *e = getenv("RECOMP_GSURF_KEEP_EPOCH");
    CHECK(e && e[0] == '1');
    g_rsx = g_rsy = 2.0f;
    for (unsigned c = 0; c < ARRAYSIZE(caster_counts); ++c) {
        unsigned casters = caster_counts[c], effects;
        reset_surfaces();
        color_state(SCREEN, WIDTH, HEIGHT, PITCH, 1);
        GSurf *world = clear_rgb(BLACK);
        draw_geometry(world, GREEN, NULL);
        uint64_t world_id = world->allocation_id;
        CHECK(world->rgb_frame == g_rgb_epoch);
        for (unsigned draw = 0; draw < casters * 3; ++draw) {
            GSurf *zeta = gsurf_get(dma_resolve(0x800000 + (draw % casters) * 0x40000), 256, 256, 1, 1);
            CHECK(zeta && zeta->is_depth);
            gsurf_mark_written(zeta);
        }
        for (effects = 0; effects < GSURF_MAX + 8; ++effects)
            CHECK(gsurf_get(dma_resolve(0x1000000 + effects * 0x10000), 128, 128, 0, 1));
        CHECK(world->allocation_id == world_id && world->tex);
        CHECK(gsurf_find(dma_resolve(SCREEN), 0) == world);
        CHECK(texture_pixel(world->tex, 640, 480) == GREEN);
        CHECK(texture_pixel(world->tex, 128, 128) == GREEN);
        /* Next frame: the world is no longer current, plain LRU may take it. */
        ++g_rgb_epoch;
        for (unsigned more = 0; more < GSURF_MAX; ++more)
            CHECK(gsurf_get(dma_resolve(0x2000000 + more * 0x10000), 128, 128, 0, 1));
        CHECK(world->allocation_id != world_id || !world->tex || world->base != dma_resolve(SCREEN));
        printf("PASS d-epoch: %u casters, %u effect targets -> %u distinct, world kept (center %06X), "
               "LRU again next epoch\n", casters, effects, 1 + casters + effects, GREEN);
    }
}
