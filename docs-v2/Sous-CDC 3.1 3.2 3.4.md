# Note technique de conception — Lots 3.1, 3.2 et 3.4 (Entropy Piano Tuner V2)

**Objet :** Spécification mathématique et architecturale du positionnement fractionnaire exact (3.1), de l'évaluation incrémentale d'entropie sur spectres creux (3.2) et de la régularisation de courbure (3.4).
**Statut :** Version 1.7 — **à tester** (corrigée sur code source, validation unitaire requise).
**Références :** Cahier des charges V2.10 (sections 3.1, 3.2, 3.4, 3.5, 3.6, Annexe B), `auditorypreprocessing.cpp`, `entropyminimizerv2.cpp`, `mathtools.cpp`.

---

## 1. Convention de signe et décomposition du déplacement spectral (Lot 3.1)

### 1.1 Grandeurs de base par touche \(k \in \{0, \dots, N-1\}\)
Tous les calculs internes de hauteur s'effectuent en **cents par rapport au tempérament égal A4 = 440 Hz**, en `double`, sans aucun arrondi à l'entier (`C1` corrigé).

*   \(f_{\text{ET440}, k} = 440 \cdot 2^{(k - k_{A4})/12}\)
*   \(\text{rec}_k = \frac{1200}{\ln 2} \ln\left(\frac{f_{\text{rec}, k}}{f_{\text{ET440}, k}}\right)\)
*   Hauteur candidate \(p_k \in \mathbb{R}\) (sur grille de 0,1 cent).
*   Déplacement spectral \(\Delta_k = p_k - \text{rec}_k\).

### 1.2 Vérification stricte du sens de décalage dans l'accumulateur
Dans le code existant, `shift = pitch - recorded_pitch`. Un pic au bin \(m_s\) se retrouve au bin \(m = m_s + \Delta_k\).

### 1.3 Décomposition partie entière / résidu fractionnaire
\[
q_k = \lfloor \Delta_k \rfloor, \qquad \varphi_k = \Delta_k - q_k \in [0 \,;\, 1)
\]

> **Note sur \(\delta_k\) :** \(\Delta_k = p_k - \text{rec}_k\) inclut **déjà** \(\delta_k = \text{round}(\text{rec}_k) - \text{rec}_k\). Ne **pas** utiliser `getRecordedPitchET440AsInt` comme référence, sous peine de compter \(\delta_k\) deux fois.

### 1.4 Bucketing déterministe et immunité au bruit flottant
**Indexation par la grille entière :** \(p_k = 0.1 \cdot g_k\) (\(g_k \in \mathbb{Z}\)). 
\[
r = ((g_k \bmod 10) + 10) \bmod 10
\]
Le résidu \(\varphi_{k, r}\) est précalculé **avec** la normalisation anti-débordement :
\[
\varphi_{k, r} = \text{frac}(0.1 \cdot r - \text{rec}_k), \qquad \text{si } \varphi \ge 1.0 - 1e-12, \text{ alors } \varphi = 0.0
\]
*(Cette normalisation doit être appliquée dès le précalcul de `KeyShiftBank`, pour que la banque et `llround` utilisent exactement le même \(\varphi\).)*

**Calcul immunisé de \(q_k\) :** 
\[
q_k = \text{round}\big(\Delta_k - \varphi_{k, r}\big)
\]
*Justification :* si \(\Delta_k\) vaut théoriquement \(4.0\) (\(\varphi_{k,r} = 0\)) mais que le flottant donne \(3.9999999999999996\), `floor` donnerait \(3\) (erreur de 1 cent entier). `round(4.0)` donne \(4\), immunisé.

> **API secondaire requise (hors grille) :** `computeShiftedMollifiedSparse(..., phi_exact)` pour les hauteurs hors grille (H_rec, courbe initiale brute, retouches manuelles, H_commun final).

---

## 2. Évaluation analytique exacte du mollificateur décalé (Lot 3.1)

### 2.1 Position exacte et distance
L'énergie du bin \(m_s\) est centrée à \(x(m_s) = m_s + q_k + \varphi_k\). La distance au bin cible \(m\) est \(u = (m - q_k) - m_s - \varphi_k\).

### 2.2 Noyau gaussien et largeur locale (gather, aligné sur V1)
V1 (`applyMollifier`) est en **gather** : boucle externe sur le bin cible \(m\), largeur `dm(m)` évaluée au bin cible, noyau `exp(-(m_s - m)^2 / dm(m)^2)`. La V2 doit reproduire exactement ce comportement à \(\varphi = 0\).

On définit le bin cible pré-translation \(m_0 = m - q_k\). C'est **cet indice** qui sert de variable de boucle externe dans `computeShiftedMollifiedSparse`. Il ne dépend pas de \(q_k\), donc le précalcul de 10 spectres est possible.

Largeur évaluée à \(m_0\) (indice cible pré-translation) :
\[
df(m_0) = \text{scale} \cdot \left(\frac{55}{f_{m_0}} + \frac{f_{m_0}}{2000}\right)
\]
\[
\text{dm}(m_0) = \min\Big(\max\big(1,\; \text{round}(\text{ftom}(f_{m_0} + df(m_0)) - m_0)\big),\; \lfloor \text{maxBassWidthCents} \rfloor\Big)
\]
Poids gaussien :
\[
w(m_0, m_s, \varphi_k) = \exp\left( - \frac{\big(m_s - m_0 + \varphi_k\big)^2}{\text{dm}(m_0)^2} \right)
\]

**Support de convolution (corrigé) :** Pour \(\varphi \in [0, 1)\), le pic en \(m_s\) est à \(m_0 - \varphi\) (décalage vers la gauche). Le support de V1 \([m_0 - 3\text{dm}, m_0 + 3\text{dm}]\) perd de l'énergie à gauche. Il faut donc étendre la borne **gauche** :
\[
m_s \in \big[\,\max(1,\; m_0 - 3\,\text{dm}(m_0) - [\varphi > 0 ? 1 : 0]),\; \min(M-1,\; m_0 + 3\,\text{dm}(m_0))\,\big]
\]
*(Le `-1` est conditionnel à `φ > 0` pour retrouver exactement V1 à `φ = 0`.)*

### 2.3 Normalisation globale et troncature
La normalisation locale \(Z(m_0, \varphi_k)\) puis globale (somme \(=1\)) est appliquée sur tout le spectre mollifié creux. Les coupures `mLowerCutoff` / `mUpperCutoff` s'appliquent **lors de l'injection dans l'accumulateur** (indice cible \(j = m_0 + q_k\)). `IncrementalEntropyAccumulator` maintient explicitement \(S = \sum A_j\) pour rester exact si un pic marginal franchit une coupure.

### 2.4 Stratégie d'accélération
10 spectres précalculés par touche, indexés par \(r = g_k \bmod 10\). 
*   Sélection : \(O(1)\).
*   Application : \(O(K_{\text{nnz}})\).

---

## 3. Entropie incrémentale sur spectres creux (Lot 3.2)

### 3.1 Représentation creuse
Deux options acceptables :
*   **AoS** : `struct SparseBin { int bin; double value; };` (16 octets / entrée).
*   **SoA (recommandé)** : `struct SparseSpectrum { std::vector<int> bins; std::vector<double> values; };` (12 octets utiles / entrée, sans padding). Gain de 25 % sur KeyShiftBank (~3,5 → 2,6 Mo).
Seuil de troncature \(\varepsilon_{\text{sparse}} = 10^{-15}\), ordre croissant des bins obligatoire.

### 3.2 Formulation exacte (nats)
`MathTools::computeEntropy` utilise `std::log`, donc \(H\) est en nats.
\[
H(S, T) = \ln S - \frac{T}{S}, \qquad S = \sum A_j, \quad T = \sum_{A_j>0} A_j \ln A_j
\]

### 3.3 Mise à jour différentielle et évaluation en lecture seule
**Pattern recommandé :** Pour une touche \(k\), retirer son spectre de \(A\) une seule fois (`removeKey`), évaluer tous ses candidats en **lecture seule** sur \(A\) (accumuler \(dS\) et \(dT\) dans des variables locales sans écrire dans \(A\)), puis committer l'unique gagnant (`commitKey`). Cela évite la dérive flottante sur les essais rejetés.

### 3.4 Contrôle de dérive numérique
À la fin de **chaque balayage complet**, on **reconstruit \(A\) à neuf** depuis les \(N\) spectres creux actifs (~35 000 additions, ~30 µs) pour remettre toute dérive cumulée à zéro.
*   Logguer l'écart \(\varepsilon\) en `LogD`.
*   `LogW` si \(\varepsilon > 10^{-9}\).
*   `/fp:precise` obligatoire sous MSVC (pas de `/fp:fast`).

---

## 4. Fonction objectif complète et régularisation au Break (Lot 3.4)

### 4.1 Objectif global
\[
J(p) = H(p) + \lambda \, R_{\text{Break}}(p)
\]
avec \(R_{\text{Break}}(p) = \sum_{k=1}^{N-2} w_k (p_{k+1} - 2p_k + p_{k-1})^2\).

### 4.2 Atténuation / suppression au Break
Autour de \(b = \text{breakKeyIndex}\) :
*   \(w_k = 1\) partout.
*   \(w_k = \alpha_{\text{Break}}\) pour \(k \in \{b-1, b\}\) (nombre de termes réglable via `breakAttenuatedTerms`, défaut 2).
*   \(\alpha_{\text{Break}} \in [0, 1]\), **défaut `0.0`**.
*   **Bornes :** \(0 < b < N\), \(k \in [1, N-2]\) (avec \(N \ge 3\)). Si \(b = 0\), le Break est **désactivé**.
*   **Masque `active`** : `std::vector<uint8_t> active` pour exclure les triplets dont une note n'est pas encore intégrée (3.9).
*   **Granularité de \(\lambda\)** : `precision="6"` dans `entropyminimizerv2.xml` (valeurs utiles 1e-5 à 1e-3).

### 4.3 Mise à jour incrémentale
Une touche \(k\) modifiée → 3 termes de \(R_{\text{Break}}\) changent → coût \(O(1)\).

---

## 5. Architecture C++

| Composant | Rôle |
| :--- | :--- |
| `AuditoryPreprocessing::computeShiftedMollifiedSparse` | Prend `mSpectrumCalculate`, `scale`, `maxBassWidthCents` et \(\varphi\). Boucle **gather** sur \(m_0 = 1 \dots M-1\), largeur `dm(m_0)`, support \([\max(1, m_0 - 3\text{dm}(m_0) - [\varphi>0?1:0]), \min(M-1, m_0 + 3\text{dm}(m_0))]\). Retourne un `SparseSpectrum` normalisé. |
| `incrementalentropyaccumulator.h/cpp` | **Nouveaux fichiers.** `KeyShiftBank` + `IncrementalEntropyAccumulator`. |
| `EntropyMinimizer` (V2) | `mPitch` en `double`, `getPitchET440` et `getRecordedPitchET440` en `double`. |

---

## 6. Décisions validées

1. **`KeyShiftBank`** dans `incrementalentropyaccumulator.h/cpp`.
2. **Empreinte mémoire** : KeyShiftBank ~2,6–4,2 Mo (SoA, L3) à scale=1, jusqu'à 30–60 Mo à scale=32. Spectres communs ~7,3 Mo.
3. **Recalibrage** : rebuild de \(A\) à chaque fin de balayage.
4. **H_commun** : chaîne inchangée, mais décalage fractionnaire. Évalué au début et à la fin sur la courbe fractionnaire finale.
5. **Base du log** : `std::log` (nats). `λ` en unités de nats par cents².
6. **Flag MSVC** : `/fp:precise` obligatoire (interdire `/fp:fast`). Retirer `/fp:fast` **et** `-fp:fast` dans `entropyminimizerv2.pro`, et vérifier que `core` n'hérite pas de `/fp:fast`.