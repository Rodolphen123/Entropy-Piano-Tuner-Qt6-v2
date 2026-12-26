# Sous-CDC 3.3 ter — Carte d'entropie locale et recherche best-first (EPT V2)

**Statut** : Version 1.13 — §0 CLOSED. §14 testé. Arbre §7.4 abandonné. M2 = candidat séparé. **Stratégie 40 runs** (24 + 16 M2). M2 confirmé 2ᵉ piano (ept3). Shannon reste. Multi-échelle [8,4,2,1] validé. **λ = 5e-5 écarté** (plage [1e-5, 2e-5]) ; **λ = 1e-5 favori** (R_Break cœur ≈ accordeur 1400). **R_Break accordeur cœur = 1400** (corrigé de 5000). Sélection finale : H et J rapportés, pas locké — à trancher par **écoute**.

**Références** : CDC V2.15 (§2.3, §2.4, §3.3, §3.4, §3.8, §3.9, §3.10, §8), Sous-CDC 3.9 bis (v1.5, candidats initiaux PC-Cum-BPS), Note technique v1.7, `entropyminimizerv2.cpp`.
**Portée** : méthode complémentaire de la CD — carte d'entropie locale (landscape-guided search). Évolution, pas remplacement de CD.

**Plage de production (V2.15, CDC)** : `λ ∈ [1e-5, 2e-5]`, **défaut `1e-5`** (favori — cf. §15.11). **λ = 5e-5 écarté** (sur-lisse). `λ = 0` = diagnostic seulement.

**Changelog** :

- **v1.0** — version initiale.
- **v1.1** — 12 corrections (J vs H, fenêtre, N_min_prom, seuils, edge_k, coût B, graphe d'adjacence, M3 P1, M2 acceptation, tie-break Δk, critère de succès, test §0).
- **v1.2** — §7.1 ordres de sweep (O1–O5).
- **v1.3** — §0 CLOSED (résultats Gaveau 4/5 régimes).
- **v1.4** — §3.1 Cascade harmonique. §7.2 Multi-start O1/O5b. §14 Protocoles de test.
- **v1.5** — Plage prod mise en évidence. `C12` → `VarC-12`. `C1` variante → `VarC1`. Comptes d'essais clarifiés.
- **v1.6** — §14 testé. VarC1/VarC-12 specs. Stratégie 16 runs.
- **v1.7** — M2-PostCD validé (§14). Stratégie 24 runs avec C3pc/C2pc.
- **v1.8** — H et J rapportés (pas locké) + contrainte VarC-12 sur C1/C3, A+ only sur C3pc/C2pc.
- **v1.9** — §7.3 CD par couronnes croissantes (esquisse, mis de côté). Corrections §ε_R, §W (borné tolérance).
- **v1.10** — §7.4 Arbre beam search : ABANDONNÉ. §7.5 A+ et M2 consolidés. Stratégie 36 runs. `'smooth'` noté (retiré v1.11).
- **v1.11** — `'smooth'` retiré. 36 → **40 runs** (M2 = 16, pas 12). M2-PostCD vs M2-PostA+. Table de référence unifiée (§13.0). §4.7 corrigé. §15.6 (test M2-PostA+).
- **v1.12** — **§15.6 RETENU** (M2-PostA+ pas à vide). **§15.7 Tests A/B/C/D** (multi-échelle validé [8,4,2,1], spline abandonné, O7 abandonné, Prim seul abandonné, warm seul gagnant, w_ij valide la cascade). **§15.8 2ᵉ piano ept3** (M2 confirmé, clés gagnantes = Break du piano, A#2 k=25). **§15.9 Shannon vs Rényi** (Shannon reste). **§15.10 Problème C13/tolérance en graves**. **λ = 5e-5 écarté**.
- **v1.13** — **R_Break accordeur corrigé** : cœur (k=13..69) = **~1400** (quasi identique au Gaveau : 1456). Le 5000 brut venait de **2 accidents isolés** (F1–F#1 +996, G6–C7 +1862). **Implication** : λ=1e-5 (R_Break cœur ≈ 1395–1440) reproduit le mieux la régularité réelle ; 2e-5 lisse déjà (~1035) ; 5e-5 sur-lisse (~300). **λ = 1e-5 favori** (défaut). Écoute recommandée pour confirmer entre 1e-5 et 2e-5.

---

## 0. Test préalable — CLOSED (V1.3)

**Résumé** (§13) : levier n°1 = candidat C1/C3 (−0,028 à −0,042 nat vs C13), levier n°2 = carte 3.3 ter (−0,003 à −0,009 nat au-delà, 4/5 régimes). Exception λ = 1e-4 (paysage lisse) → confirme `[1e-5, 2e-5]`.

---

## 1. Définition de la carte

**Carte 1D par touche** : `x_k + δ`, `δ ∈ [−W, +W]`, pas 0.1c (ou 0.5c pour la carte initiale), note **`J(δ)`** (pas `H`).

**Fenêtre effective** : **`W_effectif(k) = min(W, getTolerance(k))`** — **bornée par la tolérance §3.8**.

**W par défaut** : `15.0c` (carte initiale A+/M2), `2.5c` (phase fine CD).

**Coût** : ~61 évals par touche (W=15c, pas 0.5c) ; `61 × N ≈ 5368` évals pour N=88.

**Stockage** : ~43 Ko.

**Évaluation à 0.1c** : `mKeyShiftBank.spectrumForPitch(key, pitch, rec, shift)` — déjà utilisé par `optimizePass`. Coût marginal de la carte : nul.

**Par touche** :
- `p_min(k)` : position du minimum dans la fenêtre
- `Δ_k = J(courant) − min(J_map)`
- `R_k = max−min`
- `N_min_prom(k)` : nombre de minima avec **prominence** (§2.1)
- `κ_k = J''(p_min)` : courbure au minimum
- `edge_k ∈ {intérieur_W, hors_W_dans_tol, sur_tol}`

---

## 2. Classification (diagnostic)

### 2.1 Minimum avec prominence

`prominence(x) = min(max(J sur [x_prev_peak, x]), max(J sur [x, x_next_peak])) − J(x)`, seuil `α · R_k` (`α = 0.1`).

### 2.2 Seuils — corrigés v1.9

**Seuils retenus** :
- `R_k > 0.005 nat` (absolu, calibré Gaveau)
- `κ_k > 0.001 nat / W²` (courbure relative)
- `prominence > 1e-6` (absolu minimal)

### 2.3 Classification

| Classe | Critère | Action |
| :--- | :--- | :--- |
| **Lisse** | `R_k > seuil`, `N_min_prom = 1`, `edge = int` | Aller à `p_min` |
| **Accidenté** | `R_k > seuil`, `N_min_prom > 1` | Multi-start (M2) |
| **Plat** | `R_k < seuil` | R_Break-guided (§3.4) |
| **Penté (int)** | `p_min` bord de W, dans tol | Élargir W (M5) |
| **Penté (tol)** | `p_min` sur borne tol | Ne rien faire |
| **Inactif** | pas de min local | Laisser tranquille |

---

## 3. Best-first adaptatif — « 12 notes »

- `Δ_k = J(courant) − min(J_map[k])`, tri desc, tie-break **indice plus bas** (tol 1e-12)
- `cyc=0` : `k = N` ; `cyc>0` : `k = 12` (top-12)
- Coût B : ~2196 évals

---

## 3.1 Cascade harmonique (V1.4)

**Idée** : après un move de `k` qui améliore `J`, propager aux voisins harmoniques — ordre octave (±12), quinte (±7), douzième (±19), tierce majeure (±4).

**Propriétés** : une seule couche, ordre fixe, déterministe.

### Verdict §14.2 / §14.3 + §15.7

- **CD pure** : gagne 6/8, **4/4 à λ=1e-5**, instable à 2e-5
- **A+** : < dispersion → abandon
- **Décision** : **OFF par défaut**, optionnel sur CD pure λ=1e-5 (`cascadeOffsets = [12, 7, 19, 4]`)

### Validation empirique (v1.12)

Le top-15 des paires `w_ij` (couplage d'ordre 2 de T) **redécouvre spontanément** les offsets : **±12 (12×), ±19 (2×), ±7 (1×)**.

> **Les offsets [12, 7, 19, 4] de la cascade ne sont plus un choix d'auteur — ce sont des mesures.**

---

## 4. M2 — Multi-start rugueux (candidat séparé)

### 4.1 Principe

**M2 = candidat** (pas finition). À partir d'une **courbe convergée** (sortie CD **ou** A+), appliquer une carte 1D, extraire les **minima secondaires prometteurs**, déplacer **1 touche** vers l'un d'eux, relancer un **CD complet**, garder si J baisse.

### 4.2 Deux variantes — **M2-PostCD** vs **M2-PostA+**

| Variante | Part de | Statut |
| :--- | :--- | :--- |
| **M2-PostCD** | Courbe convergée CD | ✅ **Validé** Gaveau + 2ᵉ piano (4/6 gains sur ept3) |
| **M2-PostA+** | Courbe convergée A+ | ✅ **Validé** §15.6 (3/4 gains Gaveau) + 2ᵉ piano (à vide à bas λ, très efficace à 5e-5) |

### 4.3 Traitement comme candidat

**M2 est un candidat séparé** :
- `C1_M2`, `C3_M2`, `C3pc_M2`, `C2pc_M2` (chacun = courbe convergée → M2)

**Génération** : `generateM2Candidate(courbe_convergee)`.

### 4.4 Algorithme

```
Entrée : courbe convergée p (sortie CD ou A+), λ fixe, sweepOrder

# 1. Carte 1D (une seule)
carte = computeMap(p, toutes touches, W_effectif = min(15c, getTolerance(k)), pas=0,5c)

# 2. Extraction des minima secondaires prometteurs
minima_secondaires = []
Pour chaque touche k ≠ A4 :
    minima_k = extract_prominent_minima(carte[k])
    # Critères :
    #   - prominence ≥ 0,1 · R_k
    #   - prominence > 1e-6
    #   - |δ| ≥ 0,5c (hors minimum global)
    Pour chaque min_sec de minima_k :
        ΔJ_1D = J(min_sec) − J(courant)
        minima_secondaires.append((k, min_sec, ΔJ_1D))

# 3. Tri par ΔJ_1D croissant (tie-break : k croissant, puis |δ| croissant)

# 4. Tester au plus K = 3 candidats
best_J = J(p)
best_p = p
for i = 0..min(K, len(minima_secondaires))−1:
    (k, min_sec, _) = minima_secondaires[i]
    p_trial = copie(p)
    p_trial[k] = min_sec.p_min
    p_trial = CD_complet(p_trial, sweepOrder)
    J_trial = J(p_trial)
    if J_trial < best_J - acceptTol:
        best_J = J_trial
        best_p = p_trial

Sortie : courbe best_p, H, R_Break, J
```

### 4.5 Paramètres

| Paramètre | Valeur | Rôle |
| :--- | :---: | :--- |
| `W` | `min(15c, getTolerance(k))` | Fenêtre de la carte |
| `pas` | `0.5` | Pas de la carte |
| `prominence_seuil` | `0.1 · R_k` | Seuil de prominence |
| `prominence_min` | `1e-6` | Seuil minimal absolu |
| `delta_min` | `0.5c` | Déplacement minimal hors minimum global |
| `K` | `3` | Nombre max de candidats testés |
| `acceptTol` | `1e-10` | Gain minimal pour accepter |

### 4.6 Coût

- **65k–90k évals par candidat M2** (carte + K CD complets)
- **Coût total M2** : ~80k × 16 sorties = ~1.3M évals

### 4.7 Validité et interaction

- **M2-PostCD** : validé Gaveau (§14) + 2ᵉ piano ept3 (4/6 gains)
- **M2-PostA+** : validé Gaveau (§15.6, 3/4 gains) + 2ᵉ piano (à vide à 1e-5/2e-5, très efficace à 5e-5 : −0,00292 et −0,00342 nat)
- **M2-Init** (courbe non convergée) : **abandonné** (77% d'échec)
- **Interaction** : M2 = candidat séparé. **H et J rapportés** (pas de critère locké — cf. §16).

### 4.8 Découverte 2ᵉ piano (v1.12)

**Les clés gagnantes M2 changent selon le piano** :
- **Gaveau** : E2 (k=19), G#2 (k=23) — touches ambiguës du diagnostic
- **ept3** : **A#2 (k=25)** — qui est **exactement le Break** d'ept3 (vs 29 sur Gaveau)

> **M2 cible le puits secondaire propre au Break du piano**, pas une touche universelle.

**C'est la validation structurelle de M2** — il attrape la « transition de Break » spécifique à chaque piano.

---

## 5. Flat-key R_Break

Touches **Plat** → `R_Break` comme tiebreaker (§3.4 CDC V2.15, λ ∈ [1e-5, 2e-5]). Pas de duplication.

---

## 6. Rebuild partiel — graphe d'adjacence exact

**Interactions** : `support_bins(i) ∩ support_bins(j) ≠ ∅` (supports élargis de W + largeur du mollificateur). Sparse (~100 Ko). Ensemble affecté : ~10-30 touches.

**Coût rebuild partiel** : ~600-1800 évals.

---

## 7. Variantes hybrides

### Variante D — Move note à note + CD + rebuild partiel
Simple, coût ≈ CD. Fallback.

### Variante A+ — Carte best-first séquentielle + finition CD complète (P1 validée)

**Algorithme** :

```
Entrée : courbe initiale p (C1/C3/C3pc/C2pc), λ fixe, sweepOrder ∈ {O1, O5b}

for cyc = 0..maxCycles−1:
    # 1. Cartographie complète (toutes touches ≠ A4)
    Pour chaque touche k ≠ A4 :
        carte[k] = computeMap(p, k, W_effectif = min(15c, getTolerance(k)), pas=0,5c)
        Δ_k = J(p) − min(J_map[k])
        p_min(k) = position du minimum

    # 2. Tri par Δ_k décroissant (tie-break indice k croissant)
    ordre = touches triées par Δ_k desc

    # 3. Lot à traiter
    if cyc == 0:
        lot = toutes les touches (N−1)
    else:
        lot = ordre[:topK]    # topK = 12

    # 4. Descente séquentielle sur le lot (réévaluation obligatoire)
    for k in lot:
        réévaluer k sur l'état courant
        déplacer k vers son nouveau min si gain > minMoveGain

    # 5. Sweep CD fin (1 passe)
    CD_1passe(p, sweepOrder, W=2,5c, pas=0,1c)

    # 6. Arrêt
    if J(p) ≥ J_avant − cycleStopTol:
        break

# Finition CD complète
CD_complet(p, sweepOrder, W=2,5c, pas=0,1c, maxFinishSweeps=30)
```

**Paramètres Gaveau** : `mapWindowCents=15.0`, `mapStepCents=0.5`, `topK=12`, `maxCycles=10`, `minMoveGain=1e-8`, `cycleStopTol=1e-7`, `fineWindowCents=2.5`, `fineStepCents=0.1`, `maxFinishSweeps=30`, `acceptTol=1e-10`.

**Validée §0** : bat le meilleur CD(C0..C3) sur 4/5 régimes, jusqu'à −0,0090 nat à λ=1e-5.

**Réconciliée v1.11** : le vrai A+ §7 reproduit §13.0 et §14.1 **à 0,00008 près**.

### Variante VarC1 — Move 1 seule note (P1)

**Étape 2** : déplacer **uniquement la meilleure note** (`map[0]`, si gain > 1e-8).

**Positionnement** : variante la plus conservatrice (1 seul move par cycle).

### Variante VarC-12 — Bloc 12 + annulation + repli (P1)

**Étape 2** :
- **Top-12 d'un bloc** (sans réévaluation intermédiaire)
- **Annulation** si `J` augmente après le bloc
- **Repli** sur `map[0]` seul si l'annulation est déclenchée
- Si même le repli n'améliore pas, ne rien déplacer

**Coût** : ~2196 évals par cycle, + annulation possible.

### Variante B — Compromis 12 notes (strict)
Seulement si couplages démontrés. **Non testée en §14.**

### Variante C — Carte complète à chaque cycle
Baseline (~10000 évals/cycle). **Non testée en §14.**

### Ordre de priorité (v1.13)

1. **A+** — P1 (validée §0 + §14 + réconciliée v1.11)
2. **VarC1** — P1 (spec v1.6), à tester §14 complémentaire
3. **VarC-12** — P1 (spec v1.6), à tester §14 complémentaire
4. **D** — fallback
5. **B** — si couplages démontrés (non testé)
6. **C** — baseline (non testé)

---

## 7.1 Ordres de sweep (O1–O8)

| Ordre | Définition | Statut |
| :--- | :--- | :--- |
| **O1** | A4 oscillation : `A4−1, A4+1, A4−2, A4+2, …` + retour | **Défaut actuel** |
| **O2** | Reverse de O1 | 2ᵉ sweep alterné |
| **O3** | Cascade harmonique (§3.1) | **OFF par défaut** |
| **O4** | Par confiance `C_k` desc | À spécifier |
| **O5a** | A4 → aigus → graves + retour | Alternative |
| **O5b** | Break → aigus → graves + retour | **Multi-start avec O1** |
| **O5-naïf** | `0 → N−1` | Banc d'essai seulement |
| **O6** | **Prim + warm start** (couplage `w_ij` d'ordre 2 de T) | **Complément modeste** (ne remplace pas A+) |
| **O7** | **κ_k lissé ±3 pts dans profil J(δ)** | **Abandonné seul** ; **à réévaluer avec multi-échelle** |
| **O8** | Permutations pseudo-aléatoires à graine fixe | **Priorité basse** |

### Détail O5b
`break = mNumberOfBassKeys` (première corde nue, inclus dans le treble).
```
Sweep 1 : break, break+1, …, N−1,   break−1, break−2, …, 0
Sweep 2 : break−1, break−2, …, 0,   break, break+1, …, N−1
```

### Détail O6 (Prim + warm)
- **Prim** : arbre couvrant maximal sur `w_ij = Σ_bins [φ(a_i + a_j) − φ(a_i) − φ(a_j)]`, `φ(x) = x·ln x`. Racine = A4. **Recalculé à chaque sweep** (les positions bougent).
- **Warm start** : démarrer chaque optimisation de coordonnée à `argmin J(δ)` (le minimum de la carte, pas l'argmax).
- **`w_ij ≥ 0`** (φ(x) = x·ln x ≥ 0 pour x > 0) → Prim max bien défini.
- **Bonus théorique** : le mollificateur préserve la masse → S invariant → `H = ln S − T/S` avec `ln S` constant → objectif effectif = **max T**, et `w_ij` est le terme d'interaction pertinent de T.

### Détail O7 (κ_k lissé)
- `κ_k` = seconde différence au minimum de la carte 1D
- **Lissage ±3 points dans le profil `J(δ)` de la touche** (pas entre touches voisines)
- Tri par `κ_k` décroissant (minima nets d'abord)

### Verdicts §14.1 + §15.7
- **O1 vs O5b** : O1 gagne CD (3/4), O5b gagne A+ (3/4) → **multi-start O1/O5b confirmé**
- **O6 (Prim + warm)** : complément modeste (ne remplace pas A+). **Warm seul** = gagnant à 2e-5. **Prim seul** = nocif (6,80385 > baseline O1). → **O6 = optionnel**
- **O7 (κ_k)** : abandonné seul (instable)
- **O8** : priorité basse

---

## 7.2 Multi-start — **40 runs** (v1.13)

### 7.2.1 Stratégie

```
Multi-start 40 runs :
  # Bloc 1 : 24 runs (C1/C3/C3pc/C2pc × variantes)
  Candidat ∈ {C1 BPS, C3 BPS, C3pc, C2pc}
  Variante (contrainte par candidat) :
    - C1 BPS, C3 BPS : A+ ou VarC-12
    - C3pc, C2pc : A+ only (VarC-12 non testée)
  λ ∈ {1e-5, 2e-5}      # λ = 5e-5 écarté (v1.12)
  Ordre ∈ {O1, O5b}
  Cascade = OFF

  # Bloc 2 : 16 runs M2 (4 candidats × 2λ × 2 ordres)
  Candidat_M2 ∈ {C1_M2, C3_M2, C3pc_M2, C2pc_M2}
  Base M2 : sortie **CD** ou **A+** (les deux validés v1.12)
  λ ∈ {1e-5, 2e-5}
  Ordre ∈ {O1, O5b}
  Cascade = OFF
```

### 7.2.2 Compte exact

- C1 BPS : 2 variantes × 2 λ × 2 ordres = **8 runs**
- C3 BPS : 2 variantes × 2 λ × 2 ordres = **8 runs**
- C3pc : 1 variante (A+ only) × 2 λ × 2 ordres = **4 runs**
- C2pc : 1 variante (A+ only) × 2 λ × 2 ordres = **4 runs**
- **Sous-total bloc 1 = 24 runs**
- M2 : 4 candidats × 2 λ × 2 ordres = **16 runs**
- **Total = 40 runs**

### 7.2.3 Comptes d'essais — historique
- v1.6 : 16 runs
- v1.7/v1.8 : 24 runs
- v1.10 : 36 runs (erreur arithmétique)
- **v1.11/v1.12/v1.13 : 40 runs**

### 7.2.4 Early stopping
**NON** — multi-start pour robustesse cross-pianos.

### 7.2.5 Ordre des combos (déterministe)
`(C1→C3→C3pc→C2pc) × (A+→VarC-12) × (1e-5→2e-5) × (O1→O5b)`, puis M2 sur les sorties.

### 7.2.6 Tie-break
`H_final` égal (tol 1e-10) → `R_Break` plus bas, puis ordre du tuple.

### 7.2.7 Journalisation
`(candidat, variante, λ, ordre, cascade, H_final, R_Break, J_final, RMS)`. **H et J rapportés** (pas locké — §16).

### 7.2.8 Coût
40 runs × ~2× CD = ~80× CD unitaire = ~12M évals (vs 45 min = ~50M). **Négligeable §4.**

### 7.2.9 Meilleurs absolus attendus
- **λ = 1e-5** : `6,77612` (C3pc + A+ + O1) ou C3 + M2
- **λ = 2e-5** : `6,79713` (C3 + M2) ou `6,79781` (C2pc + A+ + O5b)

---

## 7.3 CD par couronnes croissantes (esquisse, mis de côté)

**Statut** : esquisse, mis de côté (v1.9). À reprendre plus tard si besoin.

**Idée** : au lieu de parcourir tout le clavier à chaque sweep, optimiser par **couronnes croissantes autour d'un centre** (A4, A3 ou Break).

**Centres candidats** : A4 (défaut), A3, Break. Troncature si déborde. A4 reste ancre fixe.

**À tester plus tard** — pas prioritaire.

---

## 7.4 Arbre de solutions par beam search — **ABANDONNÉ (v1.10)**

### 7.4.1 Statut
**ABANDONNÉ** après test complet V1/V2 sur Gaveau (§15.4). Raison : gain net ≤ 0,0033 nat (dans la dispersion 0,0071), coût ×5 à ×18, V1 ne bat jamais A+ sur C13ts.

### 7.4.2 Principe (pour mémoire)
Arbre de solutions (beam search) où chaque branche est une trajectoire alternative. La carte détecte l'ambiguïté (`N_min_prom > 1` ET `Δ_k(second) − Δ_k(best) < seuil`), l'arbre explore les alternatives.

### 7.4.3 Détail des tests
**Comptage préalable** : 4-7 touches ambiguës sur 84, **toutes dans les graves** (k ≤ 23). `max(N_min_prom) = 2` → B=2 suffit.

**Tests V1/V2** :
- **V1** : beam B=8, élitisme strict (root protégée), convergence finale
- **V2** : best-first avec archive, budget 5× CD
- **C13cpp** : V1 sur C3 A+ = 6,77767 (−0,01533 vs A+ base) mais **A+ base = 6,79300 était un mauvais bassin isolé** — multi-start évite déjà ça
- **C13ts** : V1 ne bat jamais A+ (0,00000 sur 8 runs), coût ×4,6–10,7

**Verdict** : gain net ≤ 0,0033 nat, coût ×5-18, **pas retenu**.

**Leçons apprises** :
- Élitisme strict nécessaire (V1) — sans, régression systématique (+0,00005 à +0,00321 sur C13ts)
- Déduplication nécessaire (67–104 branches pour 2 bassins uniques sans dédup)
- Restreindre aux graves suffit (15/16 runs : aucune bifurcation hors graves)
- Le « spectaculaire » −0,01533 sur C3 A+ = illusion (mauvais bassin isolé)

### 7.4.4 Piste résiduelle (non prioritaire)
Si un jour on veut retenter : arbre restreint aux graves + dédup + budget serré, mais gain attendu dans la dispersion. **Pas prioritaire.**

---
## 7.6 C5-LS — Moindres carrés pondérés sous contraintes sur coïncidences de partiels (v1.16)

### 7.6.1 Statut

**Candidat ajouté au multi-start** (P1). **Bassin distinct** validé sur les deux pianos. **#1 sur Gaveau, #4 sur ept3** (honnête — pas universel). **Ne remplace pas** les candidats existants mais **complète** le multi-start.

**Nom** : **C5-LS** (LS = Least Squares). Évite la collision avec C4/C4a/C4b (Quintes/Quartes + contrôles 3ce/6te).

**Note v1.16** : le gain « −0,03910 nat » de v1.14 comparait deux versions de C5-LS (v1.13 → v1.14). La **vraie** comparaison à λ et V2 identiques est dans §7.6.7 (tableau comparatif).

### 7.6.2 Principe

Construire une courbe candidate **avant V2** par **moindres carrés pondérés** sur les **coïncidences de partiels** :

- **Objectif** : minimiser les écarts à la cible tempérée (en cents), corrigés de l'inharmonicité, pour les octaves 2:1 / 4:2 / 6:3 / 8:4 / 10:5, quintes 3:2 et quartes 4:3
- **Espace** : **cents** (linéaire) — pas Hz ni BPS
- **Contraintes** : `p[k] ∈ [c13[k] − tol_k, c13[k] + tol_k]` ; A4 est fixé au diapason demandé, dans le référentiel décrit au §7.6.3.
- **Résolution** : Gauss-Seidel projeté déterministe (~120 lignes C++)

### 7.6.3 Formulation mathématique

Pour chaque touche `k` de déviation `p_k` en cents (référentiel ET440) et d'inharmonicité effective `B_k` (politique `keep`) :

```
delta_n(B_k) = (600 / ln(2)) · ln( (1 + n² B_k) / (1 + B_k) )
```

⚠️ **`600 / ln(2)`** — logarithme népérien, pas `log2`.

**Écart signé (en cents)** entre le partiel `n_lo` de la touche `k_lo` et le partiel `n_hi` de la touche `k_hi` — **affine en `p`** :

```
écart_cents = (p_hi − p_lo) + (delta_{n_hi}(B_hi) − delta_{n_lo}(B_lo)) + ε_ET
```

où :

```
ε_ET = 100 · (k_hi − k_lo) − 1200 · log2(n_lo / n_hi)
```

**Valeurs de ε_ET** :

| Intervalle | k_hi − k_lo | n_lo | n_hi | ε_ET (cents) |
| :--- | :---: | :---: | :---: | ---: |
| **Octaves** 2:1, 4:2, 6:3, 8:4, 10:5 | 12 | 2/4/6/8/10 | 1/2/3/4/5 | **0** |
| **Quintes** 3:2 | 7 | 3 | 2 | **−1,9550** |
| **Quartes** 4:3 | 5 | 4 | 3 | **+1,9550** |

**Convention retenue pour cette version** : la cible de `écart_cents` est `ε_ET` (intervalle tempéré corrigé de l'inharmonicité, convention du prototype). Pour les quintes et quartes, `écart_cents` n'est donc pas forcé à zéro. Une cible de coïncidence pure pourra être étudiée dans une version ultérieure. La simplification donne :

```
p_hi − p_lo = delta_{n_lo}(B_lo) − delta_{n_hi}(B_hi)
```

**Erreur par observation** :

```
err_i = (p_hi − p_lo) − (delta_{n_lo}(B_lo) − delta_{n_hi}(B_hi))
```

⚠️ Les **−0,70 / +0,70 de C2** sont en **BPS**, pas en cents. Pour C5-LS, `err_i = écart_cents − ε_ET`.

**Ancrage et indices** : utiliser `mKeyNumberOfA4` pour l'indice de A4 et `N = mNumberOfKeys`. En cents ET440, fixer `p[mKeyNumberOfA4] = 1200 · log2(diapason / 440)`, avec le diapason demandé par le piano (`getConcertPitch()`). En coordonnées `q = p − c13`, fixer `q[A4] = 0` si C13 est référencée au même diapason. Vérifier cette cohérence et la compatibilité des bornes avant la résolution. Conserver l'ancrage exact lors de l'arrondi des autres notes. Ne pas coder l'indice 48 en dur.

Ne créer une paire que si ses deux touches sont dans `[0, N−1]`, notamment `k+12 < N` pour les octaves. La zone extrême grave correspond à A0–G#1, soit `−48 ≤ k − mKeyNumberOfA4 ≤ −37`, intersectée avec les touches présentes. Le Break effectif suit le moteur, avec priorité à `breakKeyIndex` si sa valeur est positive, sinon au nombre de touches de basses.

**Évitement du double comptage** : budget unique par paire d'octave `(k, k+12)`, réparti entre 2:1, 4:2, 6:3 (+ 8:4, 10:5 dans l'extrême grave).

### 7.6.4 Pondération auto-adaptative dBA (spécification complète, v1.16)

**Principe** : les poids `w_i` des observations sont **déduits de l'énergie dBA mesurée**. Pas de poids fixes.

**Points validés** :
- **Σ `w_i_eff` NON normalisé à 1** (`μ_smooth = 0,015`, `μ_anchor = 1e-4` absorbent l'échelle)
- **`B_eff` extrapolé valide (`> 1e-6`) accepté** avec `fiab = 1`

#### A. Extraction de l'énergie dBA (corrigée v1.16)

**⚠️ POINT CRITIQUE — Normalisation obligatoire** : `convertToSPLA()` **ne renormalise PAS** dans le code C++. Le spectre brut ne doit **PAS** être utilisé pour les poids dBA (masses inégales entre touches).

**Source du spectre pour C5-LS** : utiliser une **copie normalisée** — soit :
- **La copie normalisée après SPLA** (`mCommunSpectraCalculate` **avant mollification** — `normalize → convertToSPLA → normalize`)
- **Soit** `AP.normalizeSpectrum(s)` sur une copie locale après `convertToSPLA()`

**Sans modifier le comportement de H_moteur** — la renormalisation reste **locale à C5-LS**.

**Formule d'extraction** :

```
E_n(k) = Σ_{bin ∈ [m − 20, m + 20]} SPLA_k_normalisé[bin]
```

où :
- `SPLA_k_normalisé` = spectre **normalisé après SPLA** (Σ = 1) — cf. ci-dessus
- `m = round(Key::FrequencyToRealIndex(f_n(k)))` — la grille EPT vaut **1 bin = 1 cent**, donc **`±20 bins = ±20 cents`**
- Fenêtre **`[m − 20, m + 20]` clampée à `[0, 10799]`** (grille : 10 800 bins)
- `f_n(k)` = fréquence du partiel `n` à la **position C13 initiale** (`p_k = c13[k]`) — poids **figés à C13**

**Pas de seuil de fréquence bas** : la grille EPT commence à **20,60 Hz** (bin 0) et finit à **10 542 Hz** (bin 10799). **Borner aux indices valides** suffit.

**Cas limites** :
- `m` hors `[0, 10799]` → `E_n(k) = 0` (hors grille)
- `E_n(k) < 1e-7` (seuil I0) → `E_n(k) = 0` (partiel **absent**)

#### B. Énergie de la paire

```
E_i = min( E_{n_lo}(k_lo), E_{n_hi}(k_hi) )
```

Règle du **maillon faible**.

#### C. Normalisation par budget d'octave (v1.16 — fallback SUPPRIMÉ)

Pour la paire d'octave `(k, k+12)` :

```
Observations :
  - 2:1, 4:2, 6:3      (partout)
  - 8:4, 10:5           (k dans la zone extrême grave définie au §7.6.3)

Total_oct = E_21 + E_42 + E_63 + (E_84 + E_105 si k appartient à la zone extrême grave)

si Total_oct > 0 :
    w_share_i = E_i / Total_oct    pour chaque observation i
sinon (Total_oct == 0) :
    ⚠️ RETIRER les observations (w_i_eff = 0)
    → la régularisation (μ_smooth + μ_anchor) maintient la continuité
    → pas de fallback uniforme
```

**⚠️ Changement v1.16** : **fallback uniforme SUPPRIMÉ**. Si `Total_oct == 0`, les observations sont **retirées** (w_eff = 0). La régularisation assure la continuité — pas de poids artificiels.

**Budget total = 1,0 par paire d'octave** (quand `Total_oct > 0`).

**Pour quintes/quartes** : pas de budget partagé, `w_share = 1` (poids vient du `coeff_famille`).

#### D. Pondération par fiabilité

| Cas | `fiab(k)` |
| :--- | :---: |
| Touche **non enregistrée** | **0** |
| **B invalide** (`B_k = 0` ou `< 1e-6`) | **0** |
| **`quality == 0`** | **0.35** (plancher doux) |
| **Atténuation HF** | `max(0, 1 − (f_partiel − 6500) / (11000 − 6500))` |
| Sinon | **1.0** |

**⚠️ Fréquence d'atténuation : sur `f_partiel`** (fréquence du partiel `n`), **PAS sur `f_k`** (fondamentale ne dépasse jamais 4 186 Hz à C8).

**Appliquée par paire** sur `max(f_partiel_lo, f_partiel_hi)` :

```
fiab_pair = base_fiab(k_lo) × base_fiab(k_hi) × hf_attenuation(max(f_{n_lo}, f_{n_hi}))
```

#### E. Poids effectif

```
w_i_eff = w_share_i × fiab_pair_i
```

Quintes/quartes :
```
w_i_eff = coeff_famille × fiab_pair_i
```

Si l’un des deux partiels est absent (`E_n = 0`), alors `w_i_eff = 0`, indépendamment de `fiab_pair`.
`coeff_famille` = **`0.35`** (quinte 3:2) ou **`0.28`** (quarte 4:3).

#### F. Traitement des partiels absents

- Un partiel absent (`E_n = 0`) → `E_i = 0` → `w_share_i = 0`
- **Tous les `E_i = 0`** dans une octave → **observations retirées** (w_eff = 0) — pas de fallback
- Observation retirée du système si `w_i_eff = 0`

**Note v1.16** : **0 fallback déclenché** sur les deux pianos (les énergies dBA sont suffisantes). La suppression du fallback est **préventive** — pas un changement de comportement.

#### G. Normalisation globale

```
min_p  (1/2) · Σ_i w_i_eff · (err_i(p))²
       + (μ_smooth / 2) · R_Break(p)
       + (μ_anchor / 2) · Σ_k (p_k − c13_k)²
```

**Σw NON normalisé à 1** — `μ_smooth = 0,015`, `μ_anchor = 1e-4` absorbent l'échelle.

#### H. Récapitulatif des décisions (v1.16)

| Étape | Décision |
| :--- | :--- |
| **Source du spectre** | **Normalisé après SPLA** (`mCommunSpectraCalculate` avant mollification, ou copie locale avec la même chaîne) |
| **Extraction dBA** | Somme sur **±20 bins** (= ±20 cents, grille 1 bin/cent), `[m−20, m+20]` clampé `[0, 10799]` |
| **Position d'extraction** | C13 initial — poids figés |
| **Seuil de fréquence** | **Aucun** — borner aux indices valides (grille 20,60 Hz à 10 542 Hz) |
| **Énergie de paire** | `min(E_lo, E_hi)` |
| **Normalisation octave** | Budget total = 1.0, proportionnel aux énergies |
| **Extrême grave** | 8:4 / 10:5 inclus dans `Total_oct` sur A0–G#1 présents (§7.6.3) |
| **Fallback** | **SUPPRIMÉ** — observations retirées si `Total_oct = 0` |
| **Fiabilité** | 0 / **0.35 (`quality == 0`)** / HF atténué sur `f_partiel` |
| **Poids effectif** | `w_share × fiab_pair` |
| **Normalisation globale** | Σw NON normalisé à 1 |
| **B_eff extrapolé** | Accepté > 1e-6 avec `fiab = 1` |

### 7.6.5 Extrême grave — 8:4 / 10:5

**Limite résiduelle** (6:3 pur v1.13) : A0 reste plat (−24,4c ept3 vs −39,2c accordeur ; −23,2c Gaveau vs −36,0c).

**Fix v1.14** : **8:4 / 10:5** dans l'extrême grave (A0–G#1, indices relatifs à A4 au §7.6.3), avec pondération auto-adaptative.

**⚠️ Vigilance R_Break en init** : les 8:4 / 10:5 **amplifient les écarts de B_k** (R_Break = 1556 ept3, 2218 Gaveau en init). **Mais V2 lisse** (862 / 1363 après V2).

**Conséquence** : **C5-LS doit toujours être suivi de V2** — pas de C5-LS seul.

### 7.6.6 Résolution globale sous contraintes

```
min_p  (1/2) · Σ_i w_i_eff · (err_i(p))²
       + (μ_smooth / 2) · R_Break(p)
       + (μ_anchor / 2) · Σ_k (p_k − c13_k)²

sous  c13[k] − tol_k ≤ p[k] ≤ c13[k] + tol_k
et    p[A4] = 1200 · log2(diapason / 440) en référentiel ET440
```

**Régularisation obligatoire** (convexité). `μ_smooth = 0,015`, `μ_anchor = 1e-4`.

**QP strictement convexe**, Gauss-Seidel projeté (max_delta < 1e-10), arrondi déterministe à 0,1c.

**Coût** : ~30-120 ms (prototype), < 0,5 ms en C++.

### 7.6.7 Résultats sur les deux pianos (v1.16 — tableau comparatif complet)

**⚠️ Point v1.16** : le « −0,03910 nat » de v1.14 comparait **C5-LS v1.13 vs C5-LS v1.14** (deux versions du même candidat). La **vraie** comparaison à λ et V2 identiques :

#### Gaveau (Queue 1927, REF EPT V2) — λ = 1e-5

| Rang | Candidat | J | H_commun | RMS vs REF | Butées |
| :---: | :--- | ---: | ---: | ---: | ---: |
| **#1** | **C5-LS** | **6,77975** | **—** | 4,01 c | 2 |
| #2 | C1 | 6,78354 | — | — | — |
| #3 | C3 | 6,79181 | — | — | — |
| #4 | C2 | 6,79497 | — | — | — |
| #5 | C13 | 6,82257 | — | — | — |

**Gain C5-LS vs #2** : **−0,00379 nat** (H_commun −0,01773)

#### Gaveau — λ = 2e-5

| Rang | Candidat | J | H_commun | RMS vs REF | Butées |
| :---: | :--- | ---: | ---: | ---: | ---: |
| **#1** | **C5-LS** | **6,79631** | **6,63360** | **4,05 c** | **0** |
| #2 | C3 | 6,79889 | — | — | — |
| #3 | C1 | 6,80268 | — | — | — |
| #4 | C2 | 6,80538 | — | — | — |
| #5 | C13 | 6,82960 | — | — | — |

**Gain C5-LS vs #2** : **−0,00258 nat** (H_commun −0,01110)

#### ept3 (Droit 1924, REF accordeur humain) — λ = 1e-5

| Rang | Candidat | J | RMS vs REF | Butées |
| :---: | :--- | ---: | ---: | ---: |
| #1 | C2 | 6,85929 | — | — |
| #2 | C3 | 6,86423 | — | — |
| #3 | C1 | 6,86521 | — | — |
| **#4** | **C5-LS** | **6,87686** | 7,12 c | 1 |
| #5 | C13 | 6,91088 | — | — |

**C5-LS #4** — **C2 gagne de +0,01757 nat** sur C5-LS.

#### ept3 — λ = 2e-5

| Rang | Candidat | J | RMS vs REF | Butées |
| :---: | :--- | ---: | ---: | ---: |
| #1 | C2 | 6,86979 | — | — |
| #2 | C3 | 6,87376 | — | — |
| #3 | C1 | 6,87384 | — | — |
| **#4** | **C5-LS** | **6,87491** | 7,00 c | 1 |
| #5 | C13 | 6,93338 | — | — |

**C5-LS #4** — **C2 gagne de +0,00512 nat**.

#### Écarts de bassin (C5-LS vs C1/C2/C3)

| Piano | RMS | Max |
| :--- | ---: | ---: |
| **Gaveau** | 2,2–3,0 c | 13,7–15,7 c |
| **ept3** | 2,9–4,6 c | 4,0–14,1 c |

**Verdict** : **C5-LS #1 sur Gaveau, #4 sur ept3**. Bassin distinct. **Pas universel** — bon candidat multi-start, pas candidat principal.

### 7.6.8 Position dans le multi-start (v1.16, honnête)

| Piano | Position | Gain vs #2 |
| :--- | :---: | :--- |
| **Gaveau** | **#1** (λ=1e-5 et 2e-5) | −0,00258 à −0,00379 nat (H_commun −0,011 à −0,018) |
| **ept3** | **#4** (λ=1e-5 et 2e-5) | C2 gagne de +0,005 à +0,018 nat |

**Verdict** : **candidat multi-start** (bassin distinct + #1 sur Gaveau). **Ne pas mettre en défaut** (C2 reste meilleur sur ept3).

### 7.6.9 Intégration dans le moteur C++ (v1.16)

**Fonction pure** : `computeLeastSquaresCandidate(keys, effB, c13, breakKey, a4Index, concertPitch)` — les indices et le Break effectifs sont fournis par le moteur.

**⚠️ Source du spectre — CRITIQUE** : `convertToSPLA()` **ne renormalise pas** en C++. C5-LS doit lire une **copie normalisée après SPLA** :
- **Option A** : utiliser `mCommunSpectraCalculate` (déjà normalisé avant mollification — `normalize → convertToSPLA → normalize`)
- **Option B** : `AP.normalizeSpectrum(s)` sur une copie locale après `convertToSPLA()`

**Sans modifier H_moteur** — la renormalisation reste **locale à C5-LS**.

**Résolution** : Gauss-Seidel projeté, bornes `c13[k] ± getTolerance(k)`, A4 fixé au diapason selon §7.6.3, arrondi à 0,1c dans les bornes.

**Exposition** : candidat supplémentaire dans le multi-start. **Ne touche pas** à C13, C1/C2/C3, C3pc/C2pc.

**Prototype** : `scripts/wls_c5_prototype.py` (renommé v1.14).

### 7.6.10 Stratégie multi-start avec C5-LS (v1.16 — **72 runs**)

**⚠️ Changement v1.16** : les **deux branches M2** (M2-PostCD **et** M2-PostA+) sont explorées → **32 runs M2** (pas 16) → **total 72 runs**.

```
Bloc 1 (32 runs) — candidats initiaux :
  C1, C2, C3 BPS × {A+, VarC-12} × 2λ × 2 ordres = 24 runs
  C3pc, C2pc × A+ only × 2λ × 2 ordres            =  8 runs

Bloc 2 (32 runs) — M2 (DEUX branches) :
  C1_M2, C3_M2, C3pc_M2, C2pc_M2
  × {M2-PostCD, M2-PostA+}    # les deux branches
  × 2λ × 2 ordres              = 32 runs

Bloc 3 (8 runs) — C5-LS :
  C5-LS × A+ × 2λ × 2 ordres   # C5-LS → V2 (A+ = V2 après C5-LS)
Total = 72 runs
```

**Option minimale** : C5-LS × A+ × λ=2e-5 × O1 = 1 run (meilleur résultat de la campagne Gaveau).

**Coût C5-LS** : ~30-120 ms (négligeable).

**Coût total 72 runs** : ~144× CD ≈ ~20M évals (vs 50M disponibles — négligeable §4).

### 7.6.11 Points ouverts C5-LS (v1.16)

1. ~~Pondération auto-adaptative dBA~~ — ✅ v1.14
2. ~~8:4 / 10:5 extrême grave~~ — ✅ v1.14
3. **Poids des quintes/quartes** — 0,35/0,28 — à calibrer
4. **Coefficients de lissage** — `μ_smooth = 0,015`, `μ_anchor = 1e-4` — à calibrer
5. ~~Politique de fiabilité~~ — ✅ v1.14
6. ~~Re-validation Gaveau~~ — ✅ v1.14 (§7.6.7)
7. **Problème graves** — C5-LS ne résout pas (reste à C13-bis)
8. ~~Renommage prototype~~ — ✅ v1.14 (`wls_c5_prototype.py`)
9. ~~`W_E = 20 c`~~ — ✅ v1.16 : **±20 bins** (= ±20 cents)
10. ~~C2 dans le multi-start~~ — ✅ v1.16 (72 runs)
11. ~~R_Break élevé en init~~ — ✅ v1.15 : C5-LS toujours suivi de V2
12. ~~Fallback uniforme~~ — ✅ v1.16 : **SUPPRIMÉ**
13. ~~Seuil 20 Hz~~ — ✅ v1.16 : **SUPPRIMÉ** (borner à [0, 10799])
14. ~~Normalisation convertToSPLA~~ — ✅ v1.16 : **vérifiée** — utiliser la copie normalisée après SPLA
15. **Re-validation 2ᵉ piano** — Gaveau + ept3 ✅, à confirmer sur un 3ᵉ piano si disponible

### 7.6.12 Critère de rétention (v1.16, honnête)

C5-LS est **retenu** si :
- **Bassin distinct** confirmé sur ≥ 2 pianos (✅ Gaveau, ept3)
- **#1 sur ≥ 1 piano** (✅ **Gaveau** : −0,00258 à −0,00379 nat)
- **Ne dégrade pas** la médiane du multi-start (✅ — c'est un candidat de plus)
- **Coût** négligeable (~30-120 ms) (✅)

**Verdict v1.16** : **retenu, candidat multi-start** — **#1 sur Gaveau, #4 sur ept3**. **Ne pas mettre en défaut**.

---

**Récapitulatif C5-LS (v1.16)** :

| Aspect | Décision |
| :--- | :--- |
| **Nom** | **C5-LS** |
| **Espace** | **Cents** |
| **Cible** | **`ε_ET`** |
| **δ_n** | `(600 / ln(2)) · ln((1+n²B)/(1+B))` |
| **Écart** | `(p_hi−p_lo) + (δ_hi−δ_lo) + ε_ET` |
| **Régularisation** | `(1/2)·Σw·err² + (μ_smooth/2)·R_Break + (μ_anchor/2)·Σ(p−c13)²` |
| **Valeurs** | `μ_smooth = 0,015`, `μ_anchor = 1e-4` |
| **Source spectre** | **Normalisé après SPLA** — `mCommunSpectraCalculate` avant mollification ou copie locale avec la même chaîne |
| **Extraction dBA** | **±20 bins** (= ±20 cents), `[m−20, m+20]` clampé `[0, 10799]` |
| **Seuil de fréquence** | **Aucun** (grille 20,60 Hz à 10 542 Hz) |
| **Fiabilité** | 0 / **0.35 (`quality == 0`)** / HF sur `f_partiel` |
| **Extrême grave** | 8:4 / 10:5 dans `Total_oct` pour A0–G#1 présents (§7.6.3) |
| **Fallback** | **SUPPRIMÉ** — observations retirées si Total_oct = 0 |
| **Résolution** | Gauss-Seidel projeté |
| **Position** | **#1 Gaveau, #4 ept3** (honnête) |
| **Gain** | −0,00258 à −0,00379 nat sur Gaveau (H_commun −0,011 à −0,018) |
| **Défaut** | ❌ Non (C2 meilleur sur ept3) |
| **Multi-start** | ✅ Ajouter (**72 runs**, 2 branches M2) |
| **Problème graves** | ❌ Non résolu (reste C13-bis) |
| **Suivi obligatoire** | ✅ C5-LS → V2 |
---

---

## 8. Méthodes dérivables de la carte

| Méthode | Dérivation | Priorité |
| :--- | :--- | :--- |
| **M1** Best-first search | Top-k par `Δ_k` | P1 (dans A+/VarC1/VarC-12) |
| **M2** Multi-start rugueux | Candidat séparé (§4) | P1 (validé Gaveau + ept3) |
| **M3** Blocs par corrélation | Graphe d'adjacence → blocs empiriques | P1 |
| **M4** Flat-key R_Break | `R_k < seuil`, λ tiebreaker | P1 (= §3.4) |
| **M5** Boundary expansion | `edge = int` → élargir W | P1 |
| **M6** Fenêtre par confiance | `W ∝ 1/C_k` | P2 |
| **M7** Batch move avec vérification | Move 12, vérifier chaque | P2 |
| **M8** Tie-break par carte | `J` égal → distance au min | P2 |
| **M9** Landscape fingerprint | `(N_min_prom, R_k, κ_k)` → anomalies | P3 |
| **M10** Carte 2D pour partition | Scan 2D (F3, A3) → C4 | P3 |

**O3 = cascade** (§3.1) : mécanisme transverse, OFF par défaut.

---

## 9. Coût/bénéfice (V1.13)

**Bénéfice** : diagnostic, multi-start (candidat + ordre + variante), flat-valley R_Break, graphe d'adjacence M3, cascade harmonique (optionnelle), M2 (validé Gaveau + 2ᵉ piano), multi-échelle validé [8,4,2,1].

**Coût** :
- Carte : ~5368 évals
- Rebuild partiel : ~600-1800
- Cascade : OFF par défaut
- **Stratégie production v1.13** : **40 runs** × ~2× CD = ~80× CD unitaire. Négligeable §4 (~12M évals vs 50M disponibles).

**Verdict** : complément validé, P1.

---

## 10. Critère de succès — ATTEINT (§0 + §14 + §15)

**§0** : `J_final(carte) < min(J_final(candidats)) − dispersion_inter_candidats`, 4/5 régimes.
**§14** : multi-start O1/O5b décroche les meilleurs absolus.
**§15** : M2 validé Gaveau + 2ᵉ piano. Shannon reste. Multi-échelle validé [8,4,2,1].

**v1.8+** : **H et J rapportés** (pas de critère de sélection locké). **v1.13** : les chiffres (R_Break cœur, RMS) pointent vers **λ = 1e-5**.

---

## 11. Points ouverts

1. ~~Test préalable (§0)~~ — **RÉSOLU v1.3**
2. ~~Choix de la variante~~ — **A+ P1, VarC1 P1, VarC-12 P1, D fallback**
3. Formule de `Δ_k` — `J(position) − min(J_map[k])`
4. ~~Seuils de classification~~ — **corrigés v1.9**
5. Taille `top-k` (`k=12`) — à valider
6. Compromis 12 (B) — algorithme exact
7. Graphe d'adjacence — formule supports de bins exacte
8. ~~Interaction ordres de sweep~~ — **multi-start O1/O5b confirmé §14.1**
9. Interaction λ / R_Break — basculement CD pur / flat-key R_Break
10. M3 blocs empiriques — remplace paires octave/quinte niveau 2 ?
11. Carte vs construction 3.9 — a priori non (complément)
12. Ordres de construction CO1–CO5 — hors périmètre
13. ~~Test §0~~ — **RÉSOLU v1.3**
14. ~~Variante `VarC1` — À CLARIFIER~~ — **RÉSOLU v1.6**
15. ~~Stratégie multi-start production~~ — **40 runs (v1.11/v1.12/v1.13)**
16. ~~Test O1 vs O5b~~ — **RÉSOLU §14.1** : multi-start confirmé
17. ~~Test cascade vs sensibilité~~ — **RÉSOLU §14.2** : OFF défaut
18. ~~Test cascade + A+~~ — **RÉSOLU §14.3** : abandon par défaut
19. ~~VarC1 vs A+~~ — **RÉSOLU v1.6**
20. ~~VarC1 et VarC-12 non testés en §14~~ — **VarC-12 partiellement testé (C1/C3)**
21. ~~**2ᵉ piano**~~ — **RÉSOLU v1.12** (§15.8 : ept3 testé, M2 confirmé, Shannon reste)
22. **Cascade sur CD pure λ=1e-5** : option validée §14.2. À documenter dans le CDC §2.3 (`cascadeOffsets = [12, 7, 19, 4]`, défaut OFF)
23. ~~Arbre §7.4~~ — **ABANDONNÉ v1.10**
24. ~~M2 comme candidat séparé~~ — **ACTÉ v1.10**
25. ~~`'smooth'` cleanSpectrum~~ — **RETIRÉ v1.11**
26. **PC-Cum-BPS** : C3pc et C2pc ajoutés (v1.7). C1pc marginal, écarté.
27. **Sélection finale H vs J** : **non lockée** — H et J rapportés. **v1.13 : les chiffres pointent vers λ = 1e-5**. **Écoute comparative recommandée** pour trancher.
28. **CD par couronnes croissantes (§7.3)** : esquisse, mis de côté — à reprendre si besoin
29. ~~M2-PostA+ — test §15.6~~ — **RÉSOLU v1.12** : retenu (pas à vide)
30. ~~Table de référence unifiée (§13.0)~~ — **RÉSOLU v1.11/v1.12** : réconciliation confirmée
31. ~~O6 (Prim + warm)~~ — **RÉSOLU v1.12** : complément modeste, warm seul gagnant à 2e-5
32. ~~O7 (κ_k)~~ — **ABANDONNÉ seul** (instable) ; **à réévaluer avec multi-échelle**
33. ~~Spline 10 nœuds~~ — **ABANDONNÉ** (7/8 dégradés)
34. ~~Multi-échelle Test A~~ — **VALIDÉ v1.12** : chaîne [8,4,2,1] (mbw=50), dispersion ÷4-23, meilleur RMS
35. ~~Shannon vs Rényi~~ — **RÉSOLU v1.12** : Shannon reste (Rényi rejeté sur tous les critères)
36. ~~λ = 5e-5~~ — **ÉCARTÉ v1.12** (sur-lisse, trop rigide vs accordeur humain)
37. **`w_ij` valide la cascade** — **DÉCOUVERTE v1.12** : top-15 redécouvre ±12, ±19, ±7 → les offsets [12, 7, 19, 4] sont des **mesures**, plus un choix d'auteur
38. **Problème C13/tolérance en graves** — **NOUVEAU v1.12** (§15.10) : C13 trop plate à A0 (−52,6c), tolérance ±30,85c bloque à −21,8c, accordeur humain à −39,2c. **C13-bis identifié comme levier** (CDC §3.8, statut Réservé).
39. ~~**R_Break accordeur humain**~~ — **CORRIGÉ v1.13** : **cœur (k=13..69) = ~1400** (quasi identique au Gaveau : 1456). Le 5000 brut venait de **2 accidents isolés** (F1–F#1 +996, G6–C7 +1862).
40. **Écoute comparative** — **PROCHAINE ÉTAPE** : trancher λ ∈ {1e-5, 2e-5} et H vs J par écoute. **v1.13 : chiffres pointent vers 1e-5**.

---

## 12. Déterminisme

- Tie-break `Δ_k` : indice le plus bas (tol 1e-12)
- Ordre des moves : tri `Δ_k` desc, tie-break indice
- Blocs (M3) : ordre par indice de touche min du bloc
- Multi-start M2 : minima par `J_map` croissant, puis `p_min` croissant
- Rebuild partiel : ensemble affecté trié indice croissant
- Ordres de sweep O1–O8 : déterministes
- **Cascade** : ordre fixe des offsets `[+12, −12, +7, −7, +19, −19, +4, −4]` ; OFF par défaut
- **Multi-start production (40 runs)** : ordre fixe `(C1→C3→C3pc→C2pc) × (A+→VarC-12) × (1e-5→2e-5) × (O1→O5b)`, puis M2 sur sorties CD et A+ ; cascade OFF ; tie-break par ordre du tuple
- **VarC1** : déplacement de `map[0]` seul (tie-break indice) ; pas de Top-12
- **VarC-12** : Top-12 en bloc (ordre `Δ_k` desc, tie-break indice) ; annulation si `J` augmente ; repli sur `map[0]`
- **A+** : cyc=0 toutes touches → cyc>0 top-12 séquentiel ; finition CD complète
- **M2** : carte 1D → minima secondaires (tri ΔJ_1D croissant, tie-break indice, |δ|) → K=3 candidats → CD complet → garder si J baisse
- **O6 (Prim + warm)** : Prim max sur `w_ij ≥ 0` (racine A4, recalculé par sweep) + warm start `argmin J(δ)`
- **O7** : `κ_k` lissé ±3 pts dans profil `J(δ)` de la touche, tri décroissant

---

## 13. Résultats banc Gaveau — v1.3 (§0 CLOSED)

### 13.0 Table de référence unifiée (v1.11 — à figer avant C++)

**Conditions de référence** :
- Piano : Gaveau 85 touches, `.ept` réel
- Prétraitement : `cleanSpectrum = keep`, `convertToSPLA = true`, `complement = true`, seuil `1e-7`
- Tolérance : **C13 C++** (`ComputeInitialTuningCurve` réel, A0 ≈ −54,1 c)
- CD : ±15c → ±2,5c, ordre **O1**, `maxSweeps = 35`
- Graine : 0 (déterminisme)

**Baselines de référence** :

| Candidat | λ | Ordre | J | Note |
| :--- | :---: | :---: | ---: | :--- |
| C1 BPS | 1e-5 | CD (O1) | 6,79255 | §13/§14 |
| C1 BPS | 1e-5 | A+ (O1) | 6,77648 | §14.1 |
| C3 BPS | 1e-5 | CD (O1) | 6,78545 | §13/§14 |
| C3 BPS | 1e-5 | A+ (O1) | 6,78523 | §14.1 |
| C1 BPS | 2e-5 | CD (O1) | 6,79982 | §13/§14 |
| C1 BPS | 2e-5 | A+ (O1) | 6,79823 | §14.1 |
| C3 BPS | 2e-5 | CD (O1) | 6,80322 | §13/§14 |
| C3 BPS | 2e-5 | A+ (O1) | 6,80313 | §14.1 |

**Note v1.11** : §15.1 (PC-Cum-BPS) et §15.4 (arbre) utilisaient des réglages différents — **à re-mesurer sur cette table** avant le C++.

### 13.1 Tableau 1 — CD pure depuis C0 (dispersion)

| λ | CD(C0) | CD(C1) | CD(C2) | CD(C3) | Dispersion |
| :--- | ---: | ---: | ---: | ---: | ---: |
| 0 | 6,75079 | 6,76269 | 6,75837 | 6,75986 | 0,01190 |
| 1e-5 | 6,81706 | 6,79255 | 6,79094 | 6,78545 | 0,03161 |
| 2e-5 | 6,84168 | 6,79982 | 6,80541 | 6,80322 | 0,04187 |
| 5e-5 | 6,85013 | 6,82174 | 6,82447 | 6,82296 | 0,02839 |
| 1e-4 | 6,86295 | 6,83281 | 6,83432 | 6,83313 | 0,03014 |

### 13.2 Tableau 2 — Carte 3.3 ter depuis C1 et C3

| λ | Départ | CD (±15c) | A+ (Δ) | VarC1 (Δ) | VarC-12 (Δ) |
| :--- | :--- | ---: | ---: | ---: | ---: |
| 0 | C1 | 6,76269 | 6,75857 | 6,75519 | 6,74809 |
| 0 | C3 | 6,75986 | 6,75095 | 6,74813 | 6,75137 |
| 1e-5 | C1 | 6,79255 | 6,77648 | 6,77655 | 6,78411 |
| 1e-5 | C3 | 6,78545 | 6,78523 | 6,77699 | 6,78425 |
| 2e-5 | C1 | 6,79982 | 6,79823 | 6,80118 | 6,80186 |
| 2e-5 | C3 | 6,80322 | 6,80313 | 6,79676 | 6,80072 |
| 5e-5 | C1 | 6,82174 | 6,82041 | 6,83223 | 6,82313 |
| 5e-5 | C3 | 6,82296 | 6,81924 | 6,81972 | 6,82469 |
| 1e-4 | C1 | 6,83281 | 6,83885 | 6,83293 | 6,83297 |
| 1e-4 | C3 | 6,83313 | 6,83278 | 6,83307 | 6,83320 |

### 13.3 Tableau 3 — Comparaison décisive

| λ | Meilleur CD (C0..C3) | Meilleur 3.3 ter | Gain réel |
| :--- | ---: | ---: | ---: |
| 0 | 6,75079 (C0) | 6,74809 (C1 + VarC-12) | −0,00270 |
| **1e-5** | 6,78545 (C3) | **6,77648 (C1 + A+)** | **−0,00897** |
| 2e-5 | 6,79982 (C1) | 6,79676 (C3 + VarC1) | −0,00306 |
| 5e-5 | 6,82174 (C1) | 6,81924 (C3 + A+) | −0,00250 |
| 1e-4 | 6,83281 (C1) | 6,83278 (C3 + A+) | −0,00003 |

---

## 14. Résultats banc Gaveau — v1.6 (protocoles §14.1/14.2/14.3)

**Repère dispersion inter-candidats** : 0,00710 nat à λ=1e-5 ; 0,00560 nat à λ=2e-5.

### 14.1 O1 vs O5b (cascade OFF) — multi-start confirmé

| Cand. | λ | Méth. | J (O1) | J (O5b) | Δ | Meilleur |
| :--- | :--- | :--- | ---: | ---: | ---: | :--- |
| C1 | 1e-5 | CD | 6,79255 | 6,79396 | +0,00141 | O1 |
| C1 | 1e-5 | A+ | 6,77648 | 6,77643 | −0,00005 | O5b |
| C1 | 2e-5 | CD | 6,79982 | 6,80619 | +0,00637 | O1 |
| C1 | 2e-5 | A+ | 6,79823 | 6,79627 | −0,00196 | O5b |
| C3 | 1e-5 | CD | 6,78545 | 6,79013 | +0,00469 | O1 |
| C3 | 1e-5 | A+ | 6,78523 | 6,78421 | −0,00102 | O5b |
| C3 | 2e-5 | CD | 6,80322 | 6,79667 | −0,00656 | O5b |
| C3 | 2e-5 | A+ | 6,80313 | 6,80314 | +0,00001 | quasi égal |

**Verdict** : O1 gagne CD (3/4), O5b gagne A+ (3/4) — **multi-start O1/O5b confirmé**.

### 14.2 Cascade OFF vs ON sur CD pure — OFF défaut, ON optionnel

| Cand. | λ | Ordre | J (OFF) | J (ON) | Δ |
| :--- | :--- | :--- | ---: | ---: | ---: |
| C1 | 1e-5 | O1 | 6,79255 | 6,77939 | −0,01316 |
| C1 | 1e-5 | O5b | 6,79396 | 6,79012 | −0,00384 |
| C1 | 2e-5 | O1 | 6,79982 | 6,80451 | +0,00470 |
| C1 | 2e-5 | O5b | 6,80619 | 6,80182 | −0,00437 |
| C3 | 1e-5 | O1 | 6,78545 | 6,78011 | −0,00533 |
| C3 | 1e-5 | O5b | 6,79013 | 6,78668 | −0,00345 |
| C3 | 2e-5 | O1 | 6,80322 | 6,80087 | −0,00235 |
| C3 | 2e-5 | O5b | 6,79667 | 6,80748 | +0,01081 |

**Verdict** : gagne 6/8, **4/4 à λ=1e-5**, instable à λ=2e-5. → **OFF par défaut, ON optionnel sur CD pure λ=1e-5.**

### 14.3 Cascade OFF vs ON sur A+ — abandon par défaut

| Cand. | λ | Ordre | J (OFF) | J (ON) | Δ |
| :--- | :--- | :--- | ---: | ---: | ---: |
| C1 | 1e-5 | O1 | 6,77648 | 6,77645 | −0,00003 |
| C1 | 2e-5 | O1 | 6,79823 | 6,79676 | −0,00147 |
| C3 | 1e-5 | O1 | 6,78523 | 6,78511 | −0,00012 |
| C3 | 2e-5 | O1 | 6,80313 | 6,80191 | −0,00122 |

**Verdict** : écarts < dispersion, ×1,03–1,34 d'évals. → **Abandon par défaut dans A+.**

---

## 15. Résultats post-§14 (v1.7 à v1.13)

### 15.1 PC-Cum-BPS (C3pc, C2pc) — v1.7

**Verdict** : C3pc (meilleur absolu 1e-5), C2pc (meilleur absolu 2e-5). **Ajoutés au multi-start.** C1pc marginal, écarté.

### 15.2 M2-PostCD — v1.7
**Gains** : 4/4 essais améliorent CD (−0,0027 à −0,0039 nat), coût 65k–90k évals.
**Meilleur absolu** : `6,79713` (C3 + M2-PostCD à 2e-5).

### 15.3 [Section retirée — v1.11]
~~`'smooth'` cleanSpectrum~~ — **RETIRÉ**. Formule TS de Gemini, non implémentée en C++, hors périmètre.

### 15.4 Arbre §7.4 — ABANDONNÉ (v1.10)
Tests V1/V2 sur Gaveau. Verdict : gain net ≤ 0,0033 nat (dans dispersion), coût ×5-18, pas retenu.

### 15.5 Récapitulatif — Stratégie production v1.11

**40 runs** : 24 + 16 M2.

### 15.6 M2-PostA+ — **RETENU (v1.12)**

**Critère §15.6 satisfait** : dès λ=1e-5, C3 M2-PostA+ gagne **−0,00164 nat** (> 0,001).

| Cand. | Variante | Base J | Final J (ΔJ) | Clé gagnante |
| :--- | :--- | ---: | ---: | :--- |
| C1 | M2-PostCD | 6,79255 | 6,79255 (0) | — |
| C1 | M2-PostA+ (O1) | 6,79056 | 6,79056 (0) | — |
| C1 | M2-PostA+ (O5b) | 6,77647 | 6,77646 (−0,00001) | k=19 E2, −7,5c |
| C3 | M2-PostCD | 6,78596 | 6,78454 (−0,00141) | k=47 G#4, +4,5c |
| C3 | M2-PostA+ (O1) | 6,78507 | 6,78344 (−0,00164) | k=19 E2, −12,5c |

**Verdict** : **M2-PostA+ n'est pas à vide**. 3/4 runs O1 améliorés (−0,00164 à −0,00226 nat), coût modeste (50k–132k évals).

**Nuance** : dans le bassin profond 6.776x (C1 O5b, 1e-5), M2-PostA+ gain retombe à −0,00001 (déjà résolu). **M2-PostCD à 2e-5 signe 6.79583** (nouveau meilleur absolu hors multi-échelle à 2e-5).

### 15.7 Tests A/B/C/D (v1.12)

#### Test A — Multi-échelle [32, 16, 12, 8, 6, 4, 3, 2, 1] — **VALIDÉ [8,4,2,1]**

**Saturation maxBassWidth=50** : à scale=32, 52,9 % des fondamentales et 46,2 % des bins sont plafonnés. À scale=8 : 32,9 % / 29,9 %.

**Résultats** :

| λ | CD_O1 (RMS C1-C3) | A+_O1 (RMS C1-C3) | MS[8,4,2,1] (mbw=50) | MS[16..1] (mbw=250) |
| :--- | :--- | :--- | :--- | :--- |
| 1e-5 | 0,35 c | 0,80 c | **0,20 c** (RMS_ept = 6,01c) | 0,11 c (RMS_ept = 6,49c) |
| 2e-5 | 0,98 c | 0,13 c | **0,10 c** (RMS_ept = **5,98c**) | 0,30 c (RMS_ept = 5,96c) |
| 5e-5 | 0,28 c | 0,20 c | **0,29 c** (RMS_ept = 6,09c) | 1,89 c (diverge!) |

**Verdict** :
- **Chaîne tronquée MS[8,4,2,1] (mbw=50)** : effondre la dispersion à 0,10–0,29c, décroche le **meilleur RMS vs ept3** (5,98c à 2e-5)
- **Relâcher mbw à 250** : déstabilise λ=5e-5 (1,89c) → **ne pas faire**

**Décision** : **multi-échelle [8,4,2,1] validé** avec `maxBassWidth = 50`.

#### Test B — Spline 10 nœuds — **ABANDONNÉ**

**Verdict** : dégrade la médiane de J sur **7/8 couples** variante × λ (tend à comprimer R_Break au prix d'un H plus élevé). **Abandonné**.

#### Test C — O6-Prim + warm + ablation — **Complément modeste**

**Top-15 `w_ij`** : distances ±12 (12×), ±19 (2×), ±7 (1×). **Le couplage d'ordre 2 de T retrouve spontanément les offsets de la cascade [12, 7, 19]**.

| λ | Variante | C1 | C3 | Méd. J |
| :--- | :--- | ---: | ---: | ---: |
| 2e-5 | CD_O1 | 6,79982 | 6,80317 | 6,80149 |
| 2e-5 | A+_O1 | 6,79805 | 6,80315 | 6,80060 |
| 2e-5 | A+_O5b | 6,79625 | 6,80314 | 6,79969 |
| 2e-5 | O6_Prim_warm | 6,79811 | 6,80455 | 6,80133 |
| 2e-5 | **O6_Prim_only** | **6,80319** | **6,80450** | **6,80385** (pire que baseline O1) |
| 2e-5 | **O6_warm_only** | 6,79770 | 6,80043 | **6,79906** (meilleure hors O7) |
| 5e-5 | CD_O1 | 6,82174 | 6,82296 | 6,82235 |
| 5e-5 | A+_O1 | 6,82021 | 6,81951 | 6,81986 |
| 5e-5 | O6_Prim_warm | 6,81988 | 6,81910 | 6,81949 |

**Verdict** :
- **Prim_only abandonné** (nocif : 6,80385 > baseline O1)
- **Warm_only gagnant à 2e-5** (meilleure médiane hors O7)
- **Prim + warm** : complément modeste (ne remplace pas A+)
- **`w_ij` valide la cascade** — découverte : les offsets [12, 7, 19, 4] sont des **mesures**, plus un choix d'auteur

#### Test D — O7 (κ_k sur profil 1D J(δ) lissé ±3 pts intra-touche) — **ABANDONNÉ seul**

| λ | C1 J | C3 J | Méd. J | Disp. |
| :--- | ---: | ---: | ---: | ---: |
| 2e-5 | 6,80133 (R=878, 250k) | 6,79633 (R=1221, 251k) | 6,79883 | 0,00499 |
| 5e-5 | 6,82888 (R=311, 228k) | 6,81942 (R=422, 247k) | 6,82415 | 0,00946 |

**Verdict** : **abandonné seul** (instable). **À réévaluer avec multi-échelle** — O7 + continuation donne les **meilleures médianes** des deux régimes (6,79577 à 2e-5, 6,82122 à 5e-5).

#### Synthèse Tests A/B/C/D

| Test | Verdict |
| :--- | :--- |
| **Test A** (multi-échelle) | ✅ **Validé** [8,4,2,1] (mbw=50), dispersion ÷4-23 |
| **Test B** (spline) | ❌ **Abandonné** (7/8 dégradés) |
| **Test C** (Prim) | ⚠️ **Prim_only abandonné** (nocif) ; warm_only gagnant à 2e-5 ; Prim+warm complément modeste |
| **Test D** (O7) | ❌ **Abandonné seul** ; **à réévaluer avec multi-échelle** |
| **`w_ij` valide la cascade** | ✅ **Découverte** : [12, 7, 19, 4] = mesures |

### 15.8 2ᵉ piano ept3 — **M2 confirmé, Shannon reste, λ=5e-5 écarté**

**Conditions** : `ept3_64051fd2.txt` (droit, 1924, 85 touches, A4=48, **Break k=25** vs 29 sur Gaveau), keep, clean+SPLA, complement, C13cpp, cascade OFF, O1, W=min(15c, tolK), pas=0,5c.

#### M2 sur ept3 (λ=1e-5 et 2e-5, 5e-5)

**Verdict M2** :
- **M2-PostCD** : confirmé 2ᵉ piano (4/6 gains : 1e-5 C1, 2e-5 C1, 5e-5 C1, 5e-5 C3)
- **M2-PostA+** : **à vide** à 1e-5 et 2e-5 sur ept3 (A+ a déjà résolu) — **très efficace à 5e-5** (2/2 gains : −0,00292 et −0,00342 nat)

**Clés gagnantes M2** :
- **Gaveau** : E2 (k=19), G#2 (k=23)
- **ept3** : **A#2 (k=25)** — qui est **exactement le Break** d'ept3 (vs 29 sur Gaveau)

> **M2 cible le puits secondaire propre au Break du piano**, pas une touche universelle. Validation structurelle.

#### Dispersion C1/C3 sur ept3 (multi-échelle corrigé)

| λ | CD_O1 | A+_O1 | MS[8,4,2,1] (mbw=50) | MS[16..1] (mbw=250) |
| :--- | :--- | :--- | :--- | :--- |
| 1e-5 | 0,35 c | 0,80 c | **0,20 c** (RMS_ept = 6,01c) | 0,11 c (RMS_ept = 6,49c) |
| 2e-5 | 0,98 c | 0,13 c | **0,10 c** (RMS_ept = **5,98c**) | 0,30 c (RMS_ept = 5,96c) |
| 5e-5 | 0,28 c | 0,20 c | **0,29 c** (RMS_ept = 6,09c) | 1,89 c (diverge!) |

**Verdict** : **MS[8,4,2,1] (mbw=50)** effondre la dispersion (0,10–0,29c) et décroche le **meilleur RMS** (5,98c à 2e-5). **Relâcher mbw à 250** déstabilise λ=5e-5.

### 15.9 Shannon vs Rényi α=2 (v1.12) — **Shannon reste**

**Test 1 — Convergence** (4 runs, sans comparaison de H) :

| Piano / Init | RMS(S, R) | max \|p_S − p_R\| | Touches > 2c | Verdict |
| :--- | ---: | :--- | ---: | :--- |
| Gaveau / C0 | 0,990 c | 4,00 c (C#1 k=4) | 6 | **DIVERGENCE** |
| Gaveau / C1 | 2,880 c | 11,20 c (G1 k=10) | 25 | **DIVERGENCE** |
| ept3 / C0 | 1,779 c | 9,00 c (A7 k=84) | 9 | **DIVERGENCE** |
| ept3 / C1 | 1,071 c | 2,50 c (B6 k=74) | 4 | **DIVERGENCE** |

**Test 2 — Critères indépendants** (puisque divergent) :

| Critère | Gaveau C0 (S vs R) | Gaveau C1 (S vs R) | ept3 C0 (S vs R) | ept3 C1 (S vs R) | Gagnant |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 1. RMS vs `.ept` | 4,06 vs 4,15 c | 4,01 vs 4,93 c | 7,16 vs 7,47 c | 6,89 vs 7,00 c | **Shannon 4/4** |
| 2. BPS (oct21/42/5e) | — | — | — | — | — |
| 3. Régularité d² | — | — | — | — | **Shannon 4/4** |
| 4. Écart à C13cpp | 8,81 vs 9,04 | 8,70 vs 10,12 | 9,70 vs 9,63 | 9,27 vs 9,33 | **Shannon 3/4** |
| 5. Écoute à l'aveugle | — | — | — | — | Non testé |

**Verdict** : **Shannon reste** — Rényi perd sur RMS (4/4), régularité (4/4), écart C13 (3/4). **Inutile de re-valider.**

### 15.10 Problème C13 / tolérance en graves — **NOUVEAU v1.12**

**Diagnostic** :

| Grandeur | Valeur |
| :--- | ---: |
| C13_CPP à A0 | **−52,6 c** |
| Tolérance à A0 | ±30,85 c → borne haute = **−21,8 c** |
| Nos solutions 1e-5 / 2e-5 | **−21,8 c** (collées au plafond) |
| Accordeur humain (ept3) | **−39,2 c** |

**Conséquence** : le RMS de ~6c **provient des extrêmes** (A0–D1, A6–A7). Le médium et la partition (F3–F4) collent à 0,3–1,5c près.

**Deux hypothèses** :
1. **C13 est trop plate en graves** — l'accordeur humain étire plus (C13-bis, déjà identifiée dans le CDC comme « Réservé »)
2. **Tolérance trop étroite en graves** — le CDC §3.8 fixe ±30c à A0, mais l'accordeur humain est à −39,2c (hors tolérance)

**Levier identifié** : **C13-bis** (C13 avec graves adoucis, 6:3 / 8:4 ou 4:2 / 6:3) — **déjà dans le CDC §3.8** comme piste future.

### 15.11 R_Break accordeur humain — **cœur = 1400** (précisé v1.13)

**Correction Gemini (v1.13)** : le R_Break brut de 5000 (formule Σ(p[k+1] − 2p[k] + p[k−1])², w[24]=w[25]=0) est **gonflé par deux accidents isolés** :
- **k=8–9 (F1–F#1)** : +996 (saut 19,4c, quality 0,27 — note grave bruitée ou corde fausse)
- **k=70–75 (G6–C7)** : +1862 (dont A6 k=72 à +21,2c → +1136)

**R_Break cœur (k=13..69)** = **~1400** (quasi identique au Gaveau : 1456).

**Implication pour λ** :

| λ | R_Break (cœur) | Fidélité terrain |
| :--- | ---: | :--- |
| **1e-5** | **1395–1440** | ✅ **Meilleure** (≈ accordeur 1400) |
| 2e-5 | 1035 | ⚠️ Lisse déjà un peu |
| 5e-5 | 300–330 | ❌ Sur-lisse |

**λ = 1e-5 reproduit le mieux la régularité réelle de l'accordeur.** Les chiffres pointent vers 1e-5 ; l'écoute reste recommandée pour confirmer.

### 15.12 Confrontation au terrain (ept3, accordeur humain)

| Courbe | RMS vs ept3 | avgJ |
| :--- | ---: | ---: |
| **REF_EPT3 (accordeur humain)** | — | 3,68 c |
| C13_CPP | 5,33 c | — |
| λ=1e-5 C1_A+_O5b (best J) | 6,27 c | 2,15 c |
| λ=1e-5 C3_A+_O1 (best RMS) | **6,01 c** | 2,11 c |
| λ=2e-5 C3_A+_O5b (best J) | 6,24 c | 1,94 c |
| λ=2e-5 C1_A+_O5b (best RMS) | 6,20 c | 1,96 c |
| λ=5e-5 C3_M2_PostA+ (best J) | 6,65 c | 1,42 c |
| λ=5e-5 C3_M2_PostCD (best RMS) | 6,59 c | 1,40 c |

**Lecture** :
- **Plus λ augmente, plus on s'éloigne de l'accordeur humain** : RMS 5,98–6,01c (1e-5/MS 2e-5) → 6,20c (2e-5) → 6,59c (5e-5)
- L'accordeur humain a **avgJ = 3,68c** (R_Break cœur = 1400) — nettement moins rigide que λ=5e-5 (avgJ ≈ 1,4c, R_Break ≈ 300)
- **λ ∈ [1e-5, 2e-5] reste la plage la plus fidèle au terrain** (5e-5 sur-lisse)
- **v1.13** : R_Break cœur accordeur ≈ 1400 → **λ = 1e-5 (R_Break 1395–1440) est le plus proche** → **1e-5 favori**

**Verdict λ** : **λ = 5e-5 écarté**. **Reste 1e-5 vs 2e-5** — **1e-5 favori** (R_Break cœur, RMS), à confirmer par **écoute**.

---

## 16. Sélection finale — H et J rapportés (v1.8+, non locké)

**Décision v1.8** : la sélection finale sur **H pur** ou **J** est **en discussion — pas lockée**. Les deux sont **rapportés** dans le journal pour comparaison.

**Raison** :
- Comparer `J` entre runs de **λ différents** est invalide (`J = H + λ·R` change d'objectif avec λ)
- Comparer `H` entre runs de λ différents **biaise** vers le petit λ (moins de régularisation → H mécaniquement plus bas)

**Options en discussion** (à trancher après écoute) :
1. **H pur** (sans pénalité) → biais vers petit λ
2. **J** à λ fixe → biais vers le λ de référence
3. **H_commun** avec contrainte `R_Break ≤ R_max`
4. **Front de Pareto** (H, R_Break)
5. **Écoute comparative** — le seul critère terrain restant

**v1.13 — La confrontation au terrain (ept3)** :
- λ=1e-5 : R_Break cœur ≈ 1400, RMS ≈ 6,01c → **fidélité terrain maximale**
- λ=2e-5 : R_Break cœur ≈ 1035, RMS ≈ 6,20c
- λ=5e-5 : R_Break cœur ≈ 300, RMS ≈ 6,59c → sur-lisse

**Les chiffres pointent vers λ = 1e-5** (défaut). **L'écoute comparative reste recommandée** pour confirmer entre 1e-5 et 2e-5.

**Prochaine étape** : **écoute comparative** entre les 3-4 meilleures configs (λ=1e-5 vs λ=2e-5, avec/sans multi-échelle, avec/sans M2).

---

## 17. Récapitulatif des décisions (v1.13)

| Aspect | Décision |
| :--- | :--- |
| **A+** | Carte best-first séquentielle + finition CD (validée §0 + §14, réconciliée v1.11) |
| **M2** | Candidat séparé — **M2-PostCD et M2-PostA+ validés** (Gaveau + 2ᵉ piano) |
| **VarC1** | 1 move par cycle (P1) |
| **VarC-12** | Bloc 12 + annulation + repli (P1) |
| **O1/O5b** | Multi-start confirmé §14.1 |
| **O6 (Prim + warm)** | Complément modeste (ne remplace pas A+) |
| **O7 (κ_k)** | Abandonné seul ; à réévaluer avec multi-échelle |
| **Spline** | ❌ Abandonné |
| **Cascade** | OFF par défaut (ON optionnel CD pure λ=1e-5) ; **validée empiriquement** par w_ij |
| **Arbre §7.4** | ❌ Abandonné (testé V1/V2) |
| **Multi-échelle** | ✅ **Validé [8,4,2,1]** (mbw=50), dispersion ÷4-23, meilleur RMS |
| **Shannon vs Rényi** | ✅ **Shannon reste** (Rényi rejeté sur tous les critères) |
| **λ** | **Plage [1e-5, 2e-5]** ; **1e-5 favori** (R_Break cœur ≈ accordeur 1400) ; 5e-5 écarté |
| **Multi-start** | **40 runs** (24 + 16 M2) |
| **Sélection finale** | H et J rapportés — **à trancher par écoute** (chiffres → 1e-5) |
| **ε_R** | `R_k > 0.005 nat` (absolu) |
| **W** | `min(W, getTolerance(k))` |
| **PC-Cum-BPS** | C3pc/C2pc ajoutés. C1pc écarté. |
| **R_Break accordeur** | **cœur = 1400** (corrigé de 5000, qui venait de 2 accidents isolés) |
| **Problème C13/graves** | **C13-bis identifié** (CDC §3.8, statut Réservé) |
| **CD couronnes** | Esquisse, mis de côté |

---

**Statut** : évolution P1. **Prêt pour implémentation** (40 runs, cascade OFF, multi-échelle [8,4,2,1]) **après** :
1. **Écoute comparative** λ ∈ {1e-5, 2e-5} + H vs J
2. **C13-bis** — pour se rapprocher de l'accordeur humain dans les graves

**Prochaine étape** : **écoute** (le seul critère terrain restant) pour trancher λ ∈ {1e-5, 2e-5} et H vs J. Puis **C13-bis** pour le problème graves.
