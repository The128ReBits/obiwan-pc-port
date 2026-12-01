[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Exe,
    [Parameter(Mandatory)] [string] $Perfil,
    [Parameter(Mandatory)] [string] $Salida,
    [string] $Pdb,
    [hashtable] $Variables = @{}
)

$ErrorActionPreference = 'Stop'
$exePath = (Resolve-Path -LiteralPath $Exe).ProviderPath
$iniPath = (Resolve-Path -LiteralPath $Perfil).ProviderPath
if (-not $Pdb) { $Pdb = [IO.Path]::ChangeExtension($exePath, '.pdb') }
$pdbPath = (Resolve-Path -LiteralPath $Pdb).ProviderPath
if ([IO.Path]::GetExtension($exePath) -ine '.exe' -or
    [IO.Path]::GetExtension($pdbPath) -ine '.pdb') {
    throw 'Indica un EXE y su PDB.'
}
$hashes = Get-FileHash -LiteralPath $exePath, $pdbPath -Algorithm SHA256

$folder = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Salida)
$privateIni = Join-Path $folder 'perfil-jinha-ab.ini'
$captures = Join-Path $folder 'capturas'
if ((Test-Path -LiteralPath $privateIni) -or $iniPath -ieq $privateIni) {
    throw "La copia ya existe: $privateIni. Indica otra carpeta de salida."
}
if ($privateIni.Length -ge 260) { throw 'La ruta --ini supera MAX_PATH del lanzador.' }

# The launcher accepts UTF-8 with or without a BOM. Keep all other INI lines.
$utf8 = New-Object Text.UTF8Encoding($false, $true)
$iniBytes = [IO.File]::ReadAllBytes($iniPath)
if ($iniBytes.Length -gt 1MB) { throw 'El INI supera el limite del lanzador.' }
$ini = $utf8.GetString($iniBytes).TrimStart([char]0xFEFF)
if ($ini.Contains([char]0)) { throw 'El INI contiene bytes nulos.' }
$lines = [Collections.Generic.List[string]]::new()
$developer = $false
$insert = $null
$priorExtra = ''
$variant = 'variante por defecto del lanzador'
foreach ($line in ($ini -split '\r\n|\r|\n')) {
    if ($line -match '^\s*\[\s*([^]]+)\]') {
        $developer = $Matches[1].Trim() -ieq 'Developer'
        if ($developer) { $insert = $lines.Count + 1 }
    } elseif ($line -match '^\s*\[') {
        $developer = $false
    } elseif ($developer) {
        if ($line -match '^\s*extra\s*=\s*(.*)$') {
            $priorExtra = $Matches[1].Trim()
            continue
        }
        if ($line -match '^\s*activo\s*=') { continue }
        if ($line -match '^\s*variante\s*=\s*(.*)$') { $variant = $Matches[1].Trim() }
    }
    $lines.Add($line)
}

# aj_es_var and aj_entorno accept these prefixes and semicolon separators.
$effective = [ordered]@{}
foreach ($part in ($priorExtra -split ';')) {
    if (!$part.Trim()) { continue }
    if ($part -notmatch '^ *((?:RECOMP_|OBIWAN_|DXVK_)[A-Z0-9_]{1,63})=(.*)$' -or $Matches[1].Length -gt 63) {
        throw "Entrada extra incompatible con el lanzador: $part"
    }
    $effective[$Matches[1].ToUpperInvariant()] = $Matches[2]
}
$effective['RECOMP_STAGE_PROBE'] = '1'
$effective['RECOMP_GATE_STATS'] = '1'
$effective['RECOMP_GPU_INSPECT_DIR'] = $captures
foreach ($key in ($Variables.Keys | Sort-Object)) {
    if ($key -notmatch '^(RECOMP_|OBIWAN_|DXVK_)[A-Z0-9_]+$' -or $key.Length -gt 63) {
        throw "Variable incompatible con el lanzador: $key"
    }
    $effective[$key.ToUpperInvariant()] = [string]$Variables[$key]
}
$extra = ($effective.GetEnumerator() | ForEach-Object {
    if ($_.Value -match '[\x00-\x1f;]' -or $_.Value -match ' $') {
        throw "Valor incompatible con extra para $($_.Key)"
    }
    '{0}={1}' -f $_.Key, $_.Value
}) -join ';'
if ($utf8.GetByteCount($extra) -gt 254) {
    throw 'extra supera los 254 bytes UTF-8 que admite AJ_VMAX. Acorta la ruta o las variables.'
}
if ($null -eq $insert) {
    $lines.Add('')
    $lines.Add('[Developer]')
    $insert = $lines.Count
}
$lines.Insert($insert, 'activo = si')
$lines.Insert($insert + 1, "extra = $extra")
$newline = [Environment]::NewLine
$payload = $utf8.GetBytes(($lines -join $newline) + $newline)
if ($payload.Length -gt 1MB) { throw 'El perfil generado supera el limite del lanzador.' }

[IO.Directory]::CreateDirectory($folder) | Out-Null
if ($effective['RECOMP_GPU_INSPECT_DIR'] -ceq $captures) {
    [IO.Directory]::CreateDirectory($captures) | Out-Null
}
# CreateNew prevents writing to the original profile or replacing a prior pass.
$stream = [IO.File]::Open($privateIni, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
try { $stream.Write($payload, 0, $payload.Length) } finally { $stream.Dispose() }

foreach ($item in $hashes) { 'SHA-256 {0}  {1}' -f $item.Hash, $item.Path }
'INI privado: {0}' -f $privateIni
'Argumento de perfil: --ini "{0}"' -f $privateIni
'Variante del perfil: {0}' -f $variant
'[Developer]'
'activo = si'
"extra = $extra"
'El lanzador resuelve el EXE segun su instalacion y la variante del INI. Los hashes identifican los ficheros indicados.'
'Se puede usar el mismo perfil para menu y combate y correlacionar el PID, el flip y el frame.'
