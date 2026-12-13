
## 10. Lot Correctif Post-Audit

### 10.1 Isolation du format audio (C1.1)

**Fichier :** `app/audioforqt/audiointerfaceforqt.cpp`

- **Input** : accepte `Float`, `Int32`, `Int16` (défaut `auto` = Float → Int32 → Int16).
- **Output** : force `Int16` uniquement (le synthétiseur génère du Int16).
- **Sécurité** : `preferred.channelCount() == mFormat.channelCount()` est vérifié avant d'accepter le format préféré du device (protection contre le passage silencieux mono → stéréo sous WASAPI).
- **Log** : `Audio format chosen` et `Raw format propagated` tracent le format effectif.

### 10.2 Nettoyage du module legacy et amendement de la Règle 3 (C1.4)

**Fichier :** `modules/algorithms/entropyminimizer/` (V1)

- Suppression des traces de debug (`qDebug() << "=== B ORIGINAL ==="`).
- Suppression du code mort (`mBreakKeyIndex` inutilisé).
- **Règle 3 amendée** : les corrections **1.0** (FFT), **1.3** (estimation B par touche, `estimateInharmonicity`) et **1.9** (pics haute résolution) s'appliquent **globalement** au chemin partagé. Le moteur V1 en bénéficie. Cette exception est documentée pour justifier que `fftanalyzer.cpp` ne soit pas isolé derrière un flag.
- **Non-régression** : V1 reste compilable, exécutable et référence de comparaison. Son comportement change légèrement (comme pour 1.0), mais reste dans la dispersion inter-graines.

### 10.3 Corrections mineures (C1.2, C1.3, C2.1, C3.1, C3.2)

| Réf | Fichier | Correction |
| :--- | :--- | :--- |
| **C1.2** | `modules/core/core.pro` | Suppression de la référence fantôme `messages/messagespectrumcalculate.h`. |
| **C1.3** | `app/dialogs/algorithmdialog/algorithmdialog.cpp` | `pr.height() * 1.4` → `pr.height() * 0.8` (fenêtre ne déborde plus). |
| **C2.1** | `modules/core/drawers/tuningcurvegraphdrawer.h` | `ROLE_GLOBAL = ROLE_GRID \| ROLE_BREAK_LINE` (plus de ligne résiduelle au redessin). |
| **C3.1a** | `auditorypreprocessing.cpp` | `detectBreakKey` : `searchStart = std::max(0, keyNumberOfA4 - 36)` au lieu de `12` en dur (portabilité petits claviers). |
| **C3.1b** | `auditorypreprocessing.cpp` | `extrapolateInharmonicity` : garde-fou `fitted > 0.0 && fitted <= 0.5` avant remplacement, aligné sur `replacementValue()`. |
| **C3.1c** | `auditorypreprocessing.cpp` | `extrapolateInharmonicity` : incrémentation effective de `nFallback` quand `getExpectedInharmonicity(f1_)` est utilisé. |
| **C3.2** | `fftanalyzer.cpp` | Suppression du `return estimate;` dupliqué. |

### 10.4 Décisions architecturales tranchées (C1.5)

- **Algorithme par défaut** : `entropyminimizerv2` reste le défaut (`getDefaultAlgorithmId()`), mais le Monte-Carlo V1 est toujours celui exécuté tant que 3.3 (VNS) n'est pas implémenté. Documenté en §3.7.
- **`maxBassWidth` max="500.0"** : on garde 500 (borne utilisateur) au lieu de 1e9. 500 cents est déjà très au-delà du besoin naturel (~122 cents à A0). La description XML est mise à jour pour retirer la mention "1e9".
- **Messages `MSG_ENTROPY_UPDATE` / `MSG_EVALUATE_ENTROPY`** : en début d'enum `MessageTypes` est sans impact (pas de sérialisation `.ept`, messages runtime). Conservé.
- **440 en dur dans `entropyminimizerv2` : référentiel ET440 figé, pas un bug (PA-004)**. Le moteur V2 utilise `440` explicitement dans `getEqualTempFrequency`, `getDefiningTempFrequency` et `estimateFrequency`. Vérification faite : c'est un **référentiel interne figé**, pas une décision d'accord. `rec_k` (mesuré) contient l'offset du diapason réel ; `p_k` (optimisé) est dans le même cadre ; `getDefiningTempFrequency(k, p_k, 440)` reconstruit la fréquence absolue correcte. L'accord relatif est identique à 435 et 440 ; seul l'accord absolu suit le diapason, via `rec_k`. Passer `mConcertPitch` à la place de 440 **double-compterait** l'offset. La chaîne amont (`KeyRecognizer::findNearestKey`, `FFTAnalyzer::estimateFrequency`, `detectFrequencyOfKnownKey`) utilise bien `piano->getConcertPitch()` pour l'affectation des touches. **Aucune correction de code** ; règle transversale ajoutée au CDC §0 pour éviter qu'un futur lecteur « corrige » le 440.

### 10.5 Mises à jour documentaires (C5)

- **§1.3 (B fin et Break)** : ajout des détails de la politique `inharmonicityPolicy = "keep"` (conservation B mesuré sauf B ≤ 0, outliers ou f > 2250 Hz, `detectBreakKey` avec seuil 0.6, ajustement Theil-Sen à partir de `breakKeyIndex + 8`, seuil dynamique d'outlier `2.0 + 1.5/(k - b + 1)`, `mSmoothedInharmonicity` séparé pour `ComputeInitialTuningCurve`).
- **§2.3 (Paramètres XML)** : ajout de `scale`, `maxBassWidth`, `breakKeyIndex`, `inharmonicityPolicy`, `highFrequencyPeaksPolicy`. Correction de la description `maxBassWidth` (max=500, pas 1e9).
- **Sous-CDC 1.11** : `SignalAnalyzerGroupBox` → `VolumeControlGroupBox` (§2.1 et §5). Critère 4 (HighResB) laissé **commenté** dans le code, en attente de la calibration 7.2 (décision : ne pas allumer de faux positifs tant que 1.9 est expérimental).
- **Sous-CDC 1.9 ter** : format effectif sur **3 lignes** (`peaks: K: / n: C: / B:`) documenté dans §2.1, §2.3, §2.4 et §4.
- **Sous-CDC 1.9.5** : clarification que `intensity` est une amplitude linéaire (`std::abs(fft[i])`), donc `0.005 * I_max` correspond à −46 dB en puissance (et non −23 dB comme écrit par erreur).
- **Log de déduplication** : `HighResB dedup (f1=...)` reste temporairement ainsi (pas de `keyIndex` dans `estimateHighResInharmonicity` sans changer la signature). Accepté pour l'instant.

### 10.6 Non traité dans ce lot (reporté et justifié)

- **C2.2** : appliqué. Les indicateurs de retouche manuelle sont protégés par mutex ; le bouton Évaluer est désactivé pendant le calcul ; une préparation initiale lancée par Évaluer s’effectue sur un thread de fond ; les entropies de référence sont précalculées et les accumulateurs de courbe ne mettent à jour que les touches déplacées. Le moteur réutilise directement les spectres mollifiés préparés par l’évaluateur, avec le mollifier historique en secours.
- **C2.3** : appliqué. TakeCheckerWidget efface son overlay et son résumé à `MSG_CLEAR_RECORDING`, et masque le résumé dès que le mode Enregistrement n’est plus actif. HighResDiagnosticLabel remet son affichage à zéro au même message. Le critère HighResB 4 et son seuil associé ont été retirés de `RecordingTakeChecker` tant que la calibration 7.2 n’est pas faite.
- **C2.4** (LogViewer neutralisé) : chantier séparé, à traiter avant une release.
- **C4** (portabilité : `#pragma comment(lib)`, chemins absolus, `SUBDIRS += libuv`) : avant une release, pas avant.
- **`varianceF` basé sur `binWidthHz` (zero-padded)** : à calibrer en 7.2 avec les données réelles.
- **`crossValidationRmsCents` calculé mais inutilisé** : à exposer dans le journal (3.10) quand il sera implémenté.
