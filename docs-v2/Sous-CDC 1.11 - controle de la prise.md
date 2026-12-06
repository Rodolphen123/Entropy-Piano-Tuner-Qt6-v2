# Sous-CDC 1.11 — Contrôle visuel de la prise et API d'overlay générique (Onglet Enregistrement)

*Version 2.3 — 06/12/2026 (version définitive verrouillée pour implémentation)*

**Principe directeur : aider au protocole, sans altérer les données.** Ce contrôle est une aide visuelle pour l'accordeur. Il ne modifie aucun calcul, ne change pas le `.ept` et reste strictement confiné à la couche interface (`app/`).

---

## 1. Objectif, périmètre et indépendance

- **But :** Permettre à l'accordeur, en fin de passe d'enregistrement, d'identifier d'un seul coup d'œil les touches présentant une anomalie de mesure (signal faible, B aberrant par rapport aux voisines, ou fit `HighResB` rejeté/incohérent) afin de les rescanner ciblément.
- **Périmètre :** Strictement limité à la couche interface (`app/`). Aucune modification du format `.ept`, aucun impact sur `core` ou les modules d'algorithmes.
- **Indépendance :** Le Sous-CDC 1.11 est **100 % implémentable indépendamment** du Sous-CDC 1.9 ter (`HighResDiagnosticLabel`) : il utilise son propre widget contrôleur autonome, et fournit l'API générique d'overlay sur `KeyboardGraphicsView` qui servira également au Sous-CDC 1.9 bis.

---

## 2. Architecture UI et cycle de vie

### 2.1. Pattern contrôleur passif (aligné sur `RecordingQualityBar` et `HighResDiagnosticLabel`)

- `SignalAnalyzerGroupBox` reste un conteneur passif sans héritage de `MessageListener`.
- Créer un widget contrôleur dédié **`TakeCheckerWidget`** (`app/mainwindow/takecheckerwidget.{h,cpp}`), héritant de `QWidget` et `MessageListener`, contenant :
  - Un bouton à bascule (`checkable`) **« Contrôler la prise »**.
  - Un `QLabel` compact de résumé à sa droite (ex. : `2 à rescanner, 1 à vérifier` ou `Prise conforme`).
- **Source des données :** `TakeCheckerWidget` accède au `const Piano&` courant via le gestionnaire de piano de l'application (`PianoManager` / `Application::getInstance().getPianoManager()`, suivant le pattern exact utilisé par `RecordingQualityBar` et `MainWindow`).
- **Câblage :** `TakeCheckerWidget` est instancié dans `SignalAnalyzerGroupBox` (sous la barre de qualité / label Hz, ou à côté de `HighResDiagnosticLabel` s'il est présent) et reçoit un pointeur vers `KeyboardGraphicsView` (câblé dans `MainWindow`).

### 2.2. Cycle de vie et messages écoutés

- **Messages écoutés (alignés sur le flux réel du 1.9 ter) :**
  - `Message::MSG_KEY_DATA_CHANGED` **et** `Message::MSG_FINAL_KEY` : déclenchent le recalcul immédiat si le bouton est coché et l'onglet Enregistrement actif.
  - `Message::MSG_PROJECT_FILE` : réinitialise le bouton à l'état défini par `ui/diagnostics/showTakeChecker` et appelle `clearKeyOverlays("take_checker")`.
- **État purement session :** La clé `ui/diagnostics/showTakeChecker` (défaut `false`) définit uniquement l'état au démarrage et à l'ouverture de projet. L'état coché n'est **jamais sauvegardé** à la fermeture de l'application. Il s'agit d'un outil de protocole ponctuel, pas d'une préférence utilisateur persistante.
- **Changement d'onglet :** Quitter l'onglet Enregistrement appelle `clearKeyOverlays("take_checker")` tout en mémorisant l'état coché du bouton. Revenir sur l'onglet Enregistrement relance automatiquement l'évaluation et réapplique les overlays si le bouton était coché.

---

## 3. Règles de diagnostic, priorités et calcul de référence

### 3.1. Calcul de la médiane de référence `B_ref`

Pour une touche enregistrée d'index `i` (0-based, 0 = note la plus grave) :
- **Cloisonnement au Break :** Recherche strictement confinée au même registre : `[0, numberOfBassKeys - 1]` (basses) ou `[numberOfBassKeys, numberOfKeys - 1]` (aigus).
- **Voisine valide :** Touche `j != i` avec `isRecorded() == true` et `measuredInharmonicity > 0`.
- **Fenêtre :** Jusqu'aux **3 voisines valides les plus proches à gauche** et **3 à droite** (maximum 6 touches).
- **Médiane :** Après tri croissant des `N` voisines valides, élément central si `N` impair, moyenne des deux éléments centraux si `N` pair. Si `N < 2`, le critère de cohérence de B est ignoré.

### 3.2. Critères de déclenchement (corrigés des branches mortes et limites physiques)

**Notation :** Dans toute cette section, **`B` désigne `measuredInharmonicity` (valeur legacy)**, pas `B_spectral`. La valeur `B_spectral` (fit HighRes) est désignée explicitement quand elle est utilisée (critère 4).

Chaque touche enregistrée (`isRecorded() == true`) est évaluée sur les 4 critères indépendants suivants :

| Critère | Critique (Rouge — À rescanner) | Avertissement (Orange — À vérifier) |
| :--- | :--- | :--- |
| **1. Qualité spectrale** *(uniquement si `i < keyboard.getKeyNumberOfA4() + maxQualityCheckSemitones`)* | `quality < thresholdQualityCritical` *(défaut `0.15`)* | `thresholdQualityCritical <= quality < thresholdQualityWarning` *(défaut `0.25`)*. *Garde-fou : si Warning < Critical, forcer Warning = Critical.* |
| **2. Cohérence de B legacy** *(si `B_ref > 0` et `B > 0`)* | `|B - B_ref| / B_ref > thresholdDeltaBCritical` *(défaut `0.45`)* | `thresholdDeltaBWarning (défaut 0.25) < |B - B_ref| / B_ref <= thresholdDeltaBCritical (défaut 0.45)`. *Garde-fou : si Warning > Critical, forcer Warning = Critical.* |
| **3. Présence de B legacy** *(si `i < keyboard.getKeyNumberOfA4() + maxInharmonicityCheckSemitones`)* | `measuredInharmonicity <= 0` *(fixe)* | *(Non applicable — au-delà, `B == 0` est normal).* |
| **4. Diagnostic `HighResB`** *(uniquement si `!candidates.empty()`)* | **Incohérence forte du fit spectral :** `identifiable == true` **et** `B_ref > 0` **et** `|B_spectral - B_ref| / B_ref > thresholdDeltaBCritical` *(défaut `0.45`)* | **Fit rejeté sous la borne physique :** (`!identifiable && i < keyboard.getKeyNumberOfA4() + maxInharmonicityCheckSemitones`) **OU** **Divergence avec le legacy :** (`identifiable == true` et `B_legacy > 0` et `|B_spectral - B_legacy| / B_legacy > thresholdHighResDiff` *(défaut `0.30`)*) |

**Distinction entre critère 2 et critère 4 :** Le critère 2 évalue la cohérence du **`B` legacy** vis-à-vis des voisines (`B_ref`). Le critère 4 évalue la cohérence du **`B_spectral`** (fit HighRes) vis-à-vis des voisines (`B_ref`) ou du legacy (`B_legacy`). Ce sont **deux sources indépendantes** :
- Si seul le critère 2 déclenche : « B legacy aberrante ».
- Si seul le critère 4 déclenche : « B spectral aberrant » (ou « Fit HighRes rejeté »).
- Si les deux déclenchent : les deux raisons sont listées distinctement dans l'infobulle (pas de fusion, pas de double comptage dans le résumé — la touche n'est comptée qu'une fois).

**Justifications terrain (calibration Gaveau 2026 & post-patch 1.9.5) :**
- **Seuils de qualité (`0.15` / `0.25`) et plafond de validité (`A4 + 7`, soit touche 55 / ~1 kHz) :** Sur un piano sain, la qualité legacy dans les graves oscille naturellement autour de `0.22–0.38` (`A0 = 0.28`). Calibrer Critique à `0.15` et Avertissement à `0.25` cible les vrais accidents dans la zone où la jauge est valide. Au-dessus de ~1 kHz (`A4 + 7`), la jauge `quality` legacy est connue périmée (constat C9) et est donc ignorée.
- **Critère 4 sans branche morte ni dilution dans les aigus :** Puisque `C = 0` dès que `identifiable == false`, un fit rejeté par le gate déclenche un **Avertissement (Orange)** uniquement sous `A4 + 17` (zone où un fit est normalement attendu), évitant d'allumer tout le haut-médium/aigu (touches 52–65) en orange après la déduplication du patch 1.9.5. **Critique (Rouge)** est réservé aux cas où `HighResB` converge vers une valeur aberrante par rapport aux voisines (`B_ref`). Si `candidates.empty()`, le critère 4 est ignoré.
- **Borne `maxInharmonicityCheckSemitones` (`17`, configurable) :** Paramétrable dans `QSettings` pour s'adapter aux pianos à cordes filées courtes ou longues.

### 3.3. Règle d'agrégation

- **Gravité retenue :** `Critique > Avertissement > OK`.
- **Infobulle :** Toutes les raisons déclenchées (Critiques puis Avertissements) sont listées dans l'infobulle, avec leur critère d'origine pour traçabilité.

---

## 4. API d'overlay générique sur `KeyboardGraphicsView` (partagée avec le 1.9 bis)

Pour éviter de dupliquer la gestion des bordures et infobulles entre le **Sous-CDC 1.9 bis** (liseré teal de confiance C) et le **Sous-CDC 1.11** (liseré rouge/orange), `KeyboardGraphicsView` expose une API générique par **couche nommée (`layerId`)** :

```cpp
struct KeyOverlay {
    QColor borderColor;      // Couleur du liseré (3 px) et du badge éventuel (invalid = pas de bordure)
    bool showAlertBadge;     // Affiche un petit badge "!" en haut à droite si true
    QString extraToolTip;    // Texte ajouté sous le baseToolTip d'origine
};

void setKeyOverlays(const QString& layerId, const QMap<int, KeyOverlay>& overlays);
void clearKeyOverlays(const QString& layerId);
```

- **Priorité d'affichage entre couches :** Si plusieurs couches sont actives simultanément (ex. `"highres_c"` du 1.9 bis et `"take_checker"` du 1.11), la couche `"take_checker"` est prioritaire pour la bordure de la touche, tandis que les `extraToolTip` actifs sont concaténés sous `baseToolTip`.
- **Survie aux redessins :** Les couches sont stockées dans `KeyboardGraphicsView` (et appliquées dans la méthode de peinture/mise à jour de l'item de touche), garantissant qu'un clic, une sélection ou un redimensionnement n'efface jamais un overlay actif.
- **Restauration stricte :** `clearKeyOverlays("take_checker")` supprime uniquement la couche du contrôleur de prise et restaure le `baseToolTip` (ou uniquement la couche 1.9 bis si elle est active).

### Exemple de rendu et de comptage (cas réel piano Gaveau, `docs-v2/gaveau v2.ept`)

- **Touche #26 (D3) :** `quality = 0.70` (OK), `B = 5.48e-5` vs `B_ref = 2.06e-4` (-73 %, Critique sur critère 2), `HighResB` identifiable (`C = 0.96`, OK sur critère 4).
  - Statut : **Critique (Rouge)** — Comptée une fois dans « à rescanner ».
  - Infobulle :
    ```text
    [Infobulle standard de la touche]
    — Contrôle de la prise : À rescanner —
    • B legacy aberrante : 5.48e-5 (médiane voisines : 2.06e-4, -73 %)
    ```

- **Touche #72 (B6, dans les aigus, au-dessus de A4+7 et A4+17) :** `quality = 0.00` (Critère 1 ignoré car index 72 >= 55), `B = 2.76e-3` vs `B_ref = 5.17e-3` (calculé sur ses voisines aiguës, -46,6 %, Critique sur le critère 2), index 72 >= 65 (Critères 3 et 4 rejet ignorés).
  - Statut : **Critique (Rouge)** — Comptée une fois dans « à rescanner ».
  - Infobulle :
    ```text
    [Infobulle standard de la touche]
    — Contrôle de la prise : À rescanner —
    • B legacy aberrante : 2.76e-3 (médiane voisines : 5.17e-3, -47 %)
    ```

- **Résumé affiché à côté du bouton :** `2 à rescanner, 0 à vérifier`.

---

## 5. Architecture technique et clés `QSettings` harmonisées

| Fichier / Classe | Action |
| :--- | :--- |
| **`app/mainwindow/recordingtakechecker.{h,cpp}`** (Nouveau) | Classe utilitaire sans état prenant `const Piano&` + seuils et retournant `QMap<int, TakeCheckResult>` (`Severity`, `QStringList reasons` avec leur critère d'origine). |
| **`app/mainwindow/takecheckerwidget.{h,cpp}`** (Nouveau) | Widget `QWidget` + `MessageListener` portant le bouton checkable et le label de résumé. Lit `const Piano&` via `PianoManager` et écoute `MSG_KEY_DATA_CHANGED`, `MSG_FINAL_KEY` et `MSG_PROJECT_FILE`. |
| **`app/keyboard/keyboardgraphicsview.{h,cpp}`** | Implémenter l'API générique `setKeyOverlays` / `clearKeyOverlays` avec persistance au redessin et sauvegarde du `baseToolTip`. |
| **`app/mainwindow/signalanalyzergroupbox.{h,cpp}`** & **`mainwindow.cpp`** | Intégrer `TakeCheckerWidget` dans le layout et lui passer la référence vers `KeyboardGraphicsView` + signal de changement d'onglet. |

**Clés `QSettings` (harmonisation au pluriel `ui/diagnostics/...`) :**
*(Toutes ces clés sont en lecture seule au démarrage, sauf modification explicite via un futur panneau d'options).*

- `ui/diagnostics/showTakeChecker` = `false`
- `ui/diagnostics/thresholdQualityCritical` = `0.15`
- `ui/diagnostics/thresholdQualityWarning` = `0.25`
- `ui/diagnostics/maxQualityCheckSemitones` = `7` *(A4 + 7 = touche 55)*
- `ui/diagnostics/thresholdDeltaBCritical` = `0.45`
- `ui/diagnostics/thresholdDeltaBWarning` = `0.25`
- `ui/diagnostics/maxInharmonicityCheckSemitones` = `17` *(A4 + 17 = touche 65)*
- `ui/diagnostics/thresholdHighResDiff` = `0.30`