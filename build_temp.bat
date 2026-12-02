@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64
cd /d "%~dp0"
rmdir /s /q build 2>nul
mkdir build
cmake -B build -A x64 -S .
if errorlevel 1 (
    echo CMAKE CONFIG FAILED
    pause
    exit /b 1
)
cmake --build build --config Release
if errorlevel 1 (
    echo BUILD FAILED
    pause
    exit /b 1
)
echo BUILD SUCCESS
pause