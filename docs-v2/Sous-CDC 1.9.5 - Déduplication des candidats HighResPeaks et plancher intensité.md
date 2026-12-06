# Patch CDC 1.9.5 — Déduplication des candidats `HighResPeaks` et plancher d'intensité

*Version 1.4 — 06/12/2026 (version finale verrouillée)*

**Principe directeur : un pic spectral physique ne peut correspondre qu'à un seul rang harmonique.** Ce patch corrige les faux fits (pente écrasée / B négatif) observés entre les touches 33 et 65 lors du chevauchement des fenêtres de recherche aux rangs élevés.

---

## 1. Problème identifié (Preuve terrain `docs-v2/gaveau v2.ept`)

- **Mécanisme :** Lorsque `B_seed` augmente dans le médium-aigu (`5e-4` → `1.6e-3`), la fenêtre de recherche `min(400, 866 * B_seed * (n² - 1) + 15)` sature à **±400 cents** (±23 %) dès `n ≈ 15–20`.
- **Conséquence :** Les fenêtres des rangs adjacents se recouvrent massivement. Un pic parasite isolé à haute fréquence (ex. `8079.79 Hz` sur la touche 48 ou `8102.09 Hz` sur la touche 46) est enregistré plusieurs fois sous des rangs différents (`n=16, 17, 18` ou `n=18..21`), écrasant la régression de `B_spectral`.
- **Bruit de fond :** Ces faux candidats ont une intensité 100 à plus de 1000 fois inférieure au pic dominant de la touche (ex. `8.25e-6` contre `5.31e-3` pour le doublon à 8079 Hz, ratio `0.00155` ; et `4.07e-6` pour celui à 11156 Hz, ratio `~0.00077`).

---

## 2. Spécification des 3 garde-fous d'extraction (`modules/core/analyzers/fftanalyzer.{h,cpp}`)

### 2.1. Plancher d'intensité relative (Filtrage amont)
- **Règle :** Soit `I_max` l'intensité maximale parmi tous les pics détectés sur la touche. Tout candidat dont l'intensité vérifie :
  `I < minRelativeIntensity * I_max`
  est rejeté avant l'association aux rangs.
- **Valeur par défaut :** `minRelativeIntensity = 0.005` (**0,5 %** de `I_max`).
  - *Validation terrain (Touche 48) :* `I_max = 5.31e-3`, seuil = `2.65e-5`. Les 3 vrais partiels (`5.31e-3`, `4.61e-3`, `2.13e-4`) passent largement, tandis que le doublon parasite à `8079.79 Hz` (`8.25e-6`, ratio `0.00155 < 0.005`) et celui à `11156 Hz` (`4.07e-6`) sont éliminés. Dans les graves, le plus faible partiel légitime observé est à `0.014 * I_max` (marge ×2,8).
- **Hypothèse sur l'unité d'intensité :** Dans le code actuel (`SignalAnalyzer::PerformFFT`), `FFTData::fft` contient des puissances (`c.real()² + c.imag()²`). Le ratio `0.005` correspond donc bien à **−23 dB en puissance**. À vérifier à l'implémentation dans `HighResPeakExtractor` : si le champ `intensity` des candidats est une amplitude (racine de la puissance), ajuster le seuil (0.005 en amplitude ≈ −46 dB en puissance).

### 2.2. Unicité d'affectation « Un pic, un rang » (Déduplication gloutonne)
- **Règle d'affectation exclusive :** Un même pic spectral (identifié par son index de bin FFT d'origine, préservé tout au long de l'association) ne peut être attribué qu'à **un seul rang `n`**. Réciproquement, un rang `n` ne peut être réclamé que par un seul pic (bijection partielle).
- **Algorithme déterministe :**
  1. Trier les pics candidats survivants par **intensité décroissante**, puis par **fréquence croissante** (départage stable des intensités égales).
  2. Maintenir un ensemble des rangs `n` déjà réclamés (`claimedRanks`).
  3. Pour chaque pic, lister tous les rangs `n` dans `[1, N_max]` non encore réclamés (`n ∉ claimedRanks`) dont la fréquence prédite `f_pred(n) = n * f1 * sqrt(1 + B_seed * n²)` se trouve à une distance `|Δc(n)| <= W(n)` (en cents).
  4. Assigner le pic au **seul rang `n*` minimisant l'écart absolu en cents** `|Δc(n)|`. **Départage** : si plusieurs rangs ont le même `|Δc|`, retenir le rang `n` le plus petit. Marquer `n*` comme réclamé. Si tous les rangs candidats sont déjà pris, abandonner ce pic parasite.
- **Post-sécurité à la relecture XML (`app/piano/pianofileioxml.cpp` & estimateur dans `fftanalyzer.cpp`) :**
  - Lors de la relecture de `<highrespeaks>` depuis un fichier `.ept` existant, dédupliquer les candidats partageant la même fréquence à **`±0.05 Hz` près** en ne conservant que l'occurrence dont l'écart `|Δc|` entre la fréquence du pic et la fréquence prédite `f_pred(n)` est minimal.
  - *Justification du ±0.05 Hz :* à 48 kHz avec une FFT de 131072 points, la largeur de bin vaut `48000/131072 ≈ 0.366 Hz`. La tolérance `±0.05 Hz` est **7× plus fine qu'un bin**, donc bien en dessous de la séparation physique entre deux partiels distincts. Elle ne fusionne que des doublons stricts (même pic enregistré deux fois sous des rangs différents), pas deux pics physiques voisins.
  - Tracer un log diagnostic clair : `HighResB dedup key=<k>: <N> doublons retirés`.

### 2.3. Resserrage du plafond de fenêtre de recherche
- **Règle :** Abaisser le plafond de la fenêtre de recherche de `400 cents` à **`200 cents`** :
  `W(n) = min(200.0, 866.0 * B_seed * (n² - 1) + 15.0)`
- **Justification :** ±200 cents (±12,2 %) couvre largement l'incertitude sur `B_seed` tout en divisant par deux le chevauchement entre rangs voisins au-delà de `n = 12`. *(Note : le ré-ensemencement itératif pour les cas extrêmes de `B_seed` sous-estimé à `n=25` reste ouvert pour le lot 7.2).*

---

## 3. Gestion des attentes et fichiers impactés

- **Évolution attendue du taux d'identifiables (A3–A5) :** Avant ce patch, certaines touches du médium-aigu (ex. touche 48) étaient soit faussement rejetées pour B négatif, soit validées à tort sur des doublons parasites. Après le patch, la touche 48 ne conserve que ses 3 vrais partiels (`n=1..3`), ce qui la fait rejeter proprement par le gate (`n_max >= 6`). **Une baisse du nombre d'identifiables dans la zone A3–A5 au prochain scan est donc le signe que le filtre fonctionne honnêtement, et non une régression.**
- **Test de non-régression :** Ajouter une fixture de test unitaire reproduisant les candidats de la touche 48 du fichier `docs-v2/gaveau v2.ept` et vérifiant la suppression des doublons à `8079.79 Hz` et `11156 Hz`.

| Fichier / Composant | Action |
| :--- | :--- |
| **`modules/core/analyzers/fftanalyzer.{h,cpp}`** | Appliquer le plancher `0.005 * I_max`, le plafond `200 cents`, l'affectation exclusive gloutonne (`n*` le plus proche, départage stable) et la post-déduplication `±0.05 Hz` dans l'estimateur `HighResB`. |
| **`app/piano/pianofileioxml.cpp`** | Vérifier la cohérence du chargement `<highrespeaks>` vers `Key::setHighResPeaks(...)` avant appel de l'estimateur. |
| **Impact `.ept` (versioning)** | Aucun changement de schéma XML (`<highrespeaks version="1">` conservé). Incrémenter `extractorVersion="2"` lors des nouveaux scans. |
| **`docs-v2/`** | Archiver `gaveau v2.ept` (et tout autre `.ept` de référence) pour que l'implémenteur et le validateur aient accès aux données de test. |