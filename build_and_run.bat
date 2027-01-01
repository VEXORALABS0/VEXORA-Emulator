@echo off
setlocal enabledelayedexpansion
cd /d "%~dp0"

:: Prefer vendored MinGW; fall back to PATH.
if exist "C:\vx-mingw64\bin\cmake.exe" set "PATH=C:\vx-mingw64\bin;%PATH%"

set "MAKE=mingw32-make"
if not exist "C:\vx-mingw64\bin\mingw32-make.exe" set "MAKE=make"

:menu
cls
echo ========================================
echo   VEXORA Emulator - build and run
echo ========================================
echo.
echo   1. Build (cmake configure + make)
echo   2. Run existing build-mingw\Vexora.exe
echo   3. Build then run
echo   0. Exit
echo.
set /p CHOICE="pick [1-3 or 0]: "

if "%CHOICE%"=="1" goto :build
if "%CHOICE%"=="2" goto :run
if "%CHOICE%"=="3" goto :build_run
if "%CHOICE%"=="0" goto :eof
echo bad choice, try again.
goto :menu

:build
if not exist build-mingw mkdir build-mingw
pushd build-mingw
cmake -G "MinGW Makefiles" ..
if errorlevel 1 goto :fail
%MAKE% -j4
if errorlevel 1 goto :fail
popd
echo [OK] build complete: build-mingw\Vexora.exe
pause
goto :menu

:run
if not exist "build-mingw\Vexora.exe" (
    echo [FAIL] build-mingw\Vexora.exe not found - pick 1 first.
    pause
    goto :menu
)
start "" "build-mingw\Vexora.exe"
goto :menu

:build_run
if not exist build-mingw mkdir build-mingw
pushd build-mingw
cmake -G "MinGW Makefiles" ..
if errorlevel 1 goto :fail
%MAKE% -j4
if errorlevel 1 goto :fail
popd
echo [OK] build complete - launching
start "" "build-mingw\Vexora.exe"
pause
goto :menu

:fail
popd
echo [FAIL] build step failed.
pause
goto :menu
