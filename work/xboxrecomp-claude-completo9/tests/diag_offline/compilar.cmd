@echo off
rem RECOMP_DIAG sin el juego: veredictos, ida y vuelta de la linea [DIAG] y el
rem informe de "Jugar y medir". Con los avisos del lanzador de Obi-Wan.exe
rem (/W4 /WX /utf-8): si esto compila, el informe no rompe build_obiwan_fusion.
rem Los archivos de prueba van a %TEMP%\obiwan_diag_offline (Windows puede no
rem dejar a un exe nuevo escribir dentro de Documentos).
setlocal
cd /d "%~dp0"
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" if defined VCToolsInstallDir goto :compilar
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
:compilar
cd /d "%~dp0"
if not exist ".build" mkdir ".build"
cl /nologo /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /Fo:".build\test_diag.obj" /Fe:".build\test_diag.exe" test_diag.c
if errorlevel 1 exit /b 1
set "SALIDA=%TEMP%\obiwan_diag_offline"
if not exist "%SALIDA%" mkdir "%SALIDA%"
".build\test_diag.exe" "%SALIDA%"
exit /b %errorlevel%
