@echo off
rem Offline renderer profile. No game binary, no title, no pad: perf.exe links
rem the renderer source with stubs and replays a synthetic 1,900-draw frame.
rem
rem   run_all.cmd           build, then WARP and hardware at 4:3 and 16:9
rem   run_all.cmd --built   skip the build
rem   run_all.cmd --full    also the timer-overhead and bulk-off comparisons
rem
rem Before the timings, the coverage runs (cases.inc), on WARP and hardware:
rem every case (points and lines excepted: no backend draws them), the lost
rem device, and the failure sweeps of Create*, Map and the renderer's own
rem allocations. Their output is left in .build\cases_*.txt, lose_*.txt and
rem sweep_*.txt.
rem
rem Every run ends with a RESULT line; compare those before and after a change
rem (hardware numbers move by a few percent from run to run: compare medians).
rem A machine without a hardware adapter prints SKIP for those runs.
setlocal
cd /d "%~dp0"
set "FULL="
set "BUILT="
:args
if "%~1"=="" goto :start
if /i "%~1"=="--built" set "BUILT=1"
if /i "%~1"=="--full" set "FULL=1"
shift
goto :args
:start
if not defined BUILT (
    call "%~dp0compilar.cmd"
    if errorlevel 1 exit /b 1
)
set "RECOMP_ASPECT="
set "RECOMP_PERFRT="
set "RECOMP_FIX_PB_LIVE_BULK="

rem Output equivalence: every switch of the offline audit's optimisations must
rem give the same image, draws, constants, decoded state and call counts at 0
rem and at 1 (--digest), on WARP and on hardware, at 4:3 and 16:9.
rem 0.5.0's fast paths are also compared with the code they replace, word for
rem word, on random and edge-case data (--selftest-opt, no device).
".build\perf.exe" warp --selftest-opt
if errorlevel 1 (
    echo FAIL selftest-opt
    exit /b 1
)
for %%F in (WALK_SW3D_SKIP WALK_VTX_ARRAYS GPU_SURFACE_MAPPED VP_DECODE_GEN TEX_USE_INDEX HWVP_MEMO EXPAND_SIMD) do (
    for %%D in (warp hardware) do (
        call :digest %%F %%D
        if errorlevel 1 exit /b 1
        set "RECOMP_ASPECT=16:9"
        call :digest %%F %%D
        if errorlevel 1 exit /b 1
        set "RECOMP_ASPECT="
    )
)

for %%D in (warp hardware) do (
    call :cases %%D
    if errorlevel 1 exit /b 1
    call :lose %%D
    if errorlevel 1 exit /b 1
    for %%K in (create map alloc) do (
        call :sweep %%D %%K
        if errorlevel 1 exit /b 1
    )
)
call :mapped_off
if errorlevel 1 exit /b 1
call :lost_window_off
if errorlevel 1 exit /b 1

call :run hardware --frames 200 --warm 20 --label hw_4x3
if errorlevel 1 exit /b 1
call :run warp --frames 30 --warm 5 --label warp_4x3
if errorlevel 1 exit /b 1
set "RECOMP_ASPECT=16:9"
call :run hardware --frames 200 --warm 20 --label hw_16x9
if errorlevel 1 exit /b 1
call :run warp --frames 30 --warm 5 --label warp_16x9
if errorlevel 1 exit /b 1
set "RECOMP_ASPECT="

if not defined FULL goto :done
rem The PT timers' own cost: same frame with RECOMP_PERFRT=0.
set "RECOMP_PERFRT=0"
call :run hardware --frames 200 --warm 20 --label hw_4x3_noperfrt
if errorlevel 1 exit /b 1
set "RECOMP_PERFRT="
rem The walker without the bulk streams (every word through the method path).
set "RECOMP_FIX_PB_LIVE_BULK=0"
call :run hardware --frames 200 --warm 20 --label hw_4x3_nobulk
if errorlevel 1 exit /b 1
set "RECOMP_FIX_PB_LIVE_BULK="
rem Inclusive time per method class (rdtsc per call: the walk total inflates).
call :run hardware --frames 200 --warm 20 --classes --label hw_4x3_classes
if errorlevel 1 exit /b 1

:done
echo perf_offline: all runs finished
exit /b 0

:digest
rem %1 switch name, %2 device
set "RECOMP_FIX_%1=0"
".build\perf.exe" %2 --frames 4 --warm 1 --digest --label digest > ".build\digest_off.txt" 2>&1
set "DG_RC=%errorlevel%"
set "RECOMP_FIX_%1="
if not "%DG_RC%"=="0" (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: perf.exe exit %DG_RC%
    exit /b 1
)
".build\perf.exe" %2 --frames 4 --warm 1 --digest --label digest > ".build\digest_on.txt" 2>&1
if errorlevel 1 (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: perf.exe failed
    exit /b 1
)
findstr /b /c:"SKIP" ".build\digest_on.txt" >nul && (
    echo SKIP digest %1 %2: no such adapter
    exit /b 0
)
findstr /b /c:"DIGESTS" ".build\digest_off.txt" > ".build\digest_off.line"
findstr /b /c:"DIGESTS" ".build\digest_on.txt" > ".build\digest_on.line"
for %%S in (".build\digest_on.line") do if %%~zS==0 (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: no DIGESTS line
    exit /b 1
)
fc /b ".build\digest_off.line" ".build\digest_on.line" >nul
if errorlevel 1 (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: output differs with the switch at 0 and at 1
    type ".build\digest_off.line"
    type ".build\digest_on.line"
    exit /b 1
)
echo PASS digest %1 %2 %RECOMP_ASPECT%: same output with the switch at 0 and at 1
exit /b 0

:cases
rem %1 device. Every case must pass but the points and lines ones (l_*, p_*):
rem no backend draws those (nv2a_pb_exec.c says so once in the log).
".build\perf.exe" %1 --cases > ".build\cases_%1.txt" 2>&1
findstr /b /c:"SKIP" ".build\cases_%1.txt" >nul && (
    echo SKIP cases %1: no such adapter
    exit /b 0
)
findstr /b /c:"CASES " ".build\cases_%1.txt" >nul || (
    echo FAIL cases %1: no CASES line ^(a crash?^)
    type ".build\cases_%1.txt"
    exit /b 1
)
findstr /b /c:"FAIL " /c:"WARN " ".build\cases_%1.txt" | findstr /v /r /c:"^FAIL case [lp]_" > ".build\cases_%1.bad"
for %%S in (".build\cases_%1.bad") do if not %%~zS==0 (
    echo FAIL cases %1:
    type ".build\cases_%1.bad"
    exit /b 1
)
findstr /b /c:"CASES " ".build\cases_%1.txt"
echo PASS cases %1: every case but the known points and lines ones
exit /b 0

:lose
rem %1 device: the device is lost mid-frame; the software renderer goes on.
".build\perf.exe" %1 --lose-device > ".build\lose_%1.txt" 2>&1
if errorlevel 1 (
    echo FAIL lose-device %1
    type ".build\lose_%1.txt"
    exit /b 1
)
findstr /b /c:"SKIP" ".build\lose_%1.txt" >nul && (
    echo SKIP lose-device %1: no such adapter
    exit /b 0
)
echo PASS lose-device %1
exit /b 0

:sweep
rem %1 device, %2 create, map or alloc: each call of that kind fails in turn.
".build\perf.exe" %1 --fail-sweep %2 > ".build\sweep_%1_%2.txt" 2>&1
if errorlevel 1 (
    echo FAIL sweep %1 %2
    findstr /b /c:"FAIL" /c:"CRASH" ".build\sweep_%1_%2.txt"
    exit /b 1
)
findstr /b /c:"SKIP" ".build\sweep_%1_%2.txt" >nul && (
    echo SKIP sweep %1 %2: no such adapter
    exit /b 0
)
echo PASS sweep %1 %2
exit /b 0

:mapped_off
rem The colour surface in the unmapped gap must still fault with
rem RECOMP_FIX_GPU_SURFACE_MAPPED=0 (0xC0000005 = -1073741819): the case
rem proves the fix, not only that the harness survives.
set "RECOMP_FIX_GPU_SURFACE_MAPPED=0"
".build\perf.exe" warp --cases o_surface_gap > ".build\mapped_off.txt" 2>&1
set "MP_RC=%errorlevel%"
set "RECOMP_FIX_GPU_SURFACE_MAPPED="
if not "%MP_RC%"=="-1073741819" (
    echo FAIL o_surface_gap with RECOMP_FIX_GPU_SURFACE_MAPPED=0: exit %MP_RC%, want the access violation
    exit /b 1
)
echo PASS o_surface_gap faults with RECOMP_FIX_GPU_SURFACE_MAPPED=0, as the code before the fix
exit /b 0

:lost_window_off
rem With RECOMP_FIX_GPU_LOST_WINDOW=0 the software frames drawn after the loss
rem must again miss the window (the bug), so --lose-device checks the fix.
set "RECOMP_FIX_GPU_LOST_WINDOW=0"
".build\perf.exe" warp --lose-device > ".build\lose_window_off.txt" 2>&1
set "LW_RC=%errorlevel%"
set "RECOMP_FIX_GPU_LOST_WINDOW="
if not "%LW_RC%"=="0" (
    echo FAIL lose-device with RECOMP_FIX_GPU_LOST_WINDOW=0: exit %LW_RC%
    type ".build\lose_window_off.txt"
    exit /b 1
)
findstr /b /c:"INFO lose-device: software frame 1 handed to the window 0 times" ".build\lose_window_off.txt" >nul || (
    echo FAIL lose-device with RECOMP_FIX_GPU_LOST_WINDOW=0: the frame reached the window anyway
    type ".build\lose_window_off.txt"
    exit /b 1
)
echo PASS lose-device with RECOMP_FIX_GPU_LOST_WINDOW=0 loses the software frames, as the code before the fix
exit /b 0

:run
echo.
echo ==== perf %*
".build\perf.exe" %*
if errorlevel 1 (
    echo FAIL perf %*
    exit /b 1
)
exit /b 0
