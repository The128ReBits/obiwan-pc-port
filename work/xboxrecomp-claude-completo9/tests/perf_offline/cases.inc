/* Coverage cases for the Direct3D 11 renderer, run offline: no game binary,
 * no title, no pad. Included by perf.c after its synthetic frame; uses its
 * pushbuffer writer (m1/mn/mni/kick), its walk and its Direct3D wrappers.
 *
 *   perf.exe <warp|hardware> --cases [prefix]   every case (or those whose name starts with prefix)
 *   perf.exe <warp|hardware> --lose-device      device removed at a Present: software renderer after it
 *   perf.exe <warp|hardware> --fail-sweep [create|map|alloc]
 *        every Create*, Map and renderer malloc/calloc/realloc of a fixed
 *        scenario failed in turn (alone, and with every later one), each in
 *        a child process (--scenario); the child must not crash or hang and
 *        must draw right once the failures stop.
 *
 * A case is a small frame: the synthetic frame's setup (640x480 A8R8G8B8 +
 * Z24S8 surface, clear, depth test, texture x diffuse combiner, programs),
 * its own draws, then Obi-Wan's flip. It is walked twice. The image read back
 * before Present must pass the case's probes (the colour at a pixel), be the
 * same both times (unless the case changes guest memory in between), and for
 * a case in a group be bit-identical to the group's first case: the same
 * picture drawn another way (16/32-bit indices, arrays, inline vertices,
 * every primitive type, separate arrays, packets split across kicks, ...).
 * The out-of-range cases draw with bad addresses, sizes, formats, primitives
 * and BEGIN/END order; they must not crash, and the reference quad drawn
 * after them must show. Guest memory is 64 MB committed followed by 64 MB
 * reserved and inaccessible, so a read past the end faults.
 */

enum { CASE_VB = 0x02000000, CASE_VB2 = 0x02100000, CASE_SLOT = 4 * 24, SCREEN2 = 0x00500000, VP_D = 60 };
enum { TEX_WHITE = 8, TEX_RED = 9, TEX_GREEN = 10, TEX_BLUE = 11, TEX_SPARE = 12 };
#define RGB_CLEAR  0x203040u
#define RGB_YELLOW 0xFFFF00u
#define RGB_RED    0xFF0000u
#define RGB_GREEN  0x00FF00u
#define RGB_BLUE   0x0000FFu
#define RGB_WHITE  0xFFFFFFu

struct cv { float x, y, z; uint32_t color; float u, v; };   /* the world layout: 6 words */

static uint32_t s_words[1u << 17], s_idx[1u << 17];

static uint32_t slot_base(unsigned slot) { return CASE_VB + slot * CASE_SLOT; }

/* A rectangle in guest pixels (640x480) as 4 vertices in a slot: top-left,
 * top-right, bottom-right, bottom-left. */
static void put_rect(unsigned slot, float x0, float y0, float x1, float y1, float z, uint32_t argb)
{
    struct cv v[4] = {
        { (x0 - 320) / 320, (240 - y0) / 240, z, argb, 0, 0 },
        { (x1 - 320) / 320, (240 - y0) / 240, z, argb, 1, 0 },
        { (x1 - 320) / 320, (240 - y1) / 240, z, argb, 1, 1 },
        { (x0 - 320) / 320, (240 - y1) / 240, z, argb, 0, 1 },
    };
    CHECK(slot < 0x100000 / CASE_SLOT);
    memcpy(guest + slot_base(slot), v, sizeof v);
}

static void fill_solid(unsigned k, uint32_t argb)
{
    uint32_t *t = (uint32_t *)(guest + TEX_BASE + k * TEX_STEP);
    for (unsigned i = 0; i < 128 * 128; ++i) t[i] = argb;
}

/* DXT1 256x256, every block one colour (565) */
static void fill_dxt1(unsigned k, uint16_t c565)
{
    uint8_t *t = guest + TEX_BASE + k * TEX_STEP;
    for (unsigned b = 0; b < 64 * 64; ++b) {
        uint8_t *p = t + b * 8;
        p[0] = p[2] = (uint8_t)c565; p[1] = p[3] = (uint8_t)(c565 >> 8);
        p[4] = p[5] = p[6] = p[7] = 0;
    }
}

/* Guest data every case starts from: slot 0 is the reference quad (yellow,
 * pixels 160..480 x 120..360, z 0.5), textures 8-11 solid white, red, green,
 * blue, texture 12 white, texture 0 a red DXT1. */
static void case_data(void)
{
    put_rect(0, 160, 120, 480, 360, 0.5f, 0xFFFFFF00u);
    fill_solid(TEX_WHITE, 0xFFFFFFFFu);
    fill_solid(TEX_RED, 0xFFFF0000u);
    fill_solid(TEX_GREEN, 0xFF00FF00u);
    fill_solid(TEX_BLUE, 0xFF0000FFu);
    fill_solid(TEX_SPARE, 0xFFFFFFFFu);
    fill_dxt1(0, 0xF800);
}

/* ---- pushbuffer helpers ---- */

static void d_begin(uint32_t prim) { m1(0x17FC, prim); }
static void d_end(void) { m1(0x17FC, 0); }
/* As the XDK: index pairs (low first) through 0x1800, an odd last index
 * through 0x1808. bulk=0: one packet per pair (the walker's single path). */
static void d_idx16(const uint32_t *idx, unsigned n, int bulk)
{
    unsigned pairs = n / 2;
    CHECK(pairs <= ARRAYSIZE(s_words));
    for (unsigned i = 0; i < pairs; ++i) s_words[i] = (idx[2 * i] & 0xFFFFu) | (idx[2 * i + 1] << 16);
    if (bulk) { if (pairs) mni(0x1800, s_words, pairs); }
    else for (unsigned i = 0; i < pairs; ++i) m1(0x1800, s_words[i]);
    if (n & 1) m1(0x1808, idx[n - 1]);
}
static void d_idx32(const uint32_t *idx, unsigned n) { if (n) mni(0x1808, idx, n); }
static void d_arrays(uint32_t start, unsigned count)
{
    unsigned n = 0;
    while (count) {
        unsigned c = count > 256 ? 256 : count;
        s_words[n++] = start | ((c - 1) << 24);
        start += c;
        count -= c;
    }
    if (n) mni(0x1810, s_words, n);
}
static void d_inline(const struct cv *v, unsigned n)
{
    CHECK(n * 6 <= ARRAYSIZE(s_words));
    memcpy(s_words, v, (size_t)n * 24);
    if (n) mni(0x1818, s_words, n * 6);
}

static const uint32_t Q4[4] = { 0, 1, 2, 3 };
static void streams_at(uint32_t base)
{
    uint32_t off[16] = {0};
    off[0] = base; off[3] = base + 12; off[9] = base + 16;
    mn(0x1720, off, 16);
}
static void use_slot(unsigned slot) { streams_at(slot_base(slot)); }
static void quad16(unsigned slot) { use_slot(slot); d_begin(8); d_idx16(Q4, 4, 1); d_end(); }
static void set_xlate(float tx, float ty)
{
    set_matrix();
    pb[g_mtx_at[g_mtx_n - 1] + 3] = fbits(tx);
    pb[g_mtx_at[g_mtx_n - 1] + 7] = fbits(ty);
}
static void set_c190(uint32_t argb)
{
    uint32_t c[4] = { fbits((float)((argb >> 16) & 255) / 255.0f), fbits((float)((argb >> 8) & 255) / 255.0f),
                      fbits((float)(argb & 255) / 255.0f), fbits((float)(argb >> 24) / 255.0f) };
    m1(0x1EA4, 190);
    mn(0x0B80, c, 4);
}
static void tex_at(uint32_t offset, uint32_t format) { uint32_t v[2] = { offset, format }; mn(0x1B00, v, 2); }

static void load_vp_d(void)
{
    uint32_t d[8][4];
    vdp4(d[0], 96, 8); vdp4(d[1], 97, 4); vdp4(d[2], 98, 2); vdp4(d[3], 99, 1);
    vmov_c(d[4], 3, 190); vmov_v(d[5], 9, 9);
    vepilogue(d[6], d[7]);
    load_program(VP_D, (const uint32_t (*)[4])d, 8);
}

static void case_prologue(void)
{
    uint32_t c58[8] = { fbits(320.0f), fbits(-240.0f), fbits(16777215.0f), 0, fbits(320.0f), fbits(240.0f), 0, 0 };
    frame_setup();
    load_vp_d();
    m1(0x1EA4, 58);
    mn(0x0B80, c58, 8);
    set_c190(0xFFFFFFFFu);
    set_matrix();
    m1(0x1EA0, VP_A);
    set_texture(TEX_WHITE);
    use_slot(0);
}

static void case_flip(uint32_t screen)
{
    m1(0x1D8C, screen);
    m1(0x0100, 0x304);
    m1(0x0130, 0);
    kick();
}

/* The state every case's reference draw expects, whatever came before. */
static void case_restore(void)
{
    d_end();
    m1(0x0200, (uint32_t)WIDTH << 16);
    m1(0x0204, (uint32_t)HEIGHT << 16);
    m1(0x0208, 0x128);
    m1(0x020C, PITCH | (PITCH << 16));
    m1(0x0210, SCREEN);
    m1(0x0214, ZETA);
    m1(0x1D98, (uint32_t)(WIDTH - 1) << 16);
    m1(0x1D9C, (uint32_t)(HEIGHT - 1) << 16);
    set_formats(0);
    set_texture(TEX_WHITE);
    m1(0x1EA0, VP_A);
    m1(0x0AC0, 0x08040000u);
    m1(0x0304, 0);
    m1(0x030C, 0);
    set_matrix();
}
static void ref_after(void) { case_restore(); quad16(0); }

/* ---- the quad group: one yellow quad, drawn every way ---- */

static void q_ref(void) { quad16(0); }
static void q_idx32(void) { use_slot(0); d_begin(8); d_idx32(Q4, 4); d_end(); }
static void q_arrays(void) { use_slot(0); d_begin(8); d_arrays(0, 4); d_end(); }
static void q_inline(void)
{
    struct cv v[4];
    memcpy(v, guest + slot_base(0), sizeof v);
    d_begin(8); d_inline(v, 4); d_end();
}
static void q_tris(void) { static const uint32_t i[6] = { 0, 1, 2, 0, 2, 3 }; use_slot(0); d_begin(5); d_idx16(i, 6, 1); d_end(); }
static void q_tris32(void) { static const uint32_t i[6] = { 0, 1, 2, 0, 2, 3 }; use_slot(0); d_begin(5); d_idx32(i, 6); d_end(); }
static void q_tris_odd(void)
{
    /* 9 indices: 4 pairs through 0x1800 and the last one through 0x1808 */
    static const uint32_t i[9] = { 0, 1, 2, 0, 2, 3, 1, 1, 1 };
    use_slot(0); d_begin(5); d_idx16(i, 9, 1); d_end();
}
static void q_strip(void) { static const uint32_t i[4] = { 0, 1, 3, 2 }; use_slot(0); d_begin(6); d_idx16(i, 4, 1); d_end(); }
static void q_fan(void) { use_slot(0); d_begin(7); d_idx16(Q4, 4, 1); d_end(); }
static void q_polygon(void) { use_slot(0); d_begin(10); d_idx16(Q4, 4, 1); d_end(); }
static void q_quadstrip(void) { static const uint32_t i[4] = { 0, 1, 3, 2 }; use_slot(0); d_begin(9); d_idx16(i, 4, 1); d_end(); }
static void q_strip_arrays(void)
{
    /* the strip order written as vertices 4..7 of slot 1 */
    struct cv v[4], s[4];
    memcpy(v, guest + slot_base(0), sizeof v);
    s[0] = v[0]; s[1] = v[1]; s[2] = v[3]; s[3] = v[2];
    memcpy(guest + slot_base(1), s, sizeof s);
    use_slot(1); d_begin(6); d_arrays(0, 4); d_end();
}
static void q_separate(void)
{
    /* position, colour and uv in three separate arrays (strides 12, 4, 8) */
    struct cv v[4];
    float *pos = (float *)(guest + CASE_VB2), *uv = (float *)(guest + CASE_VB2 + 0x2000);
    uint32_t *col = (uint32_t *)(guest + CASE_VB2 + 0x1000);
    uint32_t off[16] = {0}, fmt[16];
    memcpy(v, guest + slot_base(0), sizeof v);
    for (int k = 0; k < 4; ++k) {
        pos[3 * k] = v[k].x; pos[3 * k + 1] = v[k].y; pos[3 * k + 2] = v[k].z;
        col[k] = v[k].color;
        uv[2 * k] = v[k].u; uv[2 * k + 1] = v[k].v;
    }
    off[0] = CASE_VB2; off[3] = CASE_VB2 + 0x1000; off[9] = CASE_VB2 + 0x2000;
    for (int i = 0; i < 16; ++i) fmt[i] = 0x02;
    fmt[0] = 0x0C32; fmt[3] = 0x0440; fmt[9] = 0x0822;
    mn(0x1720, off, 16);
    mn(0x1760, fmt, 16);
    d_begin(8); d_idx16(Q4, 4, 1); d_end();
    set_formats(0);
}
/* The quad's two triangles, ntri/2 times over (the same pixels each time) */
static unsigned rep_tris(unsigned ntri)
{
    static const uint32_t t[6] = { 0, 1, 2, 0, 2, 3 };
    CHECK(ntri * 3 <= ARRAYSIZE(s_idx));
    for (unsigned i = 0; i < ntri * 3; ++i) s_idx[i] = t[i % 6];
    return ntri * 3;
}
static void q_many16_bulk(void) { unsigned n = rep_tris(2000); use_slot(0); d_begin(5); d_idx16(s_idx, n, 1); d_end(); }
static void q_many16_single(void) { unsigned n = rep_tris(2000); use_slot(0); d_begin(5); d_idx16(s_idx, n, 0); d_end(); }
static void q_many32(void) { unsigned n = rep_tris(2000); use_slot(0); d_begin(5); d_idx32(s_idx, n); d_end(); }
static void q_huge(void) { unsigned n = rep_tris(40000); use_slot(0); d_begin(5); d_idx16(s_idx, n, 1); d_end(); }
static void q_inline_many(void)
{
    /* 6,000 vertices: 36,000 words in packets of 2,047 (split inside a vertex) */
    static struct cv v[6000];
    struct cv q[4];
    memcpy(q, guest + slot_base(0), sizeof q);
    for (unsigned i = 0; i < 6000; ++i) { static const int t[6] = { 0, 1, 2, 0, 2, 3 }; v[i] = q[t[i % 6]]; }
    d_begin(5); d_inline(v, 6000); d_end();
}
static void q_redundant(void)
{
    /* the same state sent again and again, and the same draw repeated */
    for (int r = 0; r < 20; ++r) {
        set_texture(TEX_WHITE); set_matrix(); use_slot(0); set_formats(0);
        m1(0x0AC0, 0x08040000u); m1(0x030C, 1); m1(0x0304, 0); m1(0x1EA0, VP_A);
        m1(0x0354, 0x203); m1(0x035C, 1);
    }
    for (int r = 0; r < 5; ++r) quad16(0);
}
static void q_small3000(void)
{
    use_slot(0);
    for (int r = 0; r < 3000; ++r) { d_begin(8); d_idx16(Q4, 4, 1); d_end(); }
}
/* Packets split across a kick (the end of a pushbuffer segment) */
static void q_split_idx(void)
{
    static const uint32_t i[6] = { 0, 1, 2, 0, 2, 3 };
    unsigned n;
    use_slot(0); d_begin(5);
    d_idx16(i, 2, 1);
    kick();
    d_idx16(i + 2, 4, 1);
    d_end();
    /* and a bulk list split between two segments */
    n = rep_tris(2000);
    d_begin(5);
    d_idx16(s_idx, 3000, 1);
    kick();
    d_idx16(s_idx + 3000, n - 3000, 1);
    d_end();
}
static void q_split_const(void)
{
    /* a zero matrix, then the identity loaded as two packets across a kick */
    uint32_t id[16] = { fbits(1), 0, 0, 0, 0, fbits(1), 0, 0, 0, 0, fbits(1), 0, 0, 0, 0, fbits(1) };
    uint32_t zero[16] = {0};
    m1(0x1EA4, 96); mn(0x0B80, zero, 16);
    m1(0x1EA4, 96);
    mn(0x0B80, id, 8);
    kick();
    mn(0x0B80, id + 8, 8);
    quad16(0);
}
static void q_split_inline(void)
{
    struct cv v[4];
    memcpy(v, guest + slot_base(0), sizeof v);
    memcpy(s_words, v, sizeof v);
    d_begin(8);
    mni(0x1818, s_words, 9);     /* one vertex and a half */
    kick();
    mni(0x1818, s_words + 9, 15);
    d_end();
}
static void q_split_begin(void)
{
    /* BEGIN in one segment, the indices and END in the next */
    use_slot(0); d_begin(8);
    kick();
    d_idx16(Q4, 4, 1);
    kick();
    d_end();
}

/* ---- lines and points ---- */

static void l_lines(void) { static const uint32_t i[8] = { 0, 1, 1, 2, 2, 3, 3, 0 }; use_slot(0); d_begin(2); d_idx16(i, 8, 1); d_end(); }
static void l_strip(void) { static const uint32_t i[5] = { 0, 1, 2, 3, 0 }; use_slot(0); d_begin(4); d_idx16(i, 5, 1); d_end(); }
static void l_loop(void) { use_slot(0); d_begin(3); d_idx16(Q4, 4, 1); d_end(); }
static void l_loop32(void) { use_slot(0); d_begin(3); d_idx32(Q4, 4); d_end(); }
static void p_points(void) { use_slot(0); d_begin(1); d_idx16(Q4, 4, 1); d_end(); }
static void p_arrays(void) { use_slot(0); d_begin(1); d_arrays(0, 4); d_end(); }

/* ---- state changes between draws ---- */

static void s_const8(void)
{
    /* 8 small quads, each moved by its own matrix */
    put_rect(1, 300, 220, 340, 260, 0.5f, 0xFFFFFF00u);
    for (int k = 0; k < 8; ++k) { set_xlate((float)(k * 70 - 245) / 320.0f, 0); quad16(1); }
}
static void s_color_const(void)
{
    put_rect(1, 100, 140, 300, 340, 0.5f, 0xFFFFFF00u);
    put_rect(2, 340, 140, 540, 340, 0.5f, 0xFFFFFF00u);
    m1(0x1EA0, VP_D);
    set_c190(0xFF0000FFu); quad16(1);
    set_c190(0xFF00FF00u); quad16(2);
}
static void s_tex_switch(void)
{
    put_rect(1, 100, 140, 300, 340, 0.5f, 0xFFFFFFFFu);
    put_rect(2, 340, 140, 540, 340, 0.5f, 0xFFFFFFFFu);
    set_texture(TEX_RED); quad16(1);
    set_texture(TEX_GREEN); quad16(2);
}
static void s_tex_dxt(void)
{
    put_rect(1, 160, 120, 480, 360, 0.5f, 0xFFFFFFFFu);
    set_texture(0); quad16(1);
}
static void s_shader_switch(void)
{
    put_rect(1, 60, 140, 220, 340, 0.5f, 0xFFFFFF00u);
    put_rect(2, 240, 140, 400, 340, 0.5f, 0xFFFFFF00u);
    put_rect(3, 420, 140, 580, 340, 0.5f, 0xFFFFFF00u);
    set_c190(0xFF0000FFu);
    quad16(1);
    m1(0x1EA0, VP_D); quad16(2);
    m1(0x1EA0, VP_A); quad16(3);
}
static void s_ps_switch(void)
{
    put_rect(1, 100, 140, 300, 340, 0.5f, 0xFFFFFFFFu);
    put_rect(2, 340, 140, 540, 340, 0.5f, 0xFFFFFFFFu);
    set_texture(TEX_RED);
    quad16(1);                     /* texture x diffuse: red */
    m1(0x0AC0, 0x04200000u);       /* diffuse x 1: white */
    quad16(2);
    m1(0x0AC0, 0x08040000u);
}
static void s_blend(void)
{
    put_rect(1, 100, 140, 400, 340, 0.5f, 0xFF0000FFu);
    put_rect(2, 250, 140, 540, 340, 0.5f, 0x80FF0000u);
    quad16(1);
    m1(0x0304, 1);
    quad16(2);
    m1(0x0304, 0);
}
static void s_depth(void)
{
    put_rect(1, 100, 140, 400, 340, 0.3f, 0xFF00FF00u);
    put_rect(2, 250, 140, 540, 340, 0.7f, 0xFFFF0000u);
    put_rect(3, 250, 300, 540, 380, 0.9f, 0xFF0000FFu);
    quad16(1);
    quad16(2);                     /* behind the green one: hidden where they overlap */
    m1(0x030C, 0);
    quad16(3);                     /* depth test off: drawn over both */
    m1(0x030C, 1);
}
static void s_rt_switch(void)
{
    /* red into a second surface, then the quad into the screen */
    put_rect(1, 50, 50, 590, 430, 0.5f, 0xFFFF0000u);
    m1(0x0210, SCREEN2);
    m1(0x1D94, 0xF3);
    quad16(1);
    m1(0x0210, SCREEN);
    m1(0x030C, 0);
    quad16(0);
}
static void s_rt_back(void)
{
    put_rect(1, 50, 50, 590, 430, 0.5f, 0xFFFF0000u);
    quad16(0);
    m1(0x0210, SCREEN2);
    m1(0x030C, 0);
    quad16(1);
    m1(0x0210, SCREEN);
}
static void s_rt_other(void)
{
    /* the flip shows the second surface */
    put_rect(1, 50, 50, 590, 430, 0.5f, 0xFFFF0000u);
    m1(0x0210, SCREEN2);
    m1(0x1D94, 0xF3);
    quad16(1);
}
static void s_rt_other_back(void)
{
    /* red into the second surface, the quad into the screen, flip the second */
    put_rect(1, 50, 50, 590, 430, 0.5f, 0xFFFF0000u);
    m1(0x0210, SCREEN2);
    m1(0x1D94, 0xF3);
    quad16(1);
    m1(0x0210, SCREEN);
    m1(0x030C, 0);
    quad16(0);
}
/* Guest memory changed between the two frames: the second must show it */
static void s_vb_rewrite(void) { quad16(0); }
static void vb_to_green(void)
{
    struct cv *v = (struct cv *)(guest + slot_base(0));
    for (int k = 0; k < 4; ++k) v[k].color = 0xFF00FF00u;
}
static void s_tex_rewrite(void)
{
    put_rect(1, 160, 120, 480, 360, 0.5f, 0xFFFFFFFFu);
    set_texture(TEX_SPARE); quad16(1);
}
static void tex_to_red(void) { fill_solid(TEX_SPARE, 0xFFFF0000u); }
/* A swizzled texture's content is checked once every fourth texture-check tick
 * (nv2a_sw3d.inc texc_epoch; a tick is a present at least 16 ms after the last),
 * so a CPU rewrite may show up to four ticks late: by design, for speed
 * (RECOMP_TEX_CHECK_KICK=1 checks at every kick). Before the first tick (a case
 * run alone) it is checked at every kick and shows at once. s_tex_rewrite gets
 * 6 frames 17 ms apart; the vertex rewrite must still show on the next frame. */

/* ---- out of range: each must not crash, and the reference quad must show ---- */

static void o_vtx_end(void)
{
    static const uint32_t far_idx[3] = { 0, 1, 20 };
    streams_at(0x03FFFFF0u);                     /* vertex 0 crosses the end of guest memory */
    d_begin(8); d_idx16(Q4, 4, 1); d_end();
    d_begin(8); d_arrays(0, 4); d_end();
    streams_at(0x03FFFF00u);                     /* vertices 0-9 inside, 20 outside */
    d_begin(5); d_idx16(far_idx, 3, 1); d_end();
    ref_after();
}
static void o_vtx_far(void)
{
    streams_at(0x0FFFFF00u); d_begin(8); d_idx16(Q4, 4, 1); d_end();
    streams_at(0x7FFFFFF0u); d_begin(8); d_arrays(0, 4); d_end();
    streams_at(0xFFFFFF00u); d_begin(8); d_idx16(Q4, 4, 1); d_end();
    ref_after();
}
static void o_idx_huge(void)
{
    static const uint32_t i32[9] = { 0, 1, 0x00FFFFFFu, 0, 1, 0xFFFFFFFFu, 0xFFFFFFFEu, 0xFFFFFFFFu, 0 };
    static const uint32_t i16[3] = { 0, 1, 0xFFFF };
    use_slot(0);
    d_begin(5); d_idx32(i32, 9); d_end();
    d_begin(5); d_idx16(i16, 3, 1); d_end();
    ref_after();
}
static void o_arrays_huge(void)
{
    use_slot(0);
    d_begin(5); m1(0x1810, 0xFFFF00u | (255u << 24)); d_end();
    d_begin(5); d_arrays(0xFFFFF0u, 1024); d_end();
    ref_after();
}
static void o_tex_end(void)
{
    tex_at(0x03FF8000u, tex_format(8)); quad16(0);     /* 64 KB texture, 32 KB before the end */
    tex_at(0x03FFC000u, tex_format(0)); quad16(0);     /* DXT1 32 KB, 16 KB before the end */
    ref_after();
}
static void o_tex_far(void)
{
    tex_at(0x0FFF0000u, tex_format(8)); quad16(0);
    tex_at(0xFFFFF000u, tex_format(8)); quad16(0);
    ref_after();
}
static void o_tex_dims(void)
{
    /* 4096x4096 (64 MB) and 32768x32768 with 15 levels (4 GB: wraps a 32-bit size) */
    tex_at(TEX_BASE, 1u | (2u << 4) | (6u << 8) | (1u << 16) | (12u << 20) | (12u << 24)); quad16(0);
    tex_at(TEX_BASE, 1u | (2u << 4) | (6u << 8) | (15u << 16) | (15u << 20) | (15u << 24)); quad16(0);
    tex_at(TEX_BASE, 1u | (2u << 4) | (0x0Cu << 8) | (15u << 16) | (15u << 20) | (15u << 24)); quad16(0);
    ref_after();
}
static void o_surface_end(void)
{
    m1(0x0210, 0x03F00000u);                     /* 1.2 MB colour surface 1 MB before the end */
    m1(0x1D94, 0xF3);
    quad16(0);
    ref_after();
}
static void o_zeta_end(void)
{
    m1(0x0214, 0x03F00000u);
    m1(0x1D94, 0xF3);
    quad16(0);
    ref_after();
}
static void o_surface_far(void)
{
    m1(0x0210, 0x0FF00000u);
    m1(0x0214, 0xFFF00000u);
    m1(0x1D94, 0xF3);
    quad16(0);
    ref_after();
}
/* Unmapped in the game as well (xbox_memory_layout.c): the gap between RAM's
 * last mirror (29 x 64 MB = 0x74000000) and the window, and the gap after the
 * window. Before RECOMP_FIX_GPU_SURFACE_MAPPED, gpu_surface_copy_room checked
 * only a base inside the window, and the colour cases faulted in gsurf_upload
 * (run_all.cmd runs them with the switch at 0 and expects that fault). */
static void o_surface_gap(void)
{
    m1(0x0210, 0x7FF00000u);
    m1(0x1D94, 0xF3);
    quad16(0);
    ref_after();
}
static void o_surface_above(void)
{
    m1(0x0210, 0x84100000u);                     /* 1 MB past the window's end */
    m1(0x1D94, 0xF3);
    quad16(0);
    ref_after();
}
static void o_zeta_gap(void)
{
    m1(0x0214, 0x7FF00000u);
    m1(0x1D94, 0xF3);
    quad16(0);
    ref_after();
}
static void o_surface_big(void)
{
    /* 4096x4096 with a 16 KB pitch: 64 MB from 1 MB */
    m1(0x0200, 4096u << 16);
    m1(0x0204, 4096u << 16);
    m1(0x020C, 16384u | (16384u << 16));
    m1(0x1D98, 4095u << 16);
    m1(0x1D9C, 4095u << 16);
    m1(0x1D94, 0xF3);
    quad16(0);
    ref_after();
}
static void o_inline_odd(void)
{
    struct cv v[4];
    memcpy(v, guest + slot_base(0), sizeof v);
    memcpy(s_words, v, sizeof v);
    d_begin(8); mni(0x1818, s_words, 7); d_end();     /* a vertex and one word */
    d_begin(5); mni(0x1818, s_words, 1); d_end();
    ref_after();
}
static void fmt_draw(uint32_t f0, uint32_t f3, uint32_t f9, int inl)
{
    uint32_t fmt[16];
    for (int i = 0; i < 16; ++i) fmt[i] = 0x02;
    fmt[0] = f0; fmt[3] = f3; fmt[9] = f9;
    mn(0x1760, fmt, 16);
    use_slot(0);
    d_begin(8);
    if (inl) { for (int i = 0; i < 24; ++i) s_words[i] = fbits(0.25f); mni(0x1818, s_words, 24); }
    else d_idx16(Q4, 4, 1);
    d_end();
}
static void o_formats(void)
{
    fmt_draw(0x1833, 0x1840, 0x1822, 0);     /* type 3 (none) */
    fmt_draw(0x1837, 0x1840, 0x1822, 0);     /* type 7 (none) */
    fmt_draw(0x1802, 0x1840, 0x1822, 0);     /* no position */
    fmt_draw(0x02, 0x02, 0x02, 0);           /* nothing at all */
    fmt_draw(0x0032, 0x0040, 0x0022, 0);     /* stride 0 */
    fmt_draw(0xFF46, 0x1840, 0x1822, 0);     /* CMP, stride 255 */
    fmt_draw(0x0842, 0x1840, 0x1822, 0);     /* float4 in an 8-byte stride */
    fmt_draw(0x1832, 0x18F0, 0x18F2, 0);     /* size 15 */
    fmt_draw(0x1832, 0x18F0, 0x18F2, 1);     /* size 15, inline */
    fmt_draw(0x1802, 0x1800, 0x1802, 1);     /* inline with no attribute */
    ref_after();
}
static void o_unbalanced(void)
{
    static const uint32_t t[3] = { 0, 1, 2 };
    struct cv v[3];
    memcpy(v, guest + slot_base(0), sizeof v);
    use_slot(0);
    d_begin(5); d_begin(5); d_idx16(t, 3, 1); d_end(); d_end(); d_end();
    d_idx16(t, 3, 1);                              /* indices with no BEGIN */
    m1(0x1810, 0u | (2u << 24));
    d_inline(v, 3);
    d_begin(5); d_idx16(t, 2, 1);                  /* left open into the reference draw */
    ref_after();
}
static void o_prim_bad(void)
{
    use_slot(0);
    d_begin(11); d_idx16(Q4, 4, 1); d_end();
    d_begin(0x1F); d_idx16(Q4, 4, 1); d_end();
    d_begin(0xFFFFFFFFu); d_arrays(0, 4); d_end();
    ref_after();
}
static void o_const_bad(void)
{
    uint32_t ones[32];
    for (int i = 0; i < 32; ++i) ones[i] = fbits(1.0f);
    m1(0x1EA4, 300); mn(0x0B80, ones, 16);
    m1(0x1EA4, 0xFFFFFFFFu); mn(0x0B80, ones, 4);
    m1(0x1EA4, 190); mn(0x0B80, ones, 32);          /* 190..197 crosses 192 */
    quad16(0);
    ref_after();
}
static void o_prog_bad(void)
{
    uint32_t junk[32];
    for (int i = 0; i < 32; ++i) junk[i] = 0x12345678u * (uint32_t)(i + 1);
    m1(0x1E9C, 200); mn(0x0B00, junk, 32);          /* load slot beyond 136 */
    m1(0x1E9C, 132); mn(0x0B00, junk, 32);          /* 132..139 crosses 136 */
    m1(0x1EA0, 200); quad16(0);                     /* start beyond 136 */
    m1(0x1EA0, 135); quad16(0);                     /* no end flag before 136 */
    load_programs();
    load_vp_d();
    ref_after();
}

/* ---- the table ---- */

struct probe { short x, y; uint32_t rgb; unsigned char r, tol, absent, use; };
#define P(x, y, c)        { x, y, c, 0, 10, 0, 1 }
#define PR(x, y, c, r)    { x, y, c, r, 10, 0, 1 }
#define PT(x, y, c, t)    { x, y, c, 0, t, 0, 1 }
#define PN(x, y, c, r)    { x, y, c, r, 10, 1, 1 }
#define QUAD_PROBES P(320, 240, RGB_YELLOW), P(170, 130, RGB_YELLOW), P(470, 350, RGB_YELLOW), \
    P(150, 240, RGB_CLEAR), P(490, 240, RGB_CLEAR), P(320, 110, RGB_CLEAR), P(320, 370, RGB_CLEAR)
#define LINE_PROBES PR(320, 120, RGB_YELLOW, 2), PR(160, 240, RGB_YELLOW, 2), PR(479, 240, RGB_YELLOW, 2), \
    PR(320, 359, RGB_YELLOW, 2), P(320, 240, RGB_CLEAR), P(200, 200, RGB_CLEAR)
#define REF_PROBES P(320, 240, RGB_YELLOW), P(170, 130, RGB_YELLOW), P(470, 350, RGB_YELLOW)

struct tcase {
    const char *name, *group;
    void (*body)(void);
    void (*between)(void);       /* guest memory changed before the second frame */
    uint32_t flip;               /* surface shown (0: SCREEN) */
    struct probe p[10];          /* checked on the second frame */
    int settle;                  /* frames more the change may take to show (see s_tex_rewrite) */
};

/* ---- --light: the optional lighting (nv2a_d3d11_light.inc) ----
 * A room drawn with a fixed-function perspective: a grey floor, a grey wall
 * across it 10 units away, a grey box standing on the floor, a white lamp on
 * the wall and a dark HUD square over the corner. What the options may and may
 * not change is checked with the values of RECOMP_GFX_CONTACT, _GLOW and _BOUNCE. */

enum { LIGHT_SLOT = 40 };
static void light_quad(unsigned slot, const float v[4][3], uint32_t argb)
{
    struct cv q[4];
    for (int i = 0; i < 4; ++i) {
        q[i].x = v[i][0]; q[i].y = v[i][1]; q[i].z = v[i][2];
        q[i].color = argb; q[i].u = q[i].v = 0.5f;
    }
    memcpy(guest + slot_base(slot), q, sizeof q);
    quad16(slot);
}
static void light_room(void)
{
    static const float floor_[4][3] = { {-20, -1.5f, 2}, {20, -1.5f, 2}, {20, -1.5f, 10}, {-20, -1.5f, 10} };
    static const float wall[4][3] = { {-20, 3, 10}, {20, 3, 10}, {20, -1.5f, 10}, {-20, -1.5f, 10} };
    static const float front[4][3] = { {-1, 0, 6}, {1, 0, 6}, {1, -1.5f, 6}, {-1, -1.5f, 6} };
    static const float top[4][3] = { {-1, 0, 6}, {1, 0, 6}, {1, 0, 8}, {-1, 0, 8} };
    static const float lamp[4][3] = { {3, 2, 9.9f}, {4, 2, 9.9f}, {4, 1, 9.9f}, {3, 1, 9.9f} };
    const float a = 16777215.0f * 200.0f / (200.0f - 0.1f);
    uint32_t m[16] = { fbits(400), 0, 0, 0, 0, fbits(-400), 0, 0, 0, 0, fbits(a), fbits(-a * 0.1f), 0, 0, fbits(1), 0 };
    uint32_t mv[16] = { fbits(1), 0, 0, 0, 0, fbits(1), 0, 0, 0, 0, fbits(1), 0, 0, 0, 0, fbits(1) };
    uint32_t off[16] = {0};
    float hud[4][7] = { {100, 280, 0, 1}, {160, 280, 0, 1}, {160, 320, 0, 1}, {100, 320, 0, 1} };
    m1(0x1E94, 0);
    m1(0x0314, 0);
    m1(0x02A4, 0);
    mn(0x0480, mv, 16);
    mn(0x0680, m, 16);          /* the viewport centre comes from 0x0A20 (frame_setup) */
    light_quad(LIGHT_SLOT, floor_, 0xFF808080u);
    light_quad(LIGHT_SLOT + 1, wall, 0xFF808080u);
    light_quad(LIGHT_SLOT + 2, front, 0xFF808080u);
    light_quad(LIGHT_SLOT + 3, top, 0xFF808080u);
    light_quad(LIGHT_SLOT + 4, lamp, 0xFFFFFFFFu);
    m1(0x1E94, 2);
    m1(0x1EA0, VP_C);
    m1(0x030C, 0);
    m1(0x035C, 0);
    set_formats(1);
    for (int i = 0; i < 4; ++i) { uint32_t c = 0xFF404040u; memcpy(&hud[i][4], &c, 4); hud[i][5] = hud[i][6] = 0.5f; }
    memcpy(guest + CASE_VB2, hud, sizeof hud);
    off[0] = CASE_VB2; off[3] = CASE_VB2 + 16; off[9] = CASE_VB2 + 20;
    mn(0x1720, off, 16);
    d_begin(8); d_arrays(0, 4); d_end();
    m1(0x030C, 1);
    m1(0x035C, 1);
}

static const struct tcase k_cases[] = {
    { "q_ref", "quad", q_ref, NULL, 0, { QUAD_PROBES } },
    { "q_idx32", "quad", q_idx32, NULL, 0, { QUAD_PROBES } },
    { "q_arrays", "quad", q_arrays, NULL, 0, { QUAD_PROBES } },
    { "q_inline", "quad", q_inline, NULL, 0, { QUAD_PROBES } },
    { "q_tris", "quad", q_tris, NULL, 0, { QUAD_PROBES } },
    { "q_tris32", "quad", q_tris32, NULL, 0, { QUAD_PROBES } },
    { "q_tris_odd", "quad", q_tris_odd, NULL, 0, { QUAD_PROBES } },
    { "q_strip", "quad", q_strip, NULL, 0, { QUAD_PROBES } },
    { "q_strip_arrays", "quad", q_strip_arrays, NULL, 0, { QUAD_PROBES } },
    { "q_fan", "quad", q_fan, NULL, 0, { QUAD_PROBES } },
    { "q_polygon", "quad", q_polygon, NULL, 0, { QUAD_PROBES } },
    { "q_quadstrip", "quad", q_quadstrip, NULL, 0, { QUAD_PROBES } },
    { "q_separate", "quad", q_separate, NULL, 0, { QUAD_PROBES } },
    { "q_many16_bulk", "quad", q_many16_bulk, NULL, 0, { QUAD_PROBES } },
    { "q_many16_single", "quad", q_many16_single, NULL, 0, { QUAD_PROBES } },
    { "q_many32", "quad", q_many32, NULL, 0, { QUAD_PROBES } },
    { "q_huge", "quad", q_huge, NULL, 0, { QUAD_PROBES } },
    { "q_inline_many", "quad", q_inline_many, NULL, 0, { QUAD_PROBES } },
    { "q_redundant", "quad", q_redundant, NULL, 0, { QUAD_PROBES } },
    { "q_small3000", "quad", q_small3000, NULL, 0, { QUAD_PROBES } },
    { "q_split_idx", "quad", q_split_idx, NULL, 0, { QUAD_PROBES } },
    { "q_split_const", "quad", q_split_const, NULL, 0, { QUAD_PROBES } },
    { "q_split_inline", "quad", q_split_inline, NULL, 0, { QUAD_PROBES } },
    { "q_split_begin", "quad", q_split_begin, NULL, 0, { QUAD_PROBES } },
    { "l_lines", "lines", l_lines, NULL, 0, { LINE_PROBES } },
    { "l_strip", "lines", l_strip, NULL, 0, { LINE_PROBES } },
    { "l_loop", "lines", l_loop, NULL, 0, { LINE_PROBES } },
    { "l_loop32", "lines", l_loop32, NULL, 0, { LINE_PROBES } },
    { "p_points", "points", p_points, NULL, 0, { PR(160, 120, RGB_YELLOW, 2), PR(480, 120, RGB_YELLOW, 2),
        PR(480, 360, RGB_YELLOW, 2), PR(160, 360, RGB_YELLOW, 2), P(320, 240, RGB_CLEAR) } },
    { "p_arrays", "points", p_arrays, NULL, 0, { PR(160, 120, RGB_YELLOW, 2), PR(480, 360, RGB_YELLOW, 2), P(320, 240, RGB_CLEAR) } },
    { "s_const8", NULL, s_const8, NULL, 0, { P(75, 240, RGB_YELLOW), P(145, 240, RGB_YELLOW), P(215, 240, RGB_YELLOW),
        P(285, 240, RGB_YELLOW), P(355, 240, RGB_YELLOW), P(425, 240, RGB_YELLOW), P(495, 240, RGB_YELLOW),
        P(565, 240, RGB_YELLOW), P(110, 240, RGB_CLEAR), P(320, 200, RGB_CLEAR) } },
    { "s_color_const", NULL, s_color_const, NULL, 0, { P(200, 240, RGB_BLUE), P(440, 240, RGB_GREEN), P(320, 240, RGB_CLEAR) } },
    { "s_tex_switch", NULL, s_tex_switch, NULL, 0, { P(200, 240, RGB_RED), P(440, 240, RGB_GREEN), P(320, 240, RGB_CLEAR) } },
    { "s_tex_dxt", NULL, s_tex_dxt, NULL, 0, { P(320, 240, RGB_RED), P(170, 130, RGB_RED), P(150, 240, RGB_CLEAR) } },
    { "s_shader_switch", NULL, s_shader_switch, NULL, 0, { P(140, 240, RGB_YELLOW), P(320, 240, RGB_BLUE), P(500, 240, RGB_YELLOW) } },
    { "s_ps_switch", NULL, s_ps_switch, NULL, 0, { P(200, 240, RGB_RED), P(440, 240, RGB_WHITE) } },
    { "s_blend", NULL, s_blend, NULL, 0, { P(175, 240, RGB_BLUE), PT(325, 240, 0x80007Fu, 4), PT(470, 240, 0x901820u, 4) } },
    { "s_depth", NULL, s_depth, NULL, 0, { P(175, 240, RGB_GREEN), P(325, 240, RGB_GREEN), P(470, 240, RGB_RED),
        P(325, 340, RGB_BLUE), P(470, 340, RGB_BLUE) } },
    { "s_rt_switch", NULL, s_rt_switch, NULL, 0, { P(320, 240, RGB_YELLOW), P(100, 100, RGB_CLEAR), PN(320, 400, RGB_RED, 4) } },
    { "s_rt_back", NULL, s_rt_back, NULL, 0, { P(320, 240, RGB_YELLOW), P(100, 100, RGB_CLEAR), PN(320, 400, RGB_RED, 4) } },
    { "s_rt_other", NULL, s_rt_other, NULL, SCREEN2, { P(320, 240, RGB_RED), P(100, 100, RGB_RED), P(20, 20, RGB_CLEAR) } },
    { "s_rt_other_back", NULL, s_rt_other_back, NULL, SCREEN2, { P(320, 240, RGB_RED), P(20, 20, RGB_CLEAR) } },
    { "s_vb_rewrite", NULL, s_vb_rewrite, vb_to_green, 0, { P(320, 240, RGB_GREEN), P(150, 240, RGB_CLEAR) } },
    { "s_tex_rewrite", NULL, s_tex_rewrite, tex_to_red, 0, { P(320, 240, RGB_RED), P(150, 240, RGB_CLEAR) }, 6 },
    { "o_vtx_end", NULL, o_vtx_end, NULL, 0, { REF_PROBES } },
    { "o_vtx_far", NULL, o_vtx_far, NULL, 0, { REF_PROBES } },
    { "o_idx_huge", NULL, o_idx_huge, NULL, 0, { REF_PROBES } },
    { "o_arrays_huge", NULL, o_arrays_huge, NULL, 0, { REF_PROBES } },
    { "o_tex_end", NULL, o_tex_end, NULL, 0, { REF_PROBES } },
    { "o_tex_far", NULL, o_tex_far, NULL, 0, { REF_PROBES } },
    { "o_tex_dims", NULL, o_tex_dims, NULL, 0, { REF_PROBES } },
    { "o_surface_end", NULL, o_surface_end, NULL, 0, { REF_PROBES } },
    { "o_zeta_end", NULL, o_zeta_end, NULL, 0, { REF_PROBES } },
    { "o_surface_far", NULL, o_surface_far, NULL, 0, { REF_PROBES } },
    { "o_surface_gap", NULL, o_surface_gap, NULL, 0, { REF_PROBES } },
    { "o_surface_above", NULL, o_surface_above, NULL, 0, { REF_PROBES } },
    { "o_zeta_gap", NULL, o_zeta_gap, NULL, 0, { REF_PROBES } },
    { "o_surface_big", NULL, o_surface_big, NULL, 0, { REF_PROBES } },
    { "o_inline_odd", NULL, o_inline_odd, NULL, 0, { REF_PROBES } },
    { "o_formats", NULL, o_formats, NULL, 0, { REF_PROBES } },
    { "o_unbalanced", NULL, o_unbalanced, NULL, 0, { REF_PROBES } },
    { "o_prim_bad", NULL, o_prim_bad, NULL, 0, { REF_PROBES } },
    { "o_const_bad", NULL, o_const_bad, NULL, 0, { REF_PROBES } },
    { "o_prog_bad", NULL, o_prog_bad, NULL, 0, { REF_PROBES } },
    { "light_room", "light", light_room, NULL, 0,
      { P(120, 200, 0x808080), P(200, 200, 0x808080), P(462, 180, 0xFFFFFF), P(130, 301, 0x404040) } },
};

static const struct tcase *case_find(const char *name)
{
    for (size_t i = 0; i < ARRAYSIZE(k_cases); ++i)
        if (!strcmp(k_cases[i].name, name)) return &k_cases[i];
    return NULL;
}

/* ---- running a case ---- */

static void case_build(const struct tcase *c)
{
    case_data();
    pb_n = 0; seg_n = 0; g_mtx_n = 0;
    case_prologue();
    c->body();
    case_flip(c->flip ? c->flip : SCREEN);
}

/* One walk of the built frame; 1 if a picture was presented (read back). */
static int case_walk(void)
{
    unsigned before = g_cap_count;
    size_t at = 0;
    dg_reset();
    for (unsigned s = 0; s < seg_n; ++s) {
        walk_segment(pb + at, seg_end[s] - at);
        at = seg_end[s];
    }
    return g_cap_count != before;
}

static uint32_t cap_px(int x, int y)
{
    if (x < 0 || y < 0 || x >= (int)g_cap_w || y >= (int)g_cap_h) return 0xFFFFFFFFu;
    return g_cap[(size_t)y * g_cap_w + (size_t)x] & 0xFFFFFFu;
}
static int rgb_near(uint32_t a, uint32_t b, int tol)
{
    for (int s = 0; s < 24; s += 8) {
        int d = (int)((a >> s) & 255) - (int)((b >> s) & 255);
        if (d > tol || d < -tol) return 0;
    }
    return 1;
}
/* 1 if the probe holds on the last captured image; *got: the pixel at its centre */
static int probe_ok(const struct probe *p, uint32_t *got)
{
    int cx = p->x * (int)g_cap_w / 640, cy = p->y * (int)g_cap_h / 480;
    int r = p->r * (int)g_cap_w / 640;
    int found = 0;
    if (p->r && r < p->r) r = p->r;
    *got = cap_px(cx, cy);
    for (int dy = -r; dy <= r && !found; ++dy)
        for (int dx = -r; dx <= r && !found; ++dx) {
            uint32_t v = cap_px(cx + dx, cy + dy);
            if (v != 0xFFFFFFFFu && rgb_near(v, p->rgb, p->tol)) found = 1;
        }
    return p->absent ? !found : found;
}

struct case_result { uint64_t img[2]; int shown[2], probes_ok, settled; char why[160]; };

/* the probes on the last picture shown */
static void case_probe(const struct tcase *c, struct case_result *r)
{
    r->probes_ok = r->shown[1];
    r->why[0] = 0;
    if (!r->shown[1]) { snprintf(r->why, sizeof r->why, "no picture presented"); return; }
    for (int i = 0; i < 10 && c->p[i].use; ++i) {
        uint32_t got;
        if (!probe_ok(&c->p[i], &got)) {
            r->probes_ok = 0;
            snprintf(r->why, sizeof r->why, "probe (%d,%d) %s%06X r%d: pixel %06X", c->p[i].x, c->p[i].y,
                     c->p[i].absent ? "not " : "", (unsigned)c->p[i].rgb, c->p[i].r, (unsigned)got);
            return;
        }
    }
}

static void case_run(const struct tcase *c, struct case_result *r)
{
    memset(r, 0, sizeof *r);
    case_build(c);
    for (int f = 0; f < 2; ++f) {
        if (f && c->between) c->between();
        r->shown[f] = case_walk();
        r->img[f] = g_dg[DG_IMAGE];
    }
    case_probe(c, r);
    while (!r->probes_ok && r->settled < c->settle) {   /* the same frame again, a tick later */
        Sleep(17);
        r->settled++;
        r->shown[1] = case_walk();
        r->img[1] = g_dg[DG_IMAGE];
        case_probe(c, r);
    }
}

static int cases_run_all(const char *prefix)
{
    struct case_result res[ARRAYSIZE(k_cases)];
    int ran[ARRAYSIZE(k_cases)] = {0};
    unsigned pass = 0, fail = 0, warn = 0;
    for (size_t i = 0; i < ARRAYSIZE(k_cases); ++i) {
        const struct tcase *c = &k_cases[i];
        unsigned long long d0 = pc_calls[PC_DRAW];
        if (prefix && strncmp(c->name, prefix, strlen(prefix))) continue;
        case_run(c, &res[i]);
        ran[i] = 1;
        if (res[i].probes_ok) {
            pass++;
            printf("PASS case %-18s image=%016llx draws=%llu", c->name, (unsigned long long)res[i].img[1],
                   (pc_calls[PC_DRAW] - d0) / (2 + res[i].settled));
            if (res[i].settled) printf(" (shown %d frame(s) late)", res[i].settled);
            printf("\n");
        } else {
            fail++;
            printf("FAIL case %-18s %s\n", c->name, res[i].why);
        }
        if (!c->between && res[i].img[0] != res[i].img[1]) {
            warn++;
            printf("WARN case %-18s the two frames differ (%016llx, %016llx)\n", c->name,
                   (unsigned long long)res[i].img[0], (unsigned long long)res[i].img[1]);
        }
        if (c->between && res[i].img[0] == res[i].img[1]) {
            fail++;
            printf("FAIL case %-18s guest memory changed but the second frame is the same picture\n", c->name);
        }
    }
    /* groups: the same picture, bit for bit */
    for (size_t i = 0; i < ARRAYSIZE(k_cases); ++i) {
        const char *g = k_cases[i].group;
        size_t first = i;
        unsigned n = 0, bad = 0;
        if (!g || !ran[i]) continue;
        for (size_t j = 0; j < i; ++j)
            if (ran[j] && k_cases[j].group && !strcmp(k_cases[j].group, g)) { first = j; break; }
        if (first != i) continue;   /* reported with the group's first case */
        for (size_t j = i; j < ARRAYSIZE(k_cases); ++j) {
            if (!ran[j] || !k_cases[j].group || strcmp(k_cases[j].group, g)) continue;
            n++;
            if (res[j].img[1] != res[i].img[1]) {
                bad++;
                printf("FAIL group %-6s %s differs from %s (%016llx, %016llx)\n", g, k_cases[j].name, k_cases[i].name,
                       (unsigned long long)res[j].img[1], (unsigned long long)res[i].img[1]);
            }
        }
        if (bad) fail++;
        else { pass++; printf("PASS group %-6s %u cases, the same image\n", g, n); }
    }
    printf("CASES pass=%u fail=%u warn=%u device_lost=%d gpu=%d\n", pass, fail, warn, g_lost, s_gpu_mode);
    return fail ? 1 : 0;
}

/* ---- --light ---- */

static int light_grey(int x, int y)
{
    uint32_t v = cap_px(x * (int)g_cap_w / 640, y * (int)g_cap_h / 480);
    return v == 0xFFFFFFFFu ? -1 : (int)(((v >> 16 & 255) + (v >> 8 & 255) + (v & 255)) / 3);
}
static int light_test(void)
{
    const char *ec = getenv("RECOMP_GFX_CONTACT"), *eg = getenv("RECOMP_GFX_GLOW"), *eb = getenv("RECOMP_GFX_BOUNCE");
    const char *er = getenv("RECOMP_GFX_REFLECT"), *ef = getenv("RECOMP_LIGHT_FLOOR");
    int contact = ec ? atoi(ec) : 0, glow = eg ? atoi(eg) : 0, bounce = eb ? atoi(eb) : 0, refl = er && ef && atoi(ef) ? atoi(er) : 0, bad = 0, shown = 0;
    int g[8];
    case_build(case_find("light_room"));
    for (int f = 0; f < 40; ++f) { shown = case_walk(); Sleep(5); }   /* shaders may compile on a thread */
    if (!shown) { printf("FAIL light: no picture presented\n"); return 1; }
    g[0] = light_grey(560, 400);   /* open floor */
    g[1] = light_grey(200, 200);   /* open wall */
    g[2] = light_grey(200, 298);   /* the wall, in the corner with the floor */
    g[3] = light_grey(320, 343);   /* the floor at the foot of the box */
    g[4] = light_grey(492, 180);   /* the wall next to the lamp */
    g[5] = light_grey(462, 180);   /* the lamp */
    g[6] = light_grey(130, 301);   /* the HUD square, over the corner */
    g[7] = light_grey(320, 60);    /* no geometry */
    printf("light contact=%d glow=%d bounce=%d reflect=%d: floor %d wall %d corner %d foot %d by-lamp %d lamp %d hud %d sky %d\n",
           contact, glow, bounce, refl, g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7]);
#define LT(c, what) do { if (!(c)) { bad++; printf("FAIL light: %s\n", what); } } while (0)
    LT(g[6] == 64, "the HUD is not the original");
    LT(g[7] == 48, "the empty background is not the original");
    if (refl) LT(g[0] >= 134, "the polished floor does not reflect the wall");
    else LT(abs(g[0] - 128) <= 3, "the open floor changed");
    LT(abs(g[1] - 128) <= 3, "the open wall changed");
    if (refl) LT(!contact || g[2] <= 124, "no contact shadow in the corner");
    else if (contact) LT(g[2] <= 120 && g[3] <= 120, "no contact shadow in the corner or under the box");
    else LT(abs(g[2] - 128) <= (bounce ? 3 : 0) && abs(g[3] - 128) <= (bounce ? 3 : 0), "the corners changed with the option off");
    if (bounce) LT(g[4] >= 134, "the lamp does not light the wall next to it");
    if (glow) {
        LT(g[4] >= 132, "no glow next to the lamp");
        /* round: the four diagonals alike. The bounced light stands a little in
         * front of the wall, so it is seen shifted to the middle of the picture. */
        int off = bounce ? 16 : 2;
        for (int d = 24; d <= 40; d += 8) {
            int a = light_grey(462 - 20 - d, 180 - 20 - d), b = light_grey(462 + 20 + d, 180 - 20 - d);
            int c = light_grey(462 - 20 - d, 180 + 20 + d), e = light_grey(462 + 20 + d, 180 + 20 + d);
            if (getenv("RECOMP_LIGHT_LOG")) printf("ring %d: %d %d %d %d\n", d, a, b, c, e);
            if (d == 24) LT(abs(a - b) <= off && abs(c - e) <= off && abs(a - c) <= off, "the glow is lopsided");
            else LT(abs(c - e) <= off, "the glow is lopsided");   /* the background shows above the wall */
        }
    }
    else if (!bounce) LT(g[4] >= 118 && g[4] <= 128, "the wall by the lamp changed with the option off");
    LT(g[5] >= 253, "the lamp changed");
#undef LT
    if (!bad) printf("PASS light contact=%d glow=%d bounce=%d reflect=%d\n", contact, glow, bounce, refl);
    return bad ? 1 : 0;
}

/* ---- --lose-device ---- */

static uint32_t guest_px(uint32_t surface, int x, int y)
{
    return *(const uint32_t *)(guest + surface + (size_t)y * PITCH + (size_t)x * 4) & 0xFFFFFFu;
}

static void lose_body_red(void) { put_rect(1, 100, 100, 540, 380, 0.5f, 0xFFFF0000u); quad16(1); }
static void lose_body_green(void) { put_rect(1, 100, 100, 540, 380, 0.5f, 0xFF00FF00u); quad16(1); }

static int lose_device_test(void)
{
    static const struct tcase red = { "lost_red", NULL, lose_body_red, NULL, 0, {{0}} };
    static const struct tcase green = { "lost_green", NULL, lose_body_green, NULL, 0, {{0}} };
    struct case_result r;
    unsigned long long draws, creates;
    uint32_t px;
    int fail = 0;
    case_run(case_find("q_ref"), &r);
    printf("%s lose-device: before the loss, reference quad %s\n", r.probes_ok ? "PASS" : "FAIL", r.probes_ok ? "drawn" : r.why);
    fail |= !r.probes_ok;
    /* the next Present reports DXGI_ERROR_DEVICE_REMOVED; from then on
     * every Create* and Map fails as on a removed device */
    g_lose_next = 1;
    case_build(&red);
    case_walk();
    printf("%s lose-device: renderer mode after the failed Present: %s\n", s_gpu_mode == 0 ? "PASS" : "FAIL",
           s_gpu_mode == 0 ? "software" : "still Direct3D 11");
    fail |= s_gpu_mode != 0;
    draws = pc_calls[PC_DRAW];
    creates = pc_calls[PC_CREATE];
    long lost_presents = g_lost_presents;
    /* RECOMP_FIX_GPU_LOST_WINDOW (nv2a_gpu_tt.c): with it on, each software
     * frame must reach the window and nothing more go to the removed device;
     * =0 shows the old behaviour (checked by run_all.cmd). */
    int lost_window = xbox_RecompFix("GPU_LOST_WINDOW");
    for (int k = 0; k < 2; ++k) {
        const struct tcase *c = k ? &green : &red;
        uint32_t want = k ? RGB_GREEN : RGB_RED;
        unsigned win = g_win_frames;
        case_build(c);
        case_walk();
        case_walk();
        px = guest_px(SCREEN, 320, 240);
        printf("%s lose-device: software frame %d, guest screen pixel (320,240) %06X, want %06X; outside %06X\n",
               px == want && guest_px(SCREEN, 50, 50) == RGB_CLEAR ? "PASS" : "FAIL", k + 1, (unsigned)px, (unsigned)want,
               (unsigned)guest_px(SCREEN, 50, 50));
        fail |= px != want || guest_px(SCREEN, 50, 50) != RGB_CLEAR;
        int shown = g_win_frames - win == 2 && g_win_base == dma_resolve(SCREEN) && g_win_pitch == PITCH;
        printf("%s lose-device: software frame %d handed to the window %u times (want 2), base %08X pitch %u (want %08X %u)\n",
               shown ? "PASS" : lost_window ? "FAIL" : "INFO", k + 1, g_win_frames - win, (unsigned)g_win_base,
               (unsigned)g_win_pitch, (unsigned)dma_resolve(SCREEN), (unsigned)PITCH);
        if (lost_window) fail |= !shown;
    }
    unsigned long long d3d_draws = pc_calls[PC_DRAW] - draws;
    long dead_presents = g_lost_presents - lost_presents;
    printf("INFO lose-device: Direct3D draws after the loss %llu, Create* calls %llu, failed calls %ld, Present calls on the removed device %ld, frames to the window %u\n",
           d3d_draws, pc_calls[PC_CREATE] - creates, (long)g_failed, dead_presents, g_win_frames);
    if (lost_window) {
        printf("%s lose-device: no Direct3D draw or Present after the loss\n", !d3d_draws && !dead_presents ? "PASS" : "FAIL");
        fail |= d3d_draws || dead_presents;
    } else
        printf("INFO lose-device: RECOMP_FIX_GPU_LOST_WINDOW=0 (old path): draws %llu and Presents %ld after the loss\n",
               d3d_draws, dead_presents);
    printf("LOSE_DEVICE %s\n", fail ? "fail" : "pass");
    return fail;
}

/* ---- --scenario (one run of the fault sweep) ---- */

/* (no l_* or p_* case: no backend draws points or lines, so their probes
 * cannot hold; --cases still runs them, for a crash) */
static const char *const k_scenario[] = {
    "q_ref", "q_idx32", "q_inline", "q_arrays", "q_many16_bulk", "s_tex_switch", "s_tex_dxt", "s_ps_switch",
    "s_shader_switch", "s_color_const", "s_blend", "s_depth", "s_rt_switch", "s_rt_other", "q_quadstrip",
    "light_room",
};

static int scenario_pass(int check, char *why, size_t whysz)
{
    for (size_t i = 0; i < ARRAYSIZE(k_scenario); ++i) {
        struct case_result r;
        const struct tcase *c = case_find(k_scenario[i]);
        CHECK(c);
        case_run(c, &r);
        if (check && !r.probes_ok) { snprintf(why, whysz, "%s: %s", c->name, r.why); return 0; }
    }
    return 1;
}

/* Exit 0: drew right after the failures stopped; 10: did not; 20: no
 * Direct3D renderer (fell back to software). A crash ends with its NTSTATUS. */
static int scenario_main(void)
{
    char why[200] = "";
    int ok;
    scenario_pass(0, why, sizeof why);
    printf("SCENARIO pass1 done: creates %ld maps %ld allocs %ld failed %ld gpu %d\n",
           (long)g_fc.n, (long)g_fm.n, (long)g_fa.n, (long)g_failed, s_gpu_mode);
    g_fc.at = g_fm.at = g_fa.at = 0;
    if (s_gpu_mode != 1) { printf("SCENARIO result=software\n"); return 20; }
    ok = scenario_pass(1, why, sizeof why);
    if (s_gpu_mode != 1) { printf("SCENARIO result=software\n"); return 20; }
    printf("SCENARIO result=%s %s\n", ok ? "recovered" : "degraded", why);
    return ok ? 0 : 10;
}

/* ---- --fail-sweep ---- */

static DWORD sweep_child(const wchar_t *exe, const wchar_t *log, const char *dev, const char *cls,
                         unsigned long n, int from, char *out, size_t outsz)
{
    wchar_t cmd[1024];
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    HANDLE f;
    DWORD code = 0xFFFFFFFFu, got = 0;
    swprintf(cmd, ARRAYSIZE(cmd), L"\"%ls\" %hs --scenario --fault-verbose --fail-%hs %lu%hs",
             exe, dev, cls, n, from ? "+" : "");
    f = CreateFileW(log, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        printf("FAIL sweep: cannot create %ls: error %lu\n", log, GetLastError());
        exit(1);
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = f;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(f);
        snprintf(out, outsz, "CreateProcess failed %lu", GetLastError());
        return 0xFFFFFFFEu;
    }
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 0xDEADu);
        WaitForSingleObject(pi.hProcess, 10000);
        code = 0xDEADu;
    } else GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    SetFilePointer(f, 0, NULL, FILE_BEGIN);
    if (!ReadFile(f, out, (DWORD)outsz - 1, &got, NULL)) got = 0;
    out[got] = 0;
    CloseHandle(f);
    return code;
}

/* The first line of `text` that starts with `key` (without the newline) */
static void line_of(const char *text, const char *key, char *line, size_t n)
{
    const char *p = text;
    line[0] = 0;
    while (p && *p) {
        if (!strncmp(p, key, strlen(key))) {
            size_t k = strcspn(p, "\r\n");
            if (k >= n) k = n - 1;
            memcpy(line, p, k);
            line[k] = 0;
            return;
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
}

static int fail_sweep(const char *dev, const char *only)
{
    static const char *const cls[3] = { "create", "map", "alloc" };
    static char out[1 << 20];
    wchar_t exe[MAX_PATH], log[MAX_PATH];
    char why[200] = "";
    long total[3];
    unsigned crash = 0, hang = 0;
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    /* the children's log in %TEMP%: Windows' controlled folder access may
     * refuse a new program writing under Documents (error 2) */
    CHECK(GetTempPathW(MAX_PATH, log) && wcslen(log) < MAX_PATH - 40);
    {   /* one per process: the sweeps may run side by side */
        wchar_t name[60];
        swprintf(name, ARRAYSIZE(name), L"perf_offline_sweep_child_%lu.txt", GetCurrentProcessId());
        wcscat_s(log, MAX_PATH, name);
    }
    /* the count: this process does what a child does, with nothing failed */
    scenario_pass(0, why, sizeof why);
    total[0] = g_fc.n; total[1] = g_fm.n; total[2] = g_fa.n;
    if (!scenario_pass(1, why, sizeof why)) { printf("FAIL sweep: the scenario fails with no fault: %s\n", why); return 1; }
    printf("sweep: the scenario makes %ld Create*, %ld Map, %ld renderer allocations\n", total[0], total[1], total[2]);
    for (int k = 0; k < 3; ++k) {
        unsigned long pts[400];
        unsigned npts = 0, recovered = 0, software = 0, degraded = 0, other = 0, k_crash = 0, k_hang = 0;
        if (only && strcmp(only, cls[k])) continue;
        /* every call up to 300, then evenly spaced */
        if (total[k] <= 300) for (long n = 1; n <= total[k]; ++n) pts[npts++] = (unsigned long)n;
        else {
            for (unsigned long n = 1; n <= 200; ++n) pts[npts++] = n;
            for (unsigned i = 1; i <= 100; ++i) pts[npts++] = 200 + (unsigned long)((total[k] - 200) * (long long)i / 100);
        }
        for (unsigned i = 0; i < npts; ++i)
            for (int from = 0; from < 2; ++from) {
                char res[256], fault[256];
                DWORD code = sweep_child(exe, log, dev, cls[k], pts[i], from, out, sizeof out);
                line_of(out, "SCENARIO result", res, sizeof res);
                line_of(out, "FAULT", fault, sizeof fault);
                if (code == 0) { recovered++; continue; }
                if (code == 20) { software++; continue; }
                if (code == 10) degraded++;
                else if (code == 0xDEADu) k_hang++;
                else if (code == 1) other++;
                else k_crash++;
                printf("%s %s #%lu%s exit 0x%08lX | %s | %s\n",
                       code == 10 ? "DEGRADED" : code == 0xDEADu ? "HANG" : code == 1 ? "CHECKFAIL" : "CRASH",
                       cls[k], pts[i], from ? "+" : "", (unsigned long)code, fault[0] ? fault : "(no fault line)", res);
                if (code != 10 && code != 1) {   /* the end of the child's output */
                    size_t len = strlen(out);
                    const char *tail = len > 600 ? out + len - 600 : out;
                    printf("  --- child output (end) ---\n%s\n  ---\n", tail);
                }
            }
        printf("SWEEP %s points=%u runs=%u recovered=%u software=%u degraded=%u crash=%u hang=%u checkfail=%u\n",
               cls[k], npts, npts * 2, recovered, software, degraded, k_crash, k_hang, other);
        crash += k_crash;
        hang += k_hang;
    }
    printf("SWEEP total crash=%u hang=%u\n", crash, hang);
    DeleteFileW(log);
    return crash || hang ? 1 : 0;
}
