@echo off
setlocal
rem Claude 2026-11-26: builds build\setup\Instalar-Obi-Wan.exe (the installer for players).
rem Needs MSVC 2022 and a Python 3.12 with capstone 5.0.9 (set PY312 to its python.exe if "py -3.12" is not it).
if not defined VS set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
rem vcvars64.bat calls vswhere.exe from PATH
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 3
cd /d "%~dp0.."
if not exist build\setup mkdir build\setup
if defined PY312 ("%PY312%" -I -B tools\hacer_payload_setup.py build\setup\payload.zip || exit /b 4) else (py -3.12 -I -B tools\hacer_payload_setup.py build\setup\payload.zip || exit /b 4)
rc /nologo /fo build\setup\setup_obiwan.res tools\setup_obiwan.rc || exit /b 5
cl /nologo /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /Fobuild\setup\ tools\setup_obiwan.c build\setup\setup_obiwan.res /link /SUBSYSTEM:WINDOWS /MANIFEST:NO comctl32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib urlmon.lib wintrust.lib crypt32.lib advapi32.lib user32.lib gdi32.lib comdlg32.lib /OUT:build\setup\Instalar-Obi-Wan.exe || exit /b 6
rem Claude 2026-12-08 (issue #10): Defender's definitions flagged the published 0.5.0 installer as
rem Trojan:Win32/Wacatac.B!ml. Scan the new one before it can be published (report only, nothing is
rem quarantined by this scan). Update the definitions first (MpCmdRun -SignatureUpdate) for a current
rem verdict. RECOMP_FIX_SETUP_AV_GATE=0 skips the check.
if "%RECOMP_FIX_SETUP_AV_GATE%"=="0" goto :eof
set "MPCMD=%ProgramFiles%\Windows Defender\MpCmdRun.exe"
if not exist "%MPCMD%" (echo AV_GATE: no MpCmdRun.exe, not checked & goto :eof)
for /f "usebackq delims=" %%v in (`powershell -NoProfile -Command "(Get-MpComputerStatus).AntivirusSignatureVersion"`) do echo AV_GATE: Defender definitions %%v
rem MpCmdRun also exits with 2 when the scan fails (e.g. missing file), so the verdict comes from its text.
"%MPCMD%" -Scan -ScanType 3 -File "%CD%\build\setup\Instalar-Obi-Wan.exe" -DisableRemediation > build\setup\av_gate.txt 2>&1
findstr /c:"found no threats" build\setup\av_gate.txt >nul && (echo AV_GATE: clean & goto :eof)
type build\setup\av_gate.txt
findstr /r /c:"found [0-9][0-9]* threats" build\setup\av_gate.txt >nul && (echo AV_GATE: Defender flags build\setup\Instalar-Obi-Wan.exe, do not publish it & exit /b 7)
echo AV_GATE: the scan failed, not checked
exit /b 8
