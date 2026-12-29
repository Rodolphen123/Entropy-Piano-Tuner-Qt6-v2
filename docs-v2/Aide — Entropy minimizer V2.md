# Aide — Entropy minimizer V2

Guide des réglages et des résultats de la version de développement. Les noms courts sont ceux des journaux, afin de retrouver facilement une courbe. Cette aide décrit le comportement du code actuel.

## Comprendre les résultats

- **H_moteur** mesure l'entropie des spectres superposés dans la bande et avec le lissage utilisés par le moteur. Une valeur plus basse est recherchée.
- **H_commun** évalue les courbes sur une bande de référence commune. Il aide à comparer les résultats lorsque les réglages spectraux changent.
- **R_break** mesure les irrégularités de courbure de la courbe, avec une atténuation autour du passage des cordes filées aux cordes nues. Plus il est faible, plus la courbe est régulière selon ce critère.
- **J** est le score de sélection interne. Il tient compte de H_moteur et de la pénalisation de courbure réglée par lambda. Plus il est faible à réglages identiques, mieux le moteur classe la courbe.
- **RMS** résume l'écart de hauteur entre deux courbes sur les touches considérées. Un RMS faible indique des courbes proches. L'écart maximal signale la plus grande différence sur une touche.
- Une **butée** indique qu'une note atteint une limite de déplacement autorisée. Plusieurs butées peuvent justifier un essai avec une autre tolérance.

Un H plus bas ne garantit pas à lui seul un accord plus agréable. Comparer aussi la courbe, R_break et, si possible, l'écoute.

## Candidats de départ

Les candidats fournissent des courbes initiales. L'optimisation peut ensuite déplacer leurs notes dans les limites autorisées.

| Nom du journal | Construction |
| --- | --- |
| C0 | Courbe initiale de référence du moteur. |
| C1 | Tempérament construit à partir de piliers et de cibles de battements de tierces, quintes et quartes, avec contrôle de leur progression. |
| C2 | Tempérament construit par une chaîne de quintes et de quartes, puis étendu au clavier. |
| C3 | Construction de Fa à Fa avec un autre ordre de quintes et de quartes, puis extension au clavier. |
| C2pc | Variante de C2 étendue par classes de hauteur, en ajoutant ensemble les notes d'une même classe dans différentes octaves. |
| C3pc | Variante de C3 étendue par classes de hauteur, dans un ordre de construction différent. |
| C5-LS | Tempérament obtenu par moindres carrés pondérés sur les coïncidences de partiels, avec limites de hauteur et régularisation. |

Les constructions utilisent l'inharmonicité des cordes. Les battements dépendent des partiels comparés. La hauteur du La de référence reste fixée.

## Méthodes d'optimisation et post-traitements

| Nom | Rôle |
| --- | --- |
| CD / Final | Recherche déterministe par coordonnées. Le moteur essaie des positions pour les notes, puis explore aussi des déplacements de groupes selon le cycle. Final désigne la sortie de cette recherche. |
| A+ | Recherche qui cartographie les gains possibles et privilégie les déplacements prometteurs avant la finition. |
| VarC1 | Variante qui privilégie la meilleure note repérée à chaque cartographie. |
| VarC-12 | Variante qui essaie des déplacements simultanés des douze meilleures notes repérées. Si le lot dégrade le score, elle revient en arrière et essaie la meilleure note seule. |
| F2_W10_Post | Après Final, recherche plus large par pas de 1 cent jusqu'à 10 cents, suivie d'une recherche fine jusqu'à 3 cents par pas de 0,1 cent. Les limites globales restent actives. |
| M2-PostCD / M2_Post | Recherche de déplacements collectifs après CD ou Final. Elle examine notamment des classes de hauteur, des blocs et des relations d'octave. |
| M2-PostA+ | Même famille de recherche collective, appliquée à la sortie A+. |

Les post-traitements comparés partent de leur courbe de base respective. Ils peuvent produire une courbe proche de celle de départ.

## Ordre et échelles

- **O1** commence près du La de référence et parcourt les notes de part et d'autre. Le balayage inverse complète la recherche.
- **O5b** organise les passages autour de la séparation basses et aigus, avec un ordre différent de O1.
- **×1** utilise le lissage spectral de référence. **×3 → ×1**, **×4 → ×2 → ×1** et **×8 → ×4 → ×2 → ×1** commencent avec un lissage plus large, puis affinent la recherche en conservant la courbe obtenue.
- **Comparer ×1, ×3 et ×4** lance trois recherches indépendantes avec respectivement ×1 seul, ×3 → ×1 et ×4 → ×2 → ×1.

Ces échelles modifient le lissage des spectres et peuvent conduire à des courbes différentes. Elles augmentent généralement la durée lorsqu'elles ajoutent des passes.

## Modes de recherche

- **Comparer les méthodes** explore les candidats et méthodes disponibles avec les ordres de balayage comparés. Le nombre de résultats peut devenir important.
- **Comparaison compacte C2 et C5-LS** compare ces deux départs avec A+ et l'ordre O1.
- **Comparer Final et post-traitements** calcule Final une fois par configuration, puis essaie séparément F2_W10_Post et M2_Post à partir de cette sortie.
- **Diagnostic de coupure sur la courbe existante** évalue la courbe disponible avec plusieurs coupures et explore la dernière note. Les détails sont conservés dans le journal JSON.
- **Diagnostic des graves sur la courbe existante** examine le comportement des graves de la courbe disponible.
- **Recherche standard** utilise la suite de lambda et les réglages de recherche courants pour construire et optimiser les candidats.

## Paramètres réglables

| Réglage | Effet |
| --- | --- |
| Lambda de comparaison | Choisit les poids de lissage testés en comparaison. Le choix courant compare 1e-5 et 2e-5. Les autres choix permettent notamment de tester 5e-5. |
| Poids lambda | Règle l'importance de la régularité dans le score. Une valeur plus élevée favorise généralement une courbe plus lisse. Zéro retire cette pénalité. Utilisé seul lorsque la suite de lambda est vide. |
| Suite de lambda | En recherche standard, enchaîne plusieurs passes. Chaque passe reprend la courbe précédente. Le défaut va de 1e-5 à 2e-5. Les suites commençant à zéro servent notamment aux comparaisons. |
| Multi-échelle | Choisit les passes de lissage spectral. Voir les échelles ci-dessus. |
| Coupure haute du moteur | Limite haute de la bande utilisée pour H_moteur. Le défaut est 8 000 Hz. Zéro sélectionne la coupure automatique. H_commun garde sa bande de référence. |
| Diagnostic de la coupure haute | Active une analyse complémentaire des coupures et de la dernière touche dans le journal. |
| Fenêtre de recherche locale | Distance maximale explorée autour de la position courante pendant la recherche locale. Une fenêtre plus large peut augmenter le temps de calcul. |
| Échelle de tolérance totale | Multiplie les limites de déplacement autour de la courbe initiale de référence. À 1, les limites varient selon le registre. À 2, elles sont doublées. |
| Durée maximale de recherche | Budget en secondes pour la recherche. Le défaut de 2 700 secondes correspond à 45 minutes. Certains modes de comparaison peuvent avoir un comportement différent vis-à-vis du plafond. |
| Cycles sans amélioration avant arrêt | Nombre de cycles sans gain avant l'arrêt d'une passe concernée. Augmenter ce nombre peut prolonger le calcul. Une recherche déterministe peut répéter les mêmes essais sans nouveau gain. |
| Atténuation de courbure au Break | Réduit le poids des deux contributions de courbure qui traversent la rupture. Zéro les ignore, un leur donne leur poids entier. |
| Échelle du mollificateur | Modifie la largeur du lissage spectral de base. Le défaut est 1. Ce réglage peut modifier les valeurs de H et le résultat. |
| Largeur maximale dans les basses | Plafonne la largeur du lissage spectral dans le grave. Le défaut est 50 cents. |
| Index de la première touche à cordes nues | Permet de préciser la rupture du clavier. Zéro demande le choix automatique. Cet index intervient dans le traitement de B et de la courbure au Break. |
| Traitement de l'inharmonicité B | Conserver et compléter garde les mesures jugées utilisables et estime les valeurs manquantes ou peu fiables. Tout remplacer utilise l'ajustement par segments. Ce choix influence les fréquences des partiels. |
| Traitement des pics de haute fréquence | Compléter renforce certains pics du modèle au-dessus de 5 kHz lorsque le modèle dépasse la mesure. Désactivé ne complète rien. L'ancien remplacement peut écraser des données mesurées et affecter A4. |
| Entropie calculée | Affichage du résultat, en lecture seule. |

## Conseils pour les essais

Commencer avec les réglages par défaut et ne changer qu'un facteur à la fois. Pour examiner la diversité des courbes, comparer ×1 avec une recherche multi-échelle. Pour étudier la régularité, comparer les poids lambda à bande et tolérance identiques. Conserver les journaux et examiner les écarts de hauteur, les butées et les registres extrêmes avant de choisir.
