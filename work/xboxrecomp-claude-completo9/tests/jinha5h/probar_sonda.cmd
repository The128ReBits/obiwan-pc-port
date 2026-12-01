@echo off
setlocal
cd /d "%~dp0"
if not "%~1"=="--built" (
    call "%~dp0compilar.cmd"
    if errorlevel 1 exit /b 1
)
rem (Claude, Jin'ha 5 h) the probe case writes RAM over a drawn target without a lock and expects
rem the CPU picture: run it with the old sync policy (KEEP_DRAWN/NEED_LOCK are on by default)
set "RECOMP_SYNC_KEEP_DRAWN=0"
set "RECOMP_SYNC_NEED_LOCK=0"
set "RECOMP_GSURF_KEEP_EPOCH=0"
for %%D in (warp hardware) do (
    for %%F in (sdr scrgb) do (
        for %%S in (1 4) do (
            ".build\microjinha.exe" sonda %%D %%F %%S
            if errorlevel 1 exit /b 1
        )
    )
)
exit /b 0
