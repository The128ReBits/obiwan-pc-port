@echo off
setlocal
cd /d "%~dp0"
if not defined BLOCKRES_GENERATED set "BLOCKRES_GENERATED=..\..\..\obiwan-claude-completo\src\recomp\gen"
if not exist "%BLOCKRES_GENERATED%\recomp_0257.c" set "BLOCKRES_GENERATED=..\..\..\..\..\obiwan-integracion\work\obiwan-claude-completo\src\recomp\gen"
if not exist ".build" mkdir ".build"
powershell -NoProfile -ExecutionPolicy Bypass -File extraer.ps1 -Generated "%BLOCKRES_GENERATED%"
if errorlevel 1 exit /b 1
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" if defined VCToolsInstallDir goto :compilar
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
:compilar
cl /nologo /std:c11 /O2 /utf-8 /W3 /I. /Fo:".build\pruebas.obj" /Fe:".build\blockres.exe" pruebas.c
if errorlevel 1 exit /b 1
set "RECOMP_VBLOCK_TIMING=1"
set "RECOMP_BLOCKRES_DIAG="
set "RECOMP_BLOCKRES_LASTUSE="
rem (Claude, Jin'ha 5 h) the snapshot is on by default: the old modes turn it off
set "RECOMP_BLOCKRES_SNAPSHOT=0"
".build\blockres.exe" off
if errorlevel 1 exit /b 1
set "RECOMP_BLOCKRES_DIAG=1"
".build\blockres.exe" diag
if errorlevel 1 exit /b 1
set "RECOMP_BLOCKRES_DIAG="
set "RECOMP_BLOCKRES_LASTUSE=1"
".build\blockres.exe" lastuse
if errorlevel 1 exit /b 1
set "RECOMP_BLOCKRES_DIAG=1"
".build\blockres.exe" both
if errorlevel 1 exit /b 1
set "RECOMP_BLOCKRES_LASTUSE="
set "RECOMP_BLOCKRES_SNAPSHOT=1"
".build\blockres.exe" snapshot
exit /b %errorlevel%
