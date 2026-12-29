# Builds the xboxrecomp runtime and runs its offline tests on Windows.
# No game data: every test here uses synthetic input. Run from a shell that
# already has the MSVC x64 environment (vcvars64 or ilammy/msvc-dev-cmd).
#
#   pwsh .github/scripts/windows-offline-tests.ps1 [-Only name1,name2]
#
# Every test runs even after a failure; the summary at the end lists them all
# and the exit code is 1 if any failed.

param(
    [string[]]$Only = @()
)

$ErrorActionPreference = 'Stop'
$Only = @($Only -split ',' | ForEach-Object { $_.Trim() })
$repo    = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$runtime = Join-Path $repo 'work\xboxrecomp-claude-completo9'
$tests   = Join-Path $runtime 'tests'
$out     = Join-Path $repo 'build\ci'
New-Item -ItemType Directory -Force -Path $out | Out-Null

# Tests that cannot run on a Windows runner without game data:
#   *_posix, input_keyboard_sdl, mmio_decode_a64  POSIX hosts only
#   input_xinput_imports  needs a mingw objdump to read the exe's imports
#   blockres              reads the generated game C (src/recomp/gen)
#   audio_mixer           GCC harness (run.py), not MSVC
$skip = @{
    'input_keyboard_sdl'   = 'POSIX only'
    'input_xinput_imports' = 'needs a mingw objdump'
    'mmio_decode_a64'      = 'POSIX arm64 only'
    'blockres'             = 'needs the generated game code'
    'audio_mixer'          = 'GCC harness, not MSVC'
}

$results = [System.Collections.Generic.List[object]]::new()

function Invoke-Step([string]$name, [scriptblock]$body) {
    if ($Only.Count -gt 0 -and $Only -notcontains $name) { return }
    Write-Host "::group::$name"
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $ok = $false
    try {
        & $body
        $ok = $true
    } catch {
        Write-Host $_
    }
    $sw.Stop()
    Write-Host "::endgroup::"
    $state = if ($ok) { 'PASS' } else { 'FAIL' }
    if (-not $ok) { Write-Host "::error title=${name}::$name failed" }
    $results.Add([pscustomobject]@{ Test = $name; Result = $state; Seconds = [int]$sw.Elapsed.TotalSeconds })
}

function Invoke-Native([string]$exe, [string[]]$argv) {
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { throw "$exe $($argv -join ' ') exited $LASTEXITCODE" }
}

# 1. The runtime libraries, as the game build configures them.
Invoke-Step 'runtime' {
    $b = Join-Path $out 'runtime'
    Invoke-Native cmake @('-S', $runtime, '-B', $b, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=RelWithDebInfo')
    Invoke-Native cmake @('--build', $b, '--parallel')
    # d3d8_smoke is a runtime subdirectory, not a standalone CMake project.
    foreach ($test in 'd3d8_gamma', 'd3d8_smoke', 'd3d8_states_smoke', 'd3d8_a8') {
        Invoke-Native (Join-Path $b "src/d3d/d3d8_smoke/$test.exe")
    }
}

# 2. Every standalone CMake test project under tests/.
Get-ChildItem -Directory $tests | Sort-Object Name | ForEach-Object {
    $name = $_.Name
    $dir  = $_.FullName
    if (-not (Test-Path (Join-Path $dir 'CMakeLists.txt'))) { return }
    if ($name -eq 'd3d8_smoke' -or $name -like '*_posix' -or $skip.ContainsKey($name)) { return }
    Invoke-Step $name {
        # These tests map the synthetic conformance XBE and need it on a clean checkout.
        if ($name -in 'apu_phys', 'heap_window', 'kernel_events', 'memory_regressions') {
            $xbe = Join-Path $runtime 'tools/conformance/test.xbe'
            if (-not (Test-Path -LiteralPath $xbe)) {
                Invoke-Native python @((Join-Path $runtime 'tools/conformance/mkxbe.py'), $xbe)
            }
        }
        $b = Join-Path $out "tests\$name"
        Invoke-Native cmake @('-S', $dir, '-B', $b, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=RelWithDebInfo')
        Invoke-Native cmake @('--build', $b, '--parallel')
        Invoke-Native ctest @('--test-dir', $b, '--output-on-failure', '--no-tests=error', '--timeout', '600')
    }
}

# 3. The script-driven offline tests (their own cl lines).
Invoke-Step 'diag_offline' {
    Invoke-Native (Join-Path $tests 'diag_offline\compilar.cmd')
}
Invoke-Step 'jinha5h' {
    # run_all.cmd ends with blockres, which needs the game code: run the rest.
    $j = Join-Path $tests 'jinha5h'
    Invoke-Native (Join-Path $j 'compilar.cmd')
    Invoke-Native (Join-Path $j '.build\microjinha.exe') @('indices', 'warp')
    foreach ($p in 'scanout', 'aliadas', 'orden', 'presion', 'sonda') {
        Invoke-Native (Join-Path $j "probar_$p.cmd") @('--built')
    }
}
Invoke-Step 'perf_offline' {
    Invoke-Native (Join-Path $tests 'perf_offline\run_all.cmd')
}
# 4. The game's own fixtures (work\obiwan-claude-completo\tests). scope_null
#    models the generated 0xE31D0 instead of compiling it: no game code needed.
Invoke-Step 'scope_null' {
    Invoke-Native (Join-Path $repo 'work\obiwan-claude-completo\tests\scope_null\run.cmd') @((Join-Path $out 'scope_null'))
}
Invoke-Step 'pose_holster' {
    Invoke-Native (Join-Path $repo 'work\obiwan-claude-completo\tests\pose_holster\run.cmd') @((Join-Path $out 'pose_holster'))
}

if ($Only.Count -gt 0) {
    $missing = @($Only | Where-Object { $_ -notin $results.Test })
    if ($missing.Count -gt 0) { throw "Unknown or unsupported test(s): $($missing -join ', ')" }
}

# Summary
$results | Format-Table -AutoSize | Out-String | Write-Host
if ($env:GITHUB_STEP_SUMMARY) {
    $md = @('| Test | Result | Seconds |', '|---|---|---|')
    $md += $results | ForEach-Object { "| $($_.Test) | $($_.Result) | $($_.Seconds) |" }
    $md += ''
    $md += 'Skipped on Windows: ' + (($skip.GetEnumerator() | Sort-Object Name | ForEach-Object { "$($_.Name) ($($_.Value))" }) -join ', ') + ', and every *_posix test.'
    $md -join "`n" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_SUMMARY
}
$failed = @($results | Where-Object Result -eq 'FAIL')
if ($failed.Count -gt 0) {
    Write-Host "$($failed.Count) of $($results.Count) failed: $($failed.Test -join ', ')"
    exit 1
}
Write-Host "All $($results.Count) passed."
exit 0
