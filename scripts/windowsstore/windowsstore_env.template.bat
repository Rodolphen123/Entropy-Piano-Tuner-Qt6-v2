:: ========================================================================
:: basic system environment
:: 
:: Set the variables to the correct paths
:: ========================================================================

:: Specific arguments to jom (e.g. -j4)
set jomargs=-j6

:: Path to the Visual Studio installation
rem Set VSPath to the Visual Studio installation directory in your user environment.

:: Path to the Windows SDK bin directory
rem Set WinKitPath to the Windows SDK bin directory.

:: Path to the Qt kit root
rem Set QtHome to your Qt kit root.

:: Path to the Qt Creator bin directory
rem Set QtCreatorPath to the Qt Creator bin directory.

:: Set output name
set outname="entropypianotuner"

:: set tunerdir path
cd ..\..

set tunerdir=%CD%
set publishdir=%tunerdir%\publish
set windowsstoredir=%tunerdir%\scripts\windowsstore

cd scripts\windowsstore

