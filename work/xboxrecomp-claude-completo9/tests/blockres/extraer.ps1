param([Parameter(Mandatory = $true)][string]$Generated)

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$engine = Get-Content -Raw -LiteralPath '../../src/kernel/gpu_tt/kernel/nv2a_pb_exec.c'
$tracker = [regex]::Match($engine, '(?s)/\* BLOCKRES tracker\..*?/\* End BLOCKRES tracker\. \*/')
$snapshots = [regex]::Match($engine, '(?s)/\* BLOCKRES snapshots\..*?/\* End BLOCKRES snapshots\. \*/')
$fetch = [regex]::Match($engine, '(?ms)^static unsigned vertex_attribute_bytes\(.*?(?=^static uint32_t surface_bpp\()')
$dispatch = [regex]::Match($engine, '(?ms)^    case NV097_SET_BEGIN_END:.*?(?=^    case NV097_INLINE_ARRAY:)')
if (!$snapshots.Success -or !$fetch.Success -or !$dispatch.Success) { throw 'Faltan fuentes BLOCKRES SNAPSHOT del motor' }
if (!$tracker.Success) { throw 'No se encontró el registro BLOCKRES del motor' }

function Function-Source($source, $signature) {
    $pattern = '(?ms)^' + [regex]::Escape($signature) + '\r?\n\{.*?^\}'
    $result = [regex]::Match($source, $pattern)
    if (!$result.Success) { throw "No se encontró $signature" }
    return $result.Value
}

$generated257 = Get-Content -Raw -LiteralPath (Join-Path $Generated 'recomp_0257.c')
$generated258 = Get-Content -Raw -LiteralPath (Join-Path $Generated 'recomp_0258.c')
$vertexAttr = [regex]::Match($engine, '(?m)^typedef struct \{\r?\n(?: +uint32_t[^\n]+\n){4}\} VertexAttr;')
if (!$vertexAttr.Success) { throw 'No se encontró VertexAttr del motor' }

@(
    [regex]::Match($engine, '(?m)^#define NV097_SET_BEGIN_END\s+0x[0-9A-Fa-f]+').Value
    $vertexAttr.Value
    'static struct { VertexAttr attr[NV_VERTEX_ATTRS]; uint32_t idx[8], idx_count, prim, inline_count, imm_count, inline_buf[8]; int inline_active, inline_failed; } s_gpu;'
    (Function-Source $engine 'static int tt_guest_span_valid(uint64_t addr, size_t bytes)')
    $snapshots.Value
    $fetch.Value
    (Function-Source $engine 'static void blockres_snapshot_copy_wc(void *dst, const void *src, size_t bytes)')
    $tracker.Value
    'static void draw_primitive(void);'
    'static void draw_immediate(void) { CHECK(0); }'
    'static void draw_inline_array(void) { CHECK(0); }'
    'static void sw3d_zeta_sync(void) {}'
    'static void execute_begin_end(uint32_t param) { switch (NV097_SET_BEGIN_END) {'
    $dispatch.Value
    '} }'
) | Set-Content -Encoding Ascii -LiteralPath '.build/motor_real.inc'

@(
    (Function-Source $generated257 'void sub_0036B1D0(void)').Replace('void sub_0036B1D0(void)', 'void obiwan_vblock_orig(void)')
    (Function-Source $generated258 'void sub_003708B0(void)').Replace('void sub_003708B0(void)', 'void obiwan_blockres_orig(void)')
    (Function-Source $generated258 'void sub_003711E0(void)').Replace('void sub_003711E0(void)', 'void obiwan_lock2d_orig(void)')
    (Function-Source $generated258 'void sub_0036CCF0(void)')
    (Function-Source $generated258 'void sub_0036CDA0(void)')
    (Function-Source $generated258 'void sub_00370940(void)')
) | Set-Content -Encoding Ascii -LiteralPath '.build/xdk_real.inc'
