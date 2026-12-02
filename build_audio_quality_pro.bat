@echo off
setlocal EnableDelayedExpansion

echo ========================================
echo  Audio Quality Pro — Build Script
echo  Compilation C avec FFmpeg DYNAMIQUE (DLL, conforme LGPL)
echo ========================================
echo.

set PROJECT_DIR=%~dp0
set BUILD_DIR=%PROJECT_DIR%build
set VCPKG_DIR=C:\Users\laure\vcpkg
set VS_BUILD_TOOLS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools

REM --------------------------------------------------
REM Etape 1 : Initialiser l'environnement VS
REM --------------------------------------------------
echo [1/4] Initialisation environnement Visual Studio...
call "%VS_BUILD_TOOLS%\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 (
    echo ERREUR : Impossible d'initialiser l'environnement VS.
    pause
    exit /b 1
)
echo    MSVC Version : !VSCMD_VER!
echo    Architecture : !VSCMD_ARG_TGT_ARCH!
echo.

REM --------------------------------------------------
REM Etape 2 : Installer FFmpeg via vcpkg (dans l'env VS)
REM --------------------------------------------------
echo [2/4] Verification/Installation FFmpeg via vcpkg...
REM Verifier si ffmpeg:x64-windows (dynamique) est installe
if exist "%VCPKG_DIR%\installed\x64-windows\bin\avcodec-63.dll" (
    echo    FFmpeg dynamique deja installe dans vcpkg.
) else (
    echo    Installation de ffmpeg:x64-windows - DLL dynamique...
    call "%VCPKG_DIR%\vcpkg.exe" install ffmpeg:x64-windows --disable-metrics
    if errorlevel 1 (
        echo.
        echo ERREUR : Echec de l'installation FFmpeg.
        echo Essayer manuellement : vcpkg install ffmpeg:x64-windows
        pause
        exit /b 1
    )
)
echo.

REM --------------------------------------------------
REM Etape 3 : Configuration CMake
REM --------------------------------------------------
echo [3/4] Configuration CMake...
rmdir /s /q "%BUILD_DIR%" 2>nul
mkdir "%BUILD_DIR%"

cmake -B "%BUILD_DIR%" ^
    -A x64 ^
    -S "%PROJECT_DIR%"

if errorlevel 1 (
    echo.
    echo ERREUR : Echec de la configuration CMake.
    pause
    exit /b 1
)
echo.

REM --------------------------------------------------
REM Etape 4 : Compilation
REM --------------------------------------------------
echo [4/4] Compilation (Release)...
cmake --build "%BUILD_DIR%" --config Release

if errorlevel 1 (
    echo.
    echo ERREUR : Echec de la compilation.
    echo Verifier les messages d'erreur ci-dessus.
    pause
    exit /b 1
)

echo.
echo ========================================
echo  BUILD TERMINE AVEC SUCCES !
echo  Executable : %BUILD_DIR%\Release\audio_quality_pro.exe
echo  + DLLs FFmpeg (LGPL) copiees a cote de l'exe.
echo  Redistribuer l'exe AVEC ses DLLs (+ VC++ Redistributable
echo  si absent sur la machine cible).
echo ========================================
echo.
pause
