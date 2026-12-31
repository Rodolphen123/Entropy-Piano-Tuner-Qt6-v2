@echo off
rem Called by the root build scripts. Keep the environment in the caller.
if defined EPT_VCVARSALL goto use_override
if defined VSCMD_VER goto qt_environment
if exist "%~dp0..\..\VC\Auxiliary\Build\vcvarsall.bat" (
    set "EPT_VCVARSALL=%~dp0..\..\VC\Auxiliary\Build\vcvarsall.bat"
    goto use_override
)
set "EPT_VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%EPT_VSWHERE%" goto no_visual_studio
set "EPT_VS_ROOT="
for /f "usebackq tokens=*" %%I in (`"%EPT_VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "EPT_VS_ROOT=%%I"
if not defined EPT_VS_ROOT goto no_visual_studio
set "EPT_VCVARSALL=%EPT_VS_ROOT%\VC\Auxiliary\Build\vcvarsall.bat"

:use_override
if not exist "%EPT_VCVARSALL%" goto no_visual_studio
call "%EPT_VCVARSALL%" x64
if errorlevel 1 exit /b 1

:qt_environment
rem EPT_QT_DIR and QTDIR point to the Qt kit root, containing bin\qmake.exe.
if defined EPT_QT_DIR goto use_qt_override
if defined QTDIR if exist "%QTDIR%\bin\qmake.exe" set "PATH=%QTDIR%\bin;%PATH%"
where qmake.exe >nul 2>nul
if not errorlevel 1 goto check_qt
rem Also support Qt installed beside the development tree or at the system drive root.
for /d %%V in ("%~dp0..\..\..\Qt\6.*") do for /d %%D in ("%%~fV\msvc*_64") do if exist "%%~fD\bin\qmake.exe" if not defined EPT_QT_DIR set "EPT_QT_DIR=%%~fD"
if not defined EPT_QT_DIR for /d %%V in ("%~d0\Qt\6.*") do for /d %%D in ("%%~fV\msvc*_64") do if exist "%%~fD\bin\qmake.exe" if not defined EPT_QT_DIR set "EPT_QT_DIR=%%~fD"
if not defined EPT_QT_DIR for /d %%V in ("%SystemDrive%\Qt\6.*") do for /d %%D in ("%%~fV\msvc*_64") do if exist "%%~fD\bin\qmake.exe" if not defined EPT_QT_DIR set "EPT_QT_DIR=%%~fD"
if defined EPT_QT_DIR goto use_qt_override
goto check_qt

:use_qt_override
if not exist "%EPT_QT_DIR%\bin\qmake.exe" goto no_qt
set "PATH=%EPT_QT_DIR%\bin;%PATH%"

:check_qt
where qmake.exe >nul 2>nul
if errorlevel 1 goto no_qt
where nmake.exe >nul 2>nul
if errorlevel 1 goto no_visual_studio
exit /b 0

:no_visual_studio
echo Visual Studio C++ x64 introuvable. Installez les outils C++ ou definissez EPT_VCVARSALL.
exit /b 1

:no_qt
echo Qt qmake introuvable. Ajoutez le kit Qt MSVC au PATH ou definissez EPT_QT_DIR.
exit /b 1
