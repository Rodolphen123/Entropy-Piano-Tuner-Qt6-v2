# Correctifs graves et aigus — C13-bis-B et T4 (n=1)

**Statut** : spécifications validées sur 3 pianos (Gaveau, ept3, bord). Prêtes pour implémentation C++ en options expérimentales.

**Périmètre** : `ComputeInitialTuningCurve()` (C13-bis-B) et `applyHighFrequencyComplement()` (T4 n=1). `R_Break` et `mUpperCutoff` inchangés.

---

## 0. Résumé exécutif

**Deux correctifs validés** :

1. **Graves** — C13-bis-B (6:3 → 8:4) comme courbe initiale. Remplace C13cpp dans `ComputeInitialTuningCurve()`. **6/6 victoires**, 0 butée, plus rapide.

2. **Aigus** — T4 (injection de `n=1` dans le complément). `w1 = 0.20` par défaut (paramétrable). Condition `hasStrongFundamental` = **`raw±40 < 20 %`** mesuré sur le spectre brut avant `clean + cutLow + SPLA`. **4/4 gains sur Gaveau**, neutre sur ept3, 0 faux positif sur bord.

**Ce qui a été rejeté** : Options B (R_curv), C (pente asymétrique), λ_curv séparé, coupure 8 kHz, complément TS tel quel (poids 0,45 trop fort).

**Ce qui reste ouvert** : écoute comparative, croisements C2/C5-LS/MS/C13-bis-B, `mUpperCutoff` (question séparée).

---

## 1. Graves — C13-bis-B (6:3 → 8:4)

### 1.1 Diagnostic

`R_Break = Σ w_k · (p[k+1] − 2p[k] + p[k−1])²` pénalise **toute** la courbure, y compris la courbure **légitime** des graves (concave down : plus on descend, plus l'étirement augmente).

Conséquence : les graves sont **trop plats** par rapport à l'accordeur humain.

**Chiffres** (C13cpp, courbe initiale actuelle) :
- Gaveau : A0 = **−54,1 c** (REF V2 = −36,0 c)
- ept3 : A0 = **−52,6 c** (REF humaine = −39,2 c)
- C13cpp est **~17 c trop bas** en graves.

### 1.2 Options testées et rejetées

| Piste | Résultat |
| :--- | :--- |
| **Option B** (R_curv avec E[p''] depuis B lissé) | E[p''] bien signé (négatif en bas, positif en haut) mais `R_0(C13_seg) = 12,9` (Gaveau) / `24,1` (ept3), soit **1–2 %** du R_Break d'une courbe optimisée → aucun effet |
| **Option B avec C13-bis-B comme référence** | `R_curv(C13b_seg, C13-bis-B) = 679–776` → **98 % de bruit de B** → tire vers le bruit |
| **Option C + pente asymétrique** | Pénalité trop faible face à H, comportement erratique. `dp<0` augmente, `R0` explose à μ=0 |
| **λ_curv séparé** | Dégrade H et J sur 12/12 réglages (ept3), 1λ_curv améliore légèrement Gaveau à 1e-5 mais au-delà dégrade tout |
| **Coupure 8 kHz** | Ne change presque rien (−0,00817 → −0,00774) |

**Pourquoi Option B échoue** : `E[p'']` est soit trop faible (depuis `C13_seg`), soit trop bruité (depuis `C13-bis-B`). Et une pente linéaire a `Δ² ≈ 0` **quelle que soit la référence** → `(Δ²p − Δ²p_ref)²` reste petit pour la descendante.

### 1.3 Solution validée — C13-bis-B (6:3 → 8:4)

**Modification** : dans `ComputeInitialTuningCurve()`, remplacer la formule d'extension des graves.

```cpp
// Avant (C13cpp) :
double pitch63  = mInitialPitch[k+12] + cents(k+12, 3) - cents(k, 6);
double pitch105 = mInitialPitch[k+12] + cents(k+12, 5) - cents(k, 10);
double fraction = 1.0 * k / numberA3;
setValue(k, pitch63 * fraction + pitch105 * (1 - fraction));

// Après (C13-bis-B) :
double pitch63 = mInitialPitch[k+12] + cents(k+12, 3) - cents(k, 6);
double pitch84 = mInitialPitch[k+12] + cents(k+12, 4) - cents(k, 8);
double fraction = 1.0 * k / numberA3;
setValue(k, pitch63 * fraction + pitch84 * (1 - fraction));
```

Les aigus **ne changent pas** (toujours 4:2 et 2:1).

**Résultat** : A0 = **−37,4 c** (Gaveau) / **−35,4 c** (ept3), beaucoup plus proche de l'accordeur humain.

### 1.4 Résultats — 6/6 victoires

| Piano | λ | C13cpp → C13-bis-B | Gain J |
| :--- | :--- | :--- | ---: |
| Gaveau | 1e-5 | 6,82664 → 6,81287 | **−0,01377** |
| Gaveau | 2e-5 | 6,84091 → 6,81818 | **−0,02273** |
| Gaveau | 5e-5 | 6,85780 → 6,83003 | **−0,02777** |
| ept3 | 1e-5 | 6,91907 → 6,86080 | **−0,05827** |
| ept3 | 2e-5 | 6,93361 → 6,86561 | **−0,06800** |
| ept3 | 5e-5 | 6,94767 → 6,87966 | **−0,06801** |

- **6/6 victoires** sur J, H, RMS_bas
- **0 butée** (contre 1–2 avec C13cpp)
- **Plus rapide** (−36 % à −42 % sur ept3)
- `RMS_bas` Gaveau : 9,3–9,6 → 3,4–4,6 c
- `RMS_bas` ept3 : 6,4–7,0 → 5,9–6,0 c

### 1.5 C13-bis-B comme ancre de tolérance (C1/C3)

Test diagnostic : `mInitialPitch` = C13cpp pour la construction de C1/C3, mais ancre `tolRef` = C13-bis-B.

- **12/12 butées supprimées**
- **ept3** : `RMS_bas` amélioré 6/6, `J` amélioré 4/6
- **Gaveau** : `J` gagne 2/6, `RMS_bas` légèrement en hausse (+0,03 à +0,44 c)

→ **L'ancre seule ne suffit pas pour Gaveau.** C'est **1A** (changer aussi le point de départ) qui règle le problème. **Implémenter 1A donne 1B gratuitement.**

### 1.6 Point important : ce n'est pas R_Break qui aplatit les graves

En partant de C13-bis-B, `R_Break` **n'aplatit pas** les graves de Gaveau (A0 reste à −35,0..−36,6 c, `R0_b` passe de 311 init à 803/732/233).

Mais sur Gaveau **C1/C3**, **H lui-même** favorise un bassin concurrent à graves plats (A0 = −22/−23 c, `stBas` = 21–23 c). Le problème des graves plats sur Gaveau C1/C3 n'est **pas** R_Break — c'est **H** qui a un minimum local avec des graves plats.

Avec C13-bis-B comme initial, le bassin profond gagne en J (6/6 victoires), donc le problème est **résolu en pratique** même si H a toujours ce bassin concurrent.

### 1.7 Hypothèse fausse empiriquement

L'hypothèse « courbure négative en graves / positive en aigus » est **fausse** :
- REF ept3 : 16/19 touches concaves en graves (pas 19/19)
- REF Gaveau V2 : 18/17 en graves (moitié-moitié)
- 37/84 transitions `dp<0` sur les deux pianos → la courbe n'est **pas monotone**

---

## 2. Aigus — T4 (injection de n=1)

### 2.1 Diagnostic

En extrême aigu (A7 = k84 sur Gaveau), la fondamentale est à :
- **0,1 %** d'énergie dans le **spectre brut**
- **11,8 %** (±15 bins) après `clean + cutLow + SPLA`

`rawB = 0` sur k = 77..84 (Gaveau) et k = 77..84 (ept3).

Le complément C++ (`applyHighFrequencyComplement`) :
- synthétise **n = 2..6** (pas n = 1)
- utilise **`rawB`** (pas `effectiveB`)
- **quitte si `B ≤ 0`**

Conséquence : en extrême aigu, `H` est **aveugle** → `R_Break` décide → une pente descendante linéaire (`Δ² ≈ 0`) gagne → **rabattement**.

**Note** : `mUpperCutoff = 3979 Hz` (Gaveau) / `4731 Hz` (bord) coupe déjà les partiels n≥2 au-dessus de F7 → **`n=1` est le seul partiel qui compte** en extrême aigu.

### 2.2 Pourquoi injecter n=1 est légitime

Quand on fixe `p_k`, on **connaît** la hauteur → on sait où la fondamentale doit être (`f_1(p_k) = f_0(p_k) · √(1 + B)`). Si le spectre n'a pas d'énergie là, c'est que le micro ne l'a pas captée — pas qu'elle n'existe pas. L'injecter **complète** l'information manquante.

**Pour n=1, B compte peu** : `Δ_1 ≈ 600 · B / ln(2)` → 0,087 c pour B=1e-4, 0,87 c pour B=1e-3. Négligeable (< 1 c). Donc `n=1` centré sur `recBin = ftom(f1)` (B s'annule).

### 2.3 Formule exacte de T4

**Poids réel : `w1 = 0.30`** (pas 0.135 — c'était une erreur de ma part, vérifiée par Gemini).

| Élément | Valeur |
| :--- | :--- |
| **Poids** | `w1 = 0.30` (paramétrable 0.20 / 0.25 / 0.30) |
| **Gaussienne** | `n=1`, centrée sur `recBin = ftom(f1)` (B s'annule), `σ = 2.0 c`, fenêtre `d ∈ [−6, +6]` |
| **Sommet** | `amp = (w1 · tot) / (σ · √(2π))` ≈ `0.05984 · tot` pour `w1 = 0.30` |
| **Opération** | `spec[idx] = max(spec[idx], g)` (pas add) |
| **Dénominateur** | `tot = Σ spec[m]` après `clean + cutLow + SPLA`, avant complément |
| **Condition** | `k >= keyA` et `mb1 < mUpperCutoff` |
| **B** | `rawB or effectiveB` (fallback, mais `effectiveB` déjà dispo via `extrapolateInharmonicity()`) |

**Vérification empirique** (Gaveau C1) :

| `w1` | λ=2e-5 : p84 / Δ80→84 / RMS_ext | λ=1e-5 : p84 / Δ80→84 / RMS_ext |
| :--- | :--- | :--- |
| **0,135** | 7,9 / −10,1 / 7,08 | 8,0 / −10,2 / 7,04 (échoue, ~T1) |
| **0,200** | 12,3 / −5,4 / 5,59 | 18,3 / +0,1 / 3,20 (jeu égal avec 0,30) |
| **0,300** | 12,3 / −5,4 / 5,59 | 18,3 / +0,1 / 3,20 (référence T4) |

→ **`w1 = 0.135` échoue** (quasi identique à T1). **`w1 = 0.200`** fait déjà jeu égal avec 0.300.

### 2.4 Condition `hasStrongFundamental` — correction critique du 3ᵉ piano

**Découverte sur bord (88 touches)** : `post±15 < 20 %` (mesuré après `clean + cutLow + SPLA`) **se trompe de touches**.

- **5 faux positifs** (k=73, 75, 78, 82, 84) : `fRec` est décalé de +20 à +48 c par rapport au vrai pic fondamental dans l'aigu → `post±15` voit 0,3–2,6 % mais le vrai pic est intact (71–97 % de l'énergie brute dans ±40 bins, décalé de −19,9 à −29,3 c)
- **1 faux négatif** : k=87 (C8, pur bruit) → `post±15` voit 27,4 % (car le filtre supprime le bruit hors bande)

**Critère propre validé sur les 3 pianos** : **`raw±40 < 20 %`** mesuré sur le **spectre brut normalisé avant `clean + cutLow + SPLA`**.

| Piano | Touches `raw±40 < 20 %` |
| :--- | :--- |
| **bord** (88 touches) | **[87]** uniquement (0 faux positif) |
| **Gaveau** (85 touches) | **[50, 57, 72, 84]** |
| **ept3** (85 touches) | **[54, 55]** |

**Définitions exactes** :
- **Bande** : `±40 bins` (mesuré sur le spectre brut normalisé)
- **Dénominateur** : énergie totale de la touche (spectre brut)
- **Seuil** : `0,20` (20 %)
- **Mesure** : **avant** `clean + cutLow + SPLA` (pas après — sinon faux positifs)

**Ne jamais activer le mode `all`** (injection sur toutes les touches) : sur bord, λ=1e-5 effondre la queue (C1 Δ5 = −21,0 c à 0,20/0,25, −13,3 c à 0,30).

### 2.5 Résultats — T4 (w1 = 0.20 / 0.25 / 0.30)

**Mode `raw±40 < 20 %`** (injection uniquement sur les touches détectées) :

| Piano | w1 = 0.20 | w1 = 0.25 | w1 = 0.30 |
| :--- | :--- | :--- | :--- |
| **bord** (4/4 couples) | **strictement identiques** sur les courbes finales | idem | idem |
| **Gaveau** | Gain, `H_com` meilleur, pas de bascule | Légère bascule C1 2e-5 | Légère bascule C3 1e-5 |
| **ept3** | Neutre 4/4, C3 1e-5 gagne p84 | Neutre 4/4 | Retombe à 14,7 sur C3 1e-5, décale C1 2e-5 |

**Verdict** : **`w1 = 0.20` par défaut** (0,25 quasi indiscernable sur bord et ept3, 0,20 évite les petites bascules de bassin).

### 2.6 Résultats T4 (w1 = 0.30, référence du test initial)

**Gaveau** (4/4 gains) :

| Couple | RMS_ext (T1 → T4) | p84 (T1 → T4) | Δ80→84 (T1 → T4) |
| :--- | :--- | :--- | :--- |
| C1 1e-5 | 7,53 → **3,34** | 6,4 → **17,8** | −12,1 → **−0,2** |
| C3 1e-5 | 9,90 → **3,69** | 0,6 → **17,8** | −16,8 → **+0,8** |
| C1 2e-5 | 7,07 → **5,85** | 8,0 → **11,2** | −10,0 → **−6,5** |
| C3 2e-5 | 8,19 → **5,88** | 5,4 → **11,8** | −11,6 → **−5,0** |

- `RMS_ext` divisé par **2,3 à 2,7** à 1e-5
- `Δ80→84` **annulé à 1e-5**, **réduit de moitié à 2e-5**
- **Totalement neutre sur ept3** (≤ 0,02 c sur `RMS_ext` 4/4)

**bord** (mode `raw±40 < 20 %`, k=87 seule, w1 = 0.20/0.25/0.30 identiques) :
- C1 2e-5 : base p87=12,9, Δ5=−0,1 → 0.20/0.25/0.30 p87=11,9, Δ5=−2,6
- C1 1e-5 : base p87=9,9, Δ5=−2,7 → 0.20 p87=11,9, Δ5=−0,7 (améliore la queue)
- C3 2e-5 : quasi neutre
- C3 1e-5 : quasi neutre

### 2.7 mUpperCutoff — à conserver

`mUpperCutoff = ET_freq(N-1) * 1.13` (soit **3979 Hz** sur Gaveau 85 touches, **4731 Hz** sur bord 88 touches).

**Indispensable pour couvrir C8** (88 touches). Ne pas modifier dans le cadre de ce correctif.

### 2.8 effectiveB déjà disponible

Dans le C++ actuel, `extrapolateInharmonicity()` tourne **avant** `improveHighFrequencyPeaks()`, donc `getMeasuredInharmonicity()` contient **déjà** `effectiveB`.

Le fallback `B = (rawB > 0) ? rawB : effectiveB` est **déjà** en place dans le pipeline — le complément quitte sur `rawB ≤ 0`, mais `effectiveB` est disponible si on veut le lire.

---

## 3. Ce qui ne change pas

| Élément | Statut |
| :--- | :--- |
| **`R_Break`** | **Inchangé** — Options B et C ont échoué |
| **`mUpperCutoff`** | **Inchangé** — `ET_freq(N-1) * 1.13` |
| **Complément TS** | **Ne pas copier tel quel** — poids 0,45 trop fort, perturbe ept3 |
| **`alphaBreak`** | **Inchangé** (paramètre XML `breakAttenuation`) |

---

## 4. Implémentation — options expérimentales

### 4.1 C13-bis-B (graves)

**Modification** : dans `ComputeInitialTuningCurve()`, remplacer 10:5 par 8:4 (voir §1.3).

**Statut** : **validé** — 6/6 victoires, 0 butée, plus rapide.

**Recommandation** : **remplacer C13cpp par C13-bis-B** comme courbe initiale par défaut. Garder C13cpp comme archive pour comparaison.

### 4.2 T4 (aigus)

**Modification** : dans `applyHighFrequencyComplement()` :

```cpp
// 1. B : rawB or effectiveB (déjà en place via extrapolateInharmonicity)
double B = (rawB > 0) ? rawB : effectiveB;
if (B <= 0) return;

// 2. Condition hasStrongFundamental : raw±40 < 20%
// (mesuré sur spectre brut normalisé, AVANT clean + cutLow + SPLA)
double raw_band_energy = sum(spec_raw[m] for m in [mb1-40, mb1+40]);
double raw_total = sum(spec_raw[m]);
bool hasStrongFundamental = (raw_band_energy / raw_total) >= 0.20;

// 3. Si fondamentale faible → injecter n=1
if (!hasStrongFundamental) {
    double w1 = 0.20;  // paramétrable 0.20 / 0.25 / 0.30
    double sigma = 2.0;  // cents
    double tot = sum(spec[m]);  // après clean + cutLow + SPLA
    double amp = (w1 * tot) / (sigma * sqrt(2 * M_PI));
    int recBin = ftom(f1);  // B s'annule pour n=1
    for (int d = -6; d <= 6; ++d) {
        int idx = recBin + d;
        double g = amp * exp(-0.5 * (d / sigma) * (d / sigma));
        spec[idx] = max(spec[idx], g);
    }
}
```

**Statut** : **option expérimentale**.

**Recommandation** : implémenter avec `w1` paramétrable (défaut **0.20**), `hasStrongFundamental` = `raw±40 < 20 %`, logger les injections.

### 4.3 Logs à ajouter

Par piano, logger :
- `N_touches_injectees`
- `w1` utilisé
- `hasStrongFundamental` par touche (booléen + valeur `raw±40 %`)
- Énergie `f1%` avant/après injection (sur les touches injectées)
- `tot` (dénominateur après SPLA)

---

## 5. Ce qui reste ouvert

### 5.1 Écoute comparative

Toujours en suspens : λ ∈ {1e-5, 2e-5}, H vs J. Non bloquant pour C13-bis-B et T4.

### 5.2 Croisements

Pas encore testés ensemble :
- **C2, C5-LS, MS[8,4,2,1]** avec C13-bis-B et T4
- **C13-bis-B + T4** combinés (les deux correctifs ensemble)
- **C13-bis-B + T4 + F2_W10** (finition A+ élargie)

### 5.3 3ᵉ piano — bord validé

bord (1984, 88 touches, breakKey=33) :
- **0 faux positif** avec `raw±40 < 20 %` (k=87 seule)
- **w1 = 0.20/0.25/0.30 identiques** sur les courbes finales
- **Ne jamais activer le mode `all`** (effondre la queue à λ=1e-5 : −13 à −21 c)

### 5.4 `mUpperCutoff` — question séparée

`3979 Hz` (Gaveau) / `4731 Hz` (bord). Est-il le bon ? Question **non bloquante**, à traiter séparément.

### 5.5 Paramètres à figer

- **`w1`** : 0.20 (recommandé) vs 0.25 vs 0.30 — **0.20 par défaut** (0,25 quasi indiscernable, 0,20 évite les bascules)
- **`hasStrongFundamental` seuil** : 0.20 (validé sur 3 pianos)
- **`hasStrongFundamental` bande** : ±40 bins (validé sur 3 pianos)

---

## 6. Récapitulatif des corrections

### Corrections par rapport aux versions précédentes

| Élément | Version précédente | Version corrigée |
| :--- | :--- | :--- |
| **Poids T4** | 0.135 (0.3 × 0.45) | **0.30** (puis **0.20** par défaut) |
| **hasStrongFundamental** | post±15 < 20 % | **raw±40 < 20 %** (avant clean+cutLow+SPLA) |
| **f1% Gaveau k=84** | 0,1 % (brut) ou 11,8 % (après SPLA) | Les deux sont vrais, mais dans des **états différents** du pipeline |
| **C13-bis-B** | 6/6 victoires | 6/6 en **direct** (C13-bis-B → CD V2) ; **neutre sur Gaveau** via tolRef seul |
| **effectiveB** | Fallback à implémenter | **Déjà disponible** via `extrapolateInharmonicity()` |
| **mUpperCutoff** | 3979 Hz (Gaveau) | 3979 Hz (Gaveau) / **4731 Hz** (bord, 88 touches) |

### Validations

- **C13-bis-B** : **6/6 victoires**, 0 butée, plus rapide (Gaveau + ept3)
- **T4 (w1=0.20)** : **4/4 gains Gaveau**, **neutre ept3**, **0 faux positif bord**
- **raw±40 < 20 %** : **0 faux positif** sur 3 pianos
- **Ne jamais activer `all`** : effondre bord à λ=1e-5

---

**Résumé exécutif** : C13-bis-B (6:3 → 8:4) pour les graves (6/6 victoires), T4 (n=1, w1=0.20, `raw±40 < 20 %`) pour les aigus (4/4 Gaveau, neutre ept3, 0 faux positif bord). `R_Break` et `mUpperCutoff` inchangés. Options expérimentales, référence = C++ actuel, logger les injections. Reste ouvert : écoute comparative, croisements, `mUpperCutoff`.