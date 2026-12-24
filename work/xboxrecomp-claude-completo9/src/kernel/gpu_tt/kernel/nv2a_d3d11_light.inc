/* nv2a_d3d11_light.inc -- optional lighting on the finished 3D picture
 * (Claude completo-9, 2026-12-22). Off by default: with both options at 0
 * nothing here runs and the picture is the console's.
 *
 *   RECOMP_GFX_CONTACT=0..3  contact shadows: corners, folds and the ground
 *                            under things get darker (ambient occlusion from
 *                            the depth buffer)
 *   RECOMP_GFX_GLOW=0..3     bright things (sabers, blaster bolts, lamps,
 *                            windows) spread a soft light around them
 *   RECOMP_GFX_BOUNCE=0..3   bright things light what is near them: the ground,
 *                            the walls and the characters, each by its slope
 *   RECOMP_GFX_REFLECT=0..3  (0.6.0) polished floors mirror what stands on
 *                            them, softly; only in the levels whose floor is
 *                            metal or stone (xbox_floor_shine)
 *
 * It runs once a frame, on the frame-sized colour surface, right before the
 * first 2D draw that follows the 3D ones, so the HUD and texts stay as they
 * are; with no 2D draw, just before the picture is shown.
 *
 * The distance of each pixel comes from the title's own fixed-function
 * matrix: its rows give screen x, y, depth and w of a vertex, and depth is
 * A - B / w, so A, B and the lens follow from one matrix exactly.
 *
 * Tuning (tests): RECOMP_LIGHT_RADIUS, _BIAS, _FADE, _REACH (title units);
 * RECOMP_LIGHT_VIEW=1 shows the shadows alone, 2 the glow, 3 the bounced light, 4 the reflections,
 * RECOMP_LIGHT_FLOOR=0..100 the polish of the floor instead of the level's,
 * RECOMP_LIGHT_LOG=1 prints the lens and where the pass ran. */

static const char s_light_src[] =
"cbuffer L : register(b5) { float4 lens; float4 mid; float4 size; float4 ao; float4 glow; float4 dir; float4 up; };\n"
/* lens: A, B, 1/fx, 1/fy   mid: centre x, y (pixels), fx, frame odd
 * size: pw, ph, dd, view   ao: radius, bias, strength, fade
 * glow: threshold, strength, -, -   dir: blur step x, y (uv), reach, -
 * up: the world's up seen from the camera, strength of the reflections */
"Texture2D<float> zt : register(t10); Texture2D<float4> ct : register(t11); Texture2D<float4> g2 : register(t12); Texture2D pic : register(t13);\n"
"SamplerState ls : register(s10);\n"
"struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
"V vs(uint id : SV_VertexID) { V o; float2 p = float2((id << 1) & 2, id & 2); o.uv = p; o.pos = float4(p * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
"float dist(int2 q) { q = clamp(q, int2(0, 0), int2(size.xy) - 1); return lens.y / max(lens.x - zt.Load(int3(q, 0)), 1e-7); }\n"
"float3 at(int2 q) { q = clamp(q, int2(0, 0), int2(size.xy) - 1); float w = dist(q); return float3((float2(q) + 0.5 - mid.xy) * lens.zw * w, w); }\n"
"float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
/* Ambient occlusion at 1/dd of the size: r = open, g = distance. Ground truth
 * ambient occlusion (Jimenez and others, 2016): in three planes through the
 * line of sight the horizon is looked for on both sides, and what is left open
 * between the two is integrated, weighted by the slope of the surface. A flat
 * surface comes out exactly open. */
"float2 ps_ao(V i) : SV_Target {\n"
"  int2 q = int2(i.pos.xy) * (int)size.z + (int)size.z / 2; float3 p = at(q);\n"
"  if (p.z >= ao.w || zt.Load(int3(q, 0)) >= 0.999999) return float2(1, p.z);\n"
"  float3 l = p - at(q - int2(1, 0)), r = at(q + int2(1, 0)) - p, u = p - at(q - int2(0, 1)), d = at(q + int2(0, 1)) - p;\n"
"  float3 dx = abs(l.z) < abs(r.z) ? l : r, dy = abs(u.z) < abs(d.z) ? u : d;\n"
"  float3 n = cross(dy, dx); n *= 1 / max(length(n), 1e-12); if (dot(n, p) > 0) n = -n;\n"
"  float3 e = -normalize(p); float rad = ao.x, px = clamp(rad * mid.z / p.z, 4, size.y * 0.2), sum = 0; rad = max(rad, 4 * p.z / mid.z);\n"
"  int2 g4 = int2(i.pos.xy) & 3; float r1 = ((((g4.x + g4.y) & 3) << 2) + g4.x + 0.5) / 16.0, r2 = (((g4.y - g4.x) & 3) + 0.5) / 4.0; /* the 4 x 4 blur sees every angle once */\n"
"  [loop] for (int k = 0; k < 3; k++) {\n"
"    float s, c; sincos((k + r1) * 1.0471976, s, c);\n"
"    float3 w = float3(c, s, 0), o = w - dot(w, e) * e, ax = normalize(cross(o, e)), pn = n - ax * dot(n, ax);\n"
"    float ln = max(length(pn), 1e-4), cn = saturate(dot(pn, e) / ln), g = (dot(o, pn) < 0 ? -1 : 1) * acos(cn);\n"
"    float2 low = float2(cos(g + 1.5707963), cos(g - 1.5707963)), h = low;\n"
"    [loop] for (int j = 0; j < 5; j++) {\n"
"      float t = (j + r2) / 5; t = t * t; float2 f = float2(c, s) * (t * px + size.z);\n"
"      float3 a = at(q + int2(round(f))) - p, b = at(q - int2(round(f))) - p; float2 m = max(float2(length(a), length(b)), 1e-6);\n"
"      float2 v = float2(dot(a, e), dot(b, e)) / m - ao.y * p.z / m; float2 k1 = saturate((1 - m / rad) * 1.6);\n"
"      h = max(h, lerp(low, v, k1));\n"
"    }\n"
"    float h0 = -acos(clamp(h.y, -1, 1)), h1 = acos(clamp(h.x, -1, 1));\n"
"    sum += ln * ((cn + 2 * h0 * sin(g) - cos(2 * h0 - g)) + (cn + 2 * h1 * sin(g) - cos(2 * h1 - g))) * 0.25;\n"
"  }\n"
"  float o1 = pow(clamp(sum / 3, 0.02, 1), ao.z);\n"
"  return float2(lerp(o1, 1, smoothstep(ao.w * 0.5, ao.w, p.z)), p.z);\n"
"}\n"
/* 4 x 4 blur that stops at edges; what shines by itself (ct: the picture) is not darkened */
"float2 ps_blur(V i) : SV_Target {\n"
"  int2 q = int2(i.pos.xy), m; g2.GetDimensions(m.x, m.y); float2 c = g2.Load(int3(q, 0)).rg; float s = 0, w = 0;\n"
"  [loop] for (int y = -2; y < 2; y++) [loop] for (int x = -2; x < 2; x++) {\n"
"    float2 t = g2.Load(int3(clamp(q + int2(x, y), int2(0, 0), m - 1), 0)).rg; float k = saturate(1 - abs(t.g - c.g) / (0.04 * c.g + 1e-6)) + 1e-4;\n"
"    s += t.r * k; w += k; }\n"
"  float3 l = ct.Load(int3(q * (int)size.z + (int)size.z / 2, 0)).rgb;\n"
"  return float2(lerp(s / w, 1, smoothstep(0.65, 0.95, max(l.r, max(l.g, l.b)))), c.g);\n"
"}\n"
/* the bright part of the picture, small */
"float4 ps_bright(V i) : SV_Target {\n"
"  float3 s = 0; float2 st = dir.xy;\n"
"  [loop] for (int y = 0; y < 4; y++) [loop] for (int x = 0; x < 4; x++) {\n"
"    float3 c = ct.SampleLevel(ls, i.uv + (float2(x, y) - 1.5) * 0.25 * st, 0).rgb; float m = max(c.r, max(c.g, c.b));\n"
"    float k = saturate((m - glow.x) / max(1 - glow.x, 1e-3)); s += c * k * k; }\n"
"  return float4(s / 16, 1);\n"
"}\n"
/* what lights its surroundings, small. The heart of a saber is white and only
 * its halo has the colour, so the colour is looked for a little further out.
 * The sky and what is too far away do not count: they would turn into lamps
 * hanging next to whatever is in front of them. */
"float4 ps_shine(V i) : SV_Target {\n"
"  float3 s = 0, h = 0; float2 st = dir.xy; float b = 0, w = 0;\n"
"  [loop] for (int y = 0; y < 4; y++) [loop] for (int x = 0; x < 4; x++) {\n"
"    float2 o = (float2(x, y) - 1.5) * st; float3 c = ct.SampleLevel(ls, i.uv + o * 0.25, 0).rgb; float m = max(c.r, max(c.g, c.b));\n"
"    float k = saturate((m - glow.x) / max(1 - glow.x, 1e-3));\n"
"    int2 q = int2((i.uv + o * 0.25) * size.xy); if (dist(q) >= ao.w || zt.Load(int3(q, 0)) >= 0.999999) k = 0;\n"
"    s += c * k * k; b += m * k * k;\n"
"    c = ct.SampleLevel(ls, i.uv + o * 1.5, 0).rgb; m = max(c.r, max(c.g, c.b)); k = (m - min(c.r, min(c.g, c.b))) * m * m; h += c * k; w += k; }\n"
"  float m2 = max(h.r, max(h.g, h.b)); h = m2 > 1e-4 ? h / m2 : 1;\n"
"  return float4(lerp(s, h * h * b, saturate(w * 3)) / 16, 1);\n"
"}\n"
"float4 ps_gauss(V i) : SV_Target {\n"
"  static const float w[5] = { 0.2026, 0.1790, 0.1240, 0.0672, 0.0285 }; float3 s = ct.SampleLevel(ls, i.uv, 0).rgb * w[0];\n"
"  [loop] for (int k = 1; k < 5; k++) s += (ct.SampleLevel(ls, i.uv + dir.xy * k, 0).rgb + ct.SampleLevel(ls, i.uv - dir.xy * k, 0).rgb) * w[k];\n"
"  return float4(s, 1);\n"
"}\n"
/* onto the picture. Shadows: it is multiplied by alpha. Glow: a screen blend,
 * channel by channel, so a fire keeps its colours. */
"float4 ps_mix(V i, uniform bool wa, uniform bool wg) {\n"
"  float o = 1; float3 b = 0;\n"
"  if (wa) {\n"
"    int2 q = int2(i.pos.xy); float z = dist(q), s = 0, w = 0; float2 h = i.pos.xy / size.z - 0.5; int2 a = int2(floor(h)), m; float2 f = h - a; g2.GetDimensions(m.x, m.y);\n"
"    [loop] for (int k = 0; k < 4; k++) { int2 e = int2(k & 1, k >> 1); float2 t = g2.Load(int3(clamp(a + e, int2(0, 0), m - 1), 0)).rg;\n"
"      float v = (e.x ? f.x : 1 - f.x) * (e.y ? f.y : 1 - f.y) * (saturate(1 - abs(t.g - z) / (0.06 * z + 1e-6)) + 1e-4); s += t.r * v; w += v; }\n"
"    o = s / max(w, 1e-6);\n"
"  }\n"
"  if (wg) b = ct.SampleLevel(ls, i.uv, 0).rgb;\n"
"  if (size.w == 1) return float4(o, o, o, 0);\n"
"  if (size.w >= 2) return float4(b, 0);\n"
"  return float4(saturate(b), o);\n"
"}\n"
"float4 ps_mix_a(V i) : SV_Target { return ps_mix(i, true, false); }\n"
"float4 ps_mix_g(V i) : SV_Target { return ps_mix(i, false, true); }\n"
/* Bounced light at 1/dd of the size, distance in alpha. ct: what shines, small
 * and blurred, so that a thin saber is not missed between two samples. A saber
 * or a flame leaves no depth, so what shines is taken to be no further than
 * what it lights. */
"float4 ps_bounce(V i) : SV_Target {\n"
"  int2 q = int2(i.pos.xy) * (int)size.z + (int)size.z / 2; float3 p = at(q);\n"
"  if (p.z >= ao.w || zt.Load(int3(q, 0)) >= 0.999999) return float4(0, 0, 0, p.z);\n"
"  int st = max(1, (int)size.z / 2);\n"
"  float3 l = p - at(q - int2(st, 0)), r = at(q + int2(st, 0)) - p, u = p - at(q - int2(0, st)), d = at(q + int2(0, st)) - p;\n"
"  float3 dx = abs(l.z) < abs(r.z) ? l : r, dy = abs(u.z) < abs(d.z) ? u : d;\n"
"  float3 n = cross(dy, dx); n *= 1 / max(length(n), 1e-12); if (dot(n, p) > 0) n = -n;\n"
"  float R = dir.z, px = clamp(R * mid.z / p.z, 8, size.y * 0.45), wr = px * p.z / mid.z; float3 sum = 0;\n"
"  float rot = 6.2831853 * frac(52.9829189 * frac(dot(floor(i.pos.xy), float2(0.06711056, 0.00583715))));\n"
"  [loop] for (int k = 0; k < 40; k++) {\n"
"    float t = (k + 0.5) / 40, an = rot + k * 2.3999632; float s, c; sincos(an, s, c); float2 o = i.pos.xy * size.z + float2(c, s) * t * px;\n"
"    if (any(o < 0) || any(o >= size.xy)) continue;\n"
"    float3 e = ct.SampleLevel(ls, o / size.xy, 0).rgb; if (max(e.r, max(e.g, e.b)) < 0.002) continue;\n"
"    float z = dist(int2(o)); z = clamp(z, p.z - wr, p.z - 0.15 * R); float3 v = float3((o - mid.xy) * lens.zw * z, z) - p; float vv = dot(v, v);\n"
"    float f = saturate(1 - vv / (1.2 * R * R)); sum += e * t * f * f * saturate(dot(v, n) / sqrt(vv + 1e-9) * 0.85 + 0.15) / (0.12 + vv / (R * R));\n"
"  }\n"
"  return float4(sum / 40 * (1 - smoothstep(ao.w * 0.5, ao.w, p.z)), p.z);\n"
"}\n"
/* a blur of 9 along dir.xy (pixels of it) that stops at edges */
"float4 ps_smooth(V i) : SV_Target {\n"
"  int2 q = int2(i.pos.xy), m; g2.GetDimensions(m.x, m.y); float4 c = g2.Load(int3(q, 0)); float3 s = 0; float w = 0;\n"
"  [loop] for (int k = -4; k <= 4; k++) { float4 t = g2.Load(int3(clamp(q + int2(dir.xy) * k, int2(0, 0), m - 1), 0));\n"
"    float g = saturate(1 - abs(t.a - c.a) / (0.05 * c.a + 1e-6)) * (1 - abs(k) * 0.15) + 1e-4; s += t.rgb * g; w += g; }\n"
"  return float4(s / w, c.a);\n"
"}\n"
/* What a polished floor mirrors, at 1/dd of the size, distance in alpha. The
 * ray leaves the plane of the floor, not each polygon, and is followed over
 * the picture; where it ends outside the picture there is nothing to show and
 * it fades out before. What it does not meet is far away: the last colour. */
"float4 ps_refl(V i) : SV_Target {\n"
"  int2 q = int2(i.pos.xy) * (int)size.z + (int)size.z / 2; float3 p = at(q);\n"
"  if (p.z >= ao.w || zt.Load(int3(q, 0)) >= 0.999999) return float4(0, 0, 0, p.z);\n"
"  int st = max(1, (int)size.z / 2);\n"
"  float3 l = p - at(q - int2(st, 0)), r = at(q + int2(st, 0)) - p, u = p - at(q - int2(0, st)), d = at(q + int2(0, st)) - p;\n"
"  float3 dx = abs(l.z) < abs(r.z) ? l : r, dy = abs(u.z) < abs(d.z) ? u : d;\n"
"  float3 n = cross(dy, dx); n *= 1 / max(length(n), 1e-12); if (dot(n, p) > 0) n = -n;\n"
"  float flat = smoothstep(0.96, 0.99, dot(n, up.xyz)); if (flat <= 0) return float4(0, 0, 0, p.z);\n"
"  float3 e = normalize(p), o = reflect(e, up.xyz); float a = 1 - saturate(-dot(e, up.xyz));\n"
"  float r1 = frac(52.9829189 * frac(dot(floor(i.pos.xy), float2(0.06711056, 0.00583715)))), t0 = 0, t = 0.03, hit = 0; float2 s = 0;\n"
"  [loop] for (int k = 0; k < 32; k++) {\n"
"    t = 0.02 * p.z * (pow(1.19, k + r1) - 0.9); float3 v = p + o * t; if (v.z < 0.05) break;\n"
"    float2 c = v.xy / (lens.zw * v.z) + mid.xy; if (any(c < 0) || any(c >= size.xy)) break;\n"
"    s = c; float z = dist(int2(c)), th = 0.12 + (t - t0) * 1.5;\n"
"    if (z < v.z - 0.002 * v.z && z > v.z - th) { hit = 1; break; }\n"
"    t0 = t; }\n"
"  if (hit > 0) [loop] for (int j = 0; j < 5; j++) { float m = (t0 + t) * 0.5; float3 v = p + o * m; float2 c = v.xy / (lens.zw * v.z) + mid.xy;\n"
"    if (dist(int2(c)) < v.z - 0.002 * v.z) { t = m; s = c; } else t0 = m; }\n"
"  float2 g = s / size.xy, b = smoothstep(0, float2(0.06, 0.12), g) * smoothstep(0, float2(0.06, 0.12), 1 - g);\n"
"  float k2 = flat * b.x * b.y * (0.3 + 0.7 * a * a * a) * (hit > 0 ? 1 : 0.6) * (1 - smoothstep(ao.w * 0.5, ao.w, p.z));\n"
"  return float4(min(ct.SampleLevel(ls, g, 0).rgb, 1) * k2, p.z);\n"
"}\n"
/* the reflection over its floor: the grain and the joints of the floor (pic)
 * let more or less of it through */
"float4 ps_wet(V i) : SV_Target {\n"
"  int2 q = int2(i.pos.xy); float z = dist(q), w = 0; float3 s = 0; float2 h = i.pos.xy / size.z - 0.5; int2 a = int2(floor(h)), m; float2 f = h - a; g2.GetDimensions(m.x, m.y);\n"
"  [loop] for (int k = 0; k < 4; k++) { int2 e = int2(k & 1, k >> 1); float4 t = g2.Load(int3(clamp(a + e, int2(0, 0), m - 1), 0));\n"
"    float v = (e.x ? f.x : 1 - f.x) * (e.y ? f.y : 1 - f.y) * (saturate(1 - abs(t.a - z) / (0.06 * z + 1e-6)) + 1e-4); s += t.rgb * v; w += v; }\n"
"  s *= up.w / max(w, 1e-6); if (size.w == 4) return float4(s, 0);\n"
"  float3 p = pic.Load(int3(q, 0)).rgb; float y = luma(p);\n"
"  return float4(s * (0.45 + 1.4 * sqrt(y)) * (1 - smoothstep(0.5, 0.95, y)), 0);\n"
"}\n"
/* the light over the surface it falls on: its colour from the picture (pic) */
"float4 ps_lit(V i) : SV_Target {\n"
"  int2 q = int2(i.pos.xy); float z = dist(q), w = 0; float3 s = 0; float2 h = i.pos.xy / size.z - 0.5; int2 a = int2(floor(h)), m; float2 f = h - a; g2.GetDimensions(m.x, m.y);\n"
"  [loop] for (int k = 0; k < 4; k++) { int2 e = int2(k & 1, k >> 1); float4 t = g2.Load(int3(clamp(a + e, int2(0, 0), m - 1), 0));\n"
"    float v = (e.x ? f.x : 1 - f.x) * (e.y ? f.y : 1 - f.y) * (saturate(1 - abs(t.a - z) / (0.06 * z + 1e-6)) + 1e-4); s += t.rgb * v; w += v; }\n"
"  s *= glow.z / max(w, 1e-6); s = s / (1 + max(s.r, max(s.g, s.b)));\n"
"  if (size.w == 3) return float4(s, 0);\n"
"  float3 p = pic.Load(int3(q, 0)).rgb; float y = max(p.r, max(p.g, p.b));\n"
"  return float4(s * (sqrt(p) * 0.75 + 0.25 * sqrt(y)) * (1 - smoothstep(0.55, 0.95, y)), 0);\n"
"}\n"
/* two sizes of glow in one; it falls around what shines, not on it, so the
 * drawing inside a fire or a sign stays (pic: the picture). Something thin
 * covers little of the blur, so a saber would hardly glow next to a fire: weak
 * glow is raised (x4) and strong glow levels off, and its tint is deepened. */
"float4 ps_sum(V i) : SV_Target { float3 p = pic.SampleLevel(ls, i.uv, 0).rgb;\n"
"  float keep = lerp(1, 0.3, smoothstep(0.45, 0.9, max(p.r, max(p.g, p.b))));\n"
"  float3 g = ct.SampleLevel(ls, i.uv, 0).rgb * 0.55 + g2.SampleLevel(ls, i.uv, 0).rgb * 0.75;\n"
"  float m = max(g.r, max(g.g, g.b)); g = max(m + (g - m) * 1.35, 0) * 4 / (1 + 5 * m);\n"
"  return float4(g * glow.y * keep, 1); }\n";

typedef struct { ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; ID3D11RenderTargetView *rtv; UINT w, h; } LightRt;
static struct {
    int state;                /* 0 not looked at, 1 on, -1 off or failed */
    int contact, glow, bounce, reflect, view, log;
    float radius, bias, fade, reach;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ao, *blur, *bright, *gauss, *sum, *mix_a, *mix_g, *shine, *ps_bounce, *smooth, *lit, *refl, *wet;
    ID3D11Buffer *cb;
    ID3D11SamplerState *smp;
    ID3D11BlendState *mix, *screen;
    LightRt a[2], b[2], c[2], g, e[2], f[2], lit_rt, r[2], wet_rt;
    /* this frame */
    unsigned frame;           /* g_present_n it speaks of */
    int seen, done;
    uint32_t most;            /* indices of the draw the lens comes from */
    float A, B, fx, fy, cx, cy;
    float up[3];              /* the world's up seen from the camera (0: not known) */
    uint32_t up_most;
    GSurf *rt, *ds;
} g_light;

static float light_env(const char *name, float d)
{
    const char *e = getenv(name);
    return e && *e ? (float)atof(e) : d;
}

static ID3D11PixelShader *light_ps(const char *entry)
{
    ID3DBlob *b = NULL, *err = NULL;
    ID3D11PixelShader *ps = NULL;
    HRESULT hr = D3DCompile(s_light_src, sizeof s_light_src - 1, "light", NULL, NULL, entry, "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &err);
    if (FAILED(hr)) fprintf(stderr, "  [LIGHT] shader %s failed: %s\n", entry, err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
    if (err) ID3D10Blob_Release(err);
    if (FAILED(hr)) return NULL;
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &ps);
    ID3D10Blob_Release(b);
    return ps;
}

static int light_on(void)
{
    ID3DBlob *b = NULL, *err = NULL;
    D3D11_SAMPLER_DESC sd;
    D3D11_BLEND_DESC bd;
    if (g_light.state) return g_light.state > 0;
    g_light.contact = xbox_GfxGet(GFX_CONTACT);
    g_light.glow = xbox_GfxGet(GFX_GLOW);
    g_light.bounce = xbox_GfxGet(GFX_BOUNCE);
    g_light.reflect = xbox_GfxGet(GFX_REFLECT);
    g_light.state = -1;
    if (!g_light.contact && !g_light.glow && !g_light.bounce && !g_light.reflect) return 0;
    g_light.view = (int)light_env("RECOMP_LIGHT_VIEW", 0);
    g_light.log = (int)light_env("RECOMP_LIGHT_LOG", 0);
    g_light.radius = light_env("RECOMP_LIGHT_RADIUS", 1.0f);
    g_light.bias = light_env("RECOMP_LIGHT_BIAS", 0.004f);
    g_light.fade = light_env("RECOMP_LIGHT_FADE", 60.0f);
    g_light.reach = light_env("RECOMP_LIGHT_REACH", 3.0f);
    if (FAILED(D3DCompile(s_light_src, sizeof s_light_src - 1, "light", NULL, NULL, "vs", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &err))) {
        fprintf(stderr, "  [LIGHT] shader vs failed: %s\n", err ? (const char *)ID3D10Blob_GetBufferPointer(err) : "?");
        if (err) ID3D10Blob_Release(err);
        return 0;
    }
    if (err) ID3D10Blob_Release(err);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_light.vs);
    ID3D10Blob_Release(b);
    g_light.ao = light_ps("ps_ao"); g_light.blur = light_ps("ps_blur");
    g_light.bright = light_ps("ps_bright"); g_light.gauss = light_ps("ps_gauss"); g_light.sum = light_ps("ps_sum");
    g_light.mix_a = light_ps("ps_mix_a"); g_light.mix_g = light_ps("ps_mix_g");
    g_light.shine = light_ps("ps_shine"); g_light.ps_bounce = light_ps("ps_bounce"); g_light.smooth = light_ps("ps_smooth"); g_light.lit = light_ps("ps_lit");
    g_light.refl = light_ps("ps_refl"); g_light.wet = light_ps("ps_wet");
    g_light.cb = gpu_cbuf(112);
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (FAILED(ID3D11Device_CreateSamplerState(g_dev, &sd, &g_light.smp))) g_light.smp = NULL;
    memset(&bd, 0, sizeof bd);
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_ALPHA; bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO; bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    /* the picture's alpha is the shadow volumes' strength: not touched */
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
    if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bd, &g_light.mix))) g_light.mix = NULL;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_INV_DEST_COLOR; bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bd, &g_light.screen))) g_light.screen = NULL;
    if (!g_light.vs || !g_light.ao || !g_light.blur || !g_light.bright || !g_light.gauss || !g_light.sum ||
        !g_light.mix_a || !g_light.mix_g || !g_light.shine || !g_light.ps_bounce || !g_light.smooth || !g_light.lit || !g_light.refl || !g_light.wet || !g_light.cb || !g_light.smp || !g_light.mix || !g_light.screen) {
        fprintf(stderr, "  [LIGHT] not available on this card: the original picture\n");
        return 0;
    }
    fprintf(stderr, "  [LIGHT] contact shadows %d, glow %d, bounced light %d, reflections %d\n", g_light.contact, g_light.glow, g_light.bounce, g_light.reflect);
    g_light.state = 1;
    return 1;
}

static int light_rt(LightRt *r, UINT w, UINT h, DXGI_FORMAT f)
{
    D3D11_TEXTURE2D_DESC td;
    if (r->tex && r->w == w && r->h == h) return 1;
    if (r->srv) ID3D11ShaderResourceView_Release(r->srv);
    if (r->rtv) ID3D11RenderTargetView_Release(r->rtv);
    if (r->tex) ID3D11Texture2D_Release(r->tex);
    memset(r, 0, sizeof *r);
    memset(&td, 0, sizeof td);
    td.Width = w; td.Height = h; td.MipLevels = td.ArraySize = 1; td.Format = f; td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &r->tex))) { r->tex = NULL; return 0; }
    if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)r->tex, NULL, &r->srv)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)r->tex, NULL, &r->rtv))) {
        if (r->srv) ID3D11ShaderResourceView_Release(r->srv);
        ID3D11Texture2D_Release(r->tex);
        memset(r, 0, sizeof *r);
        return 0;
    }
    r->w = w; r->h = h;
    return 1;
}

/* The lens in a fixed-function matrix (see the top) and the viewport offset
 * added after the division by w. 0: not a perspective. */
static int light_lens(const float *m, const float *off, float zmax, float *out)
{
    const float *x = m, *y = m + 4, *z = m + 8, *w = m + 12;
    float ww = w[0] * w[0] + w[1] * w[1] + w[2] * w[2], cx, cy, a, b, fx = 0, fy = 0;
    int i;
    if (!(ww > 1e-12f) || !(zmax > 0)) return 0;
    cx = (x[0] * w[0] + x[1] * w[1] + x[2] * w[2]) / ww;
    cy = (y[0] * w[0] + y[1] * w[1] + y[2] * w[2]) / ww;
    a = (z[0] * w[0] + z[1] * w[1] + z[2] * w[2]) / ww;
    b = a * w[3] - z[3];
    for (i = 0; i < 3; i++) {
        fx += (x[i] - cx * w[i]) * (x[i] - cx * w[i]);
        fy += (y[i] - cy * w[i]) * (y[i] - cy * w[i]);
    }
    cx += off[0]; cy += off[1]; a += off[2];
    a /= zmax; b /= zmax;
    fx = sqrtf(fx / ww); fy = sqrtf(fy / ww);
    if (!(a > 0.5f && a < 2.0f) || !(b > 0) || !(fx > 1) || !(fy > 1) || !(b < 1e6f)) return 0;
    out[0] = a; out[1] = b; out[2] = fx; out[3] = fy; out[4] = cx; out[5] = cy;
    return 1;
}

static void light_pass(LightRt *to, ID3D11PixelShader *ps, ID3D11ShaderResourceView *c, ID3D11ShaderResourceView *g)
{
    ID3D11ShaderResourceView *two[2] = { c, g }, *none[2] = { NULL, NULL };
    D3D11_VIEWPORT vp = { 0, 0, (float)to->w, (float)to->h, 0, 1 };
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 11, 2, none);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &to->rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 11, 2, two);
    ID3D11DeviceContext_PSSetShader(g_ctx, ps, NULL, 0);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
}

/* The effect onto g_light.rt. Leaves the context for gpu_sh_reset. */
static void light_apply(const char *when)
{
    GSurf *s = g_light.rt, *z = g_light.ds;
    ID3D11ShaderResourceView *none[4] = { NULL, NULL, NULL, NULL };
    LightRt pic;
    float k[28], sx, sy, polish = 0;
    UINT dd, bw, bh, i;
    static const float strength[4] = { 0, 0.8f, 1.3f, 2.0f }, shine[4] = { 0, 0.6f, 1.1f, 1.8f }, spread[4] = { 0, 60.0f, 120.0f, 220.0f }, mirror[4] = { 0, 0.5f, 0.85f, 1.3f };
    int use_ao = g_light.contact != 0, use_glow = g_light.glow != 0, use_bounce = g_light.bounce != 0, use_refl = 0;
    g_light.done = 1;
    if (!s || !z || !s->tex || !z->tex || !s->srv || !z->srv || s->pw != z->pw || s->ph != z->ph) return;
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    gsurf_resolve(s);
    gsurf_resolve(z);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    dd = (s->ph + 1079) / 1080; if (!dd) dd = 1;
    sx = (float)s->pw / (float)s->w; sy = (float)s->ph / (float)s->h;
    memset(k, 0, sizeof k);
    k[0] = g_light.A; k[1] = g_light.B; k[2] = 1.0f / (g_light.fx * sx); k[3] = 1.0f / (g_light.fy * sy);
    k[4] = g_light.cx * sx; k[5] = g_light.cy * sy; k[6] = g_light.fx * sx;
    k[8] = (float)s->pw; k[9] = (float)s->ph; k[10] = (float)dd; k[11] = (float)g_light.view;
    k[12] = g_light.radius; k[13] = g_light.bias; k[14] = strength[g_light.contact & 3]; k[15] = g_light.fade;
    k[16] = 0.72f; k[17] = shine[g_light.glow & 3];
    bh = s->ph / 4 > 270 ? 270 : s->ph / 4; if (bh < 16) bh = 16;
    bw = (UINT)((float)bh * (float)s->pw / (float)s->ph + 0.5f);
    if (use_ao && (!light_rt(&g_light.a[0], (s->pw + dd - 1) / dd, (s->ph + dd - 1) / dd, DXGI_FORMAT_R16G16_FLOAT) ||
                   !light_rt(&g_light.a[1], (s->pw + dd - 1) / dd, (s->ph + dd - 1) / dd, DXGI_FORMAT_R16G16_FLOAT))) use_ao = 0;
    if (use_glow)
        for (i = 0; i < 2; i++)
            if (!light_rt(&g_light.b[i], bw, bh, DXGI_FORMAT_R11G11B10_FLOAT) ||
                !light_rt(&g_light.c[i], (bw + 3) / 4, (bh + 3) / 4, DXGI_FORMAT_R11G11B10_FLOAT) ||
                !light_rt(&g_light.g, bw, bh, DXGI_FORMAT_R11G11B10_FLOAT)) use_glow = 0;
    if (use_bounce) {
        UINT bd = dd * 2;
        for (i = 0; i < 2; i++)
            if (!light_rt(&g_light.e[i], bw, bh, DXGI_FORMAT_R11G11B10_FLOAT) ||
                !light_rt(&g_light.f[i], (s->pw + bd - 1) / bd, (s->ph + bd - 1) / bd, DXGI_FORMAT_R16G16B16A16_FLOAT)) use_bounce = 0;
    }
    if (g_light.reflect && g_light.up_most) {
        polish = light_env("RECOMP_LIGHT_FLOOR", (float)xbox_floor_shine) * 0.01f;
        use_refl = polish > 0;
        for (i = 0; i < 2 && use_refl; i++)
            if (!light_rt(&g_light.r[i], (s->pw + dd - 1) / dd, (s->ph + dd - 1) / dd, DXGI_FORMAT_R16G16B16A16_FLOAT)) use_refl = 0;
        k[24] = g_light.up[0]; k[25] = g_light.up[1]; k[26] = g_light.up[2]; k[27] = polish * mirror[g_light.reflect & 3];
    }
    ID3D11DeviceContext_RSSetState(g_ctx, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, NULL, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_light.vs, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 5, 1, &g_light.cb);
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 10, 1, &g_light.smp);
#define LIGHT_CB() ID3D11DeviceContext_UpdateSubresource(g_ctx, (ID3D11Resource *)g_light.cb, 0, NULL, k, 0, 0)
    LIGHT_CB();
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 10, 1, &z->srv);
    if (use_ao) {
        light_pass(&g_light.a[0], g_light.ao, NULL, NULL);
        light_pass(&g_light.a[1], g_light.blur, s->srv, g_light.a[0].srv);
    }
    if (use_refl) {
        light_pass(&g_light.r[0], g_light.refl, s->srv, NULL);
        /* longer down the picture than across, as on a floor */
        for (i = 0; i < 4; i++) {
            k[20] = i & 1 ? 0.0f : 1.0f; k[21] = i & 1 ? (i < 2 ? 1.0f : 2.0f) : 0.0f; LIGHT_CB();
            light_pass(&g_light.r[~i & 1], g_light.smooth, NULL, g_light.r[i & 1].srv);
        }
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 13, 1, &s->srv);
        if (light_rt(&g_light.wet_rt, s->pw, s->ph, DXGI_FORMAT_R11G11B10_FLOAT)) light_pass(&g_light.wet_rt, g_light.wet, NULL, g_light.r[0].srv);
        else use_refl = 0;
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 13, 1, none);
    }
    if (use_bounce) {
        ID3D11ShaderResourceView *ps = s->srv;
        k[16] = light_env("RECOMP_LIGHT_FROM", 0.68f); k[18] = spread[g_light.bounce & 3]; k[22] = g_light.reach;
        k[20] = 1.0f / (float)bw; k[21] = 1.0f / (float)bh; LIGHT_CB();
        light_pass(&g_light.e[0], g_light.shine, s->srv, NULL);
        k[21] = 0; LIGHT_CB();
        light_pass(&g_light.e[1], g_light.gauss, g_light.e[0].srv, NULL);
        k[20] = 0; k[21] = 1.0f / (float)bh; k[10] = (float)(dd * 2); LIGHT_CB();
        light_pass(&g_light.e[0], g_light.gauss, g_light.e[1].srv, NULL);
        light_pass(&g_light.f[0], g_light.ps_bounce, g_light.e[0].srv, NULL);
        for (i = 0; i < 4; i++) {
            k[20] = i & 1 ? 0.0f : i < 2 ? 1.0f : 2.0f; k[21] = i & 1 ? (i < 2 ? 1.0f : 2.0f) : 0.0f; LIGHT_CB();
            light_pass(&g_light.f[~i & 1], g_light.smooth, NULL, g_light.f[i & 1].srv);
        }
        /* The picture is read here and written further down: its own surface. */
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 13, 1, &ps);
        if (light_rt(&g_light.lit_rt, s->pw, s->ph, DXGI_FORMAT_R11G11B10_FLOAT)) light_pass(&g_light.lit_rt, g_light.lit, NULL, g_light.f[0].srv);
        else use_bounce = 0;
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 13, 1, none);
        k[10] = (float)dd; k[16] = 0.72f; LIGHT_CB();
    }
    if (use_glow) {
        k[20] = 1.0f / (float)bw; k[21] = 1.0f / (float)bh; LIGHT_CB();
        light_pass(&g_light.b[0], g_light.bright, s->srv, NULL);
        /* a quarter of it for the wide glow: the same box, everything kept */
        k[16] = -1000.0f; k[20] = 1.0f / (float)g_light.c[0].w; k[21] = 1.0f / (float)g_light.c[0].h; LIGHT_CB();
        light_pass(&g_light.c[0], g_light.bright, g_light.b[0].srv, NULL);
        k[21] = 0; LIGHT_CB();
        light_pass(&g_light.c[1], g_light.gauss, g_light.c[0].srv, NULL);
        k[20] = 0; k[21] = 1.0f / (float)g_light.c[0].h; LIGHT_CB();
        light_pass(&g_light.c[0], g_light.gauss, g_light.c[1].srv, NULL);
        k[20] = 1.0f / (float)bw; k[21] = 0; LIGHT_CB();
        light_pass(&g_light.b[1], g_light.gauss, g_light.b[0].srv, NULL);
        k[20] = 0; k[21] = 1.0f / (float)bh; LIGHT_CB();
        light_pass(&g_light.b[0], g_light.gauss, g_light.b[1].srv, NULL);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 13, 1, &s->srv);
        light_pass(&g_light.g, g_light.sum, g_light.b[0].srv, g_light.c[0].srv);
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 13, 1, none);
    }
    ID3D11DeviceContext_OMSetBlendState(g_ctx, g_light.mix, NULL, 0xFFFFFFFFu);
    pic.tex = NULL; pic.srv = NULL; pic.rtv = s->rtv; pic.w = s->pw; pic.h = s->ph;
    if (use_ao && g_light.view < 2) light_pass(&pic, g_light.mix_a, NULL, g_light.a[1].srv);
    if (g_light.view < 2) ID3D11DeviceContext_OMSetBlendState(g_ctx, g_light.screen, NULL, 0xFFFFFFFFu);
    if (use_refl && (!g_light.view || g_light.view == 4)) light_pass(&pic, g_light.mix_g, g_light.wet_rt.srv, NULL);
    if (use_bounce && (!g_light.view || g_light.view == 3)) light_pass(&pic, g_light.mix_g, g_light.lit_rt.srv, NULL);
    if (use_glow && (!g_light.view || g_light.view == 2)) light_pass(&pic, g_light.mix_g, g_light.g.srv, NULL);
#undef LIGHT_CB
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 10, 3, none);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, NULL, NULL, 0xFFFFFFFFu);
    if (use_ao || use_glow || use_bounce || use_refl) gsurf_mark_written(s);
    gpu_sh_reset();
    if (g_light.log) {
        static unsigned n;
        if (n++ % 120 == 0)
            fprintf(stderr, "  [LIGHT] frame %u draw %u %s: %ux%u /%u, near %.4g A %.7g lens %.1f %.1f centre %.1f %.1f\n", g_present_n,
                    s_3d.batches - g_frame_b0, when, s->pw, s->ph, dd, g_light.B / g_light.A, g_light.A, g_light.fx, g_light.fy, g_light.cx, g_light.cy);
    }
}

/* The world's up (y) as this draw's matrix shows it to the camera. The title's
 * camera never rolls, so a matrix whose y leans sideways belongs to a tilted
 * object, and one that mirrors belongs to the reflection the title draws
 * itself: neither counts. */
static void light_up(void)
{
    const float *m = s_3d.composite;
    float l[6], v[3][3], n, det;
    int i;
    if (!light_lens(m, s_3d.vp_off, gpu_depth_scale(), l)) return;
    for (i = 0; i < 3; i++) {
        v[i][0] = (m[i] - (l[4] - s_3d.vp_off[0]) * m[12 + i]) / l[2];
        v[i][1] = (m[4 + i] - (l[5] - s_3d.vp_off[1]) * m[12 + i]) / l[3];
        v[i][2] = m[12 + i];
    }
    n = sqrtf(v[1][0] * v[1][0] + v[1][1] * v[1][1] + v[1][2] * v[1][2]);
    det = v[0][0] * (v[1][1] * v[2][2] - v[1][2] * v[2][1]) - v[0][1] * (v[1][0] * v[2][2] - v[1][2] * v[2][0]) + v[0][2] * (v[1][0] * v[2][1] - v[1][1] * v[2][0]);
    if (!(n > 1e-6f) || det > 0 || fabsf(v[1][0]) > 0.01f * n || v[1][1] > 0) return;
    g_light.up[0] = v[1][0] / n; g_light.up[1] = v[1][1] / n; g_light.up[2] = v[1][2] / n;
    g_light.up_most = s_gpu.idx_count;
}

/* After a draw's targets are bound. Returns 1 when the effect ran: the
 * caller binds its targets again. */
static int light_draw(int need_depth)
{
    if (!light_on()) return 0;
    if (g_light.frame != g_present_n) {
        g_light.frame = g_present_n; g_light.seen = g_light.done = 0; g_light.most = g_light.up_most = 0; g_light.rt = g_light.ds = NULL;
    }
    if (g_light.done || !g_cur_rt || !GS_SCALED(g_cur_rt->w, g_cur_rt->h)) return 0;
    if (s_3d.depth_test && s_3d.depth_mask && s_3d.color_mask && g_cur_ds && s_3d.mode == 0) {
        float l[6];
        if (s_gpu.idx_count >= g_light.most && light_lens(s_3d.composite, s_3d.vp_off, gpu_depth_scale(), l)) {
            g_light.A = l[0]; g_light.B = l[1]; g_light.fx = l[2]; g_light.fy = l[3]; g_light.cx = l[4]; g_light.cy = l[5];
            g_light.most = s_gpu.idx_count; g_light.rt = g_cur_rt; g_light.ds = g_cur_ds; g_light.seen = 1;
        }
        if (g_light.reflect && s_gpu.idx_count > g_light.up_most) light_up();
        return 0;
    }
    if (!g_light.seen || need_depth || g_light.rt != g_cur_rt) return 0;
    if (!((s_3d.mode == 2 && s_vpd_len <= 3) || gpu_ff_screen_space(need_depth))) return 0;
    light_apply("before the 2D");
    return 1;
}

/* No 2D draw came: on the picture about to be shown. */
static void light_present(const GSurf *s)
{
    if (g_light.state <= 0 || g_light.frame != g_present_n || !g_light.seen || g_light.done || g_light.rt != s) return;
    light_apply("at present");
}
