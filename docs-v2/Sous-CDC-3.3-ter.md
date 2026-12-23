# Sous-CDC 3.3 ter — Carte d'entropie locale et recherche best-first (EPT V2)

**Statut** : Version 1.7 — §0 CLOSED. §14 teste O1/O5b, cascade et A+, mais pas VarC1/VarC-12. **Stratégie candidate : multi-start 16 runs, cascade OFF par défaut ; VarC-12 et validation multi-pianos restent à confirmer.** Plage de production λ ∈ [1e-5, 2e-5], défaut 1e-5.
**Références** : CDC V2.15 (§3.3, §3.4, §3.8, §3.9, §3.10, §8), Sous-CDC 3.9 bis (v1.5, candidats initiaux), Note technique v1.7, `entropyminimizerv2.cpp`.
**Portée** : méthode complémentaire de la CD — carte d'entropie locale (landscape-guided search). Évolution, pas remplacement de CD.

**Plage de production (V2.15, CDC)** : `λ ∈ [1e-5, 2e-5]`, **défaut `1e-5`**. Plage explorée : `[0, 1e-4]`. `λ = 0` = diagnostic seulement.

**Changelog** :

- **v1.0** — version initiale.
- **v1.1** — 12 corrections.
- **v1.2** — §7.1 ordres de sweep (O1–O5).
- **v1.3** — §0 CLOSED (résultats Gaveau 4/5 régimes).
- **v1.4** — §3.1 Cascade harmonique. §7.2 Multi-start O1/O5b. §14 Protocoles de test.
- **v1.5** — Plage prod mise en évidence. `C12` → `VarC-12`. `C1` variante → `VarC1`. Comptes d'essais clarifiés.
- **v1.7** — Sélection des résultats par `J` séparée pour chaque λ ; retrait de l'affirmation « O5b plus rapide » faute de durées dans §14.1 ; stratégie 16 runs requalifiée de candidate, car VarC-12 n'est pas testée dans la matrice O1/O5b ; coût à mesurer face au budget total.

---

## 0. Test préalable — CLOSED (V1.3)

**Résumé** (§13) : levier n°1 = candidat C1/C3 (−0,028 à −0,042 nat vs C13), levier n°2 = carte 3.3 ter (−0,003 à −0,009 nat au-delà, 4/5 régimes). Exception λ = 1e-4 (paysage lisse) → confirme `[1e-5, 2e-5]`.

---

## 1. Définition de la carte

**Carte 1D par touche** : `x_k + δ`, `δ ∈ [−W, +W]`, pas 0.1c, note **`J(δ)`**.

**Fenêtre** : `W = windowCents` (défaut 3.0c), bornée par `getTolerance(k)`.

**Coût** : `61 × N ≈ 5368` évals pour N=88. **Stockage** : ~43 Ko.

**Évaluation à 0.1c** : `mKeyShiftBank.spectrumForPitch(key, pitch, rec, shift)` — déjà utilisé par `optimizePass`. Coût marginal de la carte : nul.

**Par touche** : `p_min`, `Δ_k = J(courant) − min(J_map)`, `R_k = max−min`, `N_min_prom(k)`, `κ_k = J''(p_min)`, `edge_k ∈ {intérieur_W, hors_W_dans_tol, sur_tol}`.

---

## 2. Classification (diagnostic)

### 2.1 Minimum avec prominence

`prominence(x) = min(max(J sur [x_prev_peak, x]), max(J sur [x, x_next_peak])) − J(x)`, seuil `α · R_k` (`α = 0.1`).

### 2.2 Seuils relatifs à `J`

`R_k > ε_R · |J(courant)|` (`ε_R ≈ 0.01`) ; `κ_k > ε_κ · |J(courant)| / W²`. À calibrer Lot 0.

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

## 3.1 Cascade harmonique (V1.4 — remplace la sensibilité)

**Idée** : après un move de `k` qui améliore `J`, propager aux voisins harmoniques — ordre octave (±12), quinte (±7), douzième (±19), tierce majeure (±4).

### Algorithme

```
for key in sweepOrder:   # O1 ou O5b
    moved = optimizeCoordinate(key, window, tol)
    if moved > acceptTol:
        for offset in cascadeOffsets:   # [+12, -12, +7, -7, +19, -19, +4, -4]
            neighbor = key + offset
            if 0 <= neighbor < N and active(neighbor) and neighbor != k_A4:
                optimizeCoordinate(neighbor, window, tol)
```

### Propriétés

- **Une seule couche** (pas de récursion)
- **Déclencheur** : gain > `acceptTol`
- **Ordre fixe** : `cascadeOffsets = [+12, -12, +7, -7, +19, -19, +4, -4]`
- **Déterministe**

### Verdict §14.2 / §14.3 (v1.6)

- **Sur CD pure** : gain 6/8 (4/4 à λ=1e-5, jusqu'à −0,01316), **instable à λ=2e-5** (+0,00470, +0,01081). Coût ×1,45 moyen. **→ OFF par défaut, optionnel sur CD pure λ=1e-5.**
- **Sur A+** : écarts −0,00147 à +0,00090, **< dispersion** (0,0056–0,0071). **→ Abandon par défaut.**

**Paramètre XML** : `cascadeOffsets` : list, **défaut `[]` (OFF)**, `[12, 7, 19, 4]` pour activer (symétrisé `+/-`).

---

## 4. Multi-start rugueux (M2)

Pour chaque touche **Accidenté** (`N_min_prom > 1`) : envoyer sur min secondaire, relancer CD locale sur voisins affectés, **garder si J baisse**.

Coût : ~500-1500 évals par essai.

---

## 5. Flat-key R_Break

Touches **Plat** → `R_Break` comme tiebreaker (§3.4 CDC V2.15, λ = 1e-5 défaut, `[1e-5, 2e-5]` prod). Pas de duplication.

---

## 6. Rebuild partiel — graphe d'adjacence exact

**Interactions** : `support_bins(i) ∩ support_bins(j) ≠ ∅` (supports élargis de W + largeur du mollificateur). Sparse (~100 Ko). Ensemble affecté : ~10-30 touches.

**Coût rebuild partiel** : ~600-1800 évals.

---

## 7. Variantes hybrides — **specs précises (v1.6, d'après Gemini)**

### Les trois variantes (boucle commune)

**Boucle commune** (pour A+, VarC1, VarC-12) :

```
1. Carte complète (±15c, pas 0,5c) → p_min, Δ_k par touche
2. [Déplacement — voir variante]
3. 1 sweep CD fin (±2,5c, pas 0,1c) — utilise sweepOrder
4. Arrêt si J ≥ J_avant − 1e-7 (cycleStopTol)
5. Finition CD complète (max 30 sweeps, ±2,5c, 0,1c, sweepOrder)
```

**Différence entre variantes** = l'étape 2 (déplacement).

### Variante A+ — **Carte best-first séquentielle + finition CD complète (P1)**

**Étape 2** :
- `cyc = 0` : **toutes les touches** (N−1) — réévaluation avant chaque move
- `cyc > 0` : **Top-12 séquentiel** — réévaluation avant chaque move

**Spec Gemini** : « cyc=0 sur toutes les touches et cyc>0 sur Top-12 en séquentiel (réévaluation avant chaque move), puis finition CD complète ».

**Paramètres (Gaveau)** : `mapWindowCents=15.0`, `mapStepCents=0.5`, `topK=12`, `maxCycles=10`, `minMoveGain=1e-8`, `cycleStopTol=1e-7`, `fineWindowCents=2.5`, `fineStepCents=0.1`, `maxFinishSweeps=30`, `acceptTol=1e-10`.

### Variante VarC1 — **Move 1 seule note (P1, spec v1.6)**

**Étape 2** : déplacer **uniquement la meilleure note** (`map[0]`, si gain > 1e-8) — **pas** de Top-12, **pas** de séquentiel.

**Spec Gemini** : « à chaque cycle, carte complète (±15c, pas 0,5c) → déplacement de la seule meilleure note (map[0], si gain > 1e-8) → 1 sweep CD fin (±2,5c, pas 0,1c) → arrêt si J ≥ J_avant − 1e-7 → finition CD complète (max 30) ».

**Positionnement** : c'est la variante la **plus conservatrice** (1 seul move par cycle). Compare à A+ (séquentiel) et VarC-12 (bloc).

**Coût** : ~61 évals (carte sur 1 note au p_min) + 1 sweep CD fin (~5300) par cycle. Mais la carte complète reste coûteuse (~5368) — donc coût cycle ≈ 2× CD.

**Renommage v1.6** : `C1 (Δ)` dans les tableaux §13 = **`VarC1 (Δ)`**. Note : `C1` (sans préfixe) = candidat initial « Trois tierces ».

### Variante VarC-12 — **Bloc 12 + annulation + repli (P1)**

**Étape 2** :
- **Top-12 d'un bloc** (sans réévaluation intermédiaire — les 12 moves appliqués en séquence, sans revérifier chacun)
- **Annulation** si `J` augmente après le bloc
- **Repli** sur `map[0]` seul (le meilleur `Δ_k`) si l'annulation est déclenchée
- Si même le repli n'améliore pas, ne rien déplacer

**Spec Gemini** : « même boucle, en déplaçant le Top-12 d'un bloc (sans réévaluation intermédiaire), avec annulation et repli sur map[0] seul si J augmente ».

**Différence avec A+** : A+ réévalue **chaque move** séquentiellement ; VarC-12 déplace **les 12 en bloc** (rapide mais risque de dégradation), puis annule si dégradation (sécurité), puis repli (1 move).

**Coût** : ~2196 évals (12 × 61 × 3) par cycle, + annulation possible.

### Variante D — Move note à note + CD + rebuild partiel
Simple, coût ≈ CD. Fallback.

### Variante B — Compromis 12 notes (strict)
Seulement si couplages démontrés. Coût ~2200 évals par compromis. **Non testée en §14.**

### Variante C — Carte complète à chaque cycle
Baseline (~10000 évals/cycle). **Non testée en §14.**

### Ordre de priorité (v1.6)

1. **A+** depuis **C1 ou C3**, sweepOrder ∈ {O1, O5b} — **P1 (validée §0 + §14.1)**
2. **VarC1** (move 1 note) — **P1 (spec v1.6)**, à tester §14 complémentaire
3. **VarC-12** (bloc 12 + annulation) — **P1 (spec v1.6)**, à tester §14 complémentaire
4. **D** — fallback
5. **B** — si couplages démontrés (non testé)
6. **C** — baseline (non testé)

---

## 7.1 Ordres de sweep (O1–O5)

| Ordre | Définition | Statut |
| :--- | :--- | :--- |
| **O1** | A4 oscillation : `A4−1, A4+1, A4−2, A4+2, …` + retour | Défaut actuel |
| **O2** | Reverse de O1 | 2ᵉ sweep alterné |
| **O3** | Cascade harmonique (§3.1) | **OFF par défaut (v1.6)** |
| **O4** | Par confiance `C_k` desc | À spécifier |
| **O5a** | A4 → aigus → graves + retour | Alternative |
| **O5b** | Break → aigus → graves + retour | **Multi-start avec O1 (§7.2)** |
| **O5-naïf** | `0 → N−1` | Banc d'essai seulement |

**O5b** : `break = mNumberOfBassKeys` (première corde nue, inclus dans le treble).

```
Sweep 1 : break, break+1, …, N−1,   break−1, break−2, …, 0
Sweep 2 : break−1, break−2, …, 0,   break, break+1, …, N−1
```

**Verdict §14.1** : O1 gagne sur CD pure (3/4), O5b sur A+ (3/4) — **pas de gagnant tranché**. O5b décroche les meilleurs absolus (`6,77643`, `6,79627`). Les durées n'étant pas consignées dans ce tableau, aucune conclusion de vitesse n'est tirée. Le multi-start est étayé pour CD pure et A+ ; son extension à VarC-12 reste à vérifier.

---

## 7.2 Multi-start sur ordre (O1 / O5b) — **résultats comparatifs §14.1**

**Décision v1.7** : garder O1 et O5b comme ordres candidats ; les données ne justifient pas de basculer vers O5b seul.

**Stratégie multi-start candidate (v1.7)** :

```
Pour candidat ∈ {C1, C3} :
    Pour variante ∈ {A+, VarC-12} :      # VarC1 à ajouter (à tester)
        Pour λ ∈ {1e-5, 2e-5} :
            Pour ordre ∈ {O1, O5b} :
                run (cascade OFF par défaut)
Pour chaque λ séparément, garder le min(J_final)
```

→ **16 runs** (2 candidats × 2 variantes × 2 λ × 2 ordres). Cascade OFF par défaut. Le résultat est un meilleur candidat distinct pour chaque λ ; les valeurs de `J` entre λ différents ne sont pas comparées.

**Note** : VarC1 n'est pas dans les 16 runs (à tester en §14 complémentaire). Si VarC1 validée, passer à **24 runs** (3 variantes × 2 × 2 × 2).

**Early stopping** : **NON**.

**Ordre des combos** (déterministe) : candidat (`C1→C3`), variante (`A+→VarC-12`), λ (`1e-5→2e-5`), ordre (`O1→O5b`).

**Tie-break** : `J_final` égal (tol 1e-10) → premier dans l'ordre.

**Journalisation** : `(candidat, variante, λ, ordre, cascade, J_final, H, R_Break)`.

**Meilleurs résultats observés sur Gaveau** (par λ ; d'après §14.1) :
- **Meilleur absolu λ = 1e-5** : `6,77643` (C1 + A+ + O5b)
- **Meilleur absolu λ = 2e-5** : `6,79627` (C1 + A+ + O5b)

---

## 8. Méthodes dérivables de la carte

| Méthode | Dérivation | Priorité |
| :--- | :--- | :--- |
| **M1** Best-first search | Top-k par `Δ_k` | P1 |
| **M2** Multi-start rugueux | `N_min_prom > 1`, acceptation §4 | P1 |
| **M3** Blocs par corrélation | Graphe d'adjacence → blocs empiriques | P1 |
| **M4** Flat-key R_Break | `R_k < seuil`, λ tiebreaker | P1 |
| **M5** Boundary expansion | `edge = int` → élargir W | P1 |
| **M6** Fenêtre par confiance | `W ∝ 1/C_k` | P2 |
| **M7** Batch move avec vérification | Move 12, vérifier chaque | P2 |
| **M8** Tie-break par carte | `J` égal → distance au min | P2 |
| **M9** Landscape fingerprint | `(N_min_prom, R_k, κ_k)` → anomalies | P3 |
| **M10** Carte 2D pour partition | Scan 2D (F3, A3) → C4 | P3 |

**O3 = cascade** (§3.1) : mécanisme transverse, OFF par défaut.

---

## 9. Coût/bénéfice (V1.6)

**Bénéfice** : diagnostic, multi-start (candidat + ordre + variante), flat-valley R_Break, graphe d'adjacence M3, cascade harmonique (optionnelle), **validé §0 + §14**.

**Coût** :
- Carte : ~5368 évals
- Rebuild partiel : ~600-1800
- Cascade : OFF par défaut (0 coût) ; ON = ×1,45 sur CD pure, ×1,03–1,34 sur A+
- **Stratégie candidate v1.7** : 16 runs × environ 2× CD = ~32× CD unitaire selon l'estimation A+. Ce coût doit être mesuré et confronté au budget total de calcul ; il n'est pas qualifié de négligeable.

**Verdict** : complément validé, P1.

---

## 10. Critère de succès — ATTEINT (§0 + §14)

**§0** : `J_final(carte) < min(J_final(candidats)) − dispersion_inter_candidats`, 4/5 régimes.

**§14** : O1 et O5b produisent des minima différents ; A+ combinée à O5b donne les meilleurs résultats Gaveau consignés. La stratégie multi-start est étayée pour CD pure et A+, mais pas encore pour VarC-12. Cascade OFF par défaut, ON uniquement en CD pure à λ=1e-5.

---

## 11. Points ouverts

1. ~~Test préalable (§0)~~ — **RÉSOLU v1.3**
2. ~~Choix de la variante~~ — **A+ P1, VarC1 P1, VarC-12 P1, D fallback (v1.6)**
3. Formule de `Δ_k` — `J(position) − min(J_map[k])`
4. Seuils de classification (`ε_R`, `ε_κ`, `α`) — à calibrer Lot 0
5. Taille `top-k` (`k=12`) — à valider
6. Compromis 12 (B) — algorithme exact
7. Graphe d'adjacence — formule supports de bins exacte
8. ~~Interaction ordres de sweep~~ — **résultats O1/O5b consignés §14.1 ; pas de gagnant unique**
9. Interaction λ / R_Break — basculement CD pur / flat-key R_Break
10. M3 blocs empiriques — remplace paires octave/quinte niveau 2 ?
11. Carte vs construction 3.9 — a priori non (complément)
12. Ordres de construction CO1–CO5 — hors périmètre
13. ~~Test §0~~ — **RÉSOLU v1.3**
14. ~~Variante `VarC1` — À CLARIFIER~~ — **RÉSOLU v1.6** (spec Gemini intégrée §7)
15. **Stratégie multi-start** — 16 runs restent une proposition ; VarC-12 n'est pas testée dans la matrice O1/O5b et le coût complet doit être mesuré.
16. ~~Test O1 vs O5b~~ — **RÉSOLU §14.1** : les ordres atteignent des résultats distincts ; aucun gagnant unique.
17. ~~Test cascade vs sensibilité~~ — **RÉSOLU §14.2** : OFF défaut, ON optionnel CD pure λ=1e-5
18. ~~Test cascade + A+~~ — **RÉSOLU §14.3** : abandon par défaut
19. ~~VarC1 vs A+~~ — **RÉSOLU v1.6** : specs distinctes (VarC1 = 1 move, A+ = séquentiel)
20. **VarC1 et VarC-12 non testés en §14** : à tester sur 2ᵉ piano (ou complément Gaveau) avant activation. Actuellement specs v1.6 mais **pas de validation comparative**.
21. **2ᵉ piano** : à faire (§8 Sous-CDC 3.9 bis) — le Gaveau seul ne suffit pas.
22. **Cascade sur CD pure λ=1e-5** : option validée §14.2 (gain 4/4). À documenter dans le CDC §2.3 comme option `cascadeOffsets = [12, 7, 19, 4]` (défaut OFF).

---

## 12. Déterminisme

- Tie-break `Δ_k` : indice le plus bas (tol 1e-12)
- Ordre des moves : tri `Δ_k` desc, tie-break indice
- Blocs (M3) : ordre par indice de touche min du bloc
- Multi-start M2 : minima par `J_map` croissant, puis `p_min` croissant
- Rebuild partiel : ensemble affecté trié indice croissant
- Ordres de sweep O1–O5 : déterministes
- **Cascade** : ordre fixe des offsets `[+12, −12, +7, −7, +19, −19, +4, −4]` ; OFF par défaut
- **Multi-start production (16 runs)** : ordre fixe `(C1→C3) × (A+→VarC-12) × (1e-5→2e-5) × (O1→O5b)` ; cascade OFF ; tie-break par ordre du tuple
- **VarC1** : déplacement de `map[0]` seul (tie-break indice) ; pas de Top-12
- **VarC-12** : Top-12 en bloc (ordre `Δ_k` desc, tie-break indice) ; annulation si `J` augmente ; repli sur `map[0]`

---

## 13. Résultats banc Gaveau — v1.3 (§0 CLOSED)

Conditions : Gaveau 85 touches, `.ept` réel, clean+SPLA, CD ±15c→±2,5c, tolérance C13, **ordre O1**.

### Tableau 1 — CD pure depuis C0 (dispersion)

| λ | CD(C0) | CD(C1) | CD(C2) | CD(C3) | Dispersion |
| :--- | ---: | ---: | ---: | ---: | ---: |
| 0 | 6,75079 | 6,76269 | 6,75837 | 6,75986 | 0,01190 |
| 1e-5 | 6,81706 | 6,79255 | 6,79094 | 6,78545 | 0,03161 |
| 2e-5 | 6,84168 | 6,79982 | 6,80541 | 6,80322 | 0,04187 |
| 5e-5 | 6,85013 | 6,82174 | 6,82447 | 6,82296 | 0,02839 |
| 1e-4 | 6,86295 | 6,83281 | 6,83432 | 6,83313 | 0,03014 |

### Tableau 2 — Carte 3.3 ter depuis C1 et C3

| λ | Départ | CD (±15c) | A+ (Δ) | VarC1 (Δ) | VarC-12 (Δ) |
| :--- | :--- | ---: | ---: | ---: | ---: |
| 0 | C1 | 6,76269 | 6,75857 (−0,0041) | 6,75519 (−0,0075) | 6,74809 (−0,0146) |
| 0 | C3 | 6,75986 | 6,75095 (−0,0089) | 6,74813 (−0,0117) | 6,75137 (−0,0085) |
| 1e-5 | C1 | 6,79255 | 6,77648 (−0,0161) | 6,77655 (−0,0160) | 6,78411 (−0,0084) |
| 1e-5 | C3 | 6,78545 | 6,78523 (−0,0002) | 6,77699 (−0,0085) | 6,78425 (−0,0012) |
| 2e-5 | C1 | 6,79982 | 6,79823 (−0,0016) | 6,80118 (+0,0014) | 6,80186 (+0,0021) |
| 2e-5 | C3 | 6,80322 | 6,80313 (−0,0001) | 6,79676 (−0,0065) | 6,80072 (−0,0025) |
| 5e-5 | C1 | 6,82174 | 6,82041 (−0,0013) | 6,83223 (+0,0105) | 6,82313 (+0,0014) |
| 5e-5 | C3 | 6,82296 | 6,81924 (−0,0037) | 6,81972 (−0,0032) | 6,82469 (+0,0017) |
| 1e-4 | C1 | 6,83281 | 6,83885 (+0,0061) | 6,83293 (+0,0001) | 6,83297 (+0,0002) |
| 1e-4 | C3 | 6,83313 | 6,83278 (−0,0004) | 6,83307 (−0,0001) | 6,83320 (+0,0001) |

### Tableau 3 — Comparaison décisive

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

### 14.1 O1 vs O5b (cascade OFF) — **multi-start confirmé**

| Cand. | λ | Méth. | J (O1) | J (O5b) | Δ (O5b−O1) | Meilleur |
| :--- | :--- | :--- | ---: | ---: | ---: | :--- |
| C1 | 1e-5 | CD | 6,79255 | 6,79396 | +0,00141 | O1 |
| C1 | 1e-5 | A+ | 6,77648 | **6,77643** | −0,00005 | O5b |
| C1 | 2e-5 | CD | 6,79982 | 6,80619 | +0,00637 | O1 |
| C1 | 2e-5 | A+ | 6,79823 | **6,79627** | −0,00196 | O5b |
| C3 | 1e-5 | CD | 6,78545 | 6,79013 | +0,00469 | O1 |
| C3 | 1e-5 | A+ | 6,78523 | 6,78421 | −0,00102 | O5b |
| C3 | 2e-5 | CD | 6,80322 | 6,79667 | −0,00656 | O5b |
| C3 | 2e-5 | A+ | 6,80313 | 6,80314 | +0,00001 | quasi égal |

**Verdict** : O1 gagne CD (3/4), O5b gagne A+ (3/4) — **pas tranché**. O5b décroche les meilleurs absolus consignés ; les durées n'ont pas été mesurées ou rapportées ici.

### 14.2 Cascade OFF vs ON sur CD pure — **OFF défaut, ON optionnel**

| Cand. | λ | Ordre | J (OFF) | J (ON) | Δ | Évals ratio | Cascade |
| :--- | :--- | :--- | ---: | ---: | ---: | ---: | ---: |
| C1 | 1e-5 | O1 | 6,79255 | **6,77939** | **−0,01316** | ×1,89 | 778 |
| C1 | 1e-5 | O5b | 6,79396 | 6,79012 | −0,00384 | ×1,43 | 417 |
| C1 | 2e-5 | O1 | 6,79982 | 6,80451 | +0,00470 | ×1,99 | 527 |
| C1 | 2e-5 | O5b | 6,80619 | 6,80182 | −0,00437 | ×1,92 | 666 |
| C3 | 1e-5 | O1 | 6,78545 | 6,78011 | −0,00533 | ×1,39 | 512 |
| C3 | 1e-5 | O5b | 6,79013 | 6,78668 | −0,00345 | ×1,46 | 659 |
| C3 | 2e-5 | O1 | 6,80322 | 6,80087 | −0,00235 | ×0,77 | 324 |
| C3 | 2e-5 | O5b | 6,79667 | 6,80748 | +0,01081 | ×0,74 | 381 |

**Verdict** : gagne 6/8, **4/4 à λ=1e-5** (jusqu'à −0,01316), **instable à λ=2e-5**. **→ OFF par défaut, ON optionnel sur CD pure λ=1e-5.**

### 14.3 Cascade OFF vs ON sur A+ — **abandon par défaut**

| Cand. | λ | Ordre | J (OFF) | J (ON) | Δ |
| :--- | :--- | :--- | ---: | ---: | ---: |
| C1 | 1e-5 | O1 | 6,77648 | 6,77645 | −0,00003 |
| C1 | 1e-5 | O5b | 6,77643 | 6,77632 | −0,00011 |
| C1 | 2e-5 | O1 | 6,79823 | 6,79676 | −0,00147 |
| C1 | 2e-5 | O5b | 6,79627 | 6,79583 | −0,00044 |
| C3 | 1e-5 | O1 | 6,78523 | 6,78511 | −0,00012 |
| C3 | 1e-5 | O5b | 6,78421 | 6,78511 | +0,00090 |
| C3 | 2e-5 | O1 | 6,80313 | 6,80191 | −0,00122 |
| C3 | 2e-5 | O5b | 6,80314 | 6,80326 | +0,00012 |

**Verdict** : écarts −0,00147 à +0,00090, **< dispersion** (0,0056–0,0071), ×1,03–1,34 d'évals. **→ Abandon par défaut dans A+.**

---

## 15. Stratégie candidate de production (v1.7, validation incomplète)

**Configuration candidate, à valider** :

```
Multi-start 16 runs :
  Candidat ∈ {C1, C3}
  Variante ∈ {A+, VarC-12}        # VarC1 à ajouter (à tester)
  λ ∈ {1e-5, 2e-5}
  Ordre ∈ {O1, O5b}
  Cascade = OFF (défaut)
Pour chaque λ séparément, garder le min(J_final)
```

Les `J_final` calculés avec des λ différents ne sont pas comparables directement, car la fonction objectif change. La configuration doit choisir λ avant le classement ; si les deux valeurs sont explorées, conserver le meilleur candidat séparément pour chaque λ et ne pas les classer automatiquement l'un contre l'autre.

**Cascade** : OFF par défaut. Activable sur CD pure λ=1e-5 (`cascadeOffsets = [12, 7, 19, 4]`) — option validée §14.2 (gain 4/4 à λ=1e-5, jusqu'à −0,01316). **Ne pas activer par défaut.**

**Meilleurs absolus observés sur Gaveau** :
- λ=1e-5 : `6,77643` (C1 + A+ + O5b, cascade OFF)
- λ=2e-5 : `6,79627` (C1 + A+ + O5b, cascade OFF)

**Lacunes à combler** :
- **VarC1** non testé en §14 (spec v1.6, à tester)
- **VarC-12** non testé en §14 (spec v1.6, à tester)
- **2ᵉ piano** : à faire (Sous-CDC 3.9 bis §8)

---

**Statut** : évolution P1. O1/O5b et A+ ont des résultats comparatifs sur Gaveau ; VarC-12 n'est pas testée dans cette matrice et la validation multi-pianos manque. Les 16 runs constituent une stratégie candidate à implémenter après mesure de coût, pas une stratégie déjà validée dans son ensemble.

**Prochaine étape** : implémenter les variantes A+ / VarC1 / VarC-12 dans `entropyminimizerv2.cpp` avec le graphe d'adjacence, cascade OFF par défaut, multi-start 16 runs (24 si VarC1 validée). Tester sur 2ᵉ piano.
