@echo off
setlocal
cd /d "%~dp0"
if not "%~1"=="--built" (
    call "%~dp0compilar.cmd"
    if errorlevel 1 exit /b 1
)
for %%D in (warp hardware) do (
    for %%F in (sdr scrgb) do (
        for %%S in (1 4) do (
            ".build\microjinha.exe" sonda %%D %%F %%S
            if errorlevel 1 exit /b 1
        )
    )
)
exit /b 0
