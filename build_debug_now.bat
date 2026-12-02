@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 (
    echo [ERREUR] vcvarsall a echoué
    exit /b 1
)
cmake --build build_debug --config Debug
exit /b %errorlevel%
