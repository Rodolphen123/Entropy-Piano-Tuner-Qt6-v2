# Compilation Windows

Depuis le dossier du projet, lancez `build_project.bat` pour générer avec qmake et compiler avec nmake. `build_and_launch_vs.bat` génère la solution Visual Studio. `build_qtmidi.bat` compile et installe qtmidi.

Les scripts partagent `build_environment.bat`. Il recherche les outils C++ x64 de Visual Studio dans l’arborescence de développement ou via `vswhere`. Il recherche Qt 6 MSVC dans le PATH, dans `QTDIR` ou dans les dossiers Qt proches du projet et à la racine des lecteurs concernés.

Pour choisir explicitement une installation, définissez avant le lancement

- `EPT_VCVARSALL` avec le chemin du fichier `vcvarsall.bat`.
- `EPT_QT_DIR` avec le dossier du kit Qt contenant `bin\qmake.exe`.

Les chemins peuvent être définis dans l’environnement de la session. Choisissez un kit Qt MSVC x64 compatible avec les outils Visual Studio utilisés.

Les anciens scripts de publication Windows et Windows Store utilisent leurs propres fichiers d’environnement utilisateur, à renseigner à partir des modèles dans `scripts/windows` et `scripts/windowsstore`.
