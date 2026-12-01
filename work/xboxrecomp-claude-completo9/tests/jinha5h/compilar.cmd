@echo off
setlocal
cd /d "%~dp0"
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" if defined VCToolsInstallDir goto :compilar
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
:compilar
if not exist ".build" mkdir ".build"
set "SRC=..\..\src"
cl /nologo /std:c11 /O2 /Gy /Gw /utf-8 /W1 /I"%SRC%" /I"%SRC%\kernel" /I"%SRC%\kernel\gpu_tt\compat" /Fo:".build\pruebas.obj" /Fe:".build\microjinha.exe" pruebas.c /link /opt:ref d3d11.lib dxguid.lib user32.lib
exit /b %errorlevel%
