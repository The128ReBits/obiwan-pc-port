@echo off
setlocal
rem Prueba offline de las ISO reducidas con el importador real del configurador
rem (auditoría 2026-12-06). Solo compila el arnés: no arranca el juego, el
rem lanzador ni el configurador. Mismas opciones y bibliotecas que
rem tools\build_configurador_obiwan.cmd, pero de consola.
if not defined VS set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 3
cd /d "%~dp0"
if not exist obj mkdir obj
cl /nologo /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /I..\..\..\tools /Foobj\ test_importar_iso.c /link /SUBSYSTEM:CONSOLE comctl32.lib uxtheme.lib dwmapi.lib shell32.lib ole32.lib oleaut32.lib uuid.lib comdlg32.lib xinput.lib xaudio2.lib windowscodecs.lib winmm.lib advapi32.lib gdi32.lib bcrypt.lib user32.lib /OUT:test_importar_iso.exe || exit /b 6
