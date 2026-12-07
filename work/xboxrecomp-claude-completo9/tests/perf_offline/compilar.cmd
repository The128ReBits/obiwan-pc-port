@echo off
rem Offline renderer profile: builds .build\perf.exe (as the game: /O2) and
rem .build\perf_prof.exe (/Ob1, for the --sample report's function names).
setlocal
cd /d "%~dp0"
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" if defined VCToolsInstallDir goto :compilar
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
:compilar
if not exist ".build" mkdir ".build"
set "SRC=..\..\src"
set "INC=/I"%SRC%" /I"%SRC%\kernel" /I"%SRC%\kernel\gpu_tt\compat""
set "LIBS=d3d11.lib dxgi.lib dxguid.lib user32.lib dbghelp.lib"
cl /nologo /std:c11 /O2 /Gy /Gw /utf-8 /W1 /Zi %INC% /Fd:".build\perf.pdb" /Fo:".build\perf.obj" /Fe:".build\perf.exe" perf.c /link /debug /opt:ref %LIBS%
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /O2 /Ob1 /Gy /Gw /utf-8 /W1 /Zi %INC% /Fd:".build\perf_prof.pdb" /Fo:".build\perf_prof.obj" /Fe:".build\perf_prof.exe" perf.c /link /debug /opt:ref %LIBS%
exit /b %errorlevel%
