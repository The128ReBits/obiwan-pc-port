/*
 * HLSL for the Direct3D 11 backend (nv2a_d3d11.inc), compiled once at start
 * with D3DCompile.
 *
 * Vertex work stays on the CPU (the NV2A vertex program interpreter in
 * nv2a_sw3d.inc); the GPU gets window-space positions times w plus the
 * program's outputs, and this vertex shader only maps window space to clip
 * space. The pixel shader interprets the register-combiner program the title
 * set, decoded per batch into the constant buffer -- the same arithmetic as
 * sw3d_combine, so the two backends can be compared pixel for pixel.
 */
#ifndef NV2A_D3D11_SHADERS_H
#define NV2A_D3D11_SHADERS_H

static const char s_hlsl_src[] =
/* (0.5.5 A2) RECOMP_FIX_FLAT_SHADE: the flat pixel shaders define FLATQ as
 * nointerpolation (an input property of the pixel shader alone; the vertex
 * shaders' outputs are the same either way). */
"#ifndef FLATQ\n#define FLATQ\n#endif\n"
"cbuffer VSC : register(b0) { float4 vp; };\n"
"struct VI { float4 p:POSITION; float4 d0:COLOR0; float4 d1:COLOR1; float4 fog:TEXCOORD4;\n"
"            float4 t0:TEXCOORD0; float4 t1:TEXCOORD1; float4 t2:TEXCOORD2; float4 t3:TEXCOORD3; };\n"
"struct VO { float4 pos:SV_Position; FLATQ float4 d0:COLOR0; FLATQ float4 d1:COLOR1; float4 fog:TEXCOORD4;\n"
"            float4 t0:TEXCOORD0; float4 t1:TEXCOORD1; float4 t2:TEXCOORD2; float4 t3:TEXCOORD3; };\n"
"VO vs_main(VI i) {\n"
"  VO o;\n"
"  float2 xy = i.p.xy;\n"
"  if (vp.w > 0 && i.p.w > 0) xy = floor(xy / i.p.w * vp.w) / vp.w * i.p.w;\n"   /* NV2A 1/16 px snap (RECOMP_FIX_SUBPIXEL_SNAP) */
"  o.pos = float4(xy.x * vp.x - i.p.w, i.p.w - xy.y * vp.y, i.p.z * vp.z, i.p.w);\n"
"  o.d0 = i.d0; o.d1 = i.d1; o.fog = i.fog; o.t0 = i.t0; o.t1 = i.t1; o.t2 = i.t2; o.t3 = i.t3;\n"
"  return o;\n"
"}\n"
"\n"
/* Combiner program. Each input is reg | alpha<<4 | map<<8. */
"struct CStage { int4 cin; int4 ain; int4 f1; int4 f2; int4 f3; float4 c0; float4 c1; };\n"
"cbuffer PSC : register(b1) {\n"
"  CStage st[8];\n"
"  int4 fin0;      // A B C D\n"
"  int4 fin1;      // E F G has_final\n"
"  int4 misc;      // nstages, muxmsb, clamp_sum, comb_seen\n"
"  float4 ff0; float4 ff1; float4 fogc; float4 fogp;   // fogp: p0 p1 mode enable\n"
"  int4 smode;     // shader stage program per stage\n"
"  int4 sflags;    // per stage: 1 enabled, 2 used, 4 normalized, 8 normalized zeta SRV, 16 a volume (Texture3D: ps_spec only),\n"
"                  //   32 depth-format texture (compared), 64 its 24 bits, 128 its float, bits 8-10 compare func,\n"
"                  //   2048 that depth texture filtered linearly: compare, then filter (PCF)\n"
"                  //   4096 (Claude completo-7) that PCF widened to a 3x3 tent (SHADOW_SOFT)\n"
"                  //   16384 the same soft PCF folded into four gathers (SHADOW_PCF4)\n"
"                  //   bits 16-19 CLIPPLANE compare per s t r q, 0x100000 CLIPPLANE on, 0x200000 BUMPENVMAP on (0.5.5 A3)\n"
"  float4 sscale[4]; // 1/w 1/h for unnormalized coordinates\n"
"  int4 atest;     // enable func ref, stage0-enabled\n"
"  int4 sdot;      // per stage: dot-product normal mapping\n"
"  int4 sinp;      // per stage: stage supplying the normal\n"
"  float4 reflect_eye; // SET_EYE_VECTOR for DOT_RFLCT_SPEC_CONST\n"
/* (Claude, 0.5.5 report A3, 2026-12-13) BUMPENVMAP: per stage the 2x2 matrix
 * (m00 m01 m10 m11, methods TEX+28/2C/34/30) and the luminance scale/offset
 * (TEX+38/3C). sflags bit 21 turns it on (RECOMP_FIX_TEX_BUMPENV). */
"  float4 bumpm[4]; // m00 m01 m10 m11 per stage\n"
"  float4 bumps;    // luminance scale per stage\n"
"  float4 bumpo;    // luminance offset per stage\n"
"};\n"
"Texture2D tx0:register(t0); Texture2D tx1:register(t1); Texture2D tx2:register(t2); Texture2D tx3:register(t3);\n"
"SamplerState sm0:register(s0); SamplerState sm1:register(s1); SamplerState sm2:register(s2); SamplerState sm3:register(s3);\n"
"\n"
"float cmap(float x, int m) {\n"
"  if (m == 0) return max(x, 0.0);\n"
"  if (m == 1) return 1.0 - saturate(x);\n"
"  if (m == 2) return 2.0 * max(x, 0.0) - 1.0;\n"
"  if (m == 3) return -2.0 * max(x, 0.0) + 1.0;\n"
"  if (m == 4) return max(x, 0.0) - 0.5;\n"
"  if (m == 5) return -max(x, 0.0) + 0.5;\n"
"  if (m == 6) return x;\n"
"  return -x;\n"
"}\n"
"float3 crgb(int c, float4 R[16]) {\n"
"  int reg = c & 15, al = (c >> 4) & 1, m = (c >> 8) & 7;\n"
"  float4 r = R[reg];\n"
"  if (al) { float v = cmap(r.a, m); return float3(v, v, v); }\n"
"  return float3(cmap(r.r, m), cmap(r.g, m), cmap(r.b, m));\n"
"}\n"
"float calp(int c, float4 R[16]) {\n"
"  int reg = c & 15, al = (c >> 4) & 1, m = (c >> 8) & 7;\n"
"  return cmap(al ? R[reg].a : R[reg].b, m);\n"
"}\n"
"float cop(float x, int op) {\n"
"  if (op == 1) x -= 0.5; else if (op == 2) x *= 2.0; else if (op == 3) x = (x - 0.5) * 2.0;\n"
"  else if (op == 4) x *= 4.0; else if (op == 6) x *= 0.5;\n"
"  return clamp(x, -1.0, 1.0);\n"
"}\n"
"\n"
/* One stage's texel. Depth-encoded stages read the Z24S8 surface the title
 * samples as A8R8G8B8: A = z[23:16], R = z[15:8], G = z[7:0], B = stencil. */
/* (Obi-Wan port) Memory depth textures are R32_FLOAT in NV2A depth units.
 * Drawn zeta surfaces use the existing normalized depth SRV (flag 8), never
 * the ARGB reconstruction used when a colour texture aliases Z24S8.
 * Compare stored depth OP clamped r/q, matching xemu's SHADOWCTL order.
 * PROJECT2D compares with zero. Filtering/addressing come from the sampler. */
/* (Claude completo, RECOMP_FIX_SHADOW_PCF) the 2x2 compare-then-filter of one
 * shadow-map lookup, as the NV2A does it. (Claude completo-7) a function so that
 * RECOMP_FIX_SHADOW_SOFT (flag 4096) can run it at nine texel offsets. */
"float4 spcf_compare(Texture2D t, SamplerState s, float2 uv, float r, int fn, int k, int fl) {\n"
"  float4 g = t.GatherRed(s, uv);\n"
"  if (fl & 8) g *= sscale[k].z;\n"
"  return fn == 1 ? float4(g < r) : fn == 2 ? float4(g == r) : fn == 3 ? float4(g <= r)\n"
"       : fn == 4 ? float4(g > r) : fn == 5 ? float4(g != r) : float4(g >= r);\n"
"}\n"
"float spcf(Texture2D t, SamplerState s, float2 uv, float r, int fn, int k, int fl, float w, float h) {\n"
"  float2 f = uv * float2(w, h) - 0.5, b = frac(f);\n"
"  float4 c = spcf_compare(t, s, (floor(f) + 1.0) / float2(w, h), r, fn, k, fl);\n"
"  return lerp(lerp(c.w, c.z, b.x), lerp(c.x, c.y, b.x), b.y);\n"
"}\n"
/* 2026-11-29 (Claude completo-9, from Codex T17 P1, RECOMP_FIX_SHADOW_PCF4,
 * flag 16384): the nine 2x2 PCF lookups of SHADOW_SOFT overlap on one 4x4
 * texel footprint. Per axis the 1-2-1 tent of the bilinear weights folds to
 * [1-b, 2-b, 1+b, b] / 4 over texels p-1..p+2, so four disjoint gathers give
 * the same result as the nine (36 compares -> 16). */
"float spcf_soft4(Texture2D t, SamplerState s, float2 uv, float r, int fn, int k, int fl, float2 size) {\n"
"  float2 f = uv * size - 0.5, b = frac(f), p = floor(f);\n"
"  float4 x = float4(1 - b.x, 2 - b.x, 1 + b.x, b.x);\n"
"  float4 y = float4(1 - b.y, 2 - b.y, 1 + b.y, b.y);\n"
"  float4 a = spcf_compare(t, s, p / size, r, fn, k, fl);\n"
"  float4 c = spcf_compare(t, s, (p + float2(2, 0)) / size, r, fn, k, fl);\n"
"  float4 d = spcf_compare(t, s, (p + float2(0, 2)) / size, r, fn, k, fl);\n"
"  float4 e = spcf_compare(t, s, (p + 2.0) / size, r, fn, k, fl);\n"
"  return (y.x * (dot(a.wz, x.xy) + dot(c.wz, x.zw)) + y.y * (dot(a.xy, x.xy) + dot(c.xy, x.zw))\n"
"        + y.z * (dot(d.wz, x.xy) + dot(e.wz, x.zw)) + y.w * (dot(d.xy, x.xy) + dot(e.xy, x.zw))) * (1.0 / 16.0);\n"
"}\n"
"float4 sdepth(Texture2D t, SamplerState s, float4 tc, int k, int fl) {\n"
"  int fn = (fl >> 8) & 7;\n"
"  if (fn == 0) return float4(0, 0, 0, 0);\n"
"  if (fn == 7) return float4(1, 1, 1, 1);\n"
"  float q = (tc.w != 0.0) ? tc.w : 1.0;\n"
"  float2 uv = tc.xy / q;\n"
"  if (!(fl & 4)) uv *= sscale[k].xy;\n"
"  float mx = (fl & 64) ? ((fl & 128) ? 1.0e30 : 16777215.0) : ((fl & 128) ? 511.9375 : 65535.0);\n"
"  float r = (smode[k] == 2) ? clamp(tc.z / q, 0.0, mx) : 0.0;\n"
/* (Claude completo, RECOMP_FIX_SHADOW_PCF) flag 2048: a linear-filtered
 * shadow map. The NV2A, like the GeForce3, compares each of the four texels
 * and filters the results (percentage-closer filtering); filtering the depth
 * first, as below, invents depths between a caster and the floor behind it. */
"  if (fl & 2048) {\n"
"    float w, h; t.GetDimensions(w, h);\n"
"    if ((fl & 20480) == 20480) {\n"
"      float v4 = spcf_soft4(t, s, uv, r, fn, k, fl, float2(w, h));\n"
"      return float4(v4, v4, v4, v4);\n"
"    }\n"
"    float2 tx = 1.0 / float2(w, h);\n"
"    float v = spcf(t, s, uv, r, fn, k, fl, w, h);\n"
"    if (fl & 4096) {\n"
"      v *= 4.0;\n"
"      v += 2.0 * (spcf(t, s, uv + float2(-tx.x, 0), r, fn, k, fl, w, h) + spcf(t, s, uv + float2(tx.x, 0), r, fn, k, fl, w, h)\n"
"                + spcf(t, s, uv + float2(0, -tx.y), r, fn, k, fl, w, h) + spcf(t, s, uv + float2(0, tx.y), r, fn, k, fl, w, h));\n"
"      v += spcf(t, s, uv - tx, r, fn, k, fl, w, h) + spcf(t, s, uv + tx, r, fn, k, fl, w, h)\n"
"         + spcf(t, s, uv + float2(-tx.x, tx.y), r, fn, k, fl, w, h) + spcf(t, s, uv + float2(tx.x, -tx.y), r, fn, k, fl, w, h);\n"
"      v *= 1.0 / 16.0;\n"
"    }\n"
"    return float4(v, v, v, v);\n"
"  }\n"
"  float d = t.SampleLevel(s, uv, 0).r;\n"
"  if (fl & 8) d *= sscale[k].z;\n"
"  bool p = fn == 1 ? d < r : fn == 2 ? d == r : fn == 3 ? d <= r : fn == 4 ? d > r : fn == 5 ? d != r : d >= r;\n"
"  return p ? float4(1, 1, 1, 1) : float4(0, 0, 0, 0);\n"
"}\n"
/* (Claude, 0.5.5 report A3) CLIPPLANE (mode 5): texel zero, and the pixel is
 * discarded when a coordinate fails its test -- per component, bit j of
 * SHADER_CLIP_PLANE_MODE (0x17F8, 4 bits per stage, in sflags bits 16-19)
 * set: discard if >= 0, clear: discard if < 0 (xemu psh.c). Bit 20 turns it
 * on (RECOMP_FIX_TEX_CLIPPLANE); it needs no texture, so it runs before the
 * enable test. */
"float4 sclip(float4 tc, int k) {\n"
"  int cm = (sflags[k] >> 16) & 15;\n"
"  if ((cm & 1) ? tc.x >= 0.0 : tc.x < 0.0) discard;\n"
"  if ((cm & 2) ? tc.y >= 0.0 : tc.y < 0.0) discard;\n"
"  if ((cm & 4) ? tc.z >= 0.0 : tc.z < 0.0) discard;\n"
"  if ((cm & 8) ? tc.w >= 0.0 : tc.w < 0.0) discard;\n"
"  return float4(0, 0, 0, 0);\n"
"}\n"
/* (Claude, 0.5.5 report A3) BUMPENVMAP (6) / BUMPENVMAP_LUM (7), as xemu:
 * du dv from the source stage's blue/green as signed bytes (sign3), turned by
 * the stage matrix and added to the 2D coordinate; mode 7 then scales the
 * texel by (scale * source red + offset). Textures decode unsigned here, so
 * xemu's snorm branch does not apply. */
"float sgn3(float x) { x *= 255.0; return x >= 128.0 ? (x - 256.0) / 127.0 : x / 127.0; }\n"
"float4 sbump(Texture2D t, SamplerState s, float4 tc, int k, float4 src) {\n"
"  if (!(sflags[k] & 1)) return float4(0, 0, 0, 1);\n"
"  float2 d = float2(sgn3(src.b), sgn3(src.g));\n"
"  float2 uv = tc.xy + float2(bumpm[k].x * d.x + bumpm[k].z * d.y, bumpm[k].y * d.x + bumpm[k].w * d.y);\n"
"  if (!(sflags[k] & 4)) uv *= sscale[k].xy;\n"
"  float4 c = t.Sample(s, uv);\n"
"  if (smode[k] == 7) c *= bumps[k] * src.r + bumpo[k];\n"
"  return c;\n"
"}\n"
"float4 stex(Texture2D t, SamplerState s, float4 tc, int k) {\n"
"  int mode = smode[k], fl = sflags[k];\n"
"  if (mode == 0) return float4(0, 0, 0, 0);\n"
"  if (mode == 5 && (fl & 0x100000)) return sclip(tc, k);\n"
"  if (mode == 4) return saturate(tc);\n"
"  if (!(fl & 1)) return float4(0, 0, 0, 1);\n"
"  if (fl & 32) return sdepth(t, s, tc, k, fl);\n"
"  float2 uv = tc.xy;\n"
"  if ((mode == 1 || mode == 2) && tc.w != 0.0 && tc.w != 1.0) uv /= tc.w;\n"
"  if (!(fl & 4)) uv *= sscale[k].xy;\n"
"  if (fl & 8) {\n"
"    uint w, h; t.GetDimensions(w, h);\n"
"    int2 ip = int2(clamp(floor(uv * float2(w, h)), float2(0, 0), float2(w - 1, h - 1)));\n"
"    uint z = (uint)(t.Load(int3(ip, 0)).r * 16777215.0 + 0.5);\n"
"    return float4(((z >> 8) & 255) / 255.0, (z & 255) / 255.0, 0.0, ((z >> 16) & 255) / 255.0);\n"
"  }\n"
"  return t.Sample(s, uv);\n"
"}\n"
"\n"
"float3 dnorm(float4 c, int m) {\n"
"  if (m == 0) return c.rgb;\n"
"  if (m == 3) { float3 b = round(c.rgb * 255.0); return (b > 127.5 ? b - 256.0 : b) / 127.0; }\n"
"  return c.rgb * 2.0 - 1.0;\n"
"}\n"
"float4 ps_main(VO i) : SV_Target {\n"
"  float4 R[16];\n"
"  int k;\n"
"  [unroll] for (k = 0; k < 16; k++) R[k] = float4(0, 0, 0, 0);\n"
"  float dp1 = 0, dp2 = 0;\n"
"  if (sflags[0] & 2) R[8] = stex(tx0, sm0, i.t0, 0);\n"
/* Texture shader dot products: DOTPRODUCT (0x11) keeps dot(T.xyz, N) for the
 * next stage; DOT_ST (9) samples its texture at (previous dot, own dot). N is
 * an earlier stage's texel, expanded per SET_DOT_RGBMAPPING. */
"  if (smode[1] == 17) { dp1 = dot(i.t1.xyz, dnorm(R[8], sdot[1])); R[9] = float4(0, 0, 0, 0); }\n"
"  else if (sflags[1] & 0x200000) R[9] = sbump(tx1, sm1, i.t1, 1, R[8]);\n"
"  else if (sflags[1] & 2) R[9] = stex(tx1, sm1, i.t1, 1);\n"
"  if (smode[2] == 17) { dp2 = dot(i.t2.xyz, dnorm(sinp[2] ? R[9] : R[8], sdot[2])); R[10] = float4(0, 0, 0, 0); }\n"
"  else if (smode[2] == 9) { float2 uv = float2(dp1, dot(i.t2.xyz, dnorm(sinp[2] ? R[9] : R[8], sdot[2])));\n"
"    R[10] = (sflags[2] & 1) ? tx2.Sample(sm2, uv) : float4(0, 0, 0, 1); }\n"
"  else if (sflags[2] & 0x200000) R[10] = sbump(tx2, sm2, i.t2, 2, sinp[2] ? R[9] : R[8]);\n"
"  else if (sflags[2] & 2) R[10] = stex(tx2, sm2, i.t2, 2);\n"
"  if (smode[3] == 9) { float4 nn = sinp[3] == 2 ? R[10] : (sinp[3] == 1 ? R[9] : R[8]);\n"
"    float2 uv = float2(dp2, dot(i.t3.xyz, dnorm(nn, sdot[3])));\n"
"    R[11] = (sflags[3] & 1) ? tx3.Sample(sm3, uv) : float4(0, 0, 0, 1); }\n"
"  else if (sflags[3] & 0x200000) R[11] = sbump(tx3, sm3, i.t3, 3, sinp[3] == 2 ? R[10] : (sinp[3] == 1 ? R[9] : R[8]));\n"
"  else if (sflags[3] & 2) R[11] = stex(tx3, sm3, i.t3, 3);\n"
"  R[4] = i.d0; R[5] = i.d1;\n"
"  float4 fc = float4(fogc.rgb, 1.0);\n"
"  if (fogp.w != 0.0) {\n"
"    float dd = i.fog.x, f; int fm = (int)fogp.z;\n"
"    if (fogp.w > 1.5 && isinf(dd)) f = (fm == 0x801 || fm == 0x802 || fm == 0x803) ? 0.0 : 1.0;\n"
"    else if (fm == 0x800 || fm == 0x802) { if (fm == 0x802) dd = abs(dd); f = fogp.x + exp2(dd * fogp.y * 16.0) - 1.5; }\n"
"    else if (fm == 0x801 || fm == 0x803) { if (fm == 0x803) dd = abs(dd); f = fogp.x + exp2(-dd * dd * fogp.y * fogp.y * 32.0) - 1.5; }\n"
"    else { if (fm == 0x804) dd = abs(dd); f = fogp.x + dd * fogp.y - 1.0; }\n"
"    fc.a = saturate(f);\n"
"  }\n"
"  R[3] = fc;\n"
"  R[12].a = R[8].a;\n"
"  float4 o;\n"
"  if (misc.w == 0) {\n"
"    o = ((atest.w != 0) ? R[8] : float4(1, 1, 1, 1)) * R[4];\n"
"  } else {\n"
"    [loop] for (k = 0; k < misc.x; k++) {\n"
"      CStage S = st[k];\n"
"      R[1] = S.c0; R[2] = S.c1;\n"
"      float3 A = crgb(S.cin.x, R), B = crgb(S.cin.y, R), C = crgb(S.cin.z, R), D = crgb(S.cin.w, R);\n"
"      float3 ab = (S.f1.y & 2) ? dot(A, B).xxx : A * B;\n"
"      float3 cd = (S.f1.y & 1) ? dot(C, D).xxx : C * D;\n"
"      int sel = misc.y ? (R[12].a >= 0.5) : (((int)(R[12].a * 255.0 + 0.5)) & 1);\n"
"      float3 sm = (S.f1.y & 4) ? (sel ? cd : ab) : ab + cd;\n"
"      int op = S.f1.z;\n"
"      float3 rab = float3(cop(ab.x, op), cop(ab.y, op), cop(ab.z, op));\n"
"      float3 rcd = float3(cop(cd.x, op), cop(cd.y, op), cop(cd.z, op));\n"
"      float3 rsm = float3(cop(sm.x, op), cop(sm.y, op), cop(sm.z, op));\n"
"      float a0 = calp(S.ain.x, R), a1 = calp(S.ain.y, R), a2 = calp(S.ain.z, R), a3 = calp(S.ain.w, R);\n"
"      float aab = a0 * a1, acd = a2 * a3;\n"
"      float asm_ = (S.f1.y & 8) ? (sel ? acd : aab) : aab + acd;\n"
"      int aop = S.f1.w;\n"
"      float ra0 = cop(aab, aop), ra1 = cop(acd, aop), ra2 = cop(asm_, aop);\n"
/* f2: dab dcd dsum; f3: aab acd asum b2a-flags */
"      if (S.f2.x) { R[S.f2.x].rgb = rab; if (S.f3.w & 2) R[S.f2.x].a = rab.b; }\n"
"      if (S.f2.y) { R[S.f2.y].rgb = rcd; if (S.f3.w & 1) R[S.f2.y].a = rcd.b; }\n"
"      if (S.f2.z) R[S.f2.z].rgb = rsm;\n"
"      if (S.f3.x) R[S.f3.x].a = ra0;\n"
"      if (S.f3.y) R[S.f3.y].a = ra1;\n"
"      if (S.f3.z) R[S.f3.z].a = ra2;\n"
"    }\n"
"    if (fin1.w == 0) {\n"
"      o = saturate(R[12]);\n"
"    } else {\n"
"      R[1] = ff0; R[2] = ff1;\n"
"      float3 E = crgb(fin1.x, R), F = crgb(fin1.y, R);\n"
"      R[15].rgb = E * F;\n"
"      R[14].rgb = R[5].rgb + R[12].rgb;\n"
"      if (misc.z) R[14].rgb = min(R[14].rgb, 1.0);\n"
"      float3 A = crgb(fin0.x, R), B = crgb(fin0.y, R), C = crgb(fin0.z, R), D = crgb(fin0.w, R);\n"
"      float3 a = saturate(A);\n"
"      o.rgb = saturate(a * B + (1.0 - a) * C + D);\n"
"      o.a = saturate(calp(fin1.z, R));\n"
"    }\n"
"  }\n"
"  if (atest.x) {\n"
"    int a8 = (int)(saturate(o.a) * 255.0 + 0.5), r = atest.z, f = atest.y & 15, okp = 1;\n"
"    if (f == 0) okp = 0; else if (f == 1) okp = a8 < r; else if (f == 2) okp = a8 == r;\n"
"    else if (f == 3) okp = a8 <= r; else if (f == 4) okp = a8 > r; else if (f == 5) okp = a8 != r;\n"
"    else if (f == 6) okp = a8 >= r;\n"
"    if (!okp) discard;\n"
"  }\n"
"  return o;\n"
"}\n"
"\n"
/* Clears and presents: a flat colour, and a textured full-screen triangle. */
"cbuffer CLC : register(b2) { float4 clear_color; };\n"
"float4 vs_quad(uint id : SV_VertexID) : SV_Position {\n"
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * float2(2, -2) + float2(-1, 1), 0, 1);\n"
"}\n"
"float4 ps_clear(float4 p : SV_Position) : SV_Target { return clear_color; }\n"
"struct PV { float4 pos:SV_Position; float2 uv:TEXCOORD0; };\n"
"PV vs_present(uint id : SV_VertexID) {\n"
"  PV o; float2 p = float2((id << 1) & 2, id & 2);\n"
"  o.pos = float4(p * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = p * clear_color.xy; return o;\n"
"}\n"
/* Picture adjustments on the way to the window (b3): post.x = brightness
 * (gamma, 1 = original), post.y = sharpening, post.z = colour saturation. */
"cbuffer POSTC : register(b3) { float4 post; float4 look; float4 look2; float4 shade; float4 light; float4 hdr; };\n"
/* (Claude completo-9, 2026-12-12, issue #9) The title's full-screen quads
 * start and end on pixel centres (0.5 after the 1/16 snap): on the Xbox that
 * covers the whole first column and row, but at a higher internal resolution
 * the edge falls in the middle of the first pixel's block and the outer half
 * of it is never painted. It kept black or stale colour, a thin line down the
 * left of the picture (on the LucasArts logo, a grey one at 4K) and along the
 * top. The picture is read no nearer its edges than one of the title's
 * pixels: the outermost pixel repeats its neighbour's inner half.
 * post.w = 0 (RECOMP_FIX_PRESENT_EDGE=0): as before. */
"float2 present_uv(float2 uv) {\n"
"  if (post.w <= 0) return uv;\n"
"  float2 g = clear_color.xy / float2(640, 480);\n"
"  return clamp(uv, g, clear_color.xy - g);\n"
"}\n"
/* every tap of the present filters (the downsample, sharpening, FXAA) goes
 * through it, not only the centre: an offset tap read the unpainted edge. */
"float3 tx_p(float2 uv) { return tx0.SampleLevel(sm0, present_uv(uv), 0).rgb; }\n"
"float3 sharp_apply(float3 c, float3 n, float3 s, float3 w, float3 e) {\n"
"  float3 mn = min(c, min(min(n, s), min(w, e))), mx = max(c, max(max(n, s), max(w, e)));\n"
"  float3 amp = saturate(min(mn, 1.0 - mx) / max(mx, 1e-4));\n"     /* CAS-style: less where contrast is already high */
"  float3 k = sqrt(amp) * post.y * 0.25;\n"
"  return clamp(c + k * (4.0 * c - n - s - w - e), mn, mx);\n"
"}\n"
"float3 post_sharp(float3 c, float2 uv) {\n"
"  if (post.y <= 0) return c;\n"
"  float2 rc = clear_color.zw;\n"
"  float3 n = tx_p(uv + float2(0, -rc.y)), s = tx_p(uv + float2(0, rc.y));\n"
"  float3 w = tx_p(uv + float2(-rc.x, 0)), e = tx_p(uv + float2(rc.x, 0));\n"
"  return sharp_apply(c, n, s, w, e);\n"
"}\n"
/* (1.9) A picture drawn larger than the window (a high internal
 * resolution): each window pixel the mean of the texels it covers (up to
 * 8 x 8 bilinear taps, 16 x 16 texels), not one bilinear tap of them --
 * which left most texels unseen and the edges as jagged as at 1x.
 * f: texels per window pixel, across and down. */
"float2 ds_foot(float2 uv) { return float2(abs(ddx(uv.x)), abs(ddy(uv.y))) / clear_color.zw; }\n"
"float3 ds_fetch(float2 uv, float2 f) {\n"
"  if (max(f.x, f.y) <= 1.5) return tx_p(uv);\n"
"  int nx = clamp((int)ceil(f.x * 0.5), 1, 8), ny = clamp((int)ceil(f.y * 0.5), 1, 8);\n"
"  float3 a = 0;\n"
"  [loop] for (int y = 0; y < ny; y++) [loop] for (int x = 0; x < nx; x++)\n"
"    a += tx_p(uv + (float2((x + 0.5) / nx, (y + 0.5) / ny) - 0.5) * f * clear_color.zw);\n"
"  return a / (nx * ny);\n"
"}\n"
"float3 ds_present(float2 uv, float2 f) {\n"
"  float3 c = ds_fetch(uv, f);\n"
"  if (post.y > 0) {\n"
"    float2 st = f * clear_color.zw;\n"
"    c = sharp_apply(c, ds_fetch(uv - float2(0, st.y), f), ds_fetch(uv + float2(0, st.y), f), ds_fetch(uv - float2(st.x, 0), f), ds_fetch(uv + float2(st.x, 0), f));\n"
"  }\n"
"  return c;\n"
"}\n"
/* (1.9.7) the colour looks (as Athelas', MIT): look = contrast, pivot, saturation, vibrance; look2 = gamma, strength;
 * a tint over the shadows and one over the lights. hdr.x on: the picture to linear light for an scRGB swap chain,
 * normal scenes at paper white (hdr.y) and the brightest tops raised towards the screen's peak (hdr.z times it) */
"float3 post_look(float3 c) {\n"
"  if (look2.y <= 0) return c;\n"
"  float3 in0 = saturate(c);\n"
"  float3 x = look.y + (pow(in0, look2.x) - look.y) * look.x;\n"
"  x = max(x, 0);\n"
"  x = lerp(x, 0.9 + 0.1 * (1 - 2 / (exp(min((x - 0.9) / 0.05, 60)) + 1)), step(0.9, x));\n"
"  float l = dot(x, float3(0.2126, 0.7152, 0.0722));\n"
"  float mx = max(x.r, max(x.g, x.b)), mn = min(x.r, min(x.g, x.b));\n"
"  float sat = look.z * (1 + look.w * (1 - (mx - mn) / (mx + 1e-4)));\n"
"  float ws = (1 - l) * min(l * 6, 1);\n"
"  float3 v = l + (x - l) * sat + ws * shade.rgb + l * light.rgb;\n"
"  return lerp(in0, saturate(v), look2.y);\n"
"}\n"
"float3 post_hdr(float3 c) {\n"
"  if (hdr.x <= 0) return c;\n"
"  float3 lin = pow(saturate(c), 2.2);\n"
"  float mx = max(lin.r, max(lin.g, lin.b));\n"
"  float s = saturate((mx - 0.6) / 0.4);\n"
"  lin *= 1 + (hdr.z - 1) * s * s * s;\n"
"  return lin * hdr.y;\n"
"}\n"
"float3 post_grade(float3 c) {\n"
"  c = saturate(c);\n"
"  [branch] if (post.x == 1 && post.z == 1 && look2.y <= 0 && hdr.x <= 0) return c;\n"
"  c = pow(c, 1.0 / post.x);\n"
"  float l = dot(c, float3(0.299, 0.587, 0.114));\n"
"  return post_hdr(post_look(saturate(lerp(l.xxx, c, post.z))));\n"
"}\n"
"float4 ps_present(PV i) : SV_Target {\n"
"  float2 f = ds_foot(i.uv), uv = present_uv(i.uv);\n"
"  if (max(f.x, f.y) > 1.5) return float4(post_grade(ds_present(uv, f)), 1);\n"
"  float3 c = tx0.Sample(sm0, uv).rgb; return float4(post_grade(post_sharp(c, uv)), 1);\n"
"}\n"
"float4 ps_copy(PV i) : SV_Target { return tx0.Sample(sm0, i.uv); }\n"
/* The crawl's side panels extend the stars without duplicating its gold
 * logo or letters when they touch the original frame. */
"float3 menu_edge_sample(float2 uv, bool crawl) {\n"
"  float3 c = tx0.SampleLevel(sm0, uv, 0).rgb;\n"
"  if (crawl && c.r > c.b * 1.25 + 0.015 && c.g > c.b * 1.2 + 0.012) return 0;\n"
"  return c;\n"
"}\n"
/* Issue #11 (2026-12-08): the menus' side panels mirrored the picture's outer
 * tenth and repeated it 10% up and down, so anything moving near the edge
 * (the LucasArts logo flying in, the Select Mission panels) came out twice,
 * mirrored and in steps. They are now a soft light from the picture's
 * outer columns only: blurred over a fifth of its height, the same across
 * the panel and fading out towards the screen's edge, so no shape can be
 * copied. The columns are 26 to 54 pixels in: the menus are drawn inside the
 * TV safe area, with about 23 black pixels on each side (measured on the main
 * menu), and nearer columns gave black panels. The samples stay a texel and
 * a half inside the 640x480 picture (the surface around it may hold something
 * else). The opening crawl keeps its starfield extension.
 *
 * The light is the same across a row, so it is worked out once per row and
 * side: ps_menu_glow draws it into a 2x480 strip (column 0 the left side,
 * column 1 the right) before the panels, and each panel pixel reads that strip
 * and one texel of the picture's edge, 2 samples instead of 39. In the strip
 * the taps are 2 texels of the drawn surface apart, each on the line between
 * two texels, so the bilinear samples cover every row and a thin highlight
 * gives a smooth light instead of stripes. 7 columns from 26 to 54 pixels in.
 * At the join the panel starts from the picture's own edge colour and turns
 * into the light within 8% of its width, so there is no hard seam where a
 * lit picture meets the light, or where the light meets a black margin. */
"float4 ps_menu_glow(PV i) : SV_Target {\n"
"  bool right = i.pos.x > 1;\n"
"  float2 scale = clear_color.xy;\n"
"  float2 lo = 1.5 * abs(clear_color.zw) / scale;\n"
"  float texel = abs(clear_color.w) / scale.y;\n"
"  int n = (int)min(ceil(0.05 / texel), 256);\n"
"  float y0 = floor(i.pos.y / 480 / texel + 0.5) * texel;\n"
"  float3 sum = 0; float wsum = 0;\n"
"  [loop] for (int k = -n; k <= n; k++) {\n"
"    float w = n + 1 - abs(k);\n"
"    float y = clamp(y0 + 2 * k * texel, lo.y, 1 - lo.y);\n"
"    [unroll] for (int j = 0; j < 7; j++) {\n"
"      float x = max(lo.x, 0.04 + j * (0.044 / 6));\n"
"      sum += w * tx0.SampleLevel(sm0, float2(right ? 1 - x : x, y) * scale, 0).rgb;\n"
"      wsum += w;\n"
"    }\n"
"  }\n"
"  return float4(sum / wsum, 1);\n"
"}\n"
"float4 menu_edge(PV i, bool right) {\n"
"  float2 xy = i.uv / clear_color.xy;\n"
"  float d = saturate(right ? xy.x : 1 - xy.x);\n"
"  float2 scale = clear_color.xy;\n"
"  bool crawl = clear_color.w < 0;\n"
"  if (!crawl) {\n"
"    float2 lo = 1.5 * abs(clear_color.zw) / scale;\n"
"    float y = clamp(xy.y, lo.y, 1 - lo.y);\n"
"    float3 edge = tx0.SampleLevel(sm0, float2(right ? 1 - lo.x : lo.x, y) * scale, 0).rgb;\n"
"    float3 glow = tx1.SampleLevel(sm0, float2(right ? 0.75 : 0.25, saturate(xy.y)), 0).rgb * 0.55;\n"
"    float3 c = lerp(edge, glow, smoothstep(0.0, 0.08, d)) * (1 - smoothstep(0.0, 1.0, d));\n"
"    return float4(post_grade(c), 1);\n"
"  }\n"
"  float x = right ? 1 - d * 0.10 : d * 0.10;\n"
"  float y = saturate(xy.y);\n"
"  float3 edge = menu_edge_sample(float2(x, y) * scale, crawl);\n"
"  float3 blur = (menu_edge_sample(float2(x, saturate(y - 0.10)) * scale, crawl) +\n"
"                 menu_edge_sample(float2(x, saturate(y + 0.10)) * scale, crawl) + edge) / 3;\n"
"  return float4(post_grade(lerp(edge, blur, smoothstep(0.0, 0.8, d)) * (1 - 0.80 * d)), 1);\n"
"}\n"
"float4 ps_menu_left(PV i) : SV_Target { return menu_edge(i, false); }\n"
"float4 ps_menu_right(PV i) : SV_Target { return menu_edge(i, true); }\n"
/* (1.9.7) the overlays (F10 panel, notes, banner) on an HDR screen: at paper white, as the picture's normal scenes */
"float4 ps_menu(PV i) : SV_Target { float4 c = tx0.Sample(sm0, i.uv); if (hdr.x > 0) c.rgb = pow(saturate(c.rgb), 2.2) * hdr.y; return c; }\n"
/* (1.9) MSAA: a multisampled zeta surface's depth, one sample, into the
 * plain one the title samples as a texture */
"Texture2DMS<float> txms : register(t7);\n"
"float ps_zres(PV i) : SV_Depth { return txms.Load(int2(i.pos.xy), 0); }\n"
"Texture2DMS<uint2> txst : register(t8);\n"
"uint ps_sres(PV i) : SV_StencilRef { return txst.Load(int2(i.pos.xy), 0).g; }\n"
"void ps_sres_bit(PV i) {\n"
"  if (!(txst.Load(int2(i.pos.xy), 0).g & (uint)clear_color.x)) discard;\n"
"}\n"
/* (co-op markers) the depth at up to four points of the frame's zeta surface, one per pixel of a 4x1 target: what
 * the title drew in front of a hero's head there (xbox_zprobe_req, gpu_zprobe) */
"cbuffer ZPC : register(b4) { float4 zp_pt[2]; };\n"
"Texture2D<float> zp_tex : register(t6);\n"
"float ps_zprobe(PV i) : SV_Target { int k = (int)i.pos.x; float2 p = k == 0 ? zp_pt[0].xy : k == 1 ? zp_pt[0].zw : k == 2 ? zp_pt[1].xy : zp_pt[1].zw;\n"
"  return zp_tex.Load(int3(int2(p), 0)); }\n"
/* (1.9.3) Character shadow repair (see shadow_hook in nv2a_d3d11.inc): the
 * shadow's stencil as a mask, closed (dilated, then eroded, one axis at a
 * time: clear_color.x the radius, .y the axis) -- the mask carries the
 * shadow's strength (the picture's alpha, which the volume passes write) --
 * and put back into the stencil and the alpha. */
"Texture2D<float> shm0 : register(t0);\n"
"Texture2D<float> shm1 : register(t1);\n"
"Texture2D<float4> shpic : register(t2);\n"
"float4 ps_sh_one(float4 p : SV_Position) : SV_Target { return max(shpic.Load(int3(p.xy, 0)).a, 1.0 / 255.0); }\n"
"float4 ps_sh_dil(float4 p : SV_Position) : SV_Target {\n"
"  int2 q = int2(p.xy), d = clear_color.y > 0.5 ? int2(0, 1) : int2(1, 0); int r = (int)clear_color.x; float m = 0;\n"
"  [loop] for (int i = -r; i <= r; i++) m = max(m, shm0.Load(int3(q + d * i, 0)));\n"
"  return m;\n"
"}\n"
"float4 ps_sh_ero(float4 p : SV_Position) : SV_Target {\n"
"  int2 q = int2(p.xy), d = clear_color.y > 0.5 ? int2(0, 1) : int2(1, 0); int r = (int)clear_color.x; float m = 1;\n"
"  [loop] for (int i = -r; i <= r; i++) m = min(m, shm0.Load(int3(q + d * i, 0)));\n"
"  return m;\n"
"}\n"
"float4 ps_sh_down(float4 p : SV_Position) : SV_Target {\n"
"  int d = max((int)clear_color.z, 1); int2 b = int2(p.xy) * d; float m = 0;\n"
"  [loop] for (int y = 0; y < d; y++) [loop] for (int x = 0; x < d; x++) m = max(m, shm0.Load(int3(b + int2(x, y), 0)));\n"
"  return m;\n"
"}\n"
"float4 ps_sh_fill(float4 p : SV_Position) : SV_Target {\n"
"  float c = shm1.Load(int3(int2(p.xy) / max((int)clear_color.z, 1), 0));\n"
"  if (c < 0.5 / 255.0) discard;\n"
"  return float4(0, 0, 0, c);\n"
"}\n"
"PV vs_blit(uint id : SV_VertexID) {\n"
"  PV o; float2 p = float2((id << 1) & 2, id & 2);\n"
"  o.pos = float4(p * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = clear_color.zw + p * clear_color.xy; return o;\n"
"}\n"
/* FXAA (the classic small variant) on the finished frame; clear_color.zw is
 * one source texel in uv units. */
"float fx_luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
"float4 ps_fxaa(PV i) : SV_Target {\n"
"  float2 rc = clear_color.zw, uv = present_uv(i.uv);\n"
"  float2 f = ds_foot(i.uv);\n"
"  if (max(f.x, f.y) > 1.5) return float4(post_grade(ds_present(uv, f)), 1);\n"   /* (drawn larger: smoothed already) */
"  float3 nw = tx_p(uv + float2(-1, -1) * rc);\n"
"  float3 ne = tx_p(uv + float2( 1, -1) * rc);\n"
"  float3 sw = tx_p(uv + float2(-1,  1) * rc);\n"
"  float3 se = tx_p(uv + float2( 1,  1) * rc);\n"
"  float3 m  = tx_p(uv);\n"
"  [branch] if (all(nw == m) && all(ne == m) && all(sw == m) && all(se == m)) return float4(post_grade(m), 1);\n"
"  float lnw = fx_luma(nw), lne = fx_luma(ne), lsw = fx_luma(sw), lse = fx_luma(se), lm = fx_luma(m);\n"
"  float lmin = min(lm, min(min(lnw, lne), min(lsw, lse)));\n"
"  float lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));\n"
"  float2 dir = float2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));\n"
"  float red = max((lnw + lne + lsw + lse) * (0.25 / 8.0), 1.0 / 128.0);\n"
"  float rmin = 1.0 / (min(abs(dir.x), abs(dir.y)) + red);\n"
"  dir = clamp(dir * rmin, -8.0, 8.0) * rc;\n"
"  float3 a = 0.5 * (tx_p(uv + dir * (1.0 / 3.0 - 0.5)) + tx_p(uv + dir * (2.0 / 3.0 - 0.5)));\n"
"  float3 b = a * 0.5 + 0.25 * (tx_p(uv - dir * 0.5) + tx_p(uv + dir * 0.5));\n"
"  float lb = fx_luma(b);\n"
"  float3 r = (lb < lmin || lb > lmax) ? a : b;\n"
"  if (post.y > 0) r = clamp(r + post.y * 0.3 * (r - 0.25 * (nw + ne + sw + se)), min(m, min(min(nw, ne), min(sw, se))), max(m, max(max(nw, ne), max(sw, se))));\n"
"  return float4(post_grade(r), 1);\n"
"}\n";

#endif
