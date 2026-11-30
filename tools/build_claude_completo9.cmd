@echo off
rem Variante Claude completo-9 2026-11-12 (Jugar Obi-Wan 11): copia de completo-8 sin cambios funcionales (work\xboxrecomp-claude-completo9).
rem Copia nueva: no toca revision 13, causal-1, gpuwait-1, completo-1 a completo-8. El C del juego es el de work\obiwan-claude-completo (sin cambios).
setlocal
if not defined VS set "VS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 3
set "PATH=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cd /d "%~dp0.."
if not defined OBIWAN_BUILD_DIR set "OBIWAN_BUILD_DIR=%CD%\build\obiwan-claude-completo9-build"
if not defined OBIWAN_RUNTIME_DIR set "OBIWAN_RUNTIME_DIR=%CD%\build\obiwan-claude-completo-9"
if not defined OBIWAN_BUILD_JOBS set "OBIWAN_BUILD_JOBS=4"
cmake -S work\obiwan-claude-completo -B "%OBIWAN_BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOBIWAN_MSVC_IPO=OFF -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF -DXBOXRECOMP_DIR="%CD%\work\xboxrecomp-claude-completo9" -DCMAKE_PREFIX_PATH="%CD%\build\sdl2-win" -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="%OBIWAN_RUNTIME_DIR%" || exit /b 4
cmake --build "%OBIWAN_BUILD_DIR%" --target obiwan_recomp --parallel %OBIWAN_BUILD_JOBS% || exit /b 5
