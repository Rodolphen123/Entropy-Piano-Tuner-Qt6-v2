@echo off
setlocal
call "%~dp0build_environment.bat" || exit /b 1
cd /d "%~dp0qtmidi" || exit /b 1
if exist .qmake.stash del .qmake.stash
qmake -spec win32-msvc || exit /b 1
nmake || exit /b 1
nmake install
exit /b %errorlevel%
