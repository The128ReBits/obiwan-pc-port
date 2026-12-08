@echo off
rem INSTALAR-MANUAL.bat - manual install of the Star Wars Obi-Wan PC port (fan project).
rem Alternative to Instalar-Obi-Wan.exe for PCs where the antivirus gives a false positive.
rem It is plain text: open it with Notepad to see everything it does. It never downloads the game:
rem it builds the port from YOUR OWN ISO, with the Python that comes in this folder (python\)
rem and Microsoft's C++ compiler (Visual Studio 2022 Build Tools).
rem Drag the ISO onto this file, or double-click it and it will ask for the ISO.
setlocal EnableExtensions DisableDelayedExpansion
rem Run Windows' own programs (choice, where, reg...), never a same-named file in this folder.
set "NoDefaultCurrentDirectoryInExePath=1"
rem The ISO path as given, made absolute first: a relative one is relative to where this .bat was
rem started from, which stops being the current folder after the cd below.
set "ISO="
if not "%~1"=="" set "ISO=%~f1"
cd /d "%~dp0" 2>nul || goto :sin_carpeta
title Obi-Wan PC port - instalacion manual / manual install
set "PYTHONHOME="
set "PYTHONPATH="
set "PYTHONIOENCODING=utf-8"
set "PYTHONNOUSERSITE=1"
set "PY=%~dp0python\python.exe"
set "VERSION=0.5.1"

echo(
echo  Star Wars Obi-Wan - port nativo para PC %VERSION% (proyecto de fans / fan project)
echo  Instalacion manual / Manual install
echo  -------------------------------------------------------------------------------
echo  Este .bat es texto: abrelo con el Bloc de notas para ver todo lo que hace.
echo  This .bat is plain text: open it with Notepad to see everything it does.
echo(

rem --- 1. the folder -----------------------------------------------------------------
if exist "%PY%" if exist "tools\instalar_obiwan.py" goto :carpeta_ok
echo  [ERROR] Faltan archivos. Descomprime TODO el ZIP en una carpeta (por ejemplo C:\Juegos\Obi-Wan)
echo          y abre INSTALAR-MANUAL.bat desde ahi, no desde dentro del ZIP.
echo          Files are missing. Extract the WHOLE zip to a folder (for example C:\Games\Obi-Wan)
echo          and run INSTALAR-MANUAL.bat from there, not from inside the zip.
goto :fallo
:carpeta_ok
rem Only exit code 0 counts as success: a crash gives a negative code that "if errorlevel 1" misses.
"%PY%" -I -c "import os, sys; sys.exit(0 if os.getcwd().isascii() else 1)" && goto :ruta_ok
echo  [AVISO] La ruta de esta carpeta tiene tildes, enes u otros caracteres especiales y la compilacion
echo          puede fallar. Mejor algo como C:\Juegos\Obi-Wan.
echo  [WARNING] This folder's path has accents or other special characters and the build may fail.
echo          Better something like C:\Games\Obi-Wan.
choice /c SYN /m " Seguir de todas formas? / Continue anyway? (S/Y = si/yes, N = no)"
rem choice: 1 = S, 2 = Y, 3 = N, 0 = interrupted. Only S/Y count as yes.
if errorlevel 3 goto :fallo
if not errorlevel 1 goto :fallo
:ruta_ok
rem Two "%%" signs in the path: Ninja links through "cmd.exe /C", which replaces a %%NAME%% pair that names
rem a variable even inside quotes. Checked here, before Visual Studio is offered (instalar_obiwan.py and
rem Instalar-Obi-Wan.exe make the same check).
"%PY%" -I -c "import os, sys; sys.exit(0 if os.getcwd().count('%%') < 2 else 1)" && goto :porcentaje_ok
echo  [ERROR] La ruta de esta carpeta tiene mas de un signo %% y la compilacion fallaria.
echo          Mueve la carpeta a otra ruta, por ejemplo C:\Juegos\Obi-Wan.
echo          This folder's path has more than one %% sign and the build would fail.
echo          Move the folder somewhere else, for example C:\Games\Obi-Wan.
goto :fallo
:porcentaje_ok

rem --- 2. language of the messages (from Windows' regional settings) -----------------
set "IDIOMA=en"
set "LOC="
for /f "tokens=3" %%a in ('reg query "HKCU\Control Panel\International" /v LocaleName 2^>nul ^| "%SystemRoot%\System32\findstr.exe" /c:"LocaleName"') do set "LOC=%%a"
if not defined LOC goto :idioma_ok
set "LOC=%LOC:~0,2%"
if /i "%LOC%"=="es" set "IDIOMA=es"
if /i "%LOC%"=="fr" set "IDIOMA=fr"
if /i "%LOC%"=="de" set "IDIOMA=de"
if /i "%LOC%"=="it" set "IDIOMA=it"
:idioma_ok

rem --- 3. the ISO (from the command line, set at the top, or asked for) -----------------
if defined ISO goto :tengo_iso
echo  Arrastra tu ISO de Star Wars: Obi-Wan a esta ventana (o escribe su ruta) y pulsa Enter.
echo  Drag your Star Wars: Obi-Wan ISO into this window (or type its path) and press Enter.
set /p "ISO= ISO: "
if not defined ISO goto :sin_iso
:tengo_iso
set "ISO=%ISO:"=%"
if not defined ISO goto :sin_iso
if exist "%ISO%" goto :iso_existe
echo  [ERROR] No encuentro / Not found: "%ISO%"
goto :fallo
:iso_existe
echo(
"%PY%" -X utf8 -B tools\instalar_obiwan.py --idioma %IDIOMA% --comprobar-iso --iso "%ISO%" || goto :iso_mala

rem --- 4. Microsoft's C++ compiler (Visual Studio 2022 Build Tools) ------------------
:buscar_vs
"%PY%" -X utf8 -B -c "import sys; sys.path.insert(0, 'tools'); import instalar_obiwan as i; v = i.find_vs(); print(' Visual Studio: ' + (v or '-')); sys.exit(0 if v else 1)" && goto :vs_ok
if defined VS_INTENTADO goto :vs_manual
set "VS_INTENTADO=1"
echo(
echo  Falta el compilador de Microsoft (Visual Studio 2022 Build Tools, la parte de C++).
echo  Microsoft's compiler is missing (Visual Studio 2022 Build Tools, the C++ part).
rem winget is Microsoft's App Installer: run that exact file, not whatever "winget" the PATH finds first.
set "WINGET=%LOCALAPPDATA%\Microsoft\WindowsApps\winget.exe"
if not exist "%WINGET%" goto :vs_manual
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :vs_winget
"%VSWHERE%" -products Microsoft.VisualStudio.Product.BuildTools -version "[17.0,18.0)" -property instanceId | "%SystemRoot%\System32\findstr.exe" /r "." >nul || goto :vs_winget
echo(
echo  Ya tienes Build Tools 2022, pero sin la parte de C++: abre "Visual Studio Installer",
echo  pulsa "Modificar" en Build Tools 2022 y marca "Desarrollo para el escritorio con C++".
echo  You already have Build Tools 2022, but without C++: open "Visual Studio Installer",
echo  press "Modify" on Build Tools 2022 and tick "Desktop development with C++".
goto :vs_manual
:vs_winget
echo(
echo  Se puede instalar ahora con winget, el instalador de aplicaciones de Windows: lo descarga de
echo  Microsoft (varios GB) y Windows pedira permiso de administrador. Al continuar aceptas la
echo  licencia de Microsoft: https://visualstudio.microsoft.com/license-terms/
echo  It can be installed now with winget, Windows' app installer: it downloads it from Microsoft
echo  (several GB) and Windows will ask for administrator permission. By continuing you accept
echo  Microsoft's license: https://visualstudio.microsoft.com/license-terms/
choice /c SYN /m " Instalarlo ahora? / Install it now? (S/Y = si/yes, N = no)"
if errorlevel 3 goto :vs_manual
if not errorlevel 1 goto :vs_manual
"%WINGET%" install --id Microsoft.VisualStudio.2022.BuildTools --exact --source winget --accept-package-agreements --accept-source-agreements --override "--add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.CMake.Project --includeRecommended --passive --wait --norestart"
goto :buscar_vs

:vs_ok
rem --- 5. extract the game files from the ISO, translate the code to C, compile -----
echo(
echo  Preparando el juego: copia los archivos de tu ISO, traduce el codigo a C y compila.
echo  Tarda bastante. No cierres esta ventana.
echo  Preparing the game: copies the files from your ISO, translates the code to C and compiles.
echo  It takes a while. Do not close this window.
echo(
rem tools\instalar_manual.py runs tools\instalar_obiwan.py, shows its output and keeps it in instalacion.log.
"%PY%" -X utf8 -B tools\instalar_manual.py %IDIOMA% "%ISO%" || goto :fallo_juego
if not exist "Obi-Wan.exe" goto :fallo_juego

rem Same marker as Instalar-Obi-Wan.exe, so the exe can update this folder later.
> obiwan_instalacion.txt echo Star Wars Obi-Wan PC port, installed by INSTALAR-MANUAL.bat
>> obiwan_instalacion.txt echo version=%VERSION%
>> obiwan_instalacion.txt echo Uninstall: delete this folder. Saved games are kept apart, in %%LOCALAPPDATA%%\ObiWanRecomp-dev\saves
>> obiwan_instalacion.txt echo (unless the settings point [Paths] carpeta_partidas inside this folder: copy it first)

echo(
echo  ===============================================================================
echo   LISTO. Abre "Obi-Wan.exe" de esta carpeta: ahi tienes los ajustes y el juego.
echo   DONE. Start "Obi-Wan.exe" in this folder: settings and game in one window.
echo   "%~dp0Obi-Wan.exe"
echo  ===============================================================================
choice /c SYN /m " Abrir Obi-Wan.exe ahora? / Open Obi-Wan.exe now? (S/Y = si/yes, N = no)"
if errorlevel 3 goto :fin
if not errorlevel 1 goto :fin
start "" "%~dp0Obi-Wan.exe"
goto :fin

:sin_carpeta
echo  [ERROR] No puedo usar esta carpeta (una carpeta de red?). Descomprime el ZIP en una carpeta
echo          de este PC, por ejemplo C:\Juegos\Obi-Wan.
echo          Can't use this folder (a network folder?). Extract the zip to a folder on this PC,
echo          for example C:\Games\Obi-Wan.
goto :fallo

:sin_iso
echo  [ERROR] No has dado ninguna ISO. / No ISO given.
goto :fallo

:iso_mala
echo(
echo  [ERROR] Esa ISO no sirve: de momento solo sirve Star Wars: Obi-Wan (USA) de Xbox.
echo          That ISO can't be used: for now only Star Wars: Obi-Wan (USA) for the Xbox works.
goto :fallo

:vs_manual
echo(
echo  Instalalo a mano / Install it by hand:
echo   1. Descarga / Download "Build Tools for Visual Studio 2022":
echo      https://aka.ms/vs/17/release/vs_BuildTools.exe
echo   2. Marca / Tick "Desarrollo para el escritorio con C++" / "Desktop development with C++"
echo      (si ya lo tienes instalado, pulsa "Modificar" / if already installed, press "Modify").
echo   3. Cuando termine, vuelve a abrir INSTALAR-MANUAL.bat. / When it finishes, run INSTALAR-MANUAL.bat again.
rem The version-pinned 2022 download (the generic Build Tools page offers a newer one, which is not accepted).
start "" "https://aka.ms/vs/17/release/vs_BuildTools.exe"
goto :fallo

:fallo_juego
echo(
echo  [ERROR] Ha fallado la preparacion del juego. Si abres una issue en GitHub, adjunta el archivo
echo          instalacion.log de esta carpeta (o el texto de esta ventana si arriba pone que el log
echo          NO es de esta instalacion): https://github.com/The128ReBits/obiwan-pc-port/issues
echo          Preparing the game failed. If you open a GitHub issue, attach instalacion.log from this folder
echo          (or the text of this window if it says above that the log is NOT from this install).
goto :fallo

:fallo
echo(
pause
exit /b 1

:fin
echo(
pause
exit /b 0
