@echo off
rem Builds and runs the scope_null fixture (src/ambito.c) with MSVC.
rem Needs an MSVC x64 environment (vcvars64). Output in the folder given as
rem the first argument, or %TEMP%\scope_null.
setlocal
set "HERE=%~dp0"
set "OUT=%~1"
if "%OUT%"=="" set "OUT=%TEMP%\scope_null"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /W3 /O2 /I "%HERE%." "%HERE%test_scope_null.c" "%HERE%..\..\src\ambito.c" /Fo"%OUT%\\" /Fe"%OUT%\test_scope_null.exe" >"%OUT%\build.log" || (type "%OUT%\build.log" & exit /b 2)
"%OUT%\test_scope_null.exe" || exit /b 1
"%OUT%\test_scope_null.exe" off || exit /b 1
exit /b 0
