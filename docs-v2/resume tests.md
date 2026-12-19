# Résumé consolidé des tests EPT V2 et préconisations d'ajout au CDC

**Banc d'essai principal** : Gaveau (1927), 85 touches, `A4 = 440 Hz` (`keyNumberOfA = 48`), `numberOfBassKeys = 29` (`gaveau_04122026_v2_35bdc225.txt`).
**Références `.ept` stockées (Gaveau)** :
- `entropyminimizerv2` : `H = 6,04309`, saut moyen entre touches voisines = **`2,62 c`**, saut max = **`13,0 c` (`k = 12`, `A1`)**.
- `entropyminimizerv1` : `H = 6,41601`.
- Partition de référence : `F3–F4` (`k_A4 − 16` à `k_A4 − 4`, soit touches `32..44`), `A4` ancré à **`0,0 c`**.

---

## 1. Synthèse des ajouts préconisés au CDC

| Sujet / Section CDC | Ajout ou correction préconisé(e) | Valeur(s) préconisée(s) | Justification issue des tests |
| :--- | :--- | :--- | :--- |
| **§2.2 / §2.4 — Prétraitement spectral** | Rendre obligatoire `cleanSpectrum` (fenêtrage autour des partiels $f_n = n f_1 \sqrt{1 + B n^2}$) suivi de `convertToSPLA` (pondération dBA IEC 61672 + seuil dur + renormalisation par touche). | `enableCleanSpectrum = true`<br>`enableSplaWeighting = true`<br>Seuil `I0 = 1e-7` | Supprime le bruit de fond inter-partiels et aligne `V1` sur l'ordre de grandeur d'entropie du `.ept` stocké. |
| **§3.8 — Courbe initiale (`computeInitialTuningCurve`)** | Remplacer la pente linéaire trop plate dans les graves (`−12,3 c` à `A0`) par un étirement physique par coïncidences d'octaves déduit uniquement de `effectiveB`. | Central (`±12`) : pente `2:1 / 12`<br>Aigu (`> +12`) : mélange `2:1` & `4:2` (`w42 = 0,35` si `< +24`, sinon `0,05`)<br>Grave (`dist ≤ 24`) : `0,55·d21 + 0,45·d42`<br>Grave (`25..36`) : `0,25·d42 + 0,55·d63 + 0,20·d84`<br>Grave profond (`> 36`) : `0,15·d42 + 0,35·d63 + 0,50·d84`<br>Lissage : `4` passes `[0,25 ; 0,50 ; 0,25]`, `A4 = 0,0 c` | Divise par >2 l'écart `RMS` de `V1` (`9,21 c → 4,37 c`) et évite que les graves tombent dans de faux puits d'entropie (ex. `D1 k=5` : vrai puits `−27 c` vs faux puits `+5 c`). |
| **§3.1 / §3.3 — Moteur `V1` de référence** | Démarrer `V1` sur `computeInitialTuningCurve` (et non sur `recordedCents`) avec une fenêtre de recherche `L1` locale. | `L1 = ±3 c` (standard)<br>`±2 c` (fast) / `±4 c` (high)<br>`L2 = ±2,5 c` (pas `0,1 c`) | Recalibre `V1` à `RMS = 4,37 c`, saut moy. `3,00 c` (vs `.ept` `2,62 c`), max `14,0 c` (vs `.ept` `13,0 c`). |
| **§3.3 — Fenêtre de recherche `V2` (`L1` / `L2`)** | Restreindre `L1` à une recherche locale au lieu de `±20 c` (au moins pour `C1b/C2b/C3b/C4b` et recommandé en option `V2`). | **`L1 = ±3 c`** (pas `1,0 c`)<br>**`L2 = ±2,5 c`** (pas `0,1 c`, `maxSweeps = 30–35`)<br>Convergence `L1 → L2` si `changed == 0`, `|ΔH| < 1e-7`, ou `8` sweeps | Divise `R_Break` par `2` à `3` pour `λ ≤ 5e-5` et empêche les téléportations entre faux puits graves. À `λ ≥ 1e-4`, `±3 c` et `±20 c` convergent au même optimum. |
| **§3.4 — Régularisation `λ` (`R_Break`)** | Documenter deux régimes distincts au lieu de `λ = 0` par défaut (qui laisse des sauts de `12–42 c`) ou `λ = 1e-4` (lissage déjà marqué, `avgJ ≈ 0,9 c`). | **Plage réaliste (proche accord `.ept`)** : **`λ = 1e-5` à `3e-5`** (point d'équilibre **`2e-5`**)<br>**Plage lissée / conservatrice** : **`5e-5` à `1e-4`** (`λ = 3e-4` trop rigide)<br>`α_Break = 0` (à tester si transition plus marquée) | À `λ = 2e-5`, `avgJ ≈ 1,59–1,92 c` (plus proche du `.ept` `2,62 c` que `1e-4` qui descend à `~0,9 c`). À `λ = 1e-4`, le seul saut notable (`~5 c`) se place bien à `k = 12` (`A1`). |
| **§3.9 bis — Pas d'extension progressive (`K`)** | Conserver le palier naturel d'une octave pour toutes les variantes progressives (`b`). | **`K = 12` notes** (1 octave `+12 / −12`) avec masque `active` sur `R_Break` | Bat `K ∈ {1, 2, 3, 4, 5, 6, 7, 24}` en compromis `H` / `RMS` / temps de calcul (`~6,5–6,8 s` pour 3 courbes). |
| **§3.9 bis — Nouveau candidat `C4` (`Q/4 + contrôles 3ce/6te`)** | Ajouter la méthode Quintes/Quartes avec **contrôles actifs de progression de tierces (`5:4`) et sixtes (`5:3`)** (et variantes `C4a`, `C4b`). Renuméroter *Moindres carrés* en `C5` (ou nommer cette méthode `C2+`). | Audit : 7/7 quintes serrées, 8/8 quartes élargies, 9/9 tierces `5:4` et 4/4 sixtes `5:3` strictement croissantes | Meilleur audit acoustique, meilleure régularité native à `λ = 0` (`R = 2964`, `avgJ = 2,64 c`), meilleur `H` à `λ = 2e-5` (`C4b : 6,78007`) et meilleur `RMS` de toute la session (`C4a : 3,88 c`). |
| **§3.9 bis — Statut de production** | **Ne pas** activer un candidat unique par défaut avant validation sur un 2e (voire 3e) `.ept`. | Conserver `C0` comme référence + banc comparatif `C3/C3b` et `C4/C4a/C4b` | Les écarts `ΔH` entre candidats restent faibles (`0,002–0,02 nat` sur un seul piano). |
| **§3.10 — Déterminisme & observabilité** | Journaliser `enableCleanSpectrum`, `enableSplaWeighting`, `L1/L2`, `λ`, `candidateId`, `H_init`, `H_final`, `R_Break`, `avgJ`, `maxJ`. | `avgJ` et `maxJ` ajoutés aux métriques de sortie en plus de `H`, `R_Break` et `RMS vs .ept` | Permet de juger le naturel d'accordage même sans courbe `.ept` de référence. |
| **Ergonomie / IHM de revue** | Représenter les courbes en tirets horizontaux par touche (style EPT), axe Y borné fixe, zoom horizontal et plein écran. | Axe Y fixe **`−50 / +50 c`** (pas `10 c`)<br>Presets : `Tout`, `Graves`, `Partition`, `Break`, `Aigus` | Facilite la comparaison visuelle des écarts fins (1–5 cents) sans distorsion d'échelle. |

---

## 2. Valeurs recommandées pour un profil « par défaut » (provisoire Gaveau)

- **`enableCleanSpectrum`** : `true`
- **`enableSplaWeighting`** : `true` (`I0 = 1e-7`)
- **`computeInitialTuningCurve`** : modèle physique par coïncidences d'octaves depuis `effectiveB` (4 passes de lissage, `A4 = 0,0 c`)
- **`L1`** : `±3 c` (pas `1,0 c`) — aussi bien pour `V1` que pour `V2` (à moins de vouloir explorer des sauts larges avec `λ` élevé)
- **`L2`** : `±2,5 c` (pas `0,1 c`)
- **`maxSweeps`** : `30` à `35`
- **`scale`** : `1,0`, **`maxBassWidth`** : `50,0` (issu du `.ept`)
- **`λ` recommandé** :
  - Accord naturel / réplique Gaveau : **`2e-5`** (plage utile `1e-5` à `3e-5`)
  - Accord très régulier / conservateur : **`5e-5` à `1e-4`**
- **Candidats prioritaires à retenir pour le banc multi-pianos** : `C0` (référence), `C3 / C3b` (Fa–Fa), et **`C4 / C4a / C4b`** (Quintes/Quartes + contrôles actifs 3ce/6te).
- **Pas d'ajout progressif** : `K = 12` (1 octave).

---

## 3. Résumé complet des campagnes de tests (Gaveau 85 touches)

### 3.1 Campagne A — Comparaison initiale `C0–C3b` (sans `clean+SPLA`, ancienne `initCurve`, `maxSweeps = 35`)

**Audit avant V2** :
- `C1` (3 Tierces) : `H_init = 7,02858` · `A3–A4 = +0,35 BPS` · `F3–F4 = +0,85 BPS` · 13/13 contraintes BPS validées.
- `C2` (Quintes/Quartes) : `H_init = 7,01975` · `A3–A4 = +0,76 BPS` · `F3–F4 = +0,08 BPS`.
- `C3` (Fa–Fa) : `H_init = 7,02543` · `A3–A4 = +0,60 BPS` · `F3–F4 = +0,34 BPS`.

| Famille | Variante | `λ=0` : `H` | `λ=0` : `R_Break` | `λ=0` : RMS | `λ=1e-4` : `H` | `λ=1e-4` : `R_Break` | `λ=1e-4` : RMS |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| **C0** | Référence | `6,90579` | `13 413,5` | `8,38 c` | `6,97835` | `85,0` | `6,83 c` |
| **C1** | statique | `6,89763` | `6 780,5` | `7,71 c` | `6,97351` | `86,2` | `4,92 c` |
| | `C1a` (Var. 1) | `6,89437` | `7 141,7` | `8,30 c` | `6,97527` | `84,6` | `4,79 c` |
| | `C1b` (Var. 2) | **`6,89206`** | `8 465,9` | `7,92 c` | **`6,96629`** | `109,0` | **`4,76 c`** |
| **C2** | statique | `6,90066` | `7 173,7` | `7,77 c` | `6,97533` | `72,3` | `5,07 c` |
| | `C2a` (Var. 1) | `6,89818` | `7 444,3` | `8,61 c` | `6,97619` | **`69,3`** | **`4,74 c`** |
| | `C2b` (Var. 2) | **`6,89110`** | `9 371,4` | `7,85 c` | **`6,97206`** | `109,2` | `5,04 c` |
| **C3** | statique | `6,89703` | `6 411,6` | `7,36 c` | `6,97535` | `74,1` | `4,94 c` |
| | `C3a` (Var. 1) | `6,90052` | `9 532,2` | `8,00 c` | `6,97556` | `86,5` | `4,81 c` |
| | `C3b` (Var. 2) | **`6,89163`** | `8 850,1` | `7,95 c` | **`6,97176`** | `113,2` | `5,07 c` |

*Étude du pas `K` (`C1c`, `K ∈ {1,2,3,4,5,6,7,12,24}`)* : **`K = 12`** optimal (`H = 6,89190` à `λ=0`, `6,96626` et `RMS = 4,75 c` à `λ=1e-4`, 7 paliers, `3,8–4,7 s`). `K = 1` ~5× plus lent (`18,6 s`), `K = 24` trop grossier (`H = 6,97393`).

---

### 3.2 Campagne B — Effet du prétraitement `cleanSpectrum + convertToSPLA` (ancienne `initCurve`)

- **`V1` corrigé (départ `initCurve`, sans `complement`)** : `H = 6,49339` (vs `.ept` `6,41601`), `R_Break = 20 410,0`, `RMS = 9,21 c`, `avgJ = 5,00 c`, `maxJ = 32,0 c`.

| Famille | `λ=0` : `H` | `λ=0` : `R_Break` | `λ=0` : RMS | `λ=0` : `avgJ` | `λ=1e-4` : `H` | `λ=1e-4` : `R_Break` | `λ=1e-4` : RMS | `λ=1e-4` : `avgJ` |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **C0** | **`6,70684`** | **`9 349,9`** | `9,04 c` | **`4,55 c`** | `6,83827` | `157,6` | `6,51 c` | `1,08 c` |
| **C1b** | `6,71583` | `19 817,5` | `8,52 c` | `6,14 c` | `6,81743` | **`144,8`** | **`4,40 c`** | **`0,94 c`** |
| **C2b** | `6,71139` | `26 658,3` | **`8,34 c`** | `7,39 c` | **`6,81587`** | `166,1` | **`4,40 c`** | `0,97 c` |
| **C3b** | `6,71136` | `26 864,6` | `8,38 c` | `7,44 c` | `6,81597` | `166,5` | `4,43 c` | `0,98 c` |

---

### 3.3 Campagne C — Effet de la courbe initiale physique (`B(k)`) et de `V1` local (`±3 c`)

- **`V1` (corrigé, `clean+SPLA`, `L1 = ±3 c`)** : `H = 6,55256`, `R_Break = 4 420,0`, **`RMS = 4,37 c`** (divisé par >2), **`avgJ = 3,00 c`** (vs `.ept` `2,62 c`), **`maxJ = 14,0 c`** (vs `.ept` `13,0 c`).
  - Graves `A0..G#1 = [−22, −21, −21, −19, −24, −25, −24, −21, −19, −20, −21, −19]`.

| Famille | `λ=0` : `H` | `λ=0` : `R_Break` | `λ=0` : RMS | `λ=0` : `avgJ` | `λ=1e-4` : `H` | `λ=1e-4` : `R_Break` | `λ=1e-4` : RMS | `λ=1e-4` : `avgJ` |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **C0** (`Init` phys.) | `6,73353` | **`10 009,7`** | **`7,45 c`** | **`4,46 c`** | `6,81873` | **`131,7`** | **`4,33 c`** | **`0,87 c`** |
| **C1b** | **`6,70352`** | `13 671,4` | `8,80 c` | `5,84 c` | `6,81743` | `144,8` | `4,40 c` | `0,94 c` |
| **C2b** | `6,70747` | `29 238,3` | `8,58 c` | `7,86 c` | **`6,81587`** | `166,1` | `4,40 c` | `0,97 c` |
| **C3b** | `6,70821` | `31 133,0` | `8,61 c` | `8,25 c` | `6,81597` | `166,5` | `4,43 c` | `0,98 c` |

*Constat clé* : l'ancienne courbe initiale plate était la cause principale du retard de `C0`. Avec l'étirement physique depuis `B`, `C0` rejoint les variantes `b` en `RMS` (`4,33 c`) et les devance légèrement en régularité à `λ = 1e-4`.

---

### 3.4 Campagne D — Matrice complète 100 runs (`C0–C3b` × 5 `λ` × `L1 ∈ {±3 c, ±20 c}`)

Conditions : `cleanSpectrum = true`, `convertToSPLA = true`, courbe initiale physique, `maxSweeps = 30`.

| Fenêtre `L1` | `λ` | Meilleur `H` | Meilleur `RMS` | `C0` (`H` / `RMS` / `R`) | `C3` / `C3b` (`H` / `RMS` / `R`) | Saut max |
| :--- | ---: | :--- | :--- | :--- | :--- | :--- |
| **`±3 c`** | `0` | **`C3` (`6,75329`)** | **`C0` (`4,02 c`)** | `6,77094` / `4,02 c` / `3 725` | `C3`: `6,75329` / `4,90 c` / `3 894` | `12,6–23,2 c` |
| **`±3 c`** | `1e-5` | **`C3b` (`6,76926`)** | **`C3` (`3,97 c`)** | `6,78007` / `4,01 c` / `1 137` | `C3b`: `6,76926` / `5,03 c` / `2 188` | `9,3–15,4 c` |
| **`±3 c`** | **`5e-5`** | **`C3b` (`6,79633`)** | **`C3b` (`4,16 c`)** | `6,80272` / `4,19 c` / `351` | `C3b`: `6,79633` / `4,16 c` / `460` | `4,7–9,3 c` |
| **`±3 c`** | **`1e-4`** | **`C3b` (`6,81668`)** | **`C0` (`4,33 c`)** | `6,81873` / `4,33 c` / `132` | `C3b`: `6,81668` / `4,36 c` / `156` | **`4,9–5,7 c` (`k=12`)** |
| **`±3 c`** | `3e-4` | **`C1b` (`6,83389`)** | **`C0` (`4,32 c`)** | `6,83477` / `4,32 c` / `36` | `C3b`: `6,83515` / `4,51 c` / `38` | `2,9–4,8 c` |
| `±20 c` | `0` | **`C3` (`6,70147`)** | **`C0` (`7,42 c`)** | `6,73404` / `7,42 c` / `10 025` | `C3`: `6,70147` / `8,07 c` / `13 005` | `21,4–42,3 c` |
| `±20 c` | `1e-5` | **`C2b` (`6,71954`)** | **`C1a` (`4,16 c`)** | `6,76700` / `4,82 c` / `1 750` | `C3b`: `6,73348` / `8,55 c` / `2 597` | `11,1–15,7 c` |
| `±20 c` | `5e-5` | **`C2b` (`6,79964`)** | **`C0` (`4,19 c`)** | `6,80158` / `4,19 c` / `372` | `C3b`: `6,80539` / `4,60 c` / `572` | `4,8–11,7 c` |
| `±20 c` | `1e-4` | **`C3b` (`6,81601`)** | **`C0` (`4,33 c`)** | `6,81873` / `4,33 c` / `132` | `C3b`: `6,81601` / `4,36 c` / `164` | **`4,8–5,7 c` (`k=12`)** |
| `±20 c` | `3e-4` | **`C2b` (`6,83441`)** | **`C0` (`4,32 c`)** | `6,83477` / `4,32 c` / `36` | `C3b`: `6,83515` / `4,51 c` / `38` | `2,9–4,7 c` |

---

### 3.5 Campagne E — Nouvelle méthode `C4 / C4a / C4b` (Quintes/Quartes + contrôles actifs 3ce `5:4` & 6te `5:3`)

Conditions : `L1 = ±3 c`, `cleanSpectrum + convertToSPLA`, courbe initiale physique, plage réaliste `λ ∈ {0, 1e-5, 2e-5, 3e-5}`.

**Audit acoustique avant V2** :
- Octaves élargies : `F3–F4 = +0,28 BPS`, `A3–A4 = +0,53 BPS`.
- Quintes serrées (**7/7**) : `F3–C4 = −0,59`, `F#3–C#4 = −0,58`, `G3–D4 = −0,36`, `G#3–D#4 = −0,54`, `A3–E4 = −0,67`, `A#3–F4 = −0,72`, `D4–A4 = −0,51`.
- Quartes élargies (**8/8**) : `F3–A#3 = +0,69`, `F#3–B3 = +0,83`, `G3–C4 = +0,65`, `G#3–C#4 = +0,78`, `A3–D4 = +0,93`, `A#3–D#4 = +0,90`, `B3–E4 = +1,01`, `C4–F4 = +1,08`.
- **9 tierces majeures (`5:4`) strictement croissantes** : `6,66 < 7,07 < 7,53 < 7,91 < 8,07 < 8,99 < 9,22 < 10,15 < 10,39`.
- **4 sixtes majeures (`5:3`) strictement croissantes** : `7,60 < 7,97 < 8,54 < 9,00`.

| `λ` | Candidat | `H` | `R_Break` | `RMS vs .ept` | `avgJ` | `maxJ` |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: |
| **0** | `C0` (Init) | `6,77094` | `3 725` | **`4,02 c`** | `2,70 c` | `12,9 c` |
| | `C3` (Fa–Fa stat.) | **`6,75329`** | `3 894` | `4,90 c` | `3,05 c` | `12,6 c` |
| | `C3b` (Fa–Fa v2) | `6,75421` | `13 982` | `6,68 c` | `6,40 c` | `21,9 c` |
| | **`C4` (Q/4+3/6 stat.)** | `6,77850` | **`2 964`** | `4,14 c` | **`2,64 c`** | **`11,0 c`** |
| | `C4a` (Q/4+3/6 v1) | `6,77581` | `8 700` | `5,41 c` | `4,17 c` | `25,7 c` |
| | `C4b` (Q/4+3/6 v2) | `6,78742` | `8 523` | `5,57 c` | `5,00 c` | `15,8 c` |
| **1e-5** | `C0` | `6,78007` | `1 137` | `4,01 c` | `1,87 c` | `10,0 c` |
| | `C3` | `6,78238` | **`988`** | **`3,97 c`** | **`1,76 c`** | `11,0 c` |
| | `C3b` | **`6,76926`** | `2 188` | `5,03 c` | `2,63 c` | `12,0 c` |
| | `C4` | `6,78260` | `997` | `4,00 c` | `1,77 c` | `10,9 c` |
| | `C4a` | `6,78702` | `1 508` | `4,46 c` | `2,03 c` | `10,9 c` |
| | `C4b` | `6,78135` | `1 688` | `5,04 c` | `2,40 c` | `11,7 c` |
| **2e-5** | `C0` | `6,79444` | **`630`** | `4,08 c` | `1,45 c` | **`9,6 c`** |
| | `C3` | `6,78386` | `900` | `4,40 c` | `1,77 c` | `11,1 c` |
| | `C3b` | `6,80098` | `1 067` | `4,83 c` | `1,92 c` | `11,6 c` |
| | `C4` | `6,79062` | `747` | `4,39 c` | `1,63 c` | `11,0 c` |
| | **`C4a` (Q/4+3/6 v1)** | `6,78942` | `830` | **`3,88 c`** | `1,59 c` | `10,4 c` |
| | **`C4b` (Q/4+3/6 v2)** | **`6,78007`** | `1 030` | `4,19 c` | `1,92 c` | `11,3 c` |
| **3e-5** | `C0` | `6,79549` | **`522`** | `4,13 c` | `1,28 c` | `10,1 c` |
| | `C3` | `6,79131` | `584` | `4,32 c` | `1,39 c` | `10,3 c` |
| | `C3b` | **`6,78602`** | `755` | `4,35 c` | `1,75 c` | `10,3 c` |
| | `C4` | `6,79282` | `569` | `4,40 c` | `1,58 c` | **`8,7 c`** |
| | `C4a` | `6,79164` | `711` | **`4,05 c`** | `1,43 c` | `9,7 c` |
| | `C4b` | `6,79094` | `656` | `4,18 c` | `1,62 c` | `10,5 c` |

**Points forts de `C4`** :
1. Audit acoustique de partition le plus propre de toutes les méthodes (`7/7` quintes serrées, `8/8` quartes élargies, `9/9` tierces croissantes, `4/4` sixtes croissantes).
2. Meilleure régularité native à `λ = 0` (`C4` statique : `R_Break = 2 964`, `avgJ = 2,64 c` quasi identique aux `2,62 c` du `.ept`).
3. À **`λ = 2e-5`** (point d'équilibre réaliste) : **`C4b`** décroche le meilleur `H` (`6,78007`) et **`C4a`** atteint le meilleur `RMS vs .ept` de toute la session (**`3,88 c`**).

---

## 4. Limites connues et suite recommandée

1. **Un seul piano testé à ce stade (Gaveau 1927)** : les écarts `ΔH` entre candidats restent modestes (`~0,002–0,02 nat`). Avant de figer un candidat unique par défaut en production, exécuter la même matrice (`C0`, `C1/C1b`, `C2/C2b`, `C3/C3b`, `C4/C4a/C4b`, `λ ∈ {0, 1e-5, 2e-5, 3e-5, 5e-5, 1e-4}`, `L1 = ±3 c`) sur **1 à 2 autres fichiers `.ept`** (ex. piano droit moderne 88 touches + piano à queue).
2. **Numérotation dans `Sous-CDC_3.9_bis`** : décider si *Quintes/Quartes + contrôles 3ce/6te* prend l'ID **`C4`** (en décalant *Moindres carrés* en `C5`) ou **`C2+`**.
3. **Évaluation sans `.ept` de référence** : sur les futurs pianos, s'appuyer sur `H_commun` (CDC §2.4), `R_Break`, `avgJ` / `maxJ`, le respect de `getTolerance(k)` et l'audit BPS de la partition.
