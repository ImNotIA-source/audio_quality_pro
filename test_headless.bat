@echo off
cd /d "%~dp0"
build_debug\Debug\audio_quality_pro.exe "C:\Users\laure\Music\IN\01 Aint No Bird.mp3"
echo EXIT=%errorlevel%
