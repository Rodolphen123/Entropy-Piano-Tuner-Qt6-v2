# Sous-CDC 3.9 bis — Bibliothèque de candidats initiaux (EPT V2)

**Statut** : Version 1.2 — Spécification évolutive (Candidats C1, C2 et C3 + variantes 1/2 validés sur banc Gaveau)
**Références** : CDC V2.12 (§2.3, §3.3, §3.4, §3.8, §3.9, §3.10, Annexe A), Note technique v1.7 (voir §9).
**Portée** : ce sous-CDC spécifie la **bibliothèque de candidats initiaux** (C0, C1, …) qui alimente l'optimiseur global (Lot 3.3). La **construction progressive** elle-même (imitation de l'accordeur) reste décrite au CDC §3.9 ; ce document en est la bibliothèque de générateurs.

---

## 1. Objectif, principes directeurs et garde-fous

**Rôle** : produire un ensemble **déterministe** de courbes candidates complètes (N touches, résolution 0,1 cent en double, référentiel ET440) pour contourner les minimums locaux de l'optimiseur global (Lot 3.3).

**Juge final unique** : l'optimiseur global (Lot 3.3) s'applique à chaque candidat retenu ; la sélection finale se fait uniquement sur l'objectif J (et H_commun pour la comparaison inter-moteurs).

**Critère de succès** (CDC §3.9) : un candidat n'est conservé en production que s'il atteint une entropie finale plus basse **ou** une meilleure robustesse que la courbe théorique initiale (§3.8).

**Critère de rejet** : un candidat est **abandonné** (retiré de la bibliothèque de production, journalisé comme rejeté) si, après 3.3, il ne bat C0 sur **aucun** des trois critères : H, R_Break, RMS vs `.ept`. Un candidat qui ne bat C0 sur aucun critère n'a pas de valeur ajoutée démontrée.

**Règles transversales obligatoires** :

- **Ancrage fixe** : A4 reste verrouillé à 0,0 cent (440 Hz dans ET440 ; le diapason réel `mConcertPitch` est déjà porté par `rec_k`). Voir CDC §0, règle transversale Diapason / ET440.
- **Indices relatifs à A4** : aucun indice de touche en dur (F3 = k_A4 − 16, F4 = k_A4 − 4, etc.) afin de supporter tout clavier de N touches.
- **Tolérance (§3.8)** : chaque candidat (avant ou pendant 3.3) reste borné par `getTolerance(k)` autour de la courbe théorique de référence `mInitialPitch`.
- **Déterminisme & traçabilité (§3.10)** : paramètres regroupés dans une structure dédiée (`CandidateLibraryConfig`) ; chaque essai journalise `candidateId`, `H_init`, `H_final`, `R_Break`, écarts en bords de fenêtre et durée.

---

## 2. Architecture de la bibliothèque de candidats

Chaque générateur implémente une interface commune retournant une courbe `std::vector<double>` de taille N (sur grille 0,1 cent) et un bilan de validité.

**Statuts normalisés** : `Référence` (C0), `Spécifié` (spec écrite, non validée), `Validé` (validé sur banc), `Réservé` (à spécifier dans une version ultérieure).

| ID | Famille | Nom du candidat | Statut |
| :--- | :--- | :--- | :--- |
| **C0** | Référence (§3.8) | Courbe tempérée théorique `ComputeInitialTuningCurve` | Référence |
| **C1** | Acoustique BPS | Méthode traditionnelle « Trois tierces + Octaves » (statique → V2 global) | Validé (banc Gaveau) |
| **C1a** | Hybride BPS + V2 | Variante 1 : Partition → V2 partition → Extension complète → V2 global | Validé (banc Gaveau) |
| **C1b** | Hybride progressif | Variante 2 : Partition → V2 partition → Boucle (+1 oct. / −1 oct. + V2 actif) → V2 global | Validé (banc Gaveau) |
| **C1c** | Étude pas `K` | Variante 3 : Partition 3T → V2 → Boucle ±`K` notes (`K ∈ {1..24}`) → V2 global | Testé (`K=12` optimal) |
| **C2** | Acoustique BPS | Méthode 2 de l'Annexe A (quintes et quartes, pivot `G4 = k_A4 − 2`) : statique → V2 global | Validé (banc Gaveau) |
| **C2a** | Hybride BPS + V2 | C2 Variante 1 : Partition Q/4 → V2 partition → Extension complète → V2 global | Validé (banc Gaveau) |
| **C2b** | Hybride progressif | C2 Variante 2 : Partition Q/4 → V2 partition → Boucle (±1 oct. + V2 actif) → V2 global | Validé (banc Gaveau) |
| **C3** | Acoustique BPS | Méthode 3 de l'Annexe A (« Fa–Fa ») : statique → V2 global | Validé (banc Gaveau) |
| **C3a** | Hybride BPS + V2 | C3 Variante 1 : Partition Fa–Fa → V2 partition → Extension complète → V2 global | Validé (banc Gaveau) |
| **C3b** | Hybride progressif | C3 Variante 2 : Partition Fa–Fa → V2 partition → Boucle (±1 oct. + V2 actif) → V2 global | Validé (banc Gaveau) |
| **C4** | Réservé | Moindres carrés sur coïncidences de partiels (§3.3) | Réservé |

> **C4** : réservé pour spécification ultérieure. Ne pas implémenter ni activer `C1b/C2b/C3b` par défaut avant validation sur un second piano (cf. §8).

---

## 3. Spécification du Candidat #1 (C1, C1a, C1b) — Méthode traditionnelle « Trois tierces + Octaves »

### 3.1 Modèle acoustique utilisé

À partir de l'inharmonicité nettoyée `B_k` issue du Lot 1.3 (`keep` avec remplacement `B ≤ 0`, outliers `|ln B - ln B_pred| > 0,45` et `f > 2250 Hz`) :

**Fréquence du partiel n de la touche k accordée à p_k cents** (dans le référentiel ET440) :

```text
f_n(k, p_k) = n · f_ET440(k) · 2^(p_k / 1200) · sqrt(1 + B_k · n²)
avec f_ET440(k) = 440 · 2^((k − k_A4) / 12)
```

**Battement signé (en BPS)** entre le partiel `n_lo` de la note grave `k_lo` et le partiel `n_hi` de la note aiguë `k_hi` :

```text
BPS(k_lo, n_lo ; k_hi, n_hi) = f_{n_hi}(k_hi, p_{k_hi}) − f_{n_lo}(k_lo, p_{k_lo})
```

*(Convention : `BPS > 0` = intervalle élargi / haut ; `BPS < 0` = intervalle serré / bas.)*

---

### 3.2 Étape 1 — Partition « Trois tierces » (13 notes : `F3 = k_A4 − 16` à `F4 = k_A4 − 4`)

*Prérequis clavier : `k_A4 ≥ 16` et `N − k_A4 > 4` (sinon appliquer le repli de la §5).*

1. **Piliers initiaux (grille `0,1` cent) :**
   - `A4` (`k_A4`) : fixé à **`0,0` cent**.
   - `A3` (`k_A4 − 12`) : octave `2:1` sous `A4`, légèrement élargie (**`BPS_{2:1} ≈ +0,35 BPS`**).
   - `F3` (`k_A4 − 16`) : tierce majeure `5:4` `F3–A3` ciblée à **`+7,0 BPS`**.
   - `C#4` (`k_A4 − 8`) : tierce majeure `5:4` `A3–C#4` ciblée à **`+9,0 BPS`**.
   - `F4` (`k_A4 − 4`) : tierce majeure `5:4` `C#4–F4` ciblée à **`+11,0 BPS`** (referme l'octave `F3–F4`).

2. **Placement des 9 notes intermédiaires (`G#3, C4, E4, G3, B3, D#4, F#3, A#3, D4`) :**
   Descente déterministe par coordonnées (pas `0,1` cent, bornée à `[−10 ; +10]` cents) minimisant :
   - **Quintes `3:2`** (`F3–C4`, `A3–E4`, `G#3–D#4`, `F#3–C#4`, `D4–A4`) : cible **`−0,70 BPS`** (légèrement serrées).
   - **Quartes `4:3`** (`G#3–C#4`, `G3–C4`, `B3–E4`, `A#3–D#4`, `A3–D4`) : cible **`+0,70 BPS`** (légèrement élargies).
   - **Pénalité stricte sur les 10 inégalités de progression BPS (marge `δ_BPS = 0,25 BPS`, poids quadratique fort `50,0`) :**
     1. `BPS(A3–C#4)_{5:4} < BPS(G#3–F4)_{5:3} < BPS(C#4–F4)_{5:4}`
     2. `BPS(G#3–C4)_{5:4} < BPS(A3–C#4)_{5:4}`
     3. `BPS(C4–E4)_{5:4} < BPS(C#4–F4)_{5:4}`
     4. `BPS(G3–E4)_{5:3} < BPS(G#3–F4)_{5:3}`
     5. `BPS(G3–B3)_{5:4} < BPS(G#3–C4)_{5:4}`
     6. `BPS(B3–D#4)_{5:4} < BPS(C4–E4)_{5:4}`
     7. `BPS(F#3–D#4)_{5:3} < BPS(G3–E4)_{5:3}`
     8. `BPS(F#3–A#3)_{5:4} < BPS(G3–B3)_{5:4}`
     9. `BPS(A#3–D4)_{5:4} < BPS(B3–D#4)_{5:4}`

---

### 3.3 Étape 2 — Extension par octaves (« Étape des octaves »)

Progression note par note sur grille `0,1` cent vers l'aigu (`k = k_A4 − 3 … N − 1`, en sautant `k_A4`) puis vers le grave (`k = k_A4 − 17 … 0`) :

1. **Octaves légèrement hautes (pas d'octave plate ni fade) :**
   - **Vers l'aigu :** coïncidence `2:1(k−12, k)` ciblée à **`+0,30 BPS`** (`k ≤ k_A4 + 16`) puis **`+0,45 BPS`** (`k > k_A4 + 16`), avec plancher dur `BPS_{2:1} ≥ +0,05 BPS` ; compromis avec `4:2` (`+0,25 BPS`) jusqu'à `k ≤ k_A4 + 20`.
   - **Vers le grave :** compromis pondéré entre `2:1` (`+0,20 BPS`, plancher `≥ +0,02 BPS`), `4:2` (`+0,25 BPS`) et `6:3` (`+0,25 BPS`, poids renforcé sous `k_A4 − 30`).
2. **Cohérence quinte / quarte :**
   - Quinte `(k−7, k)` (`3:2`) légèrement serrée (`−0,50` à `−0,65 BPS`) et quarte `(k−5, k)` (`4:3`) légèrement élargie (`+0,50` à `+0,65 BPS`) dans la plage `[k_A4 − 32 ; k_A4 + 14]`.
3. **Progression des sixtes :**
   - Sixte majeure `(k−9, k)` (`5:3`) au moins `+0,15 BPS` plus rapide que `(k−10, k−1)` jusqu'à `k ≤ k_A4 + 10`.

---

### 3.4 Variantes hybrides d'intégration (C1a et C1b)

| Variante | Séquencement exact | Mécanisme clé |
| --- | --- | --- |
| **C1 (statique)** | Partition (§3.2) → Extension complète (§3.3) → V2 global (3.3) | Point de départ unique avant toute optimisation. |
| **C1a (Var. 1)** | Partition (§3.2) → **V2 sur partition seule** → Extension complète (§3.3) → V2 global (3.3) | Verrouille d'abord le tempérament central sans tiraillement des extrêmes. |
| **C1b (Var. 2)** | Partition (§3.2) → **V2 sur partition seule** → Boucle : **+1 octave (≤ 12 notes) + V2 actif**, **−1 octave (≤ 12 notes) + V2 actif** jusqu'aux extrémités → V2 global (3.3) | Permet des micro-compromis sur les octaves déjà posées à chaque couronne ; exploite le masque `active` de la Note v1.7 §4.2 (spectres et triplets `R_Break` actifs uniquement). |

### 3.5 Paramètres fixes & Constantes nommées (`CandidateLibraryConfig`)

Toutes les cibles acoustiques ci-dessus (`targetOct21Mid = 0.30`, `targetOct21Treble = 0.45`, `targetOct21Bass = 0.20`, `minOct21 = 0.05`, `targetFifth = -0.70 / -0.65`, `targetFourth = +0.70 / +0.65`, `bpsOrderMargin = 0.25`, bornes relatives à `k_A4`) sont figées dans `TraditionalCandidateConfig` (pas de réglages exposés à l'utilisateur final) et consignées dans le journal (§3.10).

---

### 3.6 Étude du pas d'ajout `K` — Variante 3 (`C1c`)

La variante 3 généralise la boucle de `C1b` en ajoutant `±K` notes par palier (`K ∈ {1, 2, 3, 4, 5, 6, 7, 12, 24}`). Sur le banc Gaveau :
- **`K = 12` (1 octave = `C1b`)** obtient la meilleure entropie à `λ = 0` (`6,89190`) **et** à `λ = 1e-4` (`6,96626`, `RMS = 4,75c`) en seulement 7 paliers (`3,8 s` à `4,7 s`).
- Les petits pas `K = 2, 3, 4` se dégradent légèrement à `λ = 1e-4` (`H ≈ 6,971`, `RMS ≈ 5,4–5,8c`), et `K = 1` est ~5× plus lent (`18,6 s`, `H = 6,96649`).
- Le pas `K = 24` (double octave) est trop grossier (`H = 6,97393`).

**Conclusion :** le palier naturel de **1 octave (`K = 12`)** est retenu pour toutes les variantes 2 (`C1b`, `C2b`, `C3b`).

---

## 4. Spécification du Candidat #2 (`C2`, `C2a`, `C2b`) — Quintes et quartes (Annexe A, Méthode 2)

### 4.1 Ordre de construction de la partition (15 notes incluant pivot `G4`)
Indices relatifs à `k_A4` :
1. `A4` (`0`) : ancrage fixe `0,0` cent.
2. `D4` (`−7`) par quinte `D4–A4` serrée (`3:2 ≈ −0,70 BPS`).
3. **`G4` (`−2`)** par quarte `D4–G4` élargie (`4:3 ≈ +0,70 BPS`) — pivot hors `F3..F4`, conservé dans le masque actif.
4. Alternance stricte : `C4` (`−9`, 5te), `F4` (`−4`, 4te), `A#3` (`−11`, 5te), `D#4` (`−6`, 4te), `G#3` (`−13`, 5te), `C#4` (`−8`, 4te), `F#3` (`−15`, 5te), `B3` (`−10`, 4te), `E4` (`−5`, 4te), `G3` (`−14`, 4te depuis `C4`), `A3` (`−12`, 5te depuis `E4`), `F3` (`−16`, 5te depuis `C4`).

### 4.2 Variantes `C2`, `C2a`, `C2b`
Mêmes règles d'extension par octaves (§3.3) et de séquencement (§3.4) que `C1`, en préservant `G4` dans le masque initial de la partition pour `C2a` et `C2b`.

---

## 5. Spécification du Candidat #3 (`C3`, `C3a`, `C3b`) — Méthode « Fa–Fa » (Annexe A, Méthode 3)

### 5.1 Ordre de construction de la partition (13 notes + `A4`)
Indices relatifs à `k_A4` :
1. `A4` (`0`) : ancrage fixe `0,0` cent.
2. `F3` (`−16`) par dixième majeure `F3–A4` élargie (`5:2 ≈ +7,0 BPS`).
3. `F4` (`−4`) par octave `F3–F4` légèrement élargie (`2:1 ≈ +0,35 BPS`).
4. Chaîne quintes/quartes à l'intérieur de `F3..F4` (`±0,65 BPS`) : `C4` (`−9`), `G3` (`−14`), `D4` (`−7`), `A3` (`−12`), `E4` (`−5`), `B3` (`−10`), `F#3` (`−15`), `C#4` (`−8`), `G#3` (`−13`), `D#4` (`−6`), `A#3` (`−11`).

### 5.2 Variantes `C3`, `C3a`, `C3b`
Mêmes règles d'extension par octaves (§3.3) et de séquencement (§3.4) que `C1`.

---

## 6. Validation consolidée sur banc d'essai (Gaveau 85 touches, 1927)

### 6.1 Audit des partitions avant V2
- **`C1` (3 Tierces) :** `H_init = 7,02858` · `A3–A4 = +0,35 BPS` · `F3–F4 = +0,85 BPS` · **13 / 13 contraintes BPS validées**.
- **`C2` (Quintes/Quartes) :** `H_init = 7,01975` · `A3–A4 = +0,76 BPS` · `F3–F4 = +0,08 BPS` · `C#4–E4/E4–A3 = −0,71 BPS`.
- **`C3` (Fa–Fa) :** `H_init = 7,02543` · `A3–A4 = +0,60 BPS` · `F3–F4 = +0,34 BPS` · `A#3–F4 = −0,92 BPS`.

### 6.2 Comparaison complète après optimisation V2 (`maxSweeps = 35`)

| Famille | Variante | `λ = 0` : `H` | `λ = 0` : `R_Break` | `λ = 0` : RMS `.ept` | `λ = 1e-4` : `H` | `λ = 1e-4` : `R_Break` | `λ = 1e-4` : RMS `.ept` |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| **C0** (`Init B`) | Référence | `6,90579` | `13 413,5` | `8,38c` | `6,97835` | `85,0` | `6,83c` |
| **C1** (3 tierces) | statique | `6,89763` | `6 780,5` | `7,71c` | `6,97351` | `86,2` | `4,92c` |
| | Var. 1 (`C1a`) | `6,89437` | `7 141,7` | `8,30c` | `6,97527` | `84,6` | `4,79c` |
| | **Var. 2 (`C1b`)** | **`6,89206`** | `8 465,9` | `7,92c` | **`6,96629`** | `109,0` | **`4,76c`** |
| **C2** (Quintes/4tes) | statique | `6,90066` | `7 173,7` | `7,77c` | `6,97533` | `72,3` | `5,07c` |
| | Var. 1 (`C2a`) | `6,89818` | `7 444,3` | `8,61c` | `6,97619` | **`69,3`** | **`4,74c`** |
| | **Var. 2 (`C2b`)** | **`6,89110`** | `9 371,4` | `7,85c` | **`6,97206`** | `109,2` | `5,04c` |
| **C3** (Fa–Fa) | statique | `6,89703` | `6 411,6` | `7,36c` | `6,97535` | `74,1` | `4,94c` |
| | Var. 1 (`C3a`) | `6,90052` | `9 532,2` | `8,00c` | `6,97556` | `86,5` | `4,81c` |
| | **Var. 2 (`C3b`)** | **`6,89163`** | `8 850,1` | `7,95c` | **`6,97176`** | `113,2` | `5,07c` |

### 6.3 Enseignements clés
1. **Supériorité systématique de la Variante 2 (`b`) :** sur **6 essais sur 6** (`C1/C2/C3 × λ ∈ {0, 1e-4}`), la boucle progressive par octave (`K = 12`) bat à la fois la version statique et la Variante 1 (`a`).
2. **Gain systématique vs `C0` :** les 9 variantes de la bibliothèque battent `C0` en entropie et en `RMS vs .ept` (à `λ = 1e-4`, `4,74–5,07c` contre `6,83c`).
3. **Complémentarité :** `C2b` signe le meilleur score absolu à `λ = 0` (`6,89110`), `C1b` domine à `λ = 1e-4` (`6,96629`, `RMS = 4,76c`), et `C2a` obtient la courbe la plus lisse (`R_Break = 69,3 c²`, `RMS = 4,74c`).

*Note de revue (critère de rejet §1) :* sur de futurs pianos sans courbe `.ept` historique de référence, l'indicateur `RMS vs .ept` est remplacé par la comparaison directe sur `H_moteur` / `H_commun` et la régularité (`R_Break`, taux de battements).

### 6.4 Nouveau test avec prétraitement complet EPT (`cleanSpectrum` + `convertToSPLA` dBA, `I0 = 1e-7`)

Après ajout du masquage des partiels (`cleanSpectrum`) et de la pondération dBA (`convertToSPLA`, seuil `1e-7` + renormalisation par touche, CDC §2.2/§2.4), ainsi que la correction du départ de `V1` sur `computeInitialTuningCurve` (CDC §3.8) :

- **Référence `.ept` stockée (Gaveau) :** saut moyen entre touches voisines `2,62c` (max `13,0c`).
- **`V1` (corrigé, `clean+SPLA`, sans `complement`) :** `H = 6,49339` (proche des `6,41601` du `.ept`), `R_Break = 20 410,0`, `RMS = 9,21c`, saut moyen `5,00c` (max `32,0c`).

| Famille | `λ = 0` : `H` | `λ = 0` : `R_Break` | `λ = 0` : RMS `.ept` | `λ = 0` : saut moy. | `λ = 1e-4` : `H` | `λ = 1e-4` : `R_Break` | `λ = 1e-4` : RMS `.ept` | `λ = 1e-4` : saut moy. |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **C0** (`Init B`) | **`6,70684`** | **`9 349,9`** | `9,04c` | **`4,55c`** | `6,83827` | `157,6` | `6,51c` | `1,08c` |
| **C1b** (3T v2) | `6,71583` | `19 817,5` | `8,52c` | `6,14c` | `6,81743` | **`144,8`** | **`4,40c`** | **`0,94c`** |
| **C2b** (Q/4 v2) | `6,71139` | `26 658,3` | **`8,34c`** | `7,39c` | **`6,81587`** | `166,1` | **`4,40c`** | `0,97c` |
| **C3b** (Fa–Fa v2) | `6,71136` | `26 864,6` | `8,38c` | `7,44c` | `6,81597` | `166,5` | `4,43c` | `0,98c` |

**Constat majeur :**
1. **À `λ = 0` (sans régularisation), inversion complète** : avec des pics plus fins après `clean+SPLA`, **`C0`** bat `C1b/C2b/C3b` en entropie (`6,70684` vs `6,711–6,716`) et en régularité (`R_Break` divisé par ~2–3), car les boucles progressives sans `λ` se piègent plus fortement dans des minima locaux sur les graves.
2. **À `λ = 1e-4`, net avantage aux Variantes 2** : **`C1b/C2b/C3b`** battent nettement `C0` en entropie (**−0,021 à −0,022 nat**) et surtout en fidélité à la courbe `.ept` (**`RMS = 4,40–4,43c`** contre **`6,51c`** pour `C0`), avec un saut moyen d'environ `0,94–0,98c`.
3. **Convergence entre `C1b`, `C2b` et `C3b`** : à `λ = 1e-4`, les trois méthodes convergent presque vers la même qualité globale (`H ≈ 6,816–6,817`, `RMS ≈ 4,40–4,43c`), `C1b` restant la plus régulière (`R_Break = 144,8`).

### 6.5 Correction de `computeInitialTuningCurve` (étirement physique d'octaves depuis `B`) et `V1` local (`±3c`)

En remplaçant l'ancienne courbe initiale linéaire dans les graves (`−12,3c` à `A0`) par un calcul physique d'octaves coïncidentes basé uniquement sur `B(k)` (`2:1`/`4:2` vers l'aigu, `2:1 → 4:2 → 6:3 → 8:4` vers les graves, lissage doux 4 passes, `A4 = 0`), et en limitant `V1` à une recherche locale `±3c` :

- **`V1` (corrigé, `clean+SPLA`, local `±3c`) :** `H = 6,55256` · `R_Break = 4 420,0` · **`RMS = 4,37c`** (divisé par >2 vs `9,21c`) · **saut moy. `3,00c`** (vs `2,62c` `.ept`) · **max `14,0c`** (vs `13,0c` `.ept`) · graves `A0..G#1 = [−22, −21, −21, −19, −24, −25, −24, −21, −19, −20, −21, −19]`.

| Famille | `λ = 0` : `H` | `λ = 0` : `R_Break` | `λ = 0` : RMS `.ept` | `λ = 0` : saut moy. | `λ = 1e-4` : `H` | `λ = 1e-4` : `R_Break` | `λ = 1e-4` : RMS `.ept` | `λ = 1e-4` : saut moy. |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **C0** (`Init` phys.) | `6,73353` | **`10 009,7`** | **`7,45c`** | **`4,46c`** | `6,81873` | **`131,7`** | **`4,33c`** | **`0,87c`** |
| **C1b** (3T v2) | **`6,70352`** | `13 671,4` | `8,80c` | `5,84c` | `6,81743` | `144,8` | `4,40c` | `0,94c` |
| **C2b** (Q/4 v2) | `6,70747` | `29 238,3` | `8,58c` | `7,86c` | **`6,81587`** | `166,1` | `4,40c` | `0,97c` |
| **C3b** (Fa–Fa v2) | `6,70821` | `31 133,0` | `8,61c` | `8,25c` | `6,81597` | `166,5` | `4,43c` | `0,98c` |

**Enseignement clé :** une large part du gain apparent de `C1b/C2b/C3b` sur `C0` à `λ = 1e-4` venait de l'ancienne courbe initiale trop plate dans les graves. Avec une courbe initiale physique correcte, **`C0` devient aussi régulière et proche du `.ept` (`4,33c`, `R = 131,7`) que les Variantes 2** (qui gardent un léger avantage de `0,001–0,003` nat en `H`, à confirmer sur un second piano).

### 6.6 Balayage complet (10 candidats × 5 valeurs de `λ` × `L1 ∈ {±3c, ±20c}`)

Conditions : `cleanSpectrum = true`, `convertToSPLA = true`, `complement` (V2), courbe initiale physique depuis `B(k)` (Gaveau 85 touches, `maxSweeps = 30`). Les valeurs en **gras** indiquent le meilleur `H` (ou meilleur `RMS`) de chaque ligne.

| Fenêtre `L1` | `λ` | Meilleur `H` | Meilleur `RMS vs .ept` | `C0` (`H` / `RMS` / `R`) | `C3` / `C3b` (`H` / `RMS` / `R`) | Saut max |
| --- | ---: | --- | --- | --- | --- | --- |
| **`±3c`** | `0` | **`C3` (`6,75329`)** | **`C0` (`4,02c`)** | `6,77094` / `4,02c` / `3 725` | `C3`: `6,75329` / `4,90c` / `3 894` | `12,6–23,2c` |
| **`±3c`** | `1e-5` | **`C3b` (`6,76926`)** | **`C3` (`3,97c`)** | `6,78007` / `4,01c` / `1 137` | `C3b`: `6,76926` / `5,03c` / `2 188` | `9,3–15,4c` |
| **`±3c`** | **`5e-5`** | **`C3b` (`6,79633`)** | **`C3b` (`4,16c`)** | `6,80272` / `4,19c` / `351` | `C3b`: `6,79633` / `4,16c` / `460` | `4,7–9,3c` |
| **`±3c`** | **`1e-4`** | **`C3b` (`6,81668`)** | **`C0` (`4,33c`)** | `6,81873` / `4,33c` / `132` | `C3b`: `6,81668` / `4,36c` / `156` | **`4,9–5,7c` (`k=12`)** |
| **`±3c`** | `3e-4` | **`C1b` (`6,83389`)** | **`C0` (`4,32c`)** | `6,83477` / `4,32c` / `36` | `C3b`: `6,83515` / `4,51c` / `38` | `2,9–4,8c` |
| `±20c` | `0` | **`C3` (`6,70147`)** | **`C0` (`7,42c`)** | `6,73404` / `7,42c` / `10 025` | `C3`: `6,70147` / `8,07c` / `13 005` | `21,4–42,3c` |
| `±20c` | `1e-5` | **`C2b` (`6,71954`)** | **`C1a` (`4,16c`)** | `6,76700` / `4,82c` / `1 750` | `C3b`: `6,73348` / `8,55c` / `2 597` | `11,1–15,7c` |
| `±20c` | `5e-5` | **`C2b` (`6,79964`)** | **`C0` (`4,19c`)** | `6,80158` / `4,19c` / `372` | `C3b`: `6,80539` / `4,60c` / `572` | `4,8–11,7c` |
| `±20c` | `1e-4` | **`C3b` (`6,81601`)** | **`C0` (`4,33c`)** | `6,81873` / `4,33c` / `132` | `C3b`: `6,81601` / `4,36c` / `164` | **`4,8–5,7c` (`k=12`)** |
| `±20c` | `3e-4` | **`C2b` (`6,83441`)** | **`C0` (`4,32c`)** | `6,83477` / `4,32c` / `36` | `C3b`: `6,83515` / `4,51c` / `38` | `2,9–4,7c` |

**Synthèse finale (Gaveau) :**
1. **Fenêtre `L1 = ±3c`** nettement préférable à `±20c` pour `λ ≤ 5e-5` (divise `R_Break` par 2 à 3 et supprime les sauts aberrants) ; à `λ ≥ 1e-4`, les deux fenêtres convergent au même point.
2. **Plage `λ` recommandée** : **`5e-5` à `1e-4`** (`λ = 0` produit des sauts de `12–42c` dans les graves ; `λ = 3e-4` commence à trop rigidifier). À `λ = 1e-4`, le seul saut notable (`~5c`) se place exactement à **`k = 12` (`A1`)**, vraie transition du Gaveau (`13c` dans le `.ept`).
3. **Candidat le plus constant sur Gaveau** : **`C3` / `C3b` (Fa–Fa)** décroche le meilleur `H` dans la majorité des réglages (`6/10`) et le meilleur doublé `H + RMS` à `L1 = ±3c, λ = 5e-5` (`6,79633` / `4,16c`). **Mais** à `λ = 1e-4`, tous les candidats convergent à **`~0,002` nat** et **`~0,2c` de RMS** d'écart (`C0` gardant le meilleur `R_Break` et `RMS`).

---

## 7. Cas limites : claviers tronqués ou non standard

1. **Clavier réduit contenant `A4` mais manquant `F3..F4` (`k_A4 < 16` ou `N − k_A4 ≤ 4`) :**
   - Si la zone `F4..F5` (`k_A4 − 4 .. k_A4 + 8`) est présente mais pas `F3`, décaler la partition d'une octave vers l'aigu ; sinon marquer `C1/C2/C3` comme **non applicables** dans le journal et repli propre sur `C0`.
2. **`A4` absent ou contrainte `ComputeInitialTuningCurve` non satisfaite (`k_A4 ≤ 13` ou `N − k_A4 ≤ 13`) :** désactiver la génération `C1–C3` (statut journalisé `skipped`).

---

## 8. Protocole de validation sur un second piano (prérequis avant C4 / défaut prod)

Avant de spécifier `C4` ou d'activer `C1b/C2b/C3b` par défaut :
1. Exécuter `C0`, `C1/C1a/C1b`, `C2/C2a/C2b`, `C3/C3a/C3b` sur **au moins 2 autres pianos** de gabarit différent (ex. 1 piano droit moderne 88 touches + 1 piano à queue), à **`λ = 0`** et **`λ = 1e-4`**.
2. Vérifier pour chaque piano :
   - Le gain `ΔH` en **`H_moteur`** et en **`H_commun`** (CDC §2.4).
   - L'absence d'écart hors tolérance `getTolerance(k)` (§3.8), y compris aux extrêmes aigus (`k > k_A4 + 28`).
   - La dispersion de reproductibilité `< 0,01` cent à paramètres et graine identiques.
3. Appliquer le **critère de rejet (§1)** par variante : ne conserver en production que les variantes démontrant un gain reproductible sur le jeu multi-pianos.

---

## 9. Références croisées (Note technique v1.7 & CDC V2.12)

* **Note technique v1.7 (§4.2 — Masque `active` de `R_Break`) :** indispensable pour toutes les variantes `a` et `b` afin d'exclure de la pénalité de courbure les triplets `(k−1, k, k+1)` dont une touche n'est pas encore intégrée lors des paliers partiels.
* **Note technique v1.7 (§1 & §2 — Résolution `0,1` cent & `KeyShiftBank`) :** la construction de `C1–C3` produit des positions sur grille `0,1` cent réutilisant directement `KeyShiftBank` et `IncrementalEntropyAccumulator` sans re-quantification entière.
* **CDC V2.12 (§2.4 — `H_commun`) :** toute comparaison finale entre `C0`, `C1–C3` et `V1` sur banc d'essai est vérifiée dans le référentiel commun figé (`scale = 1`, sans cap).


