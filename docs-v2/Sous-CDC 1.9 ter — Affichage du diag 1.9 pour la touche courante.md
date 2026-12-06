# Sous-CDC 1.9 ter — Affichage du diagnostic 1.9 pour la touche courante

*Version 1.4 — 04/12/2026 (validation finale avant implémentation)*

**Principe directeur : afficher, jamais décider.** Le diagnostic 1.9 (`B_spectral`, `SE(B)`, `K`, `C`) est une donnée de contrôle. Rien de ce qui suit ne modifie le calcul, la courbe d'accord, ni le contenu du `.ept`.

---

## 1. Objectif

À côté de la barre « Quality » existante, afficher en texte les valeurs du 1.9 pour la **touche sélectionnée** (celle qui vient d'être scannée).

**Source unique** : `Key::getHighResInharmonicityEstimate()` (volatile, recalculée à l'enregistrement et à l'ouverture du `.ept`) et `Key::getHighResPeaks().candidates` (persistées dans le `.ept`, versionnées — vides sur les anciens fichiers antérieurs au 1.9). Aucune modification de `key.h`.

---

## 2. Spécification

### 2.1 Emplacement et intégration visuelle

Dans le panneau `SignalAnalyzerGroupBox`, l'affichage s'intègre dans la **colonne de labels existante**, sous la fréquence en Hz. Le texte s'affiche sur deux lignes :

```text
Le texte s'affiche sur trois lignes compactes :
peaks: 4   K: 0
n: —       C: 0.00
B: —
```

**Contraintes de rendu (à vérifier à l'implémentation)** :
- **Largeur fixe** : calculer `horizontalAdvance` sur le pire cas (`"HighResB :  peaks=99   K=99   n=10→25"` et `"B_spectral = 9.9e-4   C = 0.00"`), prendre le `std::max` pour éviter toute troncature.
- **Hauteur** : s'assurer que la colonne de labels a assez de hauteur pour ces deux lignes sans compresser le nom de la touche et la fréquence.

### 2.2 Mise à jour et cycle de vie

| Message | Action |
|---|---|
| `MSG_RECORDING_STARTED` | Remettre à `—` (évite les valeurs fantômes). |
| `MSG_FINAL_KEY` | Afficher les valeurs de la prise (via le `shared_ptr<Key>` du message). |
| `MSG_KEY_SELECTION_CHANGED` | Afficher les valeurs de la touche cliquée. **Si `getKey()` renvoie `nullptr` → `—`**. |
| `MSG_PROJECT_FILE` | Remettre à `—`. |

### 2.3 Logique d'affichage et cas particuliers

Pour chaque mise à jour, appliquer la logique suivante dans l'ordre :

1. **Candidats vides** (`key->getHighResPeaks().candidates.empty()`) : ancien `.ept` ou aucun pic extrait. Afficher `HighResB : —`.
2. **Candidats non vides, mais `identifiable == false` ou `validPartials == 0`** : l'extraction a eu lieu, mais le fit échoue. Afficher `K`, `peaks`, `n=—`, la **valeur réelle de `C`** (ne pas coder `0.00`), et `B_spectral = —`.
3. **`identifiable == true`** : afficher toutes les valeurs (avec `n_min→n_max`).

*Note : `SE(B)` n'est pas affiché ici pour garder le panneau compact. Disponible dans les logs et l'export CSV (1.9 bis).*

### 2.4 Formatage

| Champ | Format | Exemple |
|---|---|---|
| `peaks` | entier | `peaks=2` |
| `K` | entier | `K=0` |
| `n_min→n_max` | entiers, ou `—` si K=0 | `n=1→12` |
| `B_spectral` | notation scientifique, 2 chiffres significatifs | `1.2e-4` |
| `C` | 2 décimales | `0.00` |

---

## 3. Architecture et Modifications

**Solution retenue** : un widget dédié `HighResDiagnosticLabel` (héritant de `QLabel` et `MessageListener`), calqué sur `RecordingQualityBar`. Il lit `MessageFinalKey::getFinalKey()` et `MessageKeySelectionChanged::getKey()` sans jamais toucher au Piano global.

| Fichier | Modification |
|---|---|
| `app/mainwindow/highresdiagnosticlabel.{h,cpp}` | **Nouveaux fichiers.** Hérite de `QLabel` et `MessageListener`. Gère sa propre mise à jour. |
| `app/mainwindow/signalanalyzergroupbox.{h,cpp}` | Instanciation du nouveau label dans le constructeur, ajout à la colonne existante avec la logique de largeur fixe. |
| `app/app.pro` | **Build qmake** : ajouter les 2 fichiers aux sections HEADERS/SOURCES. |

Aucun fichier core n'est modifié.

---

## 4. Risques et garde-fous

| Risque | Mitigation |
|---|---|
| Confusion `Quality` vs `C` | Libellés distincts, pas de code couleur commun. |
| Confusion `B_spectral` vs `B_moteur` | Le libellé dit `B_spectral`. |
| Élargissement du panneau | Largeur fixe basée sur le pire cas. |
| Valeurs fantômes pendant un nouveau scan | Écoute de `MSG_RECORDING_STARTED` → `—`. |

---

## 5. Intégration au CDC principal

1. À la fin de l'item **1.9** du CDC général, ajouter :

```text
Affichage courant (1.9 ter) : les valeurs K, B_spectral, C de la touche sélectionnée sont affichées en texte dans le panneau SignalAnalyzer, mises à jour sur MSG_FINAL_KEY, MSG_KEY_SELECTION_CHANGED et MSG_RECORDING_STARTED. Lecture seule.
```

2. Section 8 (Historique) :
```text
- V2.9.1 : ajout du sous-CDC 1.9 ter (affichage du diagnostic 1.9 pour la touche courante).
```