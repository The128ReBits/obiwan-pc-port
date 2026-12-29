@echo off
rem Builds and runs the pose_holster fixture (src/postura.c) with MSVC.
rem Needs an MSVC x64 environment (vcvars64). Output in the folder given as
rem the first argument, or %TEMP%\pose_holster.
setlocal
set "HERE=%~dp0"
set "OUT=%~1"
if "%OUT%"=="" set "OUT=%TEMP%\pose_holster"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /W3 /O2 /I "%HERE%." "%HERE%test_pose_holster.c" "%HERE%..\..\src\postura.c" /Fo"%OUT%\\" /Fe"%OUT%\test_pose_holster.exe" >"%OUT%\build.log" || (type "%OUT%\build.log" & exit /b 2)
"%OUT%\test_pose_holster.exe" || exit /b 1
"%OUT%\test_pose_holster.exe" off || exit /b 1
exit /b 0
