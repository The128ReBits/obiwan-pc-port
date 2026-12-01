@echo off
setlocal
cd /d "%~dp0"
if not "%~1"=="--built" (
    call "%~dp0compilar.cmd"
    if errorlevel 1 exit /b 1
)
for %%D in (warp hardware) do (
    ".build\microjinha.exe" scanout %%D
    if errorlevel 1 exit /b 1
)
for %%D in (warp hardware) do (
    ".build\microjinha.exe" scanout %%D fallback
    if errorlevel 1 exit /b 1
)
exit /b 0
