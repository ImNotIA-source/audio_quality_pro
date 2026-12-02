@echo off
setlocal EnableDelayedExpansion

REM Build script without pause - for automated builds
set PROJECT_DIR=%~dp0
set BUILD_DIR=%PROJECT_DIR%build
set VS_BUILD_TOOLS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools

REM Initialize VS environment
call "%VS_BUILD_TOOLS%\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 (
    echo ERROR: Cannot initialize VS environment.
    exit /b 1
)

REM Build Debug
echo Building Debug...
cmake --build "%BUILD_DIR%" --config Debug
if errorlevel 1 (
    echo ERROR: Debug build failed.
    exit /b 1
)

echo Debug build succeeded!

REM Build Release
echo Building Release...
cmake --build "%BUILD_DIR%" --config Release
if errorlevel 1 (
    echo ERROR: Release build failed.
    exit /b 1
)

echo Release build succeeded!
echo ========================================
echo BUILD TERMINE AVEC SUCCES !
echo ========================================
