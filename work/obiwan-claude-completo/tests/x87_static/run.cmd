@echo off
rem Differential test of the x87 forms of tools\localiza_regs.py.
rem   run.cmd <new copies> <old copies> <out dir> [runs per function] [more compiler options]
rem Random memory now and then holds a signalling NaN. With plain /O2 a copy of one
rem may keep or set its quiet bit, which 200 runs show in 2 of 1944 functions
rem (sub_0006D020, sub_002E34F0). To compare without that: run.cmd n o out 200 /fp:strict
setlocal
set "HERE=%~dp0"
set "NEW=%~f1"
set "OLD=%~f2"
set "OUT=%~f3"
set "RUNS=%~4"
if "%RUNS%"=="" set "RUNS=200"
set "VS=C:\Program Files\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VS%" set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VS%" set "VS=C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call "%VS%" >nul
python -B "%HERE%genera.py" "%NEW%" "%OLD%" "%OUT%" 6 || exit /b 1
cd /d "%OUT%"
del /q *.obj test_x87_static.exe 2>nul
cl /nologo /MP4 /O2 /Ob1 /DNDEBUG -std:c11 -MD /bigobj /w %~5 /I"%HERE%." /I"%HERE%..\..\src\recomp\gen" /I. t_N*.c t_V*.c "%HERE%test_main.c" /Fe:test_x87_static.exe >compila.txt 2>&1
if errorlevel 1 (findstr /c:"error" compila.txt & exit /b 1)
.\test_x87_static.exe %RUNS%
