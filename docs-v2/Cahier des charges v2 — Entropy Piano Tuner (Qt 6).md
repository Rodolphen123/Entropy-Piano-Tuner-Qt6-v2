# Cahier des charges V2.14 — Entropy Piano Tuner (Qt 6) : amélioration acoustique et algorithmique

*Version consolidée du 20/12/2026. Statuts des constats techniques : **Vérifié** = lu directement dans le code ou dans un fichier .ept ; **Scan** = issu du scan du code, à confirmer par le banc d'essai.*

**En bref (tout le projet).** Entropy Piano Tuner calcule la hauteur idéale de chaque note d'un piano à partir de son enregistrement. Ce cahier des charges décrit comment rendre ce calcul plus juste (mesures plus précises), reproductible (même résultat à chaque lancement) et plus complet (exploration plus poussée, point de rupture du chevalet, journal des essais). Le temps de calcul n'est pas une contrainte : jusqu'à environ 45 minutes sont acceptables entre le scan du piano et l'accord.

## 0. Contexte et règles de travail

**En bref.** Où se trouve le code, comment on le modifie sans casser l'existant, et comment on nomme les notes.

- Dépôt : https://github.com/smcoppola/Entropy-Piano-Tuner-Qt6 (fork Qt 6 de levush/Entropy-Piano-Tuner, licence GPL v3).
- Environnement : Qt 6.10+, MSVC 2022 (qmake via build\_project.bat), édition sous VS Code / Visual Studio.
- Fichiers audités : signalanalyzer.cpp, fftanalyzer.cpp, fftadapter.h (acquisition et FFT) ; key.cpp, piano.cpp, keyboard.h, mathtools.cpp (modèle et maths) ; auditorypreprocessing.cpp, entropyminimizer.cpp, entropyminimizer.xml (prétraitement et moteur) ; mainwindow.cpp, calculationprogressgroup.cpp, algorithmparameters.cpp (interface et paramètres).
- Lus directement lors des revues : entropyminimizer.cpp et auditorypreprocessing.cpp (branche main), et un fichier .ept. Les autres constats viennent du scan.
- **Principe directeur** :
  1. Le module historique `entropyminimizer` reste intact : c'est la référence de non-régression.
  2. Le nouveau module `entropyminimizerv2` a sa **propre copie** du prétraitement (auditorypreprocessing). Les corrections 1.2 à 1.6 s'y appliquent, jamais à l'ancien module.
  3. Par défaut, les changements du code partagé (FFT, signal, maths) sont isolés derrière un paramètre dont la valeur par défaut préserve l'ancien comportement.
     **Exceptions documentées (amendées en V2.11) :**
     - **1.0** (échelle FFT, sous-bin) : s'applique globalement, y compris au moteur historique.
     - **1.3** (estimation de B par touche dans `estimateInharmonicity`) : s'applique globalement. Le moteur V1 en bénéficie. Justification : l'estimation de B est un progrès mesurable (pondération SNR, recherche fine) qui améliore la qualité du scan pour les deux moteurs, sans changer l'API. Le comportement de V1 change légèrement mais reste dans la dispersion inter-graines.
     - **1.9** (extraction des pics haute résolution) : s'ajoute au scan sans remplacer les résultats historiques existants (`recordedFrequency`, `measuredInharmonicity` sont conservés).
     - **1.10** (audio) : le défaut auto change le comportement sur les périphériques Float-capables (écart assumé, motivé par la qualité de capture).
  4. Les essais sur l'optimiseur (données figées) et ceux sur la FFT (signaux synthétiques, nouveaux scans) sont menés séparément, pour savoir ce qui a changé quoi.
- **Notation des notes** : notation scientifique (A4 = 440 Hz, soit La3 en notation française). **Un piano n'a pas toujours 88 touches** : le nombre de touches N et l'indice de A4 (mKeyNumberOfA4) viennent des paramètres du piano. Les notes sont donc exprimées par rapport à A4 (F3 = A4−16, F4 = A4−4). Les numéros de touche donnés en exemple (A0 = 0, F3 = 32, F4 = 44, A4 = 48) ne valent que pour un piano de 88 touches commençant à A0. Contrainte vue dans le code : ComputeInitialTuningCurve s'arrête si mKeyNumberOfA4 ≤ 13 ou si N − mKeyNumberOfA4 ≤ 13.
- **Diapason et référentiel ET440 (règle transversale, V2.11)** :
  - **Deux notions distinctes.** Le *diapason du piano* (`mConcertPitch`, réglable dans les options du piano) est la hauteur réelle du La4 de l'instrument enregistré. Le *référentiel ET440* est une grille de mesure interne **figée**, dans laquelle toutes les positions du moteur sont exprimées en cents (`rec_k`, `p_k`, `Δ_k`, entropie, courbure, régularisation).
  - **Où `mConcertPitch` intervient** : en amont, à la prise de son, pour l'affectation des pics mesurés aux touches (`KeyRecognizer::findNearestKey` via `17.3123·log(f/mConcertPitch)`, `FFTAnalyzer::estimateFrequency(finalKey, concertPitch, …)`) et pour la reconstruction de la fréquence cible de l'indicateur d'accord (`detectFrequencyOfKnownKey` : `concertPitch/440.0 · getComputedFrequency()`). C'est indispensable : sur un piano à 415 Hz, un La4 mesuré à 415 Hz est à −98 cents de A4=440 et serait sinon mal affecté.
  - **Où `mConcertPitch` n'intervient PAS (et ne doit pas intervenir)** : dans `entropyminimizerv2`, `entropyevaluator`, `entropyminimizermanager` et `auditorypreprocessing`. Ces modules travaillent **en relatif** dans le cadre ET440 : `rec_k` contient déjà l'offset du diapason réel (par exemple −19,8 cents pour un piano à 435), `p_k` est dans le même cadre, et `getDefiningTempFrequency(k, p_k, 440)` reconstruit la fréquence absolue correcte **parce que `p_k` porte déjà l'offset**. L'accord relatif (forme de la courbe, Δ entre touches) est donc **identique à 435 et à 440** ; seul l'accord absolu suit le diapason du piano, via `rec_k`.
  - **Ne pas « corriger » le 440 en dur dans le moteur** : passer `mConcertPitch` à la place de 440 dans `getEqualTempFrequency` / `getDefiningTempFrequency` **double-compterait** l'offset (par exemple `435 · 2^(−19,8/1200) ≈ 430`, pas 435). Le 440 interne est correct *par construction* ; c'est un choix de référentiel, pas un oubli.
  - **Vérification effectuée (V2.11)** : la chaîne amont utilise bien `piano->getConcertPitch()` (lu dans `keyrecognizer.cpp`, `fftanalyzer.cpp`, `signalanalyzer.cpp`). Aucun correctif de code n'est nécessaire ; cette règle est documentaire.
- **Reprise avec l'assistant** : il ne peut ouvrir que les liens collés dans le message (de préférence les liens Raw). Joindre ce document et les liens des fichiers à lire.

## 1. Objectifs

**En bref.** Sept objectifs, de la mesure du son jusqu'au suivi des essais.

1. Éliminer les biais de mesure amont : échelle FFT, estimation sous-bin des fréquences, estimation de l'inharmonicité B.
2. Supprimer la quantification et l'aléatoire : résolution continue (0,1 cent) et optimisation déterministe.
3. Explorer efficacement le paysage d'entropie : évaluation incrémentale, puis recherche multi-niveaux, sans contrainte de temps.
4. Respecter la mécanique du piano : point de rupture (Break), régularisation de courbure sans brider l'étirement, indicateur du gain d'entropie.
5. Rester ancré sur l'accord tempéré théorique étiré (courbe initiale de l'ancien module) : on n'invente pas un autre tempérament (voir 3.8).
6. Générer plusieurs candidats initiaux par construction progressive imitant l'accordeur (voir 3.9). L'entropie reste le critère principal ; l'objectif $J$ (entropie + régularisation) arbitre la sélection finale.

7. Journaliser les essais pour les comparer et les reproduire (voir 3.10).

## 2. Constats techniques consolidés

**En bref.** Ce que nous avons trouvé dans le code actuel : chaque ligne donne le défaut, le degré de certitude et le lot qui le traite.

| Réf | Fichier / fonction | Constat | Statut | Lot |
| --- | --- | --- | --- | --- |
| C1 | entropyminimizer.cpp (mPitch, modifySpectralComponent, getPitchET440) | mPitch est un std::vector\<int\> ; la fréquence enregistrée (getRecordedPitchET440AsInt) et la retouche manuelle de la courbe (getPitchET440) sont arrondies à l'entier : pas de 1 cent, jusqu'à ±0,5 cent d'erreur de placement. | Vérifié | 3.1, 3.6 |
| C2 | entropyminimizer.cpp (computeEntropy, addToAccumulator) | À chaque essai : copie de l'accumulateur, parcours total, normalisation et logarithme sur tous les bins. | Vérifié | 3.2 |
| C3 | entropyminimizer.cpp (minimizeEntropy) | Monte-Carlo à température nulle, graine aléatoire, arrêt heuristique (pbVel) : minima locaux et résultat variable selon la graine. | Vérifié | 3.3 |
| C4 | auditorypreprocessing.cpp (performAuditoryPreprocessing) | cleanSpectrum s'exécute avant extrapolateInharmonicity : il utilise donc un B potentiellement faux. | Vérifié | 1.2 |
| C5 | auditorypreprocessing.cpp (cutLowFrequencies) | Calcule 5·ftom(f)/6 au lieu de ftom(5f/6). | Vérifié | 1.6 |
| C6 | auditorypreprocessing.cpp (improveHighFrequencyPeaks) | À partir de A4, écrase les partiels 2 à 6 par un modèle synthétique. Le facteur vaut 0 à A4 : les partiels y sont mis à 0. Aucun test à 5 kHz malgré le commentaire. | Vérifié | 1.4 |
| C7 | auditorypreprocessing.cpp (applyMollifier) | Largeur df = 55/f + f/2000 : environ 122 cents à A0, environ 1 cent au-dessus de 400 Hz. | Vérifié | 1.5, 3.5 |
| C8 | fftanalyzer.cpp, fftadapter.h | Échelle FFT : b = 2·fft.size()/samplingRate au lieu de la vraie longueur N ; biais jusqu'à environ 0,5 cent sur fenêtres courtes. | Scan | 1.0 |
| C9 | fftanalyzer.cpp | Retourne un bin entier sans interpolatePeakPosition() ; estimateFrequencyShift() est calculé mais jamais appliqué. | Scan | 1.0 |
| C10 | fftanalyzer.cpp (estimateInharmonicity) | Balayage grossier par pas de 3 % (scan\_B \*= 1.03), poids égal pour tous les partiels même bruités. | Scan | 1.3 |
| C11 | signalanalyzer.cpp | Fenêtre de Hann commentée, remplacée par un fondu linéaire de 2 % : fuite spectrale. | Scan | 1.7 |
| C12 | keyboard.h, piano.cpp | mNumberOfBassKeys existe (défaut 28) ; Piano::getDefiningTempFrequency accepte déjà un double en cents. | Scan | 1.3, 2.1, 3.6 |
| C13 | entropyminimizer.cpp (ComputeInitialTuningCurve, getTolerance) | Courbe initiale heuristique (interpolation linéaire A3–A5, poids fixes 0,3/0,7) et tolérance par touche, calculée par rapport à A4 (formule cubique) : ±5 à A4, ±8 à A3, ±7 à A5, ±15 à A2 et A6, ±30 à A0 et A7, environ ±35 à C8. La tolérance est ignorée par les mouvements de section et par une touche déjà hors tolérance. | Vérifié | 3.8 |
| C14 | fichiers .ept | Aujourd'hui : résultats d'analyse et spectre logarithmique de 10 800 bins (`<spectrum>`), sans PCM brut ni FFT linéaire complète. Cible 1.9 : ajouter les candidats de pics haute résolution sans conserver le PCM. Fréquences de l'ancien format écrites avec 6 chiffres significatifs ; précision propre aux nouveaux pics à fixer en 1.9. | Vérifié | 0.1, 1.9, 3.6 |

## 3. Spécifications fonctionnelles et techniques

### Lot 0 — Jeu de référence, mesures de base et journal

**En bref.** Avant de modifier quoi que ce soit, on mesure comment l'ancien moteur se comporte, pour pouvoir dire ensuite si on s'améliore.

- **0.1 Jeu de référence** : au moins 3 pianos enregistrés (droit et queue), sauvegardés en .ept, plus des signaux synthétiques contrôlés (f0 et B connus, bruit, doublets d'unissons).
- **0.1 bis Plan d'essais (conséquence de C14)** : le .ept ne contient pas le son PCM brut et aucun WAV n'est conservé. Les anciens .ept servent à tester le prétraitement et l'optimiseur ; les correctifs FFT (1.0) se valident d'abord sur signaux synthétiques, puis sur de nouveaux scans. Pour le point 1.9, chaque nouveau scan extrait et conserve les candidats de pics haute résolution pendant l'acquisition, quel que soit le moteur choisi ensuite ; le PCM est ensuite jeté. Les anciens .ept ne permettent donc pas de valider la voie PCM du 1.9.
- **0.2 Mesure de base** : exécuter l'algorithme historique avec plusieurs graines ; relever la dispersion par touche (en cents), l'entropie finale et le temps. Conserver les courbes : elles servent de point de départ optionnel (3.3).
- **0.3 Journal des essais (3.10) mis en place dès cette phase**, pour que toutes les mesures soient comparables.

### Lot 1 — Analyse FFT et prétraitement spectral

**En bref.** On améliore la mesure du son (fréquences, inharmonicité) et le nettoyage des spectres avant le calcul.

- **1.0 Échelle FFT et sous-bin de f1** : le chemin partagé utilise la longueur réelle N\_fft (fq = q·Fs/N\_fft) et l'interpolation parabolique sous-bin de `findAccuratePeakFrequency()`. `estimateFrequencyShift()` est appliqué lorsque la superposition de la touche courante a au moins 3 partiels fiables et que f1 ≤ 1 000 Hz ; la superposition est vidée à chaque touche pour éviter toute réutilisation d'état périmé. Le décalage est calculé autour de 9,5 et borné à ±10 cents. L'ancien comportement FFT n'est pas préservé : le nouveau comportement s'applique aussi au moteur historique. Valider sur signaux synthétiques (fréquences, durées, fenêtres), puis sur de nouveaux scans ; le biais d'interpolation dépend du fenêtrage (1.7).
- **1.1 Pondération dBA** : conserver la courbe existante de convertToSPLA.
- **1.2 Ordre du prétraitement** *(copie v2, validé sur données : 30/21/14 touches concernées E5 → A7 sur les trois .ept de test)* : exécuter extrapolateInharmonicity() avant cleanSpectrum().
- **1.3 B fin et Break** *(copie v2 + chemin partagé)* : par touche, recherche en deux étapes (balayage grossier puis optimisation fine) avec pondération des partiels par rapport signal/bruit. Cette partie est implémentée dans `fftanalyzer.cpp` (chemin partagé) et s'applique globalement, y compris au moteur historique (règle 3 amendée). Entre touches, ajustement robuste de ln B (Theil-Sen) en deux segments, cordes filées \[0 .. breakKeyIndex−1\] et cordes nues \[breakKeyIndex .. N−1\]. breakKeyIndex vaut par défaut mNumberOfBassKeys mais reste modifiable (le pont des basses n'est pas forcément la limite filées / nues) ; à valider en traçant ln B selon la touche. 0 = désactivé. Moins de 6 valeurs valides dans un segment : repli sur getExpectedInharmonicity(f1).
  **Détails d'implémentation (V2.11) :**
  - Politique par défaut `inharmonicityPolicy = "keep"` : conserver B mesuré, sauf B ≤ 0, outliers, ou f > 2250 Hz (où B mesuré n'est pas fiable).
  - Détection automatique du Break (`detectBreakKey`) : recherche dans la fenêtre \[A4 − 36, A4 − 8\], seuil de saut 0.6 (calé sur les 4 pianos de référence), repli sur `mNumberOfBassKeys` si le saut est trop faible.
  - Ajustement Theil-Sen du segment « cordes nues » à partir de `breakKeyIndex + 8` (marge pour éviter la transition).
  - Seuil d'outlier dynamique autour du Break : `2.0 + 1.5 / (k − break + 1)` (élargi autour de la transition filées/nues).
  - Vecteur séparé `mSmoothedInharmonicity` (utilisé uniquement par `ComputeInitialTuningCurve`) : lissage des écarts > 0.2 en ln à partir de `breakKeyIndex + 8`. Les B des touches (nettoyage, pics synthétiques) ne sont pas modifiés.
- **1.4 improveHighFrequencyPeaks** *(copie v2)* : comparer (a) comportement actuel, (b) désactivé, (c) complément uniquement au-dessus de 5 kHz via max(mesuré, synthétique), sans jamais écraser les données réelles ni annuler A4. Choisir sur données.
- **1.5 Échelle du mollificateur** *(copie v2)* : applyMollifier(key, scale, maxBassWidthCents), scale = 1 reproduit l'actuel. La largeur df = scale·(55/f + f/2000) est intrinsèquement décroissante avec la fréquence : le plafond maxBassWidthCents s'applique à toutes les fréquences mais ne mord que dans les graves (cap 50 cents : actif sous 44 Hz à scale=1, sous 62 Hz à scale=2, sous 150 Hz à scale=10 ; il ne toucherait l'aigu qu'au-delà de scale ≈ 100, hors domaine d'usage). Valeur à fixer sur données. Conserver le spectre avant mollification (voir 1.8).
- **1.6 Coupure basse** *(copie v2)* : remplacer 5·ftom(f)/6 par ftom(5.0·f/6.0). À noter dans la non-régression.
- **1.7 Fenêtrage temporel** : fenêtre paramétrable pour comparer, sur signaux synthétiques, le fondu actuel (2 %), Tukey (α entre 0,1 et 0,2), Hann et Blackman-Harris.
- **1.8 Conservation en mémoire du spectre avant mollification (`spectrumcalculate`)** : chaque touche conserve pendant l'exécution une copie du spectre moteur après prétraitement et avant mollification. Cette copie sert à `H_moteur` (2.4) et permettra de restaurer le même spectre à chaque échelle du mollificateur (3.5), sans mollification en cascade. Le spectre source du `.ept` n'est pas remplacé. Le prétraitement est recalculé à chaque nouveau lancement ; le cache est volatil, non écrit ni relu dans le `.ept`. Les anciens tags éventuels `<spectrumcalculate>` sont ignorés et les nouveaux fichiers ne les écrivent pas. Le cache est vidé si les données sources correspondantes changent.
- **1.9 Estimation spectrale de B par touche (nouvelle étude + Patch 1.9.5 validé)** : à chaque nouveau scan, extraire les pics candidats haute résolution depuis le PCM brut avant son prétraitement, indépendamment du moteur qui sera sélectionné ensuite. Persister les candidats et leurs métadonnées dans un conteneur XML dédié `<highrespeaks>` avec des enfants `<highrespeak>` (`extractorVersion="2"`) ; ne pas réutiliser `<peak>` (balise V1 d'affichage/reconnaissance). Ne pas enregistrer le PCM.
  - **Garde-fous d'extraction (Patch 1.9.5)** : plancher d'intensité relative `0.005 * I_max`, plafond de fenêtre de recherche à `200 cents`, bijection partielle gloutonne « un pic, un rang » (tri par intensité décroissante puis fréquence croissante, affectation au seul rang `n*` minimisant `|Δc|`), et post-déduplication par fréquence (`±0.05 Hz`) à la relecture XML.
  - Ajuster conjointement f1 et B par régression robuste pondérée par l'incertitude fréquentielle. Fournir une confiance et des diagnostics (`HighResDiagnosticLabel`, sous-CDC 1.9 ter). Ne pas remplacer automatiquement le B du moteur avant validation complète sur répétitions de scans réels. Voir `CDC_1.9_Estimation_B_spectrale2.md` et `Patch-CDC-1.9.5`.
- **1.10 Capture audio en Float / Int32 (V2)** : la capture audio accepte désormais les formats Float, Int32 et Int16, au lieu de Int16 uniquement. Le PCM consommé en aval (FFT, signalanalyzer, 1.9, detectClipping) reste un vecteur de doubles dans [−1, 1] : rien ne change au-delà du AudioRecorder.
- **1.11 Contrôle visuel de la prise (UI)** *(implémenté et validé, interface uniquement)* : outil d'aide à l'accordeur pour identifier les touches aberrantes après une passe d'enregistrement, afin de les rescanner ciblément.
  - **Architecture et déclenchement** : contrôleur dédié `TakeCheckerWidget` (`MessageListener` autonome, `SignalAnalyzerGroupBox` restant passif) intégré dans `VolumeControlGroupBox` sous les boutons de niveau/mute, contenant le bouton à bascule « Contrôler la prise » et un label de résumé compact. L'analyse porte uniquement sur les touches enregistrées (`isRecorded()`). État purement session (`ui/diagnostics/showTakeChecker = false` au démarrage et à l'ouverture de projet).
  - **Logique de détection (calibrée terrain)** :
    - Qualité spectrale (`< 0.15` Critique, `< 0.25` Avertissement) évaluée uniquement sous `A4 + 7` (plafond de validité de la jauge legacy).
    - Cohérence de `B_legacy` : référence `B_ref` calculée par **régression linéaire robuste de Theil-Sen sur `ln(B)`** sur une fenêtre de ±8 voisines valides dans le même registre (cloisonnée au Break `numberOfBassKeys`), éliminant la contagion par paquets d'outliers. Seuils : `> 45 %` Critique, `> 25 %` Avertissement.
    - Présence de `B_legacy > 0` sous `A4 + 17` (`maxInharmonicityCheckSemitones`).
  - **Rendu et API d'overlay générique** : API par couches nommées (`setKeyOverlays` / `clearKeyOverlays`) sur `KeyboardGraphicsView` et `GraphicsKeyItem` (liseré 3 px rouge/orange + badge `!`), partagée avec le sous-CDC 1.9 bis, avec persistance au redessin et restauration stricte du `baseToolTip`.
  - **Impact** : aucune modification du `.ept` ni des calculs. Voir `Sous-CDC-1.11` (v2.3).

### Lot 2 — Interface, paramètres et indicateur d'entropie (Qt 6 / Qwt)

**En bref.** Ce que l'utilisateur voit et règle : le point de rupture, quelques paramètres, un indicateur de progression.

- **2.1 Point de rupture** : le champ « Index de la touche de rupture » existe déjà dans la feuille de piano (connecté à mNumberOfBassKeys, persisté dans le .ept, défaut 28). Deux lignes verticales visualisent la rupture, affichées si 0 < numberOfBassKeys < N : PlotsDialog (Qwt) : QwtPlotMarker VLine à numberOfBassKeys + getKeyOffset(). Conforme au CDC. TuningCurveGraph (GraphicsItem, role ROLE_BREAK_LINE) : visible pendant le calcul. Ajout pour le confort visuel.
- **2.2 Audit de la pondération psychoacoustique (avant toute extension)** : déjà établi : conversion dBA (courbe voisine de 40 phones) et seuil dur I0 = 1e-7 appliqué sur un spectre normalisé par touche ; pas de renormalisation après SPLA, donc un poids relatif des touches implicite. Reste à confirmer dans convertToSPLA et initializeSPLAFilter qu'aucune autre correction fréquentielle n'existe. Pas d'égaliseur 6 bandes ni de nouvelle pondération tant que l'audit n'a pas montré qu'une fonction manque et que son effet n'est pas validé expérimentalement (piste préférable à un égaliseur : rendre le niveau de la courbe et le seuil paramétrables).
- **2.3 Paramètres XML du plug-in** (entropyminimizerv2.xml) : budget de temps, nombre de cycles sans gain, poids de régularisation λ, fenêtre de recherche W, nombre de termes atténués au Break, calendrier multi-échelle, tolérance autour de la courbe initiale. Les constantes de la construction progressive (3.9) restent en dur dans le code.
  **Paramètres XML de `entropyminimizerv2.xml` (V2.14) :**

  | Paramètre | Type | Défaut | Plage | Rôle |
  | --- | --- | --- | --- | --- |
  | `scale` | double | `1.0` | 0.1-10.0 | Échelle du mollificateur (1.0 = legacy). |
  | `maxBassWidth` | double | `50.0` | 1.0-500.0 | Plafond de largeur dans les graves (cents). 500 est déjà très au-delà du besoin (~122 à A0). |
  | `breakKeyIndex` | int | `0` | 0-127 | Index de la première touche des cordes nues (0 = auto : `numberOfBassKeys`). |
  | `inharmonicityPolicy` | list | `keep` | `keep` / `replace` | `keep` = conserver B mesuré sauf B ≤ 0/outliers/f > 2250 Hz. `replace` = ancien comportement. |
  | `highFrequencyPeaksPolicy` | list | `complement` | `complement` / `off` / `legacy` | Politique de renforcement des raies > 5 kHz. |
  | `windowCents` | double | `3.0` | 0.1-20.0 | Rayon local de descente par coordonnées, borné par `getTolerance(k)`. |
  | `timeBudgetSeconds` | double | `2700` | 1-10800 | Budget total pour la génération des candidats et l'optimisation déterministe. |
  | `maxNoGainCycles` | int | `1` | 1-100 | Cycles complets VNS sans amélioration avant arrêt. |
  | **`lambda`** | double | `5e-5` | 0 - 5e-4 | **Régularisation de courbure** (nats/cents²). **Actif en production** (5e-5 à 1e-4). `0` = diagnostic seulement (montre la vallée plate). Exposé dans les paramètres de calcul pour le moment (à cacher plus tard). |
  | **`lambdaSchedule`** | list | `[0, 5e-6, 2e-5, 5e-5]` | vide ou liste strictement croissante de valeurs finies dans `[0 ; 5e-4]` | Si non vide, remplace le mode scalaire et exécute une passe par valeur, chaque passe partant du résultat de la précédente ; la dernière valeur est le λ final de `J`. Si vide, une seule passe utilise `lambda`. Valeurs invalides (non finies, négatives ou non strictement croissantes) : configuration rejetée avec diagnostic explicite. |
  | `breakAttenuation` | double | `0.1` | 0-1 | Poids des deux termes de courbure qui chevauchent le Break. |
  | `entropy` | double | `0` | (read-only) | Valeur courante de l'entropie (affichage). |
- **2.4 Indicateur H_rec, H_courbe et double référentiel** :
  - **Bouton dans l'onglet Calcul (CalculationProgressGroup)** : placé à côté des boutons « Lancer le calcul » et « Info », il déclenche une évaluation statique instantanée sans lancer d'optimisation.
  - **Double référentiel de mesure** :
    1. **Entropie moteur (H_moteur)** : calculée avec la chaîne de prétraitement complète de l'algorithme sélectionné (utile pour suivre la descente interne et l'effet des paramètres propres à v2). Les grandeurs H_moteur ne sont comparables qu'au sein d'un même moteur : elles ne servent pas aux comparaisons croisées.
    2. **Entropie du référentiel commun (H_commun)** : calculée sur les spectres enregistrés du .ept (`<spectrum>`, déjà issus de l'analyse FFT du scan — pas de son brut disponible, cf. C14), avec une chaîne figée indépendante du moteur et du modèle d'inharmonicité : normaliser → convertToSPLA (dBA + seuil) → renormaliser par touche → mollificateur à échelle 1, sans cap. Sont exclus : cleanSpectrum (filtrage par B), improveHighFrequencyPeaks (synthèse de partiels dépendante de B) et cutLowFrequencies (la pondération dBA suffit). La renormalisation après SPLA est indispensable : sans elle, le poids de chaque touche dépendrait de son niveau d'enregistrement, sans rapport avec l'accord (cf. audit 2.2). Ce score permet de comparer objectivement v1, v2, l'enregistrement et toute retouche manuelle sur une base commune.
  - **Définition versionnée** : la chaîne du référentiel commun est figée, numérotée et enregistrée dans le journal (3.10) ; tout changement ultérieur de la chaîne crée une nouvelle version, pour que les anciens journaux restent interprétables. Noter que ce référentiel n'est pas « sans modèle » : mollificateur, dBA et seuil sont des choix fixes et partagés ; « commun » signifie indépendant du moteur et du modèle d'inharmonicité.
  - **Suivi temps réel** : mise à jour à chaque retouche manuelle (MSG_CHANGE_TUNING_CURVE) via deux accumulateurs incrémentaux (un par référentiel, environ 15 Mo au total) ; affichage de H_rec, H_courbe et ΔH = H_courbe − H_rec dans les deux référentiels ; objectif < 1 ms par retouche. Indicateur de progression, pas une mesure indépendante de la qualité de l'accord ; comparable seulement pour un même piano et les mêmes réglages.

### Lot 3 — Cœur de l'optimiseur (entropyminimizerv2)

**En bref.** On remplace le tirage au sort par une recherche systématique, plus précise, et on ajoute un point de départ construit comme le ferait un accordeur.

- **3.1 Positionnement fractionnaire exact (pas de 0,1 cent)** : `mPitch` est représenté en double, en cents, et l'optimiseur explore les positions sur une grille de 0,1 cent. Pour chaque touche, conserver le résidu exact δ\_k = R\_k − rec\_k (R\_k = position enregistrée arrondie au cent le plus proche ; δ\_k ∈ [−0,5 ; +0,5] cent). Pour une position candidate p\_k, le déplacement spectral total est Δ\_k = p\_k − rec\_k = q\_k + φ\_k, où q\_k est le décalage entier en cents et φ\_k le résidu fractionnaire exact, incluant δ\_k et la position candidate. L'intégrer dans l'évaluation analytique du mollificateur : S'\_k,p(m) = Σ c\_k\[ms\]·w(ms − (m − q\_k) + φ\_k) / norme. **Ne pas approximer ce décalage par un mélange linéaire de bins voisins.** Des tables précalculées sont permises pour accélérer le calcul seulement si chaque fraction (dont les dixièmes de cent combinés au résidu propre à la touche) est calculée par la formule exacte du mollificateur, et non interpolée entre spectres décalés. Prérequis confirmé : les bins sont indexés en fréquence absolue (`Key::IndexToFrequency` ; 10 800 bins, soit 9 octaves de bins d'un cent). Dans V2, `getPitchET440` et `getRecordedPitchET440` (mesure et retouche manuelle) doivent préserver la précision fractionnaire, sans réarrondi à l'entier.
- **3.2 Objectif unique et entropie incrémentale** : J(x) = H\_globale(x) + λ·Σ w\_k·(x\_{k+1} − 2·x\_k + x\_{k−1})², H étant l'entropie de Shannon de la superposition des N spectres. H = ln S − T/S avec S = Σ A\_j et T = Σ A\_j·ln A\_j. Minimiser H revient à maximiser l'interaction entre partiels de touches différentes : seuls les bins où plusieurs touches se recouvrent les couplent. Spectres prétraités stockés sous forme creuse ; mise à jour en O(bins non nuls) ; recalcul de T de zéro à la fin de chaque balayage, avec contrôle de concordance à tolérance relative (environ 1e-9).
- **3.3 Optimisation globale finale (VNS déterministe)** : s'applique à un candidat complet de N notes ; distincte de la construction de 3.9.
  - Règle d'or : garder la meilleure solution connue (bestPitch, bestJ) ; toute exploration qui dégrade J est rejetée.
  - Point de départ : la courbe initiale (3.8) ; options : un candidat de 3.9, le résultat de l'ancien Monte-Carlo, ou la courbe aux moindres carrés sur les coïncidences de partiels.
  - Niveau 1 : descente par coordonnées, fenêtre \[−W, +W\] par touche, minimum exact, ordre de parcours déterminé alterné (de A4 vers les extrémités puis l'inverse).
  - Niveau 2 : blocs harmoniquement couplés (octaves k et k+12, quintes k et k+7, douzièmes k et k+19, triplets k, k+7, k+12), pas égal à la moitié de la largeur du mollificateur de l'échelle courante, grille de 3 valeurs par touche puis affinage. Évolution possible : graphe d'interactions calculé à partir des partiels réels et des B mesurés.
  - Niveau 3 : translations de section (touches ≤ k ou ≥ k) et recherche locale itérée avec une suite fixe de perturbations plus grandes que le mollificateur (par exemple blocs d'octaves de ±5 cents), puis descente complète.
  - La tolérance de 3.8 s'applique à tous les mouvements. Arrêt : un cycle complet sans amélioration (ΔJ inférieur à 1e-10), borné par le budget de temps et l'annulation (cancelThread()).
- **3.4 Régularisation de courbure** : pénalité sur la dérivée seconde `R_Break(x) = Σ_i w_i · (x_{i+1} − 2·x_i + x_{i−1})²`, λ configurable en nats par cents².
  - **Rôle de λ** : H_moteur est le terme principal ; R_Break est un terme de régularisation souple qui départage notamment les solutions de la vallée plate où ±1 cent sur une note change peu H. Le minimizer optimise `J(x) = H_moteur(x) + λ·R_Break(x)` à chaque essai. Ce n'est pas une contrainte dure sur R_Break. Garder λ petit (défaut 5e-5) ; ne pas l'augmenter pour forcer la régularité. Garde-fou indicatif : si à λ = 1e-4, H se dégrade de plus de ~0,005 nat par rapport à λ = 0, λ est trop fort.
  - **Défaut** : λ = **5e-5** (plage basse de production). Plage de production **5e-5 à 1e-4** ; au-delà de 3e-4, la régularisation rigidifie la courbe. **λ = 0 en passe scalaire = diagnostic seulement** (montre la vallée plate, mesure l'effet propre de la régularisation). Dans un schedule, λ = 0 peut servir de passe d'initialisation ; seule la solution de la dernière passe, au λ final, sert au classement.
  - **Priorité et continuation** : si `lambdaSchedule` est non vide, il remplace `lambda` et le minimizer exécute une passe par valeur, strictement croissante, chaque passe partant du résultat de la précédente ; la dernière valeur est le λ final utilisé pour classer les solutions par J. Si le schedule est vide, une seule passe utilise `lambda` (par exemple `0` pour le diagnostic ou `1e-4` pour une passe directe). Les valeurs doivent être finies, non négatives et strictement croissantes ; une liste invalide est rejetée avec diagnostic. Défaut : `lambda = 5e-5`, `lambdaSchedule = [0, 5e-6, 2e-5, 5e-5]` (quatre passes, dernière valeur alignée sur `lambda`). Le coût est estimé à 2,5–3,4× la première passe si les trois reprises coûtent chacune 0,5–0,8× la première ; mesurer la valeur réelle dans le journal (§3.10). La continuation peut éviter qu'un λ de production appliqué d'emblée piège l'optimiseur dans un bassin trop lisse.
  - **Intégration dans le minimizer** : J est évalué **à chaque essai** (pas en post-traitement — sinon l'optimiseur a déjà choisi au hasard dans la vallée plate). `ΔR_Break` en **O(1)** (quand x_k change, seuls les termes centrés à k−1, k, k+1 changent) — négligeable devant `ΔH` (accumulateur incrémental, §3.2).
  - **Affichage** : H_moteur et H_commun affichés restent **purs** (sans λ) — sinon on ne peut plus comparer avec le référentiel commun ni lire le gain réel de H. R_Break et J journalisés en parallèle (§3.10).
  - **Break** : au Break (entre les touches b−1 et b), on atténue les deux termes qui le chevauchent, c'est-à-dire les motifs (b−2, b−1, b) et (b−1, b, b+1), soit 4 touches concernées ; le nombre de termes atténués reste réglable (`α_Break`, par exemple 0.1 ou 0.0). Pas de borne dure sur la variation entre notes (la pente naturelle atteint 1 à 2 cents par touche aux extrémités).
  - **Critère de succès (§3.9)** : s'évalue à la valeur de λ de production, pas à λ = 0.
  - **Exposition UI** : `lambda` et `lambdaSchedule` sont exposés dans les paramètres de calcul **pour le moment** (à cacher plus tard — décision Q1).
- **3.5 Multi-échelle** : recherche sur un calendrier décroissant d'échelles du mollificateur, chaque niveau initialisant le suivant (par exemple 32, 16, 12, 8, 6, 4, 3, 2, 1). L'entropie n'est comparable qu'au sein d'une même échelle. Chaque changement d'échelle restaure le spectre depuis le cache spectrumcalculate (1.8) puis remollifie : jamais de mollification en cascade.
- **3.6 Raffinement final sub-cent** : à l'échelle 1, effectuer une recherche locale sur la grille de 0,1 cent définie par le positionnement exact du 3.1 ; ce point ne réintroduit aucune interpolation linéaire. Transmettre la position fractionnaire obtenue à `Piano::getDefiningTempFrequency` (qui accepte déjà un `double`). Une interpolation parabolique de l'objectif n'est envisageable que si sa validité est démontrée ; elle ne remplace pas l'évaluation exacte du mollificateur aux positions candidates. Précision du fichier : les fréquences du .ept sont écrites avec 6 chiffres significatifs, soit une résolution de 0,002 à 0,017 cent selon la fréquence, suffisante pour 0,1 cent ; vérifier à l'implémentation (modules/core/file/, non lu à ce jour) que le format d'écriture XML et les arrondis d'interface ne re-quantifient pas l'accordage raffiné.
- **3.7 Architecture plug-in** : créer modules/algorithms/entropyminimizerv2/, enregistré via ALGORITHM\_CPP\_START, avec son XML de description, sélectionnable dans l'interface. Le bloc `<algorithms current>` à la fin du .ept indique que le format prévoit un algorithme courant et ses paramètres XML : avant de conclure qu'aucune modification du format n'est nécessaire, tester l'ouverture dans l'ancienne version d'un .ept enregistré avec entropyminimizerv2, et l'inverse.
- **3.8 Tolérance, courbe initiale et ancrage au tempérament théorique**
  - **En bref** : la courbe initiale de l'ancien module (accord tempéré théorique avec l'étirement calculé à partir de B) reste la référence et le garde-fou. On n'invente pas un autre tempérament.
  - Décision : conserver la courbe initiale et la tolérance de l'ancien module (C13), appliquée de façon cohérente à tous les mouvements et aux touches déjà hors tolérance. Tolérance paramétrable (2.3).
  - L'ancrage reste cette courbe de référence pendant la construction progressive (3.9) et l'optimisation globale (3.3) : jamais le candidat en cours.
  - A4 reste à la fréquence demandée par l'utilisateur et constitue l'ancrage fixe de toutes les phases.
  - Mouvement par classe de hauteur (décalage commun de toutes les touches de même nom) : **non retenu**, car il modifierait le tempérament.
  - Test de dérive facultatif : mesurer l'effet d'une tolérance élargie sans l'adopter si le résultat s'éloigne du tempérament théorique (quintes ou tierces plus pures).
  - Amélioration possible de la courbe initiale par moindres carrés sur les coïncidences de partiels, sans changer sa nature (piste C4, cf. sous-CDC 3.9 bis §2, statut `Réservé`).
  - **Courbe initiale : statut.** La référence officielle reste **C13** (`ComputeInitialTuningCurve()` C++, courbe heuristique 6:3 / 10:5, pondération 0,3·4:2 + 0,7·2:1), qui descend à ≈ −54,1 c à A0. Elle est conservée telle quelle. Une variante **C13-bis** (aigus de C13 conservés, graves adoucis par 6:3 / 8:4 ou 4:2 / 6:3) est identifiée comme piste d'amélioration future : voir sous-CDC 3.9 bis, §2 tableau des candidats (statut `Réservé`). Aucune modification de C13 avant validation multi-pianos.
- **3.9 Construction progressive de candidats (imitation de l'accordeur)**
  - **En bref** : au lieu de partir d'une seule courbe, on fabrique plusieurs candidats comme le ferait un accordeur : d'abord l'octave de tempérament autour du La 440, puis report octave par octave. Chaque candidat est ensuite amélioré par l'optimisation globale sur les N notes (3.3), qui reste le juge final.
  - Rôle : générer des candidats initiaux. Aucune modification de l'entropie globale ni de l'optimiseur final.
  - **Rôle des méthodes manuelles.** Les méthodes de l'Annexe A fournissent l'**ordre** d'ajout des notes **et** des cibles acoustiques usuelles (rapports de battement sur tierces, quintes, quartes, octaves) qui permettent de construire un point de départ réaliste, comparable à ce que ferait un accordeur. Ces cibles servent **uniquement** à guider la construction (sous-CDC 3.9 bis) ; elles ne sont jamais l'objectif final. Le juge unique reste l'optimisation globale (3.3) appliquée à chaque candidat retenu, avec la fonction objectif J (entropie + régularisation). Les cibles restent bornées par la tolérance `getTolerance(k)` autour de la courbe initiale (3.8), ce qui interdit de fait de dériver vers un autre tempérament que l'ET440 étiré. Les entropies d'étapes différentes ne sont pas comparables ; la comparaison décisive se fait après intégration des N touches et optimisation globale, avec la même fonction objectif.
  - **Étape 1, octave de tempérament** : ancre A4 fixe ; zone de base de 13 notes, de F3 (`A4−16`) à F4 (`A4−4`), initialisées à `mInitialPitch[k]` arrondi à `0,1` cent et bornées par `±getTolerance(k)` autour de C13. Exception C2 : ajouter le pivot G4 (`A4−2`) à la partition active (15 notes au total avec A4), conformément au sous-CDC 3.9 bis §4.1. Sur la grille `0,1` cent, les générateurs acoustiques C1, C2 et C3 placent leur partition selon leur règle de famille : descente par coordonnées sur `C_part` pour C1 (§3.2 du sous-CDC), chaîne séquentielle de quintes/quartes pour C2 et C3 (§4.1 et §5.1). Une passe V2 actif sur la partition seule suit pour les variantes `a` et `b`. La recherche combinatoire par groupes/faisceau est retirée pour ces générateurs et reste réservée à d'éventuels générateurs sans cible BPS. Si le clavier ne contient pas la zone requise, appliquer les replis du sous-CDC 3.9 bis §7.
  - **Étape 2, report par octaves** : appliquer l'extension acoustique note par note définie au sous-CDC 3.9 bis §3.3, dans la fenêtre de tolérance de chaque touche autour de C13. Pour les variantes statiques, étendre l'aigu puis le grave avant V2 global. Pour les variantes `a`, optimiser la partition seule, étendre entièrement, puis lancer V2 global. Pour les variantes `b`, alterner un groupe aigu d'une octave (au plus 12 notes) et un groupe grave d'une octave (au plus 12 notes), avec V2 actif après chaque groupe ; les notes déjà intégrées restent retouchables dans l'ensemble actif.
  - **Étape 3, extrémités et Break** : grave et aigu jusqu'aux N touches. La régularisation de 3.4 ne porte que sur les motifs dont les trois notes sont déjà intégrées.
  - **Retouches pendant l'extension** : dans la variante `b`, V2 actif peut ajuster les notes déjà intégrées ; les touches hors de l'ensemble actif restent figées à C13. Le V2 global reprend ensuite l'ensemble complet.
  - **Déterminisme** : ordre des notes, coûts acoustiques, taille des groupes et règles de départage sont des constantes nommées regroupées dans `TraditionalCandidateConfig` et enregistrées par le journal (3.10). La recherche par faisceau n'est pas utilisée pour C1–C3.
  - **Critère de succès** : garder 3.9 seulement si l'entropie finale après 3.3 est plus basse, ou la robustesse meilleure (dispersion plus faible), que celle obtenue en partant de la courbe initiale ou du résultat de l'ancien Monte-Carlo. Si tous les candidats convergent vers le même résultat, c'est un gain de robustesse, pas d'accord.
  - Idée facultative à tester plus tard : garder libres les 3 ou 4 dernières notes ajoutées au lieu de la fixation stricte (à la 6e note, les notes 3 à 6 libres, les notes 1 et 2 fixes), seulement si la version stricte montre une dépendance à l'ordre.
- **3.10 Journal des essais**
  - **En bref** : chaque exécution écrit un fichier structuré qui permet de comparer les essais et de les reproduire.
  - Pour chaque exécution : identifiant unique, version du moteur, paramètres et constantes, données d'entrée, séquence utilisée.
  - Pour chaque étape : notes ajoutées et déjà fixes, positions explorées, pas et fenêtre, nombre de combinaisons évaluées, entropie avant et après, position retenue (avec un signalement du bord de fenêtre), nombre de candidats conservés, durée.
  - Pour chaque candidat complet : entropie à la fin de la construction, résultat et entropie après optimisation globale, courbe finale, durée totale, statut d'arrêt.
  - Format structuré exploitable automatiquement (JSON ou CSV). Le journal ne doit ni modifier le résultat ni introduire de non-déterminisme ; son coût est mesuré.
  - **Métriques par candidat** : H_moteur, H_commun, R_Break, J (avec λ utilisé). Toutes les courbes finales sont journalisées pour comparaison A/B (pas seulement la gagnante).

### Lot 4 — Banc d'essai et validation

**En bref.** On vérifie, avec des mesures et à l'oreille, que la nouvelle version est réellement meilleure.

- Export CSV des courbes ; mesure de précision sur signaux synthétiques (erreur de f0 et de B).
- Déterminisme : dispersion entre exécutions inférieure à 0,01 cent pour une même version compilée sur une même machine ; documenter l'écart éventuel entre machines ou compilateurs.
- Indicateur (H\_rec, H\_courbe, ΔH) dans les deux référentiels (H\_moteur et H\_commun) ; critères indépendants : taux de battement et régularité (dérivée seconde des battements) sur octaves, quintes, tierces et sixtes ; comportement au Break ; écart à la courbe de référence (3.8).
- Comparaison des candidats de 3.9 : mêmes données, mêmes paramètres, critère de succès de 3.9.
- Validation acoustique : tests A/B (algorithme original contre v2) sur le jeu de référence (comparés via H\_commun), et écoute à l'aveugle sur piano réel.

## 4. Critères et contraintes

**En bref.** Les conditions pour considérer le travail réussi.

- **Non-régression** : v2 ne reproduira pas exactement l'ancien résultat (l'ancien est aléatoire, et la correction de C1 déplace légitimement les spectres). Critère : écart RMS à la courbe moyenne de l'original inférieur ou comparable à la dispersion de l'original entre graines (mesure 0.2).
- **Performance** : pas de contrainte ; jusqu'à environ 45 minutes acceptables. Budget de temps réglable, progression fiable, annulation possible.
- **Compatibilité** : anciens fichiers .ept chargeables (champs ajoutés optionnels) ; ouverture croisée des .ept entre ancienne version et v2 à tester (3.7). Pianos de N touches quelconque (voir section 0). Qt 6.10+, MSVC 2022.
- **Licence** : GPL v3 ; les versions modifiées distribuées restent sous GPL v3.

## 5. Risques

**En bref.** Ce qui peut mal tourner, pour y penser à l'avance.

- Changements FFT qui brouillent la comparaison avec l'optimiseur si les essais sont mélangés.
- Modèle de B par segment non validé ; pont des basses différent de la limite filées / nues.
- Grille grossière inadaptée à la largeur du mollificateur (3.3).
- Dépendance au chemin de construction (3.9) : comparer plusieurs séquences et conserver plusieurs candidats.
- Explosion combinatoire si trop de notes sont ajoutées à la fois : contrôler la taille des groupes, la fenêtre et la largeur du faisceau.
- Fenêtre issue de la tolérance de l'ancien module trop étroite : repérer les bords de fenêtre dans le journal.
- Pianos non standard (moins de 88 touches, A4 à un autre indice) : zone F3–F4 incomplète, indices en dur à proscrire.
- Régularisation trop forte qui lisse des irrégularités réelles ; déterminisme à la précision des flottants seulement. **Garde-fou λ** : si λ = 1e-4 dégrade H de > ~0,005 nat par rapport à λ = 0, λ est trop fort.
- Pics haute résolution du 1.9 : valider la compatibilité XML, la taille ajoutée par touche et le comportement d'une ancienne version qui ouvre puis réenregistre le fichier. Le PCM brut n'est jamais persisté.

## 6. Plan de réalisation incrémental

**En bref.** L'ordre des étapes, de la mesure de base à la validation.

1. **Phase 0** (Lot 0) : scan complémentaire (mécanisme de plug-in, lecture de modules/core/file/), jeu de référence, mesures de base de l'ancien moteur, journal (3.10).
2. **Phase 1** : squelette du module entropyminimizerv2 (3.7) avec copie du prétraitement ; corrections 1.2 et 1.6 dans cette copie ; correctifs FFT 1.0 testés sur signaux synthétiques. Les volets 1.0 s'appliquent au chemin partagé, l'ancien comportement n'étant pas conservé.
3. **Phase 2** (3.1, 3.2, 2.4) : positionnement fractionnaire, accumulateur incrémental, indicateur H\_rec et H\_courbe (H\_moteur et H\_commun).
4. **Phase 3** (3.3, 3.4, 3.8) : optimisation globale (niveaux 1 à 3), régularisation, tolérance cohérente.
5. **Phase 3 bis** (3.9) : construction progressive, une fois 3.3 fonctionnel et les mesures de base disponibles ; évaluation selon le critère de succès.
6. **Phase 4** (1.5, 3.5, 3.6) : multi-échelle et raffinement à 0,1 cent.
7. **Phase 5** (1.3, 1.4, 1.7, 2.1, 2.2, 1.9, Lot 4) : B fin et Break, tests improveHighFrequencyPeaks et fenêtrage, interface du Break, audit de la pondération, capture PCM haute résolution et validation complète sur de nouveaux scans.

## 7. Questions ouvertes

**En bref.** Ce qui reste à décider ou à vérifier.

- Point 1.9 : calibrage des seuils SNR, de l'identifiabilité, des poids et du score de confiance à partir des scans réels ; aucune substitution automatique de B avant validation.
- Séquences de l'Annexe A : choix de l'étape 6 de la méthode 1 (D#4 ou C#3) ; placement des octaves de la méthode 2 (G4 hors zone).
- Pianos dont le clavier ne contient pas toute la zone F3–F4 : quelle octave de tempérament utiliser, et quelles notes sauter (3.9) ?
- Fenêtre issue de la tolérance de l'ancien module suffisante pour l'octave centrale (réponse du journal) ?
- breakKeyIndex : valeur par défaut mNumberOfBassKeys ou détection depuis les données ?
- Format du journal : JSON ou CSV ?
- libuv : retirable ou non (résultat de `git grep -nE 'uv.h|uv_|libuv'`) ? libuv conservé, utilisé par sharedlibrary.cpp pour le chargement des plug-ins ; pas de retrait.
- Courbe initiale C13-bis (graves adoucis, aigus C13 conservés) : opportunité et priorité, à évaluer après validation multi-pianos de C13.
- **Q3 (5 meilleurs candidats)** : persistance dans le `.ept` (nouveau tag `<candidates>`) ou session seulement ? Critère « 5 meilleurs » : par J, ou 1 par famille (C0 + C1b/C2b/C3b + 1 complément) ?
- **Essais manuels du schedule λ** : le défaut est fixé à `[0, 5e-6, 2e-5, 5e-5]` (§3.4). Des schedules alternatifs, notamment avec λ final `1e-4`, restent à comparer et à consigner au banc d'essai.

## 8. Historique des versions

- **V2.1** : scan complet, module séparé, indicateur H\_rec et H\_courbe, corrections FFT.
- **V2.2** : corrections de revue (copie du prétraitement, essais séparés, tolérance remise).
- **V2.3** : construction progressive, journalisation, audit de pondération à la place de l'égaliseur.
- **V2.4** : ancrage sur le tempérament théorique, Break à 4 touches, trois étapes de 3.9 avec fenêtre égale à la tolérance de l'ancien module, critère de succès, résumés « En bref », annexe des séquences.
- **V2.5** : nombre de touches variable (N, notes relatives à A4), contenu des .ept établi (C14) et plan d'essais sans WAV, arrondis de getPitchET440, précision XML ramenée à une phrase, test d'ouverture croisée des .ept, séquences complétées (A3 en méthode 1, F3 en méthode 2).
- **V2.8** : intégration de la revue du 1.5 bis (1.8) : spécification complète du cache spectrumcalculate, clarification de la portée du cap du mollificateur (1.5), dépendance de 3.5 au cache, risques .ept et portabilité du hash, double référentiel H_moteur / H_commun (2.4).
- **V2.9** : ajout du point 1.9 (estimation spectrale de B depuis le PCM au scan, candidats haute résolution persistés sans conserver l'audio), décision d'extraire ces pics pour chaque nouveau scan quel que soit le moteur ultérieur, schéma XML distinct de `<peak>`, mise à jour du point 1.8 en cache mémoire uniquement et état du point 1.0 après activation de la correction multi-partiels.
- **V2.10** : consolidation du point 1.9 avec le Patch 1.9.5 (`extractorVersion="2"`, plancher `0.005 * I_max`, bijection gloutonne « un pic, un rang », post-déduplication `±0.05 Hz` à la relecture XML) et mise à jour du point 1.11 après implémentation et validation terrain (`TakeCheckerWidget` dans `VolumeControlGroupBox`, régression linéaire robuste de Theil-Sen sur ±8 voisines cloisonnée au Break, seuils calibrés `0.15` / `0.25` sous `A4 + 7`, API d'overlay générique sur `KeyboardGraphicsView`).
- **V2.11** : amendement de la règle 3 pour inclure 1.3 dans les exceptions globales (l'estimation de B par touche dans `estimateInharmonicity` s'applique aussi au moteur historique) ; détail de l'implémentation réelle du 1.3 (`inharmonicityPolicy = "keep"`, `detectBreakKey`, Theil-Sen, seuil d'outlier dynamique, `mSmoothedInharmonicity`) ; ajout du tableau des paramètres XML de `entropyminimizerv2.xml` au §2.3 avec correction de `maxBassWidth` (500 au lieu de 1e9).
- **V2.12** : consolidation 13/12/2026 ; voir aussi `Correctifs-post-audit.md` §10 pour le suivi des écarts code/CDC constatés lors des audits, dont PA-004 « 440 en dur dans le moteur V2 » rejeté comme faux positif.
- **V2.13** : amendements de cohérence avec le sous-CDC 3.9 bis (§3.9 : suppression de la clause « aucune règle de battement » au profit d'une formulation explicite sur le rôle des cibles acoustiques dans la construction progressive ; §3.4 : clarification λ = 0 comme valeur de diagnostic vs plage de production 5e-5–1e-4 ; §3.8 : statut de la courbe initiale C13 conservée, C13-bis `Réservé` ; §7 : ajout de la question ouverte C13-bis).
- **V2.14** : consolidation 20/12/2026. §3.4 : H_moteur est le terme principal, R_Break une régularisation souple ; `J = H_moteur + λ·R_Break` est évalué à chaque essai. §2.3/§3.4 : `lambda` défaut `5e-5`; `lambdaSchedule` défaut `[0, 5e-6, 2e-5, 5e-5]`, qui remplace `lambda` lorsqu'il est non vide ; vide, une passe utilise `lambda`. Validation des valeurs et coût estimé documentés. `ΔR_Break` en O(1), H_moteur/H_commun purs à l'affichage, R_Break et J journalisés. Annexe A : cibles acoustiques = guide de construction (Sous-CDC 3.9 bis), juge final = 3.3, statut « Pré-validé sur prototype Gaveau, indicatif — §6 ; à valider multi-pianos (§8) ». §7 : ajout Q3 persistance 5 meilleurs et critère.

## 9 — Amélioration à envisager

- 9.1 Robustesse des valeurs d'inharmonicité B mesurées
  Il s'agit d'une amélioration complémentaire au point 1.3 : le point 1.3 construit une tendance robuste et extrapole les valeurs manquantes ; le point 9.1 utilise cette tendance pour repérer d'éventuelles mesures positives atypiques.
- 9.2 — Évolution future : parallélisation multicœur

**Objectif :** réduire le temps de calcul d'Entropy Piano Tuner en exploitant plusieurs cœurs du processeur, sans compromettre la précision, la reproductibilité ni le déterminisme des résultats.

La parallélisation sera envisagée après stabilisation et validation de la version séquentielle de `entropyminimizerv2`. Elle ne doit pas retarder le développement ni modifier prématurément l'architecture de l'optimiseur.

**Axes de parallélisation envisagés :**

1. **Prétraitement par touche** : paralléliser les traitements indépendants (analyse FFT, estimation de l'inharmonicité B, prétraitement spectral), chaque touche pouvant être traitée séparément dans les limites de ses dépendances.
2. **Construction progressive des candidats (3.9)** : paralléliser l'évaluation de candidats indépendants avant leur optimisation globale.
3. **Calcul de l'entropie** : étudier la parallélisation des sommes et réductions internes, avec un ordre de réduction contrôlé pour limiter les écarts numériques.

**Contraintes impératives :**

- Conserver une version séquentielle de référence.
- Préserver le déterminisme des parcours et des décisions de l'optimiseur.
- Éviter les mises à jour concurrentes non maîtrisées de l'accumulateur d'entropie.
- Comparer systématiquement les résultats multicœurs à ceux de la version séquentielle.
- Vérifier que les éventuelles différences numériques restent dans les tolérances définies par le cahier des charges.
- Pouvoir interrompre proprement les calculs en cours.

**Stratégie de mise en œuvre :**

La parallélisation sera progressive : commencer par les tâches indépendantes, puis étudier les calculs internes de l'optimiseur. Chaque étape devra démontrer un gain de performance mesurable sans dégradation de la qualité de l'accord.

Le temps de calcul n'étant pas une contrainte majeure (jusqu'à environ 45 minutes étant acceptable entre le scan et l'accord), la priorité reste la qualité acoustique et la fiabilité des résultats, avant la vitesse d'exécution.

**Statut :** évolution future, non prioritaire. À engager après stabilisation et validation de l'optimiseur séquentiel.

- **9.3 Pondération de la régularisation par la confiance** : au lieu de `w_k = 1` partout sauf `α_Break` au Break (cf. 3.4), pondérer chaque terme de la pénalité de courbure par la confiance locale du fit (par exemple `C_k` de HighResB, ou un SNR local). Une touche mal mesurée devrait moins peser sur la régularisation. À évaluer après validation de 3.4 à la plage de production `5e-5 – 1e-4` (λ = 0 restant la valeur de diagnostic), et après la calibration 7.2. **Note** : λ ne doit pas être trop élevé — maximum `1e-4` ; préférer des étapes successives avec λ faible (continuation, §3.4) plutôt qu'un λ élevé unique. Hors périmètre de la V2.14.
- **9.4 (esquisse) Continuation λ** : si la continuation n'est pas retenue en production dans V2.14, la reporter ici comme évolution (schedule `[0, 5e-6, 2e-5, 5e-5, 1e-4]`). Statut : à évaluer après le premier run de production.

## Annexe A — Séquences d'accordage (ordre d'ajout des notes)

**En bref.** Trois ordres inspirés de méthodes manuelles, convertis de la notation française en notation scientifique, en numéros de touche (piano de 88 touches, A0 = 0) et en position relative à A4 (à utiliser pour un piano de N touches quelconque). Seul l'ordre et les cibles acoustiques usuelles (BPS sur tierces, quintes, quartes, octaves) sont utilisés, comme guide de construction progressive (Sous-CDC 3.9 bis) ; ces cibles ne sont jamais l'objectif final, le juge restant l'optimisation globale (3.3). Origine : documents fournis par l'utilisateur, fidélité historique non vérifiée. Les trois méthodes ne diffèrent que dans l'octave de tempérament ; le report par octaves est commun. **Pré-validé sur banc Gaveau (indicatif — Sous-CDC 3.9 bis §6) ; à valider multi-pianos (Sous-CDC 3.9 bis §8).**

**Méthode 1 — « trois tierces »**

| Étape | Français | Scientifique | Touche | Rel. A4 |
| --- | --- | --- | --- | --- |
| 1 | La3 (référence) | A4 | 48 | 0 |
| 2 | Fa2 | F3 | 32 | −16 |
| 3 | Do♯3 | C#4 | 40 | −8 |
| 4 | Fa3 | F4 | 44 | −4 |
| 5 | Sol♯2 | G#3 | 35 | −13 |
| 6 | Ré♯3 (la source dit « Do♯2 ou Ré♯3 ») | D#4 (ou C#3) | 42 (ou 28) | −6 (ou −20) |
| 7 | Mi3 | E4 | 43 | −5 |
| 8 | Si2 | B3 | 38 | −10 |
| 9 | Fa♯2 | F#3 | 33 | −15 |
| 10 | Do3 | C4 | 39 | −9 |
| 11 | Sol2 | G3 | 34 | −14 |
| 12 | Ré3 | D4 | 41 | −7 |
| 13 | La♯2 | A#3 | 37 | −11 |
| 14 | La2 (ajout) | A3 | 36 | −12 |

L'étape 14 est ajoutée pour compléter la zone F3–F4 ; elle ne figure pas dans la liste source.

**Méthode 2 — quintes et quartes**

| Étape | Français | Scientifique | Touche | Rel. A4 |
| --- | --- | --- | --- | --- |
| 1 | La3 (référence) | A4 | 48 | 0 |
| 2 | Ré3 | D4 | 41 | −7 |
| 3 | Sol3 | G4 | 46 | −2 |
| 4 | Do3 | C4 | 39 | −9 |
| 5 | Fa3 | F4 | 44 | −4 |
| 6 | La♯2 | A#3 | 37 | −11 |
| 7 | Ré♯3 | D#4 | 42 | −6 |
| 8 | Sol♯2 | G#3 | 35 | −13 |
| 9 | Do♯3 | C#4 | 40 | −8 |
| 10 | Fa♯2 | F#3 | 33 | −15 |
| 11 | Si2 | B3 | 38 | −10 |
| 12 | Mi3 | E4 | 43 | −5 |
| 13 | Sol2 (ajout) | G3 | 34 | −14 |
| 14 | La2 (ajout) | A3 | 36 | −12 |
| 15 | Fa2 (ajout) | F3 | 32 | −16 |

Les étapes 13 à 15 sont ajoutées pour compléter la zone F3–F4. G4 (étape 3) est hors zone, comme dans la source.

**Méthode 3 — « Fa–Fa »**

| Étape | Français | Scientifique | Touche | Rel. A4 |
| --- | --- | --- | --- | --- |
| 1 | La3 (référence) | A4 | 48 | 0 |
| 2 | Fa2 | F3 | 32 | −16 |
| 3 | Fa3 | F4 | 44 | −4 |
| 4 | Do3 | C4 | 39 | −9 |
| 5 | Sol2 | G3 | 34 | −14 |
| 6 | Ré3 | D4 | 41 | −7 |
| 7 | La2 | A3 | 36 | −12 |
| 8 | Mi3 | E4 | 43 | −5 |
| 9 | Si2 | B3 | 38 | −10 |
| 10 | Fa♯2 | F#3 | 33 | −15 |
| 11 | Do♯3 | C#4 | 40 | −8 |
| 12 | Sol♯2 | G#3 | 35 | −13 |
| 13 | Ré♯3 | D#4 | 42 | −6 |
| 14 | La♯2 | A#3 | 37 | −11 |

Couvre les 13 notes de F3 à F4.

## Annexe B — Conservation en mémoire du spectre pré-mollification (1.8)

**Décision V2.9.** `spectrumcalculate` est un cache de travail volatil. Il n'est pas sérialisé dans le `.ept` et n'est pas rechargé depuis un fichier. Le prétraitement moteur est donc recalculé au lancement de chaque nouveau calcul.

### Rôle du cache

`applyMollifier` modifie le spectre de travail. `spectrumcalculate` conserve en mémoire la copie préparée par le moteur avant mollification, afin de pouvoir construire `H_moteur` (2.4) et de restaurer cette copie avant chaque échelle de mollification (3.5). Il ne remplace jamais le spectre enregistré `<spectrum>` : celui-ci reste la source pour les calculs et pour `H_commun`.

### Cycle de vie

- Au début d'un calcul, repartir du `<spectrum>` source et exécuter le prétraitement complet.
- Après `normalize`, `clean`, `cut`, conversion SPLA et amélioration éventuelle des pics, copier le résultat dans `mSpectrumCalculate`, avant `applyMollifier`.
- Garder le cache dans la copie locale du piano et le réutiliser pendant cette exécution pour `H_moteur` et les futurs niveaux de 3.5.
- Le détruire avec l'instance du calcul. Un nouveau calcul reconstruit le cache depuis le spectre source.
- Invalider la copie si le spectre source, la fréquence ou le B de la touche change pendant son cycle de vie.

### Compatibilité `.ept`

Le lecteur ignore les éventuels anciens champs `<spectrumcalculate>` et `<spectrumcalculatesignature>` ; le writer ne les émet plus. Aucun changement de taille du `.ept` n'est attendu au titre du point 1.8. Cette décision évite de dupliquer les spectres, de maintenir une signature persistante et de risquer de réutiliser un cache périmé après réouverture.

Les données `<highrespeaks>` du point 1.9 sont distinctes : elles conservent une liste compacte de candidats extraits du PCM lors du scan, pas le spectre moteur prétraité.

### Vérifications

- Vérifier que le prétraitement moteur laisse inchangé le `<spectrum>` source du piano qui sera sauvegardé.
- Vérifier que `H_commun` est calculé depuis le spectre source et que `H_moteur` exploite la chaîne moteur.
- Pour 3.5, vérifier que chaque niveau repart de la même copie pré-mollification en mémoire, jamais du spectre déjà mollifié au niveau précédent.
- Vérifier que l'ouverture d'un ancien `.ept` contenant les anciens tags de cache fonctionne, que ces tags sont ignorés et qu'une nouvelle sauvegarde ne les réécrit pas.
