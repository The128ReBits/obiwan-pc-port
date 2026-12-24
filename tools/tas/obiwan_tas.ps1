# Records a game and plays it back for repeatable tests (src/tas.c). Development
# tool, 2026-12-22. ASCII only: PowerShell 5.1 reads it without a BOM.
#   -Grabar                 play normally; every button goes to build\grabaciones\<date>
#   -Repetir [<folder>]     play a recording back (default: the newest one)
#   -Tramo <n> [-Hasta <m>] play back only these segments, from their start
#                           point (puntos\segNNN, kept by -Puntos). Without one
#                           the level is started straight away, as the mission
#                           menu does, on the saves the recording began with
#   -Perfil <seconds>       also sample where the CPU time goes (src/perfil.c);
#                           the sampling slows the game: not for measuring FPS
#   -Capturas <n>           a BMP of every n-th frame shown, in <replay>\capturas:
#                           the same frames each time, to compare two versions
#   -Fotogramas <n>[,<m>]   the n-th frame as the renderer received it, and 5 more
#                           every m frames, in <replay>\fotogramas: perf_offline
#                           --replay draws them again without the game. They hold
#                           game data (about 490 MB each): never publish them
#   -Puntos                 keeps a start point for each level it goes through
#   -Copia                  also records the playback, as it went, as a new
#                           recording with its voices (copia-<date>)
#   -Libre                  playback flat out instead of at the recorded pace. Sounds
#                           last longer in frames then, and a segment that is exact
#                           at the recorded pace may drift: not for checking that
#   -Seco                   prepare everything, print it, do not start the game
# The player's saves are only ever read: a playback runs on its own copy, and
# the cached sounds of that copy (270 MB) are deleted when it ends.
param([switch]$Grabar, [switch]$Repetir, [string]$Carpeta = '', [switch]$Libre, [switch]$Seco,
      [int]$Tramo = -1, [int]$Hasta = -1, [int]$Perfil = 0, [int]$Capturas = 0, [int[]]$Fotogramas = @(),
      [switch]$Puntos, [switch]$Copia, [string]$DePunto = '', [int]$Punto = -1)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$lanzador = Join-Path $root 'Jugar Obi-Wan.exe'
$exe = Join-Path $root 'build\obiwan-claude-completo-9\obiwan_recomp.exe'
$grabaciones = Join-Path $root 'build\grabaciones'
$logs = Join-Path $env:LOCALAPPDATA 'ObiWanRecomp-dev\logs'
$grande = 1048576   # cached sounds: 256 MB that never change, not worth a copy per recording

function Fallo($t) { Write-Host ''; Write-Host "  ERROR: $t" -ForegroundColor Red; exit 1 }
# The disk images are sparse: gigabytes of nothing with a few KB in use. Only
# the ranges in use are read and written; robocopy would write them whole.
function CopiarDiscos($de, $a) {
    foreach ($f in Get-ChildItem -LiteralPath $de -Filter 'Partition*.img' -File) {
        if (-not ($f.Attributes -band [IO.FileAttributes]::SparseFile)) { Copy-Item -LiteralPath $f.FullName -Destination $a; continue }
        $rangos = @(& fsutil sparse queryrange $f.FullName | ForEach-Object {
            $n = [regex]::Matches($_, '0x([0-9a-fA-F]+)')
            if ($n.Count -eq 2) { , @([Convert]::ToInt64($n[0].Groups[1].Value, 16), [Convert]::ToInt64($n[1].Groups[1].Value, 16)) }
        })
        if ($LASTEXITCODE) { Fallo "No pude leer $($f.FullName)" }
        $dest = Join-Path $a $f.Name
        $in = [IO.File]::Open($f.FullName, 'Open', 'Read', 'ReadWrite')
        try {
            [IO.File]::Create($dest).Close()
            & fsutil sparse setflag $dest | Out-Null
            if ($LASTEXITCODE) { Fallo "No pude preparar $dest" }
            $out = [IO.File]::Open($dest, 'Open', 'Write')
            try {
                $out.SetLength($in.Length)
                $buf = New-Object byte[] 1048576
                foreach ($r in $rangos) {
                    $in.Position = $r[0]; $out.Position = $r[0]; $queda = $r[1]
                    while ($queda -gt 0 -and ($n = $in.Read($buf, 0, [Math]::Min($queda, $buf.Length))) -gt 0) { $out.Write($buf, 0, $n); $queda -= $n }
                }
            } finally { $out.Close() }
        } finally { $in.Close() }
    }
}
function Copiar($de, $a, $extra) {
    & robocopy $de $a /E /XF 'Partition*.img' /R:1 /W:1 /NFL /NDL /NJH /NJS /NP @extra | Out-Null
    if ($LASTEXITCODE -ge 8) { Fallo "No pude copiar $de (robocopy $LASTEXITCODE)" }
    $global:LASTEXITCODE = 0
}
function Grandes($d) {
    @(Get-ChildItem -LiteralPath $d -Recurse -File | Where-Object { $_.Length -gt $grande -and $_.Name -notlike 'Partition*.img' } |
      ForEach-Object { '{0}|{1}' -f $_.FullName.Substring($d.Length + 1), $_.Length } | Sort-Object)
}
# Where this launcher keeps the saves: asked to the launcher itself.
function CarpetaPartidas {
    $tmp = [IO.Path]::GetTempFileName()
    $p = Start-Process -FilePath $lanzador -ArgumentList 'medir', '--en-seco' -WorkingDirectory $root -RedirectStandardOutput $tmp -Wait -PassThru -NoNewWindow
    $t = Get-Content -LiteralPath $tmp -Encoding UTF8
    Remove-Item -LiteralPath $tmp
    $orden = @($t | Where-Object { $_ -like 'orden:*' })
    if ($p.ExitCode -ne 0 -or $orden.Count -ne 1) { Fallo 'El lanzador no me ha dicho donde estan las partidas.' }
    $partes = [regex]::Matches($orden[0], '"([^"]+)"')
    $partes[2].Groups[1].Value
}
function Lanzar($argumentos) {
    if ($Seco) { Write-Host "  EN SECO: no abro el juego. Seria: $argumentos"; return 0 }
    (Start-Process -FilePath $lanzador -ArgumentList $argumentos -WorkingDirectory $root -Wait -PassThru).ExitCode
}
function RecogerLogs($desde, $a) {
    New-Item -ItemType Directory -Force $a | Out-Null
    if (Test-Path $logs) { Get-ChildItem -LiteralPath $logs -File | Where-Object { $_.LastWriteTime -ge $desde } | Copy-Item -Destination $a }
}

# Run by the game itself (RECOMP_TAS_PUNTOS) as a level starts: keeps the launch
# page and the saves of that moment in <recording>\puntos\segNNN.
if ($DePunto) {
    $d = Join-Path $Carpeta ('puntos\seg{0:d3}' -f $Punto)
    $pagina = Join-Path $d 'launch.txt'
    if (Test-Path -LiteralPath $pagina) { exit 0 }
    if (-not $env:RECOMP_LAUNCH_PAGE) { exit 1 }
    $a = Join-Path $d 'partida'
    New-Item -ItemType Directory -Force $a | Out-Null
    Copiar $DePunto $a @("/MAX:$grande", '/XD', 'sfx', 'voice')   # the sounds never change: they come from the recording
    CopiarDiscos $DePunto $a
    $pantalla = Join-Path $DePunto 'Cache\FrontBuffer'
    if (Test-Path -LiteralPath $pantalla) { Copy-Item -LiteralPath $pantalla (Join-Path $a 'Cache\FrontBuffer') -Force }
    [IO.File]::WriteAllText($pagina, $env:RECOMP_LAUNCH_PAGE)
    exit 0
}

# The level a segment of the recording loaded, from the log kept with it.
function NivelDelTramo($g, $n) {
    $en = $false
    foreach ($log in Get-ChildItem -LiteralPath (Join-Path $g 'logs') -Filter '*.log' -File | Sort-Object LastWriteTime) {
        foreach ($l in [IO.File]::ReadLines($log.FullName)) {
            if ($l.StartsWith('[TAS] ') -and $l -match ', segmento (\d+)(,|$)') { $en = [int]$matches[1] -eq $n }
            elseif ($en -and $l -match 'levels\\.*\\(\w+)\.tan') { $m = $matches[1]; return $m.Substring(0, 1).ToUpper() + $m.Substring(1).ToLower() }
        }
    }
}
# The launch page the title leaves when it changes to a level: type 0, its own
# id and path, and in its own part seven flags and the name of the level. The
# rest is whatever was on the stack.
function PaginaDeNivel($nivel) {
    $b = New-Object byte[] 4096
    [BitConverter]::GetBytes([uint32]0x4C410001).CopyTo($b, 4)
    [Text.Encoding]::ASCII.GetBytes('\Device\CdRom0;default.xbe').CopyTo($b, 8)
    [byte[]](0, 1, 0, 1, 1, 0, 1) | ForEach-Object { $i = 0x400 } { $b[$i++] = $_ }
    [Text.Encoding]::ASCII.GetBytes($nivel).CopyTo($b, 0x407)
    [BitConverter]::ToString($b) -replace '-', ''
}

if ([bool]$Grabar -eq [bool]$Repetir) { Fallo 'Usa -Grabar o -Repetir.' }
foreach ($f in $lanzador, $exe) { if (-not (Test-Path -LiteralPath $f)) { Fallo "No encuentro $f" } }
if (-not $Seco -and (Get-Process obiwan_recomp -ErrorAction SilentlyContinue)) { Fallo 'El juego ya esta abierto. Cierralo primero.' }
foreach ($v in 'GRABAR', 'REPRODUCIR', 'SEG', 'RITMO', 'CSV', 'PUNTOS', 'COPIA') { Remove-Item "env:RECOMP_TAS_$v" -ErrorAction SilentlyContinue }
$sello = Get-Date -Format 'yyyyMMdd-HHmmss'
$partidas = CarpetaPartidas
$huella = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash

if ($Grabar) {
    $g = Join-Path $grabaciones $sello
    if ($Seco) { $g += '-seco' }
    New-Item -ItemType Directory -Force $g | Out-Null
    if (Test-Path -LiteralPath $partidas) {
        Copiar $partidas (Join-Path $g 'partida-inicial') @("/MAX:$grande")
        CopiarDiscos $partidas (Join-Path $g 'partida-inicial')
        Grandes $partidas | Set-Content -LiteralPath (Join-Path $g 'sonidos.txt') -Encoding UTF8
    } else { New-Item -ItemType Directory (Join-Path $g 'partida-inicial') | Out-Null }
    $ini = Join-Path $root 'obiwan.ini'
    if (Test-Path -LiteralPath $ini) { Copy-Item -LiteralPath $ini (Join-Path $g 'obiwan.ini') }
    @("exe=$huella", "partidas=$partidas", "commit=$(& git -C $root log -1 --format=%h 2>$null)") |
        Set-Content -LiteralPath (Join-Path $g 'datos.txt') -Encoding UTF8
    Write-Host ''
    Write-Host '  GRABANDO: juega normal, desde el menu. Se apunta cada boton.' -ForegroundColor Yellow
    Write-Host '  Cuando acabes, cierra el juego como siempre.'
    $antes = Get-Date
    $env:RECOMP_TAS_GRABAR = $g
    $rc = Lanzar 'medir'
    if ($Seco) { Write-Host "  Preparado en $g"; exit 0 }
    RecogerLogs $antes (Join-Path $g 'logs')
    $seg = @(Get-ChildItem -LiteralPath $g -Filter 'seg*.tas')
    if (-not $seg.Count) { Fallo "No se ha grabado nada (el juego salio con codigo $rc)" }
    Write-Host ''
    Write-Host ("  Grabado: {0} tramos, {1:N1} MB, en {2}" -f $seg.Count, (($seg | Measure-Object Length -Sum).Sum / 1MB), $g) -ForegroundColor Green
    exit 0
}

if ($Carpeta) { $g = (Resolve-Path -LiteralPath $Carpeta).Path } else {
    $g = Get-ChildItem -LiteralPath $grabaciones -Directory -ErrorAction SilentlyContinue |
         Where-Object { Test-Path (Join-Path $_.FullName 'seg000.tas') -PathType Leaf } | Sort-Object Name | Select-Object -Last 1 -ExpandProperty FullName
}
if (-not $g -or -not (Test-Path -Path (Join-Path $g 'seg*.tas'))) { Fallo 'No hay ninguna grabacion.' }
$datos = Get-Content -LiteralPath (Join-Path $g 'datos.txt') -Encoding UTF8
if ($datos -notcontains "exe=$huella") { Write-Host '  Aviso: el juego se ha recompilado desde la grabacion. Es lo normal al comparar versiones.' -ForegroundColor Yellow }
$inicial = Join-Path $g 'partida-inicial'
$nombre = $sello + $(if ($Libre) { '-libre' } else { '-ritmo' })
if ($Tramo -ge 0) {
    if ($Hasta -lt $Tramo) { $Hasta = $Tramo }
    $nombre += '-tramo{0:d3}' -f $Tramo
    if ($Tramo -gt 0) {
        $suPunto = Join-Path $g ('puntos\seg{0:d3}' -f $Tramo)
        if (Test-Path -LiteralPath (Join-Path $suPunto 'launch.txt')) {
            $inicial = Join-Path $suPunto 'partida'
            $pagina = (Get-Content -LiteralPath (Join-Path $suPunto 'launch.txt') -Raw).Trim()
        } else {
            $nivel = NivelDelTramo $g $Tramo
            if (-not $nivel) { Fallo "El tramo $Tramo no es un nivel (es un menu) y no tiene punto de partida." }
            $pagina = PaginaDeNivel $nivel
            Write-Host "  Tramo ${Tramo}: nivel $nivel, arrancado directamente"
        }
    }
}
if ($Perfil -gt 0) { $nombre += '-perfil' }
if ($Capturas -gt 0) { $nombre += '-capt' }
if ($Fotogramas) { $nombre += '-foto' }
$r = Join-Path $g ('repeticiones\' + $nombre)
$suPartida = Join-Path $r 'partida'
if ($suPartida.Length -gt 180) { Fallo "La ruta es demasiado larga para el juego ($($suPartida.Length) de 180): $suPartida" }
New-Item -ItemType Directory -Force $suPartida | Out-Null
Copiar $inicial $suPartida @()
CopiarDiscos $inicial $suPartida
if ($Tramo -gt 0) { Copiar (Join-Path $g 'partida-inicial\Cache\data') (Join-Path $suPartida 'Cache\data') @() }
if (Test-Path -LiteralPath $partidas) { Copiar $partidas $suPartida @("/MIN:$($grande + 1)", '/XC', '/XN', '/XO') }
$lista = Join-Path $g 'sonidos.txt'
if (Test-Path -LiteralPath $lista) {
    $hay = Grandes $suPartida
    $faltan = @(Get-Content -LiteralPath $lista -Encoding UTF8 | Where-Object { $_ -and $hay -notcontains $_ })
    if ($faltan.Count) { Fallo "Faltan $($faltan.Count) sonidos que estaban al grabar; la repeticion no seria igual." }
}
# The recorded settings, with the saves pointed at the copy.
$conf = @()
if (Test-Path -LiteralPath (Join-Path $g 'obiwan.ini')) {
    $conf = @(Get-Content -LiteralPath (Join-Path $g 'obiwan.ini') -Encoding UTF8 | Where-Object { $_ -notmatch '^\s*carpeta_partidas\s*=' })
}
$i = [array]::FindIndex([string[]]$conf, [Predicate[string]] { param($l) $l -match '^\s*\[Paths\]' })
if ($i -ge 0) { $conf = @($conf[0..$i]) + "carpeta_partidas=$suPartida" + @($conf | Select-Object -Skip ($i + 1)) }
else { $conf += '[Paths]', "carpeta_partidas=$suPartida" }
$ini = Join-Path $r 'obiwan.ini'
[IO.File]::WriteAllLines($ini, [string[]]$conf, (New-Object Text.UTF8Encoding $false))
# Never start on the player's own saves: the launcher must say it uses the copy.
$tmp = Join-Path $r 'lanzador.txt'
Start-Process -FilePath $lanzador -ArgumentList "medir --en-seco --ini `"$ini`"" -WorkingDirectory $root -RedirectStandardOutput $tmp -Wait -NoNewWindow
if (-not (Select-String -LiteralPath $tmp -SimpleMatch "`"$suPartida`"" -Encoding UTF8 -Quiet)) { Fallo "El lanzador no usa la copia de las partidas (mira $tmp)" }

Write-Host "  Repitiendo $g"
Write-Host '  No toques nada: se cierra solo al terminar.' -ForegroundColor Yellow
$antes = Get-Date
$env:RECOMP_TAS_REPRODUCIR = $g
if ($Tramo -ge 0) {
    # The player stops where the segments stop: a folder with only the wanted ones.
    $solo = Join-Path $r 'tramos'
    New-Item -ItemType Directory $solo | Out-Null
    foreach ($n in $Tramo..$Hasta) {
        Copy-Item -LiteralPath (Join-Path $g ('seg{0:d3}.tas' -f $n)) -Destination $solo
        $v = Join-Path $g ('seg{0:d3}.voces' -f $n)
        if (Test-Path -LiteralPath $v) { Copy-Item -LiteralPath $v -Destination $solo }
    }
    $env:RECOMP_TAS_REPRODUCIR = $solo
    $env:RECOMP_TAS_SEG = "$Tramo"
    if ($Tramo -gt 0) { $env:RECOMP_LAUNCH_PAGE = $pagina }
}
$env:RECOMP_TAS_RITMO = $(if ($Libre) { 'libre' } else { 'grabado' })
$env:RECOMP_TAS_CSV = Join-Path $r 'tas'
if ($Copia -and -not $Seco) {
    $c2 = Join-Path (Split-Path $g) ('copia-' + $sello.Substring(4))   # short: the game refuses save paths over 180 characters
    New-Item -ItemType Directory $c2 | Out-Null
    Copiar $inicial (Join-Path $c2 'partida-inicial') @()
    CopiarDiscos $inicial (Join-Path $c2 'partida-inicial')
    if ($Tramo -gt 0) {   # it starts at this level, not at the menu
        $p2 = Join-Path $c2 ('puntos\seg{0:d3}' -f $Tramo)
        New-Item -ItemType Directory -Force $p2 | Out-Null
        Copiar $inicial (Join-Path $p2 'partida') @()
        CopiarDiscos $inicial (Join-Path $p2 'partida')
        [IO.File]::WriteAllText((Join-Path $p2 'launch.txt'), $pagina)
    }
    foreach ($n in 'datos.txt', 'sonidos.txt', 'obiwan.ini') {
        if (Test-Path -LiteralPath (Join-Path $g $n)) { Copy-Item -LiteralPath (Join-Path $g $n) -Destination $c2 }
    }
    $env:RECOMP_TAS_COPIA = $c2
    Write-Host "  Copia en $c2"
}
if ($Puntos) {
    $env:RECOMP_TAS_PUNTOS = 'powershell -NoProfile -ExecutionPolicy Bypass -File "{0}" -Carpeta "{1}" -DePunto "{2}" -Punto' -f $PSCommandPath, $g, $suPartida
}
if (($Perfil -gt 0 -or $Capturas -gt 0 -or $Fotogramas) -and -not $Seco) {
    # The launcher clears RECOMP_PROFILE and RECOMP_PRESENT_DUMP, and has no captures: start the game itself, with what the launcher said it would use.
    $dicho = Get-Content -LiteralPath $tmp -Encoding UTF8
    foreach ($l in $dicho) { if ($l -match '^  (RECOMP_\w+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
    $c = [regex]::Matches(@($dicho | Where-Object { $_ -like 'orden:*' })[0], '"([^"]+)"')
    # A European edition runs the USA edition's code, next to its own folder.
    $env:OBIWAN_CODE_DIR = $null
    foreach ($l in $dicho) { if ($l -match '^\[LAUNCH\] datos=\S+ codigo=(\S+)') { $env:OBIWAN_CODE_DIR = Join-Path (Split-Path -Parent $c[1].Groups[1].Value) $matches[1] } }
    if ($Perfil -gt 0) { $env:RECOMP_PROFILE = "$Perfil" }
    if ($Capturas -gt 0) {
        $env:RECOMP_PRESENT_DUMP = Join-Path $r 'capturas\p'
        $env:RECOMP_PRESENT_DUMP_EVERY = "$Capturas"
        New-Item -ItemType Directory -Force (Join-Path $r 'capturas') | Out-Null
    }
    if ($Fotogramas) {
        $env:RECOMP_CAPTURE = $Fotogramas -join ','
        $env:RECOMP_CAPTURE_FILE = Join-Path $r 'fotogramas\f'
        New-Item -ItemType Directory -Force (Join-Path $r 'fotogramas') | Out-Null
    }
    New-Item -ItemType Directory -Force (Join-Path $r 'logs') | Out-Null
    # Through cmd: the files Start-Process -Redirect... opens cost the game about 1 ms per line written.
    $orden = '/d /s /c ""{0}" "{1}" "{2}" 2>"{3}" 1>"{4}""' -f $c[0].Groups[1].Value, $c[1].Groups[1].Value, $c[2].Groups[1].Value, (Join-Path $r 'logs\perfil.log'), (Join-Path $r 'logs\perfil-salida.log')
    $rc = (Start-Process -FilePath $env:ComSpec -ArgumentList $orden -WorkingDirectory $root -NoNewWindow -Wait -PassThru).ExitCode
} else { $rc = Lanzar "medir --ini `"$ini`"" }
if ($Seco) { Write-Host "  Preparado en $r"; exit 0 }
# Only this playback's own copy of the sounds, and only if it is a real folder.
$sonidos = Join-Path $suPartida 'Cache\data'
if ((Test-Path -LiteralPath $sonidos) -and
    -not @(@(Get-Item -LiteralPath $sonidos -Force) + @(Get-ChildItem -LiteralPath $sonidos -Recurse -Directory -Force) |
           Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }).Count) {
    try { Remove-Item -LiteralPath $sonidos -Recurse -Force } catch { Write-Host "  Aviso: no he podido quitar la copia de los sonidos: $sonidos" -ForegroundColor Yellow }
}
RecogerLogs $antes (Join-Path $r 'logs')
Write-Host "  Terminado (codigo $rc). Resultados en $r" -ForegroundColor Green
if (Get-Command python -ErrorAction SilentlyContinue) { & python (Join-Path $PSScriptRoot 'informe.py') $r }
