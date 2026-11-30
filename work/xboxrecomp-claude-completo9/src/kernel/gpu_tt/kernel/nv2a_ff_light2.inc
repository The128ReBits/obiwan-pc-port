/* nv2a_ff_light2.inc -- (Claude completo-9, 2026-11-29) RECOMP_FIX_FF_LIGHT2:
 * the NV2A's fixed-function vertex lighting, on by default (=0: the old
 * sw3d_lit_color). Included by nv2a_sw3d.inc; it reads only the register
 * copy it is given, so tools/ can test it on its own.
 *
 * The old code left out the spot cone (every spot light lit all around it,
 * like a bulb), the specular term, emission and the colour-material sources
 * from the specular colour, the local viewer, and took normals through the
 * model-view itself. This is our own code. It follows the semantics of xemu's
 * fixed-function generator (hw/xbox/nv2a/pgraph/glsl/vsh-ff.c, which credits
 * hardware tests), not its text:
 *  - normal: INVERSE_MODEL_VIEW (0x0580) rows times the normal, normalized
 *    only with NORMALIZATION_ENABLE (0x03A4); if the game never wrote 0x0580
 *    (all zero) the model-view and a normalize, as before;
 *  - base colour: scene ambient (0x0A10) when emission or ambient comes from
 *    the material, else emission source + ambient source * MATERIAL_EMISSION
 *    (0x03A8). Alpha from the diffuse source (material: 0x03B4);
 *  - infinite light: normalized direction (+0x34), half vector (+0x28) or,
 *    with LOCALEYE, normalize(dir + eye vector);
 *  - local/spot: lit only within range (+0x24), 1/(a0 + a1 d + a2 d^2)
 *    (+0x68); spot: s = dot(direction +0x4C, VP) + its w, none if s <= 0,
 *    else clamp((s + L) / (M s + N)) from the falloff at +0x40;
 *  - specular: (nDotHV + L) / (M nDotHV + N) from SPECULAR_PARAMS (0x09E0),
 *    clamped 0..10000, times the light's specular (+0x18), into D1 only with
 *    SPECULAR_ENABLE (0x03B8); without it D1 = (0,0,0,1). Without
 *    SEPARATE_SPECULAR (0x0294 bit 0) it is added to D0 and D1 becomes the
 *    vertex specular. D1 alpha is 1 unless 0x0294 bit 17.
 * Each colour term is multiplied by the vertex colour its COLOR_MATERIAL
 * source (0x0298) names; a source naming a colour the vertex lacks counts as
 * the material, as the old code did. Back colours stay unlit. Nothing is
 * clamped here (the caller clamps). Not compared on screen. */

enum {
    FFL2_SPEC = 2, FFL2_SEP = 4, FFL2_EYE = 8, FFL2_ALPHA = 16, FFL2_NORM = 32, FFL2_VS = 64
};

static float ffl2_f(const uint32_t *r, uint32_t m) { float f; memcpy(&f, &r[m / 4], 4); return f; }
static float ffl2_dot(const float a[3], const float b[3]) { float x = a[0] * b[0] + a[1] * b[1]; return x + a[2] * b[2]; }
static float ffl2_len(const float a[3]) { float x = a[0] * a[0] + a[1] * a[1]; return sqrtf(x + a[2] * a[2]); }
static void ffl2_nz(float a[3]) { float l = ffl2_len(a); if (l > 1e-12f) { a[0] /= l; a[1] /= l; a[2] /= l; } }

/* COLOR_MATERIAL with sources naming an absent colour turned to material. */
static uint32_t ffl2_colmat(uint32_t cm, int have_vd, int have_vs)
{
    uint32_t out = 0, k;
    for (k = 0; k < 4; k++) {
        uint32_t s = (cm >> (2 * k)) & 3;
        if ((s == 1 && !have_vd) || (s == 2 && !have_vs) || s == 3) s = 0;
        out |= s << (2 * k);
    }
    return out;
}
/* The discrete state, as bits for the GPU key too. */
static uint32_t ffl2_flags(const uint32_t *r, int have_vs)
{
    uint32_t lc = r[0x0294 / 4];
    return 1u | (r[0x03B8 / 4] ? FFL2_SPEC : 0) | ((lc & 1) ? FFL2_SEP : 0) |
           ((lc >> 16 & 1) ? FFL2_EYE : 0) | ((lc >> 17 & 1) ? FFL2_ALPHA : 0) |
           (r[0x03A4 / 4] ? FFL2_NORM : 0) | (have_vs ? FFL2_VS : 0);
}

static void ff_light2(const uint32_t *r, const float in[16][4], int have_vd, int have_vs,
                      float d0[4], float d1[4])
{
    static const float one[4] = { 1, 1, 1, 1 }, zero[4] = { 0, 0, 0, 0 };
    const float *mv = (const float *)&r[0x0480 / 4], *imv = (const float *)&r[0x0580 / 4];
    const float *P = in[0], *N = in[2];
    const float *vd = have_vd ? in[3] : one, *vsp = have_vs ? in[4] : zero;
    const float *S[3];
    uint32_t mask = r[0x03BC / 4], cm = ffl2_colmat(r[0x0298 / 4], have_vd, have_vs);
    uint32_t fl = ffl2_flags(r, have_vs);
    uint32_t es = cm & 3, as = cm >> 2 & 3, ds = cm >> 4 & 3, ss = cm >> 6 & 3;
    float e[4], tp[3], n[3], ve[3] = { 0, 0, 0 }, sp[3] = { 0, 0, 0 };
    float sL = ffl2_f(r, 0x09E0), sM = ffl2_f(r, 0x09E4), sN = ffl2_f(r, 0x09E8);
    int i, k, inv = 0;

    S[0] = one; S[1] = vd; S[2] = vsp;
    for (i = 0; i < 4; i++) {
        float x = mv[4*i] * P[0] + mv[4*i+1] * P[1];
        x = x + mv[4*i+2] * P[2];
        e[i] = x + mv[4*i+3] * P[3];
    }
    for (i = 0; i < 3; i++) tp[i] = e[3] != 0.0f ? e[i] / e[3] : e[i];
    for (i = 0; i < 12; i++) if ((i & 3) != 3 && imv[i] != 0.0f) inv = 1;
    for (i = 0; i < 3; i++) {
        const float *m = inv ? imv : mv;
        float x = m[4*i] * N[0] + m[4*i+1] * N[1];
        n[i] = x + m[4*i+2] * N[2];
    }
    if (!inv || (fl & FFL2_NORM)) ffl2_nz(n);
    if (fl & FFL2_EYE) {
        float ew = ffl2_f(r, 0x0A5C);
        for (i = 0; i < 3; i++) {
            float ep = ffl2_f(r, 0x0A50 + 4 * i);
            if (ew != 0.0f) ep = ep / ew;
            ve[i] = ep - tp[i];
        }
        ffl2_nz(ve);
    }

    if (es == 0 || as == 0) {
        for (k = 0; k < 3; k++) d0[k] = ffl2_f(r, 0x0A10 + 4 * k);
    } else {
        for (k = 0; k < 3; k++) d0[k] = S[es][k] + S[as][k] * ffl2_f(r, 0x03A8 + 4 * k);
    }
    d0[3] = ds == 0 ? ffl2_f(r, 0x03B4) : S[ds][3];

    for (i = 0; i < 8; i++) {
        uint32_t kind = mask >> (2 * i) & 3, b = 0x1000 + (uint32_t)i * 0x80;
        float l[3], h[3], att = 1.0f, ndv, ndh = 0.0f, pf = 0.0f;
        if (!kind) continue;
        if (kind == 1) {
            for (k = 0; k < 3; k++) l[k] = ffl2_f(r, b + 0x34 + 4 * k);
            ffl2_nz(l);
            if (fl & FFL2_EYE) {
                for (k = 0; k < 3; k++) h[k] = l[k] + ve[k];
                ffl2_nz(h);
            } else
                for (k = 0; k < 3; k++) h[k] = ffl2_f(r, b + 0x28 + 4 * k);
            ndh = ffl2_dot(n, h);
        } else {
            float d, a;
            for (k = 0; k < 3; k++) l[k] = ffl2_f(r, b + 0x5C + 4 * k) - tp[k];
            d = ffl2_len(l);
            if (!(d <= ffl2_f(r, b + 0x24))) continue;            /* out of range */
            if (d > 1e-12f) { l[0] /= d; l[1] /= d; l[2] /= d; }
            a = ffl2_f(r, b + 0x68) + ffl2_f(r, b + 0x6C) * d;
            a = a + (ffl2_f(r, b + 0x70) * d) * d;
            att = a > 1e-8f ? 1.0f / a : 1.0f;
            for (k = 0; k < 3; k++) h[k] = l[k] + ve[k];
            ffl2_nz(h);
            ndh = ffl2_dot(n, h);
            if (kind == 3) {                                       /* spot cone */
                float dir[3], s, sf = 0.0f;
                for (k = 0; k < 3; k++) dir[k] = ffl2_f(r, b + 0x4C + 4 * k);
                s = ffl2_dot(dir, l) + ffl2_f(r, b + 0x58);
                if (s > -ffl2_f(r, b + 0x40)) {
                    float dn = ffl2_f(r, b + 0x44) * s + ffl2_f(r, b + 0x48);
                    if (dn == 0.0f) sf = 1.0f;
                    else if (dn > 0.0f) {
                        sf = (s + ffl2_f(r, b + 0x40)) / dn;
                        sf = sf > 0.0f ? (sf > 1.0f ? 1.0f : sf) : 0.0f;
                    }
                }
                if (s <= 0.0f) sf = 0.0f;
                att = att * sf;
            }
        }
        ndv = ffl2_dot(n, l);
        if (ndv < 0.0f) ndv = 0.0f;
        if (ndh < 0.0f) ndh = 0.0f;
        if (ndv > 0.0f && ndh > -sL) {
            float q = (ndh + sL) / (sM * ndh + sN);
            pf = q > 0.0f ? (q > 10000.0f ? 10000.0f : q) : 0.0f;
        }
        for (k = 0; k < 3; k++) {
            float am = ffl2_f(r, b + 4 * k) * att;
            float di = (ffl2_f(r, b + 0x0C + 4 * k) * att) * ndv;
            float sc = (ffl2_f(r, b + 0x18 + 4 * k) * att) * pf;
            d0[k] = d0[k] + S[as][k] * am;
            d0[k] = d0[k] + S[ds][k] * di;
            sp[k] = sp[k] + S[ss][k] * sc;
        }
    }

    if (fl & FFL2_SPEC) { d1[0] = sp[0]; d1[1] = sp[1]; d1[2] = sp[2]; d1[3] = vsp[3]; }
    else { d1[0] = d1[1] = d1[2] = 0.0f; d1[3] = 1.0f; }
    if (!(fl & FFL2_SEP)) {
        for (k = 0; k < 3; k++) d0[k] = d0[k] + d1[k];
        for (k = 0; k < 4; k++) d1[k] = vsp[k];
    }
    if (!(fl & FFL2_ALPHA)) d1[3] = 1.0f;
}
