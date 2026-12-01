@echo off
setlocal
cd /d "%~dp0"
call "%~dp0compilar.cmd"
if errorlevel 1 exit /b 1
for %%P in (scanout aliadas orden presion sonda) do (
    call "%~dp0probar_%%P.cmd" --built
    if errorlevel 1 exit /b 1
)
exit /b 0
