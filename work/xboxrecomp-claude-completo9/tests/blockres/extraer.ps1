param([Parameter(Mandatory = $true)][string]$Generated)

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$engine = Get-Content -Raw -LiteralPath '../../src/kernel/gpu_tt/kernel/nv2a_pb_exec.c'
$tracker = [regex]::Match($engine, '(?s)/\* BLOCKRES tracker\..*?/\* End BLOCKRES tracker\. \*/')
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
    $vertexAttr.Value
    'static struct { VertexAttr attr[NV_VERTEX_ATTRS]; uint32_t idx[8], idx_count; } s_gpu;'
    (Function-Source $engine 'static int tt_guest_span_valid(uint64_t addr, size_t bytes)')
    (Function-Source $engine 'static unsigned vertex_attribute_bytes(const VertexAttr *a)')
    $tracker.Value
) | Set-Content -Encoding Ascii -LiteralPath '.build/motor_real.inc'

@(
    (Function-Source $generated257 'void sub_0036B1D0(void)').Replace('void sub_0036B1D0(void)', 'void obiwan_vblock_orig(void)')
    (Function-Source $generated258 'void sub_003708B0(void)').Replace('void sub_003708B0(void)', 'void obiwan_blockres_orig(void)')
    (Function-Source $generated258 'void sub_003711E0(void)').Replace('void sub_003711E0(void)', 'void obiwan_lock2d_orig(void)')
    (Function-Source $generated258 'void sub_0036CCF0(void)')
    (Function-Source $generated258 'void sub_0036CDA0(void)')
    (Function-Source $generated258 'void sub_00370940(void)')
) | Set-Content -Encoding Ascii -LiteralPath '.build/xdk_real.inc'
