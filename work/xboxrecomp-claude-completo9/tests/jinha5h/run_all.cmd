@echo off
setlocal
cd /d "%~dp0"
call "%~dp0compilar.cmd"
if errorlevel 1 exit /b 1
".build\microjinha.exe" indices warp
if errorlevel 1 exit /b 1
for %%P in (scanout aliadas orden presion sonda) do (
    call "%~dp0probar_%%P.cmd" --built
    if errorlevel 1 exit /b 1
)
call "%~dp0..\blockres\run_all.cmd"
if errorlevel 1 exit /b 1
exit /b 0
