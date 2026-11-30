@echo off
setlocal
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto build
set "VSVARS="
rem vcvars64.bat calls vswhere.exe from PATH
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
if defined VS if exist "%VS%\VC\Auxiliary\Build\vcvars64.bat" set "VSVARS=%VS%\VC\Auxiliary\Build\vcvars64.bat"
if defined VSVARS goto vsvars
for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find VC\Auxiliary\Build\vcvars64.bat`) do set "VSVARS=%%I"
if not defined VSVARS exit /b 3
:vsvars
call "%VSVARS%" >nul || exit /b 3

:build
cd /d "%~dp0.." || exit /b 4
if not exist build\obiwan-fusion mkdir build\obiwan-fusion || exit /b 4
rc /nologo /d OBIWAN_FUSION /fo build\obiwan-fusion\configurador.res tools\configurador_obiwan.rc || exit /b 5
cl /nologo /c /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DwWinMain=obiwan_worker_winmain /Fobuild\obiwan-fusion\obiwan_worker.obj tools\lanzador_obiwan_completo9.c || exit /b 6
cl /nologo /O2 /W4 /WX /utf-8 /DUNICODE /D_UNICODE /DOBIWAN_FUSION /Fobuild\obiwan-fusion\ tools\configurador_obiwan.c build\obiwan-fusion\obiwan_worker.obj build\obiwan-fusion\configurador.res /link /SUBSYSTEM:WINDOWS /MANIFEST:NO comctl32.lib uxtheme.lib dwmapi.lib shell32.lib ole32.lib oleaut32.lib uuid.lib comdlg32.lib xinput.lib xaudio2.lib windowscodecs.lib winmm.lib advapi32.lib gdi32.lib bcrypt.lib user32.lib /OUT:"Obi-Wan.exe" || exit /b 7
