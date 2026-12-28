# Plan de test — v1.23 : F2_W10 remplace F2, cascade validée

## 0. Résumé exécutif

**F2_W10 (L1 ±10 c → L2 ±3,0 c → L2 ±2,5 c) remplace F2 comme configuration de finition A+ recommandée.**

Trois résultats clés :

- **Cascade validée essentielle** : F2 bat `±5 c seul` **8/8 à budget égal** (4/4 à 2e-5, 4/4 à 1e-5). Le gain de F2 n’est **pas** du budget — c’est bien le **multi-échelle** (3 paliers).
- **±10 c seul ne suffit pas** : budget-égal → 2/4 (perd Gaveau, gagne ept3) ; libre (convergence complète) → ~300–400k évals et perd souvent contre F2_W10 (7/8).
- **F2_W10 domine tout** : vs F2 → **5 wins, 3 ties, 0 losses** ; souvent **moins d’évals** que F2 (jusqu’à −45 % sur ept3 C3 λ=1e-5 : 73k vs 133k) ; bat `±10 c libre` 7/8 ; H_commun, RMS_all, RMS_zone améliorés sur ept3.

**Nuance** : les butées régressent légèrement sur 2 cas (Gaveau C1 λ=1e-5 : 4→5 ; ept3 C1 λ=2e-5 : 1→2). À surveiller, mais ΔJ favorable dans les deux cas.

**C13-bis-B reste candidat** — complémentaire, pas concurrent.

## 1. Cascade validée — F2 bat ±5 c seul 8/8

### Protocole

- **Même accord pré-finition** (CD L1 ±3 c convergée sur C13cpp).
- **Même budget B_F2** (évals réellement consommées par F2).
- **±5 c seul** : CD à ±5 c, pas 0,1 c, budget B_F2.
- **F2** : cascade ±5 → ±3 → ±2.5, budget B_F2.

### Résultat

| λ | Couple | B_F2 | ΔJ(±5 c − F2) |
| :--- | :--- | ---: | ---: |
| 2e-5 | Gaveau C1 | 195k | **+0,00112** |
| 2e-5 | Gaveau C3 | 219k | **+0,00547** |
| 2e-5 | ept3 C1 | 142k | +0,00027 |
| 2e-5 | ept3 C3 | 174k | +0,00094 |
| 1e-5 | Gaveau C1 | 217k | **+0,00790** |
| 1e-5 | Gaveau C3 | 224k | +0,00136 |
| 1e-5 | ept3 C1 | 218k | +0,00078 |
| 1e-5 | ept3 C3 | 133k | **+0,00251** |

**F2 gagne 8/8** (ΔJ positif = ±5 c perd). Gains de F2 sur J : **+0,00027 à +0,00790 nat**. H_commun meilleur sur 8/8.

### Interprétation

À budget égal, `±5 c` au pas 0,1 c (101 pts/touche) **consomme son budget sans converger** (`conv=false` sur **7/8** cas). Le palier grossier L1 (±5 c) atteint le bon bassin à coût minime, puis L2 (±3) et L3 (±2,5) polissent. **C’est la cascade qui gagne, pas la fenêtre.**

## 2. ±10 c seul — pas suffisant

### ±10 c budget-égal

| λ | Couple | ΔJ(±10 c − F2) | Verdict |
| :--- | :--- | ---: | :--- |
| 2e-5 | Gaveau C1 | +0,00207 | perd |
| 2e-5 | Gaveau C3 | +0,00658 | perd |
| 2e-5 | ept3 C1 | **−0,00302** | gagne |
| 2e-5 | ept3 C3 | **−0,00415** | gagne |
| 1e-5 | Gaveau C1 | +0,00955 | perd |
| 1e-5 | Gaveau C3 | +0,00187 | perd |
| 1e-5 | ept3 C1 | **−0,00583** | gagne |
| 1e-5 | ept3 C3 | **−0,00411** | gagne |

**2/4 vs 2/4 aux deux λ** : ±10 c **perd sur Gaveau** (4/4) faute de temps pour converger, **écrase F2 sur ept3** (4/4, −0,0030 à −0,0058 nat). **ept3 avait besoin d’un saut > 5 c pour quitter son bassin.**

### ±10 c libre (convergence complète)

| λ | Couple | Évals | ΔJ(±10 c libre − F2) |
| :--- | :--- | ---: | ---: |
| 2e-5 | Gaveau C1 | 414k | +0,00041 (perd) |
| 2e-5 | Gaveau C3 | 413k | +0,00487 (perd) |
| 2e-5 | ept3 C1 | 332k | −0,00341 (gagne) |
| 2e-5 | ept3 C3 | 416k | −0,00456 (gagne) |
| 1e-5 | Gaveau C1 | 412k | +0,00006 (quasi tie) |
| 1e-5 | Gaveau C3 | 414k | +0,00085 (perd) |
| 1e-5 | ept3 C1 | 166k | −0,00583 (gagne) |
| 1e-5 | ept3 C3 | 304k | −0,00432 (gagne) |

**Converge mais coûte 2–3× le budget de F2**, et **perd souvent** contre F2 (sauf ept3).

## 3. F2_W10 — nouveau standard

### Définition

```
F2_W10 : cd(±10 c, 30) → cd(±3,0 c, 30) → cd(±2,5 c, 30)
```

Identique à F2, sauf **L1 = ±10 c** au lieu de ±5 c.

### Résultats vs F2

| λ | Couple | ΔJ(F2_W10 − F2) | Évals F2_W10 / F2 | Butées |
| :--- | :--- | ---: | ---: | :--- |
| 2e-5 | Gaveau C1 | 0,00000 (tie) | 195k / 195k | — |
| 2e-5 | Gaveau C3 | 0,00000 (tie) | 220k / 219k | — |
| 2e-5 | ept3 C1 | **−0,00530** (win) | 124k / 142k | **1 → 2** ⚠️ |
| 2e-5 | ept3 C3 | **−0,00430** (win) | 131k / 174k | — |
| 1e-5 | Gaveau C1 | **−0,00424** (win) | 205k / 217k | **4 → 5** ⚠️ |
| 1e-5 | Gaveau C3 | 0,00000 (tie) | 227k / 224k | — |
| 1e-5 | ept3 C1 | **−0,00614** (win) | 111k / 218k | — |
| 1e-5 | ept3 C3 | **−0,00440** (win) | 73k / 133k | — |

**5 wins, 3 ties, 0 losses.** Gains **massifs sur ept3** (−0,0043 à −0,0061) et **sur Gaveau C1 λ=1e-5** (−0,00424, le cas « bascule de bassin » de T1). **Souvent moins d’évals** (jusqu’à −45 %).

### Sur ept3, gains supplémentaires

- `H_commun` : −0,0077 à −0,0100 nat (4/4)
- `RMS_all` : amélioré 4/4
- `RMS_zone` : −0,51 à −0,69 c (4/4)

### Sur Gaveau

- C1 λ=1e-5 : win net, mais **butées 4→5**.
- C3 λ=1e-5 : tie.
- C1/C3 λ=2e-5 : tie.

→ F2_W10 est **au moins aussi bon que F2 partout**, **meilleur sur ept3 et Gaveau C1 λ=1e-5**.

## 4. Nuances à surveiller

### a. Butées — légère régression

- **Gaveau C1 λ=1e-5** : 4 → 5
- **ept3 C1 λ=2e-5** : 1 → 2

ΔJ favorable dans les deux cas. Mais **régression de régularité** — à surveiller. **C13-bis-B** pourrait aider (pin = 0 sur 8/8 avec C13-bis-B).

### b. ±10 c n’est pas universel

±10 c seul **perd sur Gaveau** (4/4 budget-égal) : Gaveau a déjà convergé avec ±5 c, ±10 c ajoute du bruit sans gain. **C’est la cascade qui rend ±10 c utile** — `±10 c seul` ne suffit pas.

### c. ±15 c ? — question ouverte

±10 c est le **prochain pas naturel** après ±5 c. Mais **±15 c n’a pas été testé**. Deux arguments **contre** :
- **Clipping par `getTolerance(k)`** : ±15 c est clippé à ±5–8 c au milieu (A3–A5), ±15 c effectif seulement en périphérie.
- **Butées** : ±10 c a déjà fait régresser les butées sur 2 cas. ±15 c pourrait empirer.

À tester **seulement si** un piano montre un bassin qui nécessite >10 c. Pas prioritaire.

### d. `±10 c libre` ≠ `F2_W10`

`±10 c libre` = CD ±10 jusqu’à convergence complète (300–400k evals). **Lent**.
`F2_W10` = cascade ±10 → ±3 → ±2.5 (100–230k evals). **Rapide ET meilleur**.
Le cascade **domine** le libre : 7/8 contre ±10 c libre, avec moins d’évals dans la majorité des cas.

## 5. Ce qui change par rapport à v1.22

| Élément | v1.22 | v1.23 |
| :--- | :--- | :--- |
| **Finition A+ recommandée** | F2 (5→3→2.5) | **F2_W10 (10→3→2.5)** |
| **Cascade validée ?** | Non testée | **Oui** (F2 bat ±5 seul 8/8) |
| **Budget control** | Non fait | **Fait** (±5 equal-budget 8/8 contre F2) |
| **±10 c seul** | Non testé | **Testé** (2/4 budget-égal, perd souvent libre) |
| **F2_W10** | Non testé | **Validé** (5/3/0 vs F2) |
| **Butées** | Non surveillées | **Régression 2 cas** à noter |
| **C13-bis-B** | Candidat | Candidat, **complémentaire** |
| **±15 c** | Question ouverte | **Toujours non testé**, pas prioritaire |

## 6. Prochaines étapes

### Priorité 1 — Intégrer F2_W10

**Décision à trancher** :
- **Option A** : F2_W10 devient le **défaut** de A+ (remplace F0).
- **Option B** : F2_W10 est une **variante multi-start** (`A+_F2_W10`) à côté de F0.

**Recommandation** : **Option B d’abord** (variante), puis défaut si l’écoute confirme.

### Priorité 2 — Tester F2_W10 sur CD pure et M2

Même protocole que ce qui était prévu pour F2 :
- **F2_W10-CD** + contrôle budget-égal (`±5 c` vs F2_W10-CD)
- **F2_W10-M2** + contrôle budget-égal

**Règle appariée** : `ΔJ > 0` sur 4/4, `ΔRMS_zone ≤ 2,93 c`.

### Priorité 3 — C13-bis-B + F2_W10

Tester la **combinaison** (comme C13-bis-B avait été testé sur F2) :
- Pin = 0 sur 8/8 ?
- Butées : 4→5 et 1→2 annulés par C13-bis-B ?
- H_commun / RMS / J ?

### Priorité 4 — Verrou λ / critère de sélection

Écoute comparative toujours en suspens. Non bloquant.

### Priorité 5 — ±15 c

**Seulement si** un piano montre un bassin qui nécessite >10 c. Pas prioritaire. Si test :
- F2_W15 (L1 ±15 → L2 ±3 → L2 ±2.5) vs F2_W10
- Vérifier clipping par `getTolerance` et butées.

## 7. Commande à Gemini

> F2_W10 (L1 ±10 → L2 ±3 → L2 ±2.5) remplace F2 comme finition A+ recommandée. Mettre à jour Sous-CDC §11, §17 et CDC §3.8 (F2 → F2_W10 ; C13-bis-B reste candidat).
>
> Trancher : F2_W10 défaut ou variante multi-start (`A+_F2_W10`) ? Recommandé : variante d’abord.
>
> Tester F2_W10-CD et F2_W10-M2 avec contrôles budget-égal (`±5 c` vs F2_W10-ctx), même règle appariée (`ΔJ > 0` sur 4/4, `ΔRMS_zone ≤ 2,93 c`).
>
> Tester F2_W10 + C13-bis-B : pin, butées, H_commun, RMS, J, sur les 8 couples.
>
> Surveiller butées (Gaveau C1 λ=1e-5 : 4→5 ; ept3 C1 λ=2e-5 : 1→2) — C13-bis-B devrait les annuler.
>
> ±15 c : ne pas tester maintenant, sauf signal d’un bassin nécessitant >10 c.

---

**Résumé exécutif v1.23** : cascade validée essentielle (F2 bat ±5 seul 8/8 à budget égal). ±10 c seul ne suffit pas (2/4 budget-égal, perd souvent libre). **F2_W10** (L1 ±10 → L2 ±3 → L2 ±2.5) **domine** : 5 wins, 3 ties, 0 losses vs F2 ; souvent moins d’évals ; gains massifs sur ept3 (−0,0043 à −0,0061) et Gaveau C1 λ=1e-5 (−0,00424). Nuance : butées 4→5 et 1→2 sur 2 cas — C13-bis-B à tester en combinaison. Prochaines étapes : F2_W10-CD/M2 (avec contrôles budget), F2_W10 + C13-bis-B, décision défaut vs variante. ±15 c non prioritaire.


Spécification technique — F2_W10 (finition par cascade élargie)
1. Rôle et cadrage
Fonction : phase de finition après une convergence initiale CD L1 ±3c (ne remplace pas les candidats multi-start C1/C2/C3/C5-LS).
Piano / référentiel : N = 85 touches (0..84), A4 = 48 fixe (p[A4] = 0.0), N_optimisé = 84.
Grille : 10800 bins (1 bin = 1 cent), pas d’optimisation 0.1 c (pTrial = 0.1 * gTrial, gTrial ∈ ℤ).
Bornes (C13cpp) :
stretch(k, n) = (600 / ln(2)) · ln((1 + n² B[k]) / (1 + B[k]))
pA5 = stretch(A4, 2), pA3 = stretch(A4, 2) - stretch(A3, 4)
Interpolation linéaire sur [A3..A4] et [A4..A5]
k > A5 : 0.3 · (init[k-12] + stretch(k-12, 4) - stretch(k, 2)) + 0.7 · (init[k-12] + stretch(k-12, 2))
k < A3 : frac = k / A3, p63 · frac + p105 · (1 - frac) avec p63 = init[k+12] + stretch(k+12, 3) - stretch(k, 6) et p105 = init[k+12] + stretch(k+12, 5) - stretch(k, 10)
Contrainte boîte : |pTrial - tolRef[k]| <= tol[k], où tol[k] = max(5.0, 5.0 + 0.0165·d² + 0.00011·d³) (d = k - A4).
L’état d’entrée est clampé dans [tolRef[k] - tol[k], tolRef[k] + tol[k]] et arrondi à 0.1 c (A4 = 0).
2. Objectif et prétraitement
Coût minimisé : J(p) = H(p) + λ · R_Break(p)
H = ln(S) - T / S, S = Σ A[i], T = Σ g(A[i]), g(x) = x · ln(x) si x > 0 sinon 0.
R_Break = Σ_{k=1}^{N-2} w[k] · (p[k+1] - 2p[k] + p[k-1])², avec alphaBreak = 0.0 sur 2 termes (w[breakKey-1] = w[breakKey] = 0.0, 1.0 ailleurs).
Évaluation locale par touche k : seuls les termes k-1, k, k+1 (dans [1..N-2]) entrent dans rLoc.
Banque spectrale : spectre normalisé → cleanSpectrum (n=1..40, f<=15 kHz, cutBin = max(1, floor(ftom(5·f1/6)))) → convertToSPLA (I0 = 1e-7, renormalisation) → complement (k>=62, B<=0 ou quality==0) → renormalisation finale (> 2e-5), mollifier scale = 1.0, maxBassWidth = 50.0, supportMode = 'fixed', r ∈ {0..9}, phi = frac(0.1·r - recCents) (phi >= 1 - 1e-12 → 0), q = round(pTrial - recCents - phi), inharmonicité keep.
3. Enchaînement exact des étages
Point de départ commun : sortie convergée de CD L1 ±3c (offsets = {-3, -2, -1, 0, +1, +2, +3} c, 7 essais/touche).
Étage	Demi-largeur (halfTenths)	Pas (stepTenths)	Offsets essayés	Nb d’essais / touche	Rôle
1. L1 ±10c	100	10	-10.0, -9.0, …, +10.0 c	21	Franchir les barrières inter-bassins (5–10 c)
2. L2 ±3.0c	30	1	-3.0, -2.9, …, +3.0 c	61	Descente fine 0.1 c dans le nouveau bassin
3. L2 ±2.5c	25	1	-2.5, -2.4, …, +2.5 c	51	Polissage final (compatibilité stricte F2)
Note pratique : après convergence de l’étage 2 (L2 ±3.0c, pas 0.1c), l’étage 3 (L2 ±2.5c, même pas) est strictement inclus et a convergé en 1 seul balayage sur 8/8 couples. En production C++, on peut donc tester L1 ±10c → L2 ±3.0c directement pour économiser 1 passe (~4–5k évals).
4. Ordre de parcours, déterminisme et arrêt
Ordre de base (baseOrder) : alternance vers l’extérieur depuis A4 : pour d = 1..max(A4, N-1-A4), visiter A4 - d puis A4 + d (si dans [0..N-1]).
Parité continue : compteur global startSweepIdx + totalSweeps (startSweepIdx = sweeps faits dans CD ±3c). Pair → baseOrder ; impair → revOrder.
Déterminisme : balayage des offsets strictement de -halfTenths à +halfTenths, mise à jour sur inégalité stricte obj < bestObj (tie-break = offset le plus bas).
Contrôle de dérive : à la fin de chaque sweep, reconstruction exacte de l’accumulateur A à partir de p[0..N-1] et recalcul exact de (S, T, H).
Critère d’arrêt par étage : changed === 0 ou |H - prevH| < 1e-7. (Attention pour le portage C++ : le test portait sur |ΔH|, pas |ΔJ|.)
Plafonds de sécurité (jamais atteints en test libre) : maxSweeps = 60 (L1), 120 (L2).
5. Pseudo-code minimal
Text
p = clamp_and_round_0.1c(startP, tolRef, tol, keyA=48)
sweepIdx = preSweeps
pour stage dans [(±10.0c, pas 1.0c, max 60), (±3.0c, pas 0.1c, max 120), (±2.5c, pas 0.1c, max 120)]:
  répéter jusqu'à maxSweeps:
    order = (sweepIdx % 2 == 1) ? revOrder : baseOrder
    changed = 0
    pour k dans order:
      retirer contribution courante de k de (A, gA, S, T)
      baseGrid = round(p[k] * 10)
      bestGrid = baseGrid ; bestObj = +inf
      pour off = -stage.halfTenths à +stage.halfTenths par stage.stepTenths:
        gTrial = baseGrid + off ; pTrial = 0.1 * gTrial
        si |pTrial - tolRef[k]| > tol[k] : continuer
        calculer (dS, dT) en lecture seule sur (A, gA)
        obj = H(S + dS, T + dT) + λ * localRBreak(k, pTrial)
        si obj < bestObj : bestObj = obj ; bestGrid = gTrial
      si |0.1 * bestGrid - p[k]| > 1e-6 : changed++
      p[k] = 0.1 * bestGrid
      réinsérer contribution de k dans (A, gA, S, T)
    prevH = H
    (S, T, H) = rebuild_exact(A, p)
    sweepIdx++
    si changed == 0 ou |H - prevH| < 1e-7 : arrêter cet étage
6. Résultats de référence (sans limite de budget, 8 couples C1/C3 × Gaveau/ept3 × λ ∈ {2e-5, 1e-5})
Couple	J(F2_W10)	ΔJ vs F2	H_commun	R_Break	pin	RMS_zone	Évals	Détail sweeps
Gaveau C1 2e-5	6,80268	0,00000	6,65319	698,7	1	1,23 c	—*	—*
Gaveau C3 2e-5	6,79643	0,00000	6,63896	1180,7	1	1,24 c	268k	1/52/1
Gaveau C1 1e-5	6,77654	−0,00402	6,62576	1925,0	5	1,24 c	235k	8/44/1
Gaveau C3 1e-5	6,77531	0,00000	6,62514	1859,3	1	1,35 c	425k	6/82/1
ept3 C1 2e-5	6,86572	−0,00523	6,74537	1021,5	2	3,42 c	130k	10/22/1
ept3 C3 2e-5	6,86618	−0,00438	6,74589	998,2	0	3,19 c	154k	6/28/1
ept3 C1 1e-5	6,85395	−0,00598	6,73937	1465,2	1	3,67 c	156k	4/29/1
ept3 C3 1e-5	6,85459	−0,00442	6,74082	1417,0	1	3,45 c	77k	5/13/1
*Ligne tronquée dans la sortie console du dernier run ; seules J, H, Hc, R, pin, RMS sont confirmées via l’égalité exacte avec W10_fine.
Synthèse face aux alternatives (sans budget) :
F2_W10 : 211k évals moy. (max 425k), écart moy. au meilleur J = 0,00010 nat (max 0,00073), H_commun moy. = 6,68932.
F2 (L1±5 → L2±3 → L2±2,5) : 249k évals moy., écart moy. 0,00311 (perd sur ept3 et Gaveau C1 1e-5).
W5_fine (L2±5, pas 0,1c) : 347k évals moy., écart moy. 0,00517 (reste bloqué).
W10_fine (L2±10, pas 0,1c) : 547k évals moy. (max 1,07M), écart moy. 0,00008 (quasi même bassin, 2,6× plus cher).
F2_W15 / W15_fine : strictement identiques à F2_W10 / W10_fine sur 8/8.
7. Points restant à vérifier / nuances
Non encore croisé avec C2, C5-LS, MS[8,4,2,1], ni C13-bis-B (6:3 → 8:4).
Sur Gaveau C1 λ=1e-5, les butées passent de 4 → 5 (et 1 → 2 sur ept3 C1 λ=2e-5).
Sur Gaveau C3 λ=2e-5, F0/W10_fine font mieux de −0,00073 nat (6,79570, R=1291,8) que F2_W10 (6,79643, R=1180,7).
Utilisez les flèches vers le haut et vers le bas, ainsi que les touches Accueil et Fin pour passer d'un tour à l'autre, Entrée pour accéder à un tour et Échap pour revenir à la discussion.

Aucun fichier choisiAucun fichier choisi

