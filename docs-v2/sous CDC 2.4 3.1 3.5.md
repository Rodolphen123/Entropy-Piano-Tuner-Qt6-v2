
Cahier des charges détaillé — Lot 3.1 : Positionnement fractionnaire exact (0,1 cent)


1. Objectif et périmètre

• But : Supprimer la quantification à 1 cent dans la boucle d'optimisation de entropyminimizerv2. Le moteur représente et évalue exactement les décalages fractionnaires au moyen du mollificateur ; l'optimiseur explore une grille de 0,1 cent et produit une courbe précise au dixième de cent.
• Périmètre : Strictement confiné à modules/algorithms/entropyminimizerv2/. Les spectres d'entrée (Key::NumberOfBins, pas de 1 cent) et l'ancien moteur entropyminimizer restent inchangés.

2. Représentation interne et grille de 0,1 cent

Le 3.1 supprime le pas entier de 1 cent dans la v2. La représentation de référence du CDC général est conservée : mPitch est en double et représente les cents par rapport à ET440. Les positions proposées à l'optimiseur sont sur une grille de 0,1 cent ; les écarts de pitch, les mesures et les retouches manuelles ne doivent pas être réarrondis au cent entier.
• Initialisation : conserver mInitialPitch en double. Les propositions de l'optimiseur sont sur la grille de 0,1 cent. Une représentation auxiliaire en dixièmes entiers peut servir d'index exact pour ces propositions, mais ne remplace pas la valeur de référence en double du CDC ; la conversion entre les deux doit être déterministe.
• Mesure et retouche : getRecordedPitchET440 et getPitchET440 retournent des doubles en cents. Ne pas arrondir ces valeurs à l'entier avant le calcul du décalage spectral ; remplacer les variantes suffixées AsInt qui perdent cette précision.
• Conversion vers l'affichage / le piano (updateTuningcurve) : transmettre le pitch fractionnaire à mPiano.getDefiningTempFrequency(keynumber, pitch, 440), dont l'argument pitch accepte déjà un double.

3. Décalage fractionnaire exact par le mollificateur

La fraction de bin ne doit pas être obtenue en mélangeant linéairement deux bins voisins. Pour chaque touche k et chaque position candidate p_k, calculer le déplacement total Δ_k = p_k − rec_k, le décomposer en Δ_k = q_k + φ_k avec q_k = floor(Δ_k) en cents et φ_k ∈ [0,1) cent, puis évaluer φ_k dans la formule analytique du mollificateur spécifiée en 3.1 du CDC général : S'_{k,p}(m) = Σ_{m_s} c_k[m_s]·w(m_s − (m − q_k) + φ_k) / norme. Le résidu fixe δ_k = R_k − rec_k (R_k = arrondi de rec_k au cent le plus proche) est inclus dans Δ_k avec le déplacement de la position candidate ; il ne faut ni l'omettre, ni le compter deux fois.
• Résidu de mesure par touche : R_k = arrondi de rec_k au cent le plus proche et δ_k = R_k − rec_k, avec δ_k dans [−0,5 ; +0,5] cent. Le résidu reste propre à la touche et contribue au déplacement total Δ_k ; il n'est jamais supprimé lors de la conversion vers un décalage de bins.
• Position candidate : représenter la position optimisée au pas de 0,1 cent. Calculer q_k et φ_k depuis Δ_k = p_k − rec_k, puis appliquer la somme pondérée exacte S'_{k,p}(m) = Σ c_k[ms]·w(ms − (m − q_k) + φ_k) / norme. Le calcul doit produire le spectre correspondant à cette position candidate, sans approximation par (1−α)·S[m] + α·S[m−1].
• Précalcul facultatif : pour réduire le coût Monte-Carlo, il est permis de précalculer, pour chaque touche, les réponses correspondant aux dix positions candidates de dixième de cent en incluant son δ_k ; chaque réponse doit être produite en évaluant w exactement. Il est interdit de construire ces tables par interpolation linéaire de spectres entiers déjà décalés. Le coût, la mémoire et la concordance numérique doivent être mesurés avant de retenir cette optimisation.
• Division entière et fractionnaire : calculer q_k et φ_k de façon correcte pour les déplacements positifs et négatifs (par exemple avec floor, de sorte que φ_k reste dans [0,1)). Si une représentation auxiliaire en dixièmes est employée pour les propositions, vérifier les retenues entre q_k et φ_k après combinaison avec δ_k ; ne pas supposer que δ_k est lui-même un multiple de 0,1 cent.
• addToAccumulator et H_commun doivent utiliser la même position fractionnaire et le même modèle de décalage afin que H_moteur et H_commun évaluent la courbe au même dixième de cent. L'ajout puis le retrait doivent être numériquement réversibles à une tolérance définie par les tests ; ne pas promettre une identité bit à bit en virgule flottante.

4. Adaptation de la recherche au pas de 0,1 cent

• Les bornes et tolérances de getTolerance(k) restent exprimées en cents, en double. Les tests de franchissement de fenêtre doivent comparer des valeurs fractionnaires sans arrondi préalable.
• Les propositions individuelles et de bloc doivent pouvoir atteindre les dixièmes de cent. Les amplitudes et distributions de proposition (exploration large puis affinage, ou autre stratégie) sont à choisir et calibrer avec le critère d'arrêt et le taux d'acceptation ; les valeurs proposées ci-dessous ne sont pas des décisions figées.
	• Exemple de représentation auxiliaire : un pas de 1 unité entière vaut 0,1 cent ; une fenêtre de ±50 unités vaut ±5 cents.
	• Pour les déplacements de bloc, le pas de proposition peut être élargi au début puis ramené à 0,1 cent pendant l'affinage, à valider expérimentalement.
• Le 3.6 du CDC général décrit le raffinement local final à l'échelle 1 en réutilisant le positionnement exact du 3.1 ; il ne constitue pas la première étape où la v2 devient fractionnaire.

5. Critères de validation du Lot 3.1

1. Pour un décalage entier en cents, la nouvelle formule doit reproduire le chemin entier historique dans la tolérance numérique définie, avec une comparaison dédiée de H.
2. Vérifier sur les dix phases (0,0 à 0,9 cent) que les spectres calculés correspondent à l'évaluation directe du mollificateur et ne sont pas des mélanges linéaires de bins.
3. Après une séquence aléatoire d'au moins 100 000 ajouts/retraits de composantes fractionnaires, le résidu de mAccumulator doit rester inférieur à 1e-12 (ou à une tolérance justifiée par l'échelle numérique), sans dérive cumulative.
4. La courbe finale peut contenir des valeurs au dixième de cent (ex. +14,3 cents), le résultat est sérialisé puis relu sans re-quantification, et H_courbe est comparé à la version entière sur les mêmes spectres et le même référentiel.

Autres points complexes à détailler dans le Lot 2 (et début du Lot 3)

Dans la feuille de route globale, trois autres briques présentent une complexité algorithmique élevée et mériteront un CDC dédié au moment de les attaquer :
1. Lot 2.4 (UI & Messages — prochaine étape immédiate) :
	• Le piège technique : EntropyMinimizerV2 est compilé dans une DLL de plug-in séparée (modules/algorithms/entropyminimizerv2/), alors que CalculationProgressGroup et les messages (modules/core/messages/) résident dans core / l'exécutable principal.
	• Conséquence : Toute nouvelle classe de message (ex. MessageEntropyMetrics) doit être déclarée dans modules/core/messages/ avec la macro d'export EPT_EXTERN (sinon erreur de linkage MSVC LNK2019 lors de la compilation de la DLL entropyminimizerv2). De plus, H_rec n'a besoin d'être calculé qu'une seule fois avant la boucle Monte-Carlo (dans ton code actuel, H_rec est recalculé à l'intérieur de la branche (b) du while, ce qui ralentit les mouvements de bloc).
2. Lot 2.2 / 2.3 — Optimisation / Recuit simulé et critère d'arrêt :
	• Pourquoi c'est délicat : Le moteur actuel fait une descente pure à température nulle (if (Hnew < H)), qui peut rester piégée dans des minimums locaux (surtout avec des pas fins de 0,1 cent), et son critère d'arrêt (pbAcc / pbVel) dépend du taux d'acceptation. Si le taux d'acceptation change à cause du passage en 0,1 cent, la barre de progression et le temps de calcul changent aussi. Il faudra calibrer la température/refroidissement et le critère de convergence.
3. Lot 3.5 — Approche multi-échelle (scale décroissant) :
	• Pourquoi c'est délicat : L'idée est de démarrer avec un spectre très lissé (ex. scale = 3.0, bassin d'attraction large, aucun minimum local parasite) puis de réduire progressivement scale vers 1.0 en remollifiant les spectres pré-mollifiés en mémoire. La difficulté est de synchroniser le calendrier de réduction de scale avec la tolérance getTolerance(k) et la température d'optimisation, tout en maintenant H_commun (qui, lui, reste toujours à scale = 1.0) comme juge de paix objectif.
