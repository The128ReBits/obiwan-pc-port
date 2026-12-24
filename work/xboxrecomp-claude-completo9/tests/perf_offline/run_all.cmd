@echo off
rem Offline renderer profile. No game binary, no title, no pad: perf.exe links
rem the renderer source with stubs and replays a synthetic 1,900-draw frame.
rem
rem   run_all.cmd           build, then WARP and hardware at 4:3 and 16:9
rem   run_all.cmd --built   skip the build
rem   run_all.cmd --full    also the timer-overhead and bulk-off comparisons
rem   run_all.cmd --built --part <name>   one part of the checks (list: PARTS)
rem
rem The checks are independent of each other: their parts run at the same time,
rem at low priority, each one's output in .build\part_<name>.txt. The timings
rem come afterwards, alone.
rem
rem Before the timings, the coverage runs (cases.inc), on WARP and hardware:
rem every case (points and lines excepted: no backend draws them), the lost
rem device, and the failure sweeps of Create*, Map and the renderer's own
rem allocations. Their output is left in .build\cases_*.txt, lose_*.txt and
rem sweep_*.txt.
rem
rem RAW_FF moves the fixed-function transform to the card, so its pixels are
rem compared with same-image (rounding allowed) instead of --digest. Images and
rem logs: .build\rawff_*.
rem
rem The optional lighting is checked in a room of its own (--light), and it is on
rem in the failure sweeps. Logs: .build\light_*.
rem
rem Every run ends with a RESULT line; compare those before and after a change
rem (hardware numbers move by a few percent from run to run: compare medians).
rem A machine without a hardware adapter prints SKIP for those runs.
setlocal
cd /d "%~dp0"
set "FULL="
set "BUILT="
set "PART="
set "PARTS=digest_warp_4x3 digest_warp_16x9 digest_hardware_4x3 digest_hardware_16x9 cases_warp cases_hardware sweep_warp_create sweep_warp_map sweep_warp_alloc sweep_hardware_create sweep_hardware_map sweep_hardware_alloc other"
:args
if "%~1"=="" goto :start
if /i "%~1"=="--built" set "BUILT=1"
if /i "%~1"=="--full" set "FULL=1"
if /i "%~1"=="--part" (
    set "PART=%~2"
    shift
)
shift
goto :args
:start
if not defined BUILT (
    call "%~dp0compilar.cmd"
    if errorlevel 1 goto :failed
)
set "RECOMP_ASPECT="
set "RECOMP_PERFRT="
set "RECOMP_FIX_PB_LIVE_BULK="

if defined PART goto :part

for %%P in (%PARTS%) do (
    if exist ".build\part_%%P.rc" del ".build\part_%%P.rc"
    start "" /b /belownormal cmd /c call .\run_all.cmd --built --part %%P ^> .build\part_%%P.txt 2^>^&1
)
rem 45 minutes at most (a slow or busy machine needs over 15): a part that crashed or hangs leaves no .rc file.
set "LEFT=2700"
:wait
set "MISSING="
for %%P in (%PARTS%) do if not exist ".build\part_%%P.rc" set "MISSING=%%P"
if not defined MISSING goto :parts_done
set /a LEFT-=1
if %LEFT% LEQ 0 goto :parts_done
ping -n 2 127.0.0.1 >nul
goto :wait
:parts_done
set "BAD="
for %%P in (%PARTS%) do (
    type ".build\part_%%P.txt"
    if not exist ".build\part_%%P.rc" (
        echo FAIL part %%P: it did not finish
        set "BAD=1"
    ) else (
        findstr /b /c:"0" ".build\part_%%P.rc" >nul || (
            echo FAIL part %%P
            set "BAD=1"
        )
    )
)
if defined BAD goto :failed

call :run hardware --frames 200 --warm 20 --label hw_4x3
if errorlevel 1 goto :failed
call :run warp --frames 30 --warm 5 --label warp_4x3
if errorlevel 1 goto :failed
set "RECOMP_ASPECT=16:9"
call :run hardware --frames 200 --warm 20 --label hw_16x9
if errorlevel 1 goto :failed
call :run warp --frames 30 --warm 5 --label warp_16x9
if errorlevel 1 goto :failed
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

:failed
rem (an "exit /b 1" inside a FOR block with more lines after it ends the script,
rem but "cmd /c run_all.cmd" then returns 0: leave through here instead)
exit /b 1

:part
set "PART_RC=1"
call :part_%PART%
if not errorlevel 1 set "PART_RC=0"
> ".build\part_%PART%.tmp" echo %PART_RC%
move /y ".build\part_%PART%.tmp" ".build\part_%PART%.rc" >nul
exit /b %PART_RC%

:part_digest_warp_4x3
call :digests warp
exit /b
:part_digest_hardware_4x3
call :digests hardware
exit /b
:part_digest_warp_16x9
set "RECOMP_ASPECT=16:9"
call :digests warp
exit /b
:part_digest_hardware_16x9
set "RECOMP_ASPECT=16:9"
call :digests hardware
exit /b
:part_cases_warp
call :device warp
exit /b
:part_cases_hardware
call :device hardware
exit /b
:part_sweep_warp_create
call :sweep warp create
exit /b
:part_sweep_warp_map
call :sweep warp map
exit /b
:part_sweep_warp_alloc
call :sweep warp alloc
exit /b
:part_sweep_hardware_create
call :sweep hardware create
exit /b
:part_sweep_hardware_map
call :sweep hardware map
exit /b
:part_sweep_hardware_alloc
call :sweep hardware alloc
exit /b

:part_other
rem 0.5.0's fast paths are also compared with the code they replace, word for
rem word, on random and edge-case data (--selftest-opt, no device).
".build\perf.exe" warp --selftest-opt
if errorlevel 1 (
    echo FAIL selftest-opt
    exit /b 1
)
rem The orders dropped for repeating a value: same state after random orders.
".build\perf.exe" warp --selftest-same
if errorlevel 1 (
    echo FAIL selftest-same
    exit /b 1
)
call :mapped_off
if errorlevel 1 exit /b 1
call :lost_window_off
if errorlevel 1 exit /b 1
rem Force the CPU vertex interpreter as well, even when the GPU accepts the program.
set "RECOMP_HW_VP=0"
set "RECOMP_ASPECT=16:9"
call :digest VP_INPUT_FETCH warp
if errorlevel 1 exit /b 1
call :digest VP_INPUT_FETCH hardware
exit /b

:digests
rem %1 device. Output equivalence: every switch of the offline audit's
rem optimisations must give the same image, draws, constants, decoded state and
rem call counts at 0 and at 1 (--digest), on WARP and on hardware, at 4:3 and 16:9.
for %%F in (WALK_SW3D_SKIP WALK_VTX_ARRAYS GPU_SURFACE_MAPPED VP_DECODE_GEN VP_INPUT_FETCH TEX_USE_INDEX HWVP_MEMO EXPAND_SIMD PB_SAME_VALUE) do (
    call :digest %%F %1
    if errorlevel 1 exit /b 1
)
call :rawff %1
exit /b

:device
call :cases %1
if errorlevel 1 exit /b 1
call :lose %1
if errorlevel 1 exit /b 1
call :light %1
exit /b

:digest
rem %1 switch name, %2 device
set "RECOMP_FIX_%1=0"
".build\perf.exe" %2 --frames 4 --warm 1 --digest --label digest > ".build\digest_off%PART%.txt" 2>&1
set "DG_RC=%errorlevel%"
set "RECOMP_FIX_%1="
if not "%DG_RC%"=="0" (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: perf.exe exit %DG_RC%
    exit /b 1
)
".build\perf.exe" %2 --frames 4 --warm 1 --digest --label digest > ".build\digest_on%PART%.txt" 2>&1
if errorlevel 1 (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: perf.exe failed
    exit /b 1
)
findstr /b /c:"SKIP" ".build\digest_on%PART%.txt" >nul && (
    echo SKIP digest %1 %2: no such adapter
    exit /b 0
)
findstr /b /c:"DIGESTS" ".build\digest_off%PART%.txt" > ".build\digest_off%PART%.line"
findstr /b /c:"DIGESTS" ".build\digest_on%PART%.txt" > ".build\digest_on%PART%.line"
for %%S in (".build\digest_on%PART%.line") do if %%~zS==0 (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: no DIGESTS line
    exit /b 1
)
fc /b ".build\digest_off%PART%.line" ".build\digest_on%PART%.line" >nul
if errorlevel 1 (
    echo FAIL digest %1 %2 %RECOMP_ASPECT%: output differs with the switch at 0 and at 1
    type ".build\digest_off%PART%.line"
    type ".build\digest_on%PART%.line"
    exit /b 1
)
echo PASS digest %1 %2 %RECOMP_ASPECT%: same output with the switch at 0 and at 1
exit /b 0

:rawff
rem %1 device. The fixed-function draws read by the card (RECOMP_FIX_RAW_FF) must
rem show the picture of the CPU path, and some of them must have gone that way:
rem the shaders compile on a thread, hence the warm-up frames.
for %%V in (0 1) do (
    set "RECOMP_FIX_RAW_FF=%%V"
    ".build\perf.exe" %1 --frames 2 --warm 40 --draws 600 --ff 240 --ff-vary --dump ".build\rawff_%%V%PART%.bmp" > ".build\rawff_%%V%PART%.txt" 2>&1
    if errorlevel 1 (
        set "RECOMP_FIX_RAW_FF="
        echo FAIL rawff %1 %RECOMP_ASPECT%: perf.exe failed with the switch at %%V
        exit /b 1
    )
)
set "RECOMP_FIX_RAW_FF="
findstr /b /c:"SKIP" ".build\rawff_1%PART%.txt" >nul && (
    echo SKIP rawff %1: no such adapter
    exit /b 0
)
findstr /r /c:"PORTPERF-RAWFF. done [1-9]" ".build\rawff_1%PART%.txt" >nul || (
    echo FAIL rawff %1 %RECOMP_ASPECT%: no draw took the new route
    exit /b 1
)
".build\perf.exe" same-image ".build\rawff_0%PART%.bmp" ".build\rawff_1%PART%.bmp"
if errorlevel 1 (
    echo FAIL rawff %1 %RECOMP_ASPECT%: the picture differs with the switch at 0 and at 1
    exit /b 1
)
echo PASS rawff %1 %RECOMP_ASPECT%: same picture with the switch at 0 and at 1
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

:light
rem %1 device. The optional lighting (RECOMP_GFX_CONTACT, _GLOW, _BOUNCE, _REFLECT) in a
rem room with corners and a lamp: off, the plain picture; on, only what it should
rem change, also at twice the resolution; and the lost device with it on.
setlocal
for %%V in (0 1 2 3) do (
    for %%S in (1 2) do (
        set "RECOMP_RENDER_SCALE=%%S"
        for %%P in ("%%V 0 0 0" "0 %%V 0 0" "0 0 %%V 0" "0 0 0 %%V" "%%V %%V %%V %%V") do (
            call :light1 %1 %%~P
            if errorlevel 1 exit /b 1
        )
    )
)
set "RECOMP_RENDER_SCALE="
set "RECOMP_GFX_CONTACT=2"
set "RECOMP_GFX_GLOW=2"
set "RECOMP_GFX_BOUNCE=2"
set "RECOMP_GFX_REFLECT=2"
set "RECOMP_LIGHT_FLOOR=100"
".build\perf.exe" %1 --lose-device > ".build\light_%1.txt" 2>&1
if errorlevel 1 (
    echo FAIL light %1: the lost device
    exit /b 1
)
echo PASS light %1
exit /b 0
:light1
set "RECOMP_GFX_CONTACT=%2"
set "RECOMP_GFX_GLOW=%3"
set "RECOMP_GFX_BOUNCE=%4"
set "RECOMP_GFX_REFLECT=%5"
set "RECOMP_LIGHT_FLOOR=100"
".build\perf.exe" %1 --light > ".build\light_%1.txt" 2>&1
if errorlevel 1 (
    echo FAIL light %1 contact %2 glow %3 bounce %4 reflect %5 scale %RECOMP_RENDER_SCALE%
    findstr /b /c:"FAIL" /c:"light" ".build\light_%1.txt"
    exit /b 1
)
exit /b 0
:sweep
rem %1 device, %2 create, map or alloc: each call of that kind fails in turn.
rem With the optional lighting on: its calls come on top of the default ones.
setlocal
set "RECOMP_GFX_CONTACT=2"
set "RECOMP_GFX_GLOW=2"
set "RECOMP_GFX_BOUNCE=2"
set "RECOMP_GFX_REFLECT=2"
set "RECOMP_LIGHT_FLOOR=100"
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
