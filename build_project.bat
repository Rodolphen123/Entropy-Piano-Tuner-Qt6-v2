@echo off
setlocal
cd /d "%~dp0" || exit /b 1
call "%~dp0build_environment.bat" || exit /b 1
if exist ".qmake.stash" del ".qmake.stash"
qmake -spec win32-msvc entropypianotuner.pro || exit /b 1
nmake
exit /b %errorlevel%
