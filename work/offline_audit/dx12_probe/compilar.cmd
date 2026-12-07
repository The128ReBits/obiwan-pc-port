@echo off
rem Compila y ejecuta la sonda Direct3D 12 offline (no carga el juego ni partidas).
rem Usa el HLSL del renderizador tal cual (solo lectura, por /I).
setlocal
if not defined VS set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 3
cd /d "%~dp0"
set "KDIR=%~dp0..\..\xboxrecomp-claude-completo9\src\kernel\gpu_tt\kernel"
if not defined DX12_PROBE_OUT set "DX12_PROBE_OUT=%TEMP%\oa\dx12_probe"
if not exist "%DX12_PROBE_OUT%" mkdir "%DX12_PROBE_OUT%"
cl /nologo /O2 /W4 /wd4201 /wd4204 /wd4221 /analyze /analyze:quiet /I "%KDIR%" dx12_probe.c /Fo"%DX12_PROBE_OUT%\\" /Fe"%DX12_PROBE_OUT%\dx12_probe.exe" /link /SUBSYSTEM:CONSOLE || exit /b 4
"%DX12_PROBE_OUT%\dx12_probe.exe" %*
