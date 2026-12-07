@echo off
setlocal
rem Prueba offline de ediciones (auditoría 2026-12-06). Solo compila el arnés:
rem no arranca el juego, el lanzador ni el configurador.
if not defined VS set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 3
cd /d "%~dp0"
if not exist obj mkdir obj
cl /nologo /Od /W4 /WX /utf-8 /DUNICODE /D_UNICODE /Foobj\ test_ediciones.c /link /SUBSYSTEM:CONSOLE advapi32.lib bcrypt.lib user32.lib /OUT:test_ediciones.exe || exit /b 6
