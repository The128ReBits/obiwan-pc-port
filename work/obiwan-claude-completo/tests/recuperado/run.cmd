@echo off
rem Builds and runs the fixture of src/recuperado.c with MSVC (vcvars64).
rem Output in the folder given as the first argument, or %TEMP%\recuperado.
setlocal
set "HERE=%~dp0"
set "OUT=%~1"
if "%OUT%"=="" set "OUT=%TEMP%\recuperado"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /W3 /O2 /D_CRT_SECURE_NO_WARNINGS "%HERE%test_recuperado.c" /Fo"%OUT%\\" /Fe"%OUT%\test_recuperado.exe" >"%OUT%\build.log" || (type "%OUT%\build.log" & exit /b 2)
"%OUT%\test_recuperado.exe" || exit /b 1
exit /b 0
