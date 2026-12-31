:: ========================================================================
:: basic system environment
:: 
:: Set the variables to the correct paths
:: ========================================================================

:: Path to the Qt Installer Framework bin directory
rem Set QtIFW to the Qt Installer Framework bin directory in your user environment.

:: Installer type (--online, --offline, --offline-only, online-only)
set installer_type=online-only

:: Path to the Qt Creator bin directory
rem Set QtCreatorPath to the Qt Creator bin directory in your user environment.

:: Compiler to use: msvc or mingw
set compiler=mingw

:: Specific arguments to jom (e.g. -j4)
set jomargs=-j6

:: Path to the Visual Studio installation
rem Set VSPath to the Visual Studio installation directory in your user environment.

:: Path to the MinGW bin directory
rem Set MinGWPath only when using MinGW.

:: QtHome dir
rem Set QtHome to your Qt installation root.

:: Path to the 32-bit Qt kit root
rem Set QtDir_x86 to the 32-bit Qt kit root if needed.

:: Path to the 64-bit Qt kit root
rem Set QtDir_x64 to the 64-bit Qt kit root.

:: Path to the cygwin bin dir (e.g. "C:\cygwin64\bin")
rem Set CygwinBin only if required.

:: The used msvc_spec (default win32-msvc2013, also win32-g++ for MinGW)
set msvc_spec=win32-g++
