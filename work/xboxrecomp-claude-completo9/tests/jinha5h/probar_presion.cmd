@echo off
setlocal
cd /d "%~dp0"
if not "%~1"=="--built" (
    call "%~dp0compilar.cmd"
    if errorlevel 1 exit /b 1
)
set "RECOMP_GSURF_KEEP_EPOCH=1"
for %%D in (warp hardware) do (
    ".build\microjinha.exe" presion_epoch %%D
    if errorlevel 1 exit /b 1
)
set "RECOMP_GSURF_KEEP_EPOCH="
for %%D in (warp hardware) do (
    ".build\microjinha.exe" presion %%D
    if errorlevel 1 exit /b 1
)
exit /b 0
