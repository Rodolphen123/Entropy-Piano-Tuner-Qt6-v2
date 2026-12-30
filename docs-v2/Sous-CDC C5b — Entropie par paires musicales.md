# Sous-CDC — C5b, entropie par paires musicales

**Statut** — v0.1, proposition pour relecture. Le calcul C5b reste à implémenter après validation. Les résultats disponibles proviennent du prototype Gemini.

## 1. Objectif

Réduire les bosses des graves en limitant les interactions spectrales aux paires de notes musicalement choisies. Garder V2 comme référence et proposer ensuite V2 + C5b comme variante distincte.

C5b est une méthode d’affinement des graves. Elle est distincte du candidat initial C5-LS.

## 2. Périmètre du premier essai

- Partir de la courbe finale V2 de chaque candidat.
- Modifier seulement les touches `k < breakKey`. Les autres restent fixes pendant C5b et servent de partenaires aux graves.
- Inclure les paires `(k, k+12)`, `(k, k+19)` et `(k, k+24)` lorsque le partenaire existe.
- Conserver les bornes autour de `mInitialPitch`, l’ancrage A4 et les règles de déterminisme de V2.
- Utiliser dBA, avec injection grave désactivée. Conserver le réglage T4 aigu de référence identique pour les deux variantes.
- Garder le réglage `bassAnchorWeight` identique pour les deux variantes. Premier essai sans ancrage, poids zéro.

## 3. Coût proposé

Pour chaque paire, construire les deux spectres déplacés aux hauteurs courantes, avec le mollificateur de référence à ×1. Normaliser chaque spectre à masse 1 selon une convention identique, indépendante du nombre de bins qui se chevauchent.

`φ(x) = x ln(x)`, avec `φ(0) = 0`.

`I(a,b) = Σ_bins [φ(a+b) − φ(a) − φ(b)]`.

`P = − Σ_paires w_p I(a,b) / Σ_paires w_p`.

Le signe négatif favorise le recouvrement lors de la minimisation. Les poids initiaux des trois familles sont égaux. Le prototype utilisait une moyenne des paires. Le poids de +19 pourra être étudié séparément après le premier essai.

Objectif de l’affinement proposé

`J_C5b = P + λ R_Break + μ Σ_{k < breakKey}(p[k] − mInitialPitch[k])²`.

Calculer R_Break sur la courbe entière, raccord compris. La régularisation et l’ancrage utilisent les mêmes conventions que V2. La valeur de λ devra être vérifiée pour cette nouvelle échelle de coût. Le premier essai reprend λ = 2e-5, μ = 0 pour reproduire le prototype autant que possible.

À confirmer avant codage — ordre exact de normalisation et traitement de la coupure fréquentielle du prototype. Une masse nulle exclut la paire. Fixer la liste des paires valides au départ et signaler toute masse devenant nulle pendant une recherche.

Les paires limitent les interactions entre touches. Des recouvrements entre différents rangs peuvent encore apparaître à l’intérieur d’une paire.

## 4. Recherche

- Utiliser la descente déterministe par coordonnées de V2, en respectant les tolérances à chaque essai.
- Commencer avec le même pas, la même fenêtre et le même ordre de balayage que la référence V2 retenue.
- Réévaluer le coût complet des paires touchées par une note déplacée, y compris les paires dont elle est le partenaire.
- Accepter une amélioration selon les seuils numériques de V2. Départager les égalités de façon déterministe.
- Arrêter après le nombre configuré de cycles sans gain ou à la limite de durée. Conserver la courbe V2 initiale si aucun mouvement n’améliore le coût C5b.
- La version de validation devra reproduire les résultats du prototype avant de généraliser la recherche.

## 5. Cache

Préparer la liste des paires et un index des paires incidentes à chaque touche. Mettre en cache les contributions des paires inchangées. Pour un essai sur une note, recalculer uniquement ses paires incidentes et les termes de courbure concernés.

Invalider le cache si les spectres sources, la pondération, les coupures, le mollificateur, les poids ou le Break changent. Vérifier périodiquement la somme incrémentale contre un recalcul complet. La rapidité reste secondaire devant la concordance numérique.

## 6. Comparaison et sélection

Mode envisagé pour le premier essai

1. Construire quatre départs au maximum, C2, C2pc, C3pc et C5-LS.
2. Optimiser chacun en V2 avec λ = 2e-5, ordre O1 et échelles ×2 puis ×1.
3. Sauvegarder chaque résultat V2.
4. Affiner une copie par C5b et conserver les deux courbes.

Le mode réduit V2 est disponible séparément. Le post-traitement C5b et son entrée de menu restent à développer après validation du présent document. Le nom C5-LS désigne le générateur par moindres carrés existant.

H global et J V2 restent utiles pour comparer les courbes sous une même définition. Ils ne mesurent pas directement le coût C5b. Ne jamais comparer numériquement J V2 à J_C5b pour désigner le gagnant.

Pour le premier essai, afficher les deux versions dans le sélecteur. Conserver la sélection automatique V2 actuelle jusqu’à décision sur le critère commun. Journaliser le coût C5b et les paramètres pour reproduire le calcul. Éviter d’ajouter une série de scores à l’écran principal.

## 7. Validation

- Gaveau, ept3 et Bord, puis un quatrième piano si disponible.
- Même départ, mêmes bornes, mêmes paramètres et mêmes spectres pour les deux versions.
- Vérifier les dix premières notes et le raccord au Break, les butées et les battements d’octaves et de douzièmes.
- Rapporter dans le journal H global, R_Break, J V2 et J_C5b avec leurs définitions. Comparer les métriques physiques sur les mêmes pics mesurés, avec leurs limites de fiabilité.
- Vérifier deux exécutions déterministes, la cohérence du cache et l’absence de mouvement hors tolérance.
- Écoute comparative des versions V2 et V2 + C5b. Vérifier particulièrement E1/F1 sur Gaveau.

## 8. Questions pour relecture

1. La normalisation de chaque spectre et la gestion des coupures reproduisent-elles le prototype ?
2. Le choix de paires complètes jusqu’au Break et les poids égaux sont-ils adaptés au premier essai ?
3. Le terme de courbure doit-il conserver sa valeur initiale ou être recalibré après mesure de l’échelle de P ?
4. La sélection doit-elle rester manuelle pour C5b jusqu’à validation d’un critère commun ?
5. Le gain de C5b subsiste-t-il lorsque les autres paramètres sont strictement identiques à V2 ?
