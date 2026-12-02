@echo off
setlocal EnableDelayedExpansion
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64
if errorlevel 1 ( echo ERROR: vcvarsall failed & exit /b 1 )
set "CMAKE_PATH=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
"%CMAKE_PATH%" --build build --config Debug
echo Debug exit: !errorlevel!
"%CMAKE_PATH%" --build build --config Release
echo Release exit: !errorlevel!
echo DONE
