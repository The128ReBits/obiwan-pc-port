@echo off
setlocal
cd /d "%~dp0"
if not "%~1"=="--built" (
    call "%~dp0compilar.cmd"
    if errorlevel 1 exit /b 1
)
for %%D in (warp hardware) do (
    ".build\microjinha.exe" aliadas %%D
    if errorlevel 1 exit /b 1
)
exit /b 0
