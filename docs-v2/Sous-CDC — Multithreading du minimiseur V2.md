# Sous-CDC — Multithreading du minimiseur V2

**Version 0.5 — Checklist de réentrance et validation de l’ordonnancement.** Aucun changement moteur prévu avant validation. Les résultats des tests acoustiques en cours restent la référence.

## 1. Objectif

Réduire le temps écoulé des comparaisons V2 en exécutant plusieurs recherches indépendantes sur plusieurs cœurs. Conserver le calcul séquentiel comme référence et comme solution de repli. Aucun changement de la fonction de coût, des bornes, de la grille ou des critères de sélection.

Le gain dépend du nombre de cœurs, de la mémoire, des variantes et des étapes séquentielles. Aucun facteur ×10 n’est garanti.

## 2. Unité de travail

Une tâche optimise une copie privée d’un candidat avec une configuration immuable. Son identité comprend le candidat initial, λ, la fenêtre CD, l’ordre de balayage, la séquence multi-échelle et le groupe de méthodes exécutées. Les options acoustiques et les transitions sont figées au démarrage.

- Les candidats, λ, fenêtres, ordres et séquences indépendants peuvent être distribués.
- Les échelles d’une même séquence et les passes de continuation λ restent séquentielles. Des λ explicitement comparés à départ indépendant restent indépendants.
- Final puis F2 et M2-PostCD forment des dépendances. Les deux post-traitements partent chacun d’une copie du même Final.
- A+ puis M2-PostA+ suivent la même règle. VarC part du candidat initial selon le protocole actuel.
- Pour la première version, une tâche traite une combinaison candidat initial, λ, fenêtre, ordre et séquence multi-échelle, avec ses méthodes et branches indépendantes après leur parent. Final est calculé une seule fois pour F2 et M2-PostCD. A+ est calculé une seule fois pour M2-PostA+. VarC repart de la graine lorsque le mode le prévoit. Une évolution pourra distribuer les branches après mesure.
- La construction des candidats, dont les classes cumulatives de PC2, reste séquentielle dans chaque candidat. Une fois les graines construites, elles deviennent immuables.

Les coordonnées, déplacements collectifs et essais d’une même recherche restent séquentiels. Aucun parallélisme imbriqué dans la première version.

Une fenêtre W est le rayon de recherche locale CD en cents autour de la hauteur courante. Dans « Comparer ±1 à ±6 », les six valeurs comparées sont ±1, ±2, ±3, ±4, ±5 et ±6 cents. « Comparer ±1 à ±10 » ajoute ±7, ±8, ±9 et ±10. Ce sont des recherches indépendantes. Les ordres de balayage O1 et O5b sont un axe distinct. Les séquences multi-échelles ×1, ×3→×1 et ×4→×2→×1 constituent encore un autre axe, avec des étapes successives à l’intérieur de chaque séquence. Les fenêtres internes de F2 gardent leurs propres valeurs.

Exemple pour ces deux modes de comparaison avec les neuf graines disponibles `C0`, `C1`, `C2`, `C3`, `C3pc`, `C2pc`, `C2pc2`, `C3pc2` et `C5-LS`. `C0` est la courbe initiale de référence. Avec 2 λ, 2 ordres, 3 séquences et 6 valeurs de W, le plan contient 9 × 2 × 2 × 3 × 6 = 648 tâches groupées. Avec 10 valeurs de W, il en contient 1 080. Ce sont des exemples de plans complets. Le nombre réel est calculé à l’exécution après les exclusions et la disponibilité des graines.

Les post-traitements internes augmentent la durée d’une tâche, sans augmenter le nombre de tâches groupées. Une tâche peut produire plusieurs résultats affichables. La construction préalable des graines reste séquentielle.

Pour une campagne sur plusieurs pianos, distinguer le nombre de résultats et de tâches par piano du total de campagne. Les pianos sont exécutés séparément dans cette première version.

## 3. État et isolation

Le moteur actuel possède notamment `mPitch`, `mEntropyAccumulator`, `mKeyShiftBank`, `mSweepTrace`, `mSweepTraceContext` et des mises à jour de la courbe. Ces éléments ne doivent pas être utilisés simultanément par plusieurs tâches.

Créer un contexte de recherche privé par worker avec ses pitches, accumulateurs, traces, compteurs, buffers temporaires et état de recherche. Séparer les données d’entrée figées du contexte mutable. Examiner toutes les fonctions appelées par `optimizePass`, CD, A+, VarC et M2 avant de les rendre réentrantes.

Les spectres sources, hauteurs initiales, tolérances, valeurs de B et paramètres peuvent être partagés en lecture seule après construction et validation de leur durée de vie. Un `const` sur `Piano` ne suffit pas à garantir l’absence de modifications indirectes. Préférer un instantané de données indépendant de l’interface.

`KeyShiftBank` contient actuellement `mutable mScratchSparse`. Une banque ne peut donc pas être partagée telle quelle entre workers. Soit chaque worker possède sa banque, soit les tables immuables sont séparées d’un scratch privé passé explicitement. Les références aux spectres temporaires ne doivent pas survivre à leur réutilisation.

Évaluer le partage des tables par échelle et des spectres sources en lecture seule dès l’étape A. Chaque worker conserve son scratch, son accumulateur et ses traces. Vérifier la durée de vie des pointeurs de sources et des références retournées, notamment dans les appels imbriqués. Si l’extraction modifie les résultats ou complique excessivement la première livraison, conserver des banques privées et mesurer leur coût.

Les changements de banque par `std::swap` restent locaux au contexte. Aucun worker ne modifie `mPiano`, les paramètres UI ou la courbe affichée. Les lectures de données de configuration passent par l’instantané.

### Checklist de réentrance avant ouverture à plusieurs workers

- Suivre les appels de `optimizePass`, CD, A+, VarC et M2 jusqu’aux fonctions de spectre, de coût et de trace. Inventorier les variables `static` modifiables, membres `mutable`, pointeurs, singletons et données globales. Vérifier les accès indirects.
- Contrôler `mScratchSparse`, les accumulateurs, les traces, `mPitch`, les échanges de banques et les buffers temporaires. Aucun état de recherche modifiable ne doit être partagé.
- Construire complètement les tables partagées avant le lancement. Interdire leur remplissage différé non synchronisé. Garantir leur durée de vie jusqu’à la jonction des workers.
- Vérifier les appels à `rand`, `srand`, `random_device` et aux générateurs. La méthode historique `minimizeEntropy` contient un générateur local, à distinguer du chemin déterministe. Si une méthode aléatoire entre dans le périmètre, définir une graine stable par tâche et vérifier sa concordance avec la référence.
- Auditer `Log` et `tp3log`, les destinations de fichiers et `MessageHandler`. Vérifier les garanties de concurrence jusqu’au récepteur. Centraliser les messages des workers si ces garanties ne sont pas établies.
- Vérifier les appels à `updateTuningcurve` et aux paramètres. Les workers produisent des données privées et des événements, sans modifier l’interface ou le piano partagé.

## 4. Ordonnancement

Utiliser un groupe borné de workers et une file centrale de tâches. Réutiliser les workers entre tâches. Chaque worker prend la prochaine tâche disponible après avoir terminé la précédente. Commencer avec un seul worker pour valider l’extraction du contexte, puis tester 2, 4 et 5 workers selon la machine.

La limite est configurable. Pour le premier essai automatique, plafonner à 5 workers, avec un minimum de 1. Réduire ce nombre selon les cœurs disponibles et le budget mémoire décrit au §8. Ce plafond initial correspond à la machine de test à 6 cœurs physiques et 12 processeurs logiques. Ne pas créer un thread par candidat ou par résultat.

Lorsque le nombre de cœurs physiques est disponible, viser au plus ce nombre moins un, avec un minimum de 1. Les 12 processeurs logiques de la machine de test ne justifient pas un plafond de 12. Si le nombre physique est inconnu, conserver le plafond de 5 et une limite CPU prudente fondée sur les ressources disponibles. Tester une priorité de calcul inférieure à la normale sous Windows pour préserver la réactivité de l’interface, sans modifier la priorité du thread UI.

Le coordinateur s’exécute dans le thread de calcul existant, lancé par `SimpleThreadHandler` via `Algorithm::workerFunction_impl`. Il crée et rejoint les workers du calcul. Le thread principal Qt reste disponible pour l’interface et ne doit pas attendre longuement la jonction des workers.

Attribuer un identifiant stable à chaque tâche avant lancement. Enregistrer les résultats dans des emplacements associés à cet identifiant. Le coordinateur publie et classe les résultats selon les règles existantes, indépendamment de l’ordre de fin des workers. Les doublons sont filtrés après collecte dans un ordre stable.

Le coordinateur vérifie le nombre de tâches prêtes au lancement et démarre au plus autant de workers que de tâches. Au moins 5 tâches prêtes permettent d’occuper 5 workers au départ. Leur occupation permanente n’est pas garantie, notamment en fin de calcul ou pour un petit plan. Mesurer les temps d’attente et les tâches longues avant de changer la granularité.

L’ordre d’exécution peut différer des identifiants. Tester éventuellement les tâches longues en premier à partir de durées mesurées, avec l’identifiant comme départage. Le classement et les graines restent liés aux identifiants initiaux. Tenir compte de l’effet sur les résultats disponibles en cas d’expiration.

Pour limiter le faux partage, mesurer les écritures concurrentes sur les compteurs et emplacements de résultats. Tester un alignement des états privés si les mesures le justifient. Une taille de ligne de cache de 64 octets est une hypothèse courante à vérifier sur la cible. Éviter les conteneurs compactés dont plusieurs éléments partagent la même unité d’écriture.

## 5. Déterminisme et classement

À entrées, configuration et budget de travail identiques, les sorties doivent être identiques entre mode séquentiel et parallèle sur la même compilation et la même machine. Conserver l’ordre des opérations flottantes à l’intérieur de chaque recherche. Aucune somme flottante concurrente et aucune réduction dépendant de l’ordre de fin.

Enregistrer le compilateur, les options et l’architecture de compilation avec les références. Sous MSVC, conserver `/fp:precise` et exclure `/fp:fast` conformément au sous-CDC 3.1/3.2/3.4. Comparer à options identiques. L’égalité bit à bit entre compilateurs ou architectures différents n’est pas garantie.

Préserver les seuils d’amélioration, départages, bornes, A4 fixe, cache et règles de convergence. Le classement utilise le λ de sélection prévu par le mode et les métriques calculées avec les conventions correspondantes. Ne pas comparer directement des J calculés à des λ différents.

Les égalités sont départagées par l’ordre stable des tâches. Une tâche interrompue est marquée incomplète et ne peut pas gagner comme si elle avait convergé. Conserver le dernier état valide pour le diagnostic.

## 6. Durée et annulation

Le plafond est une durée murale globale mesurée avec `steady_clock`, incluant la préparation. Un signal d’annulation partagé est vérifié dans les boucles coûteuses et entre les tâches. À l’arrêt, ne plus lancer de tâches, demander l’arrêt des tâches actives et attendre leur fin avant de libérer leurs données.

Un résultat terminé reste disponible. Journaliser les tâches terminées, interrompues et non démarrées. En cas d’exception, isoler la tâche, conserver le diagnostic et signaler que la comparaison est incomplète.

Une exception récupérable termine uniquement la tâche concernée. Les autres continuent. Les résultats valides déjà terminés restent consultables, avec un statut global incomplet et la liste des échecs. Un échec de préparation indispensable, une corruption d’état ou une impossibilité de poursuivre en sécurité provoque un arrêt global coordonné. L’annulation utilisateur et l’expiration restent globales.

Chaque point d’entrée de worker intercepte toutes les exceptions. Un `std::bad_alloc` déclenche l’arrêt global coordonné, avec un diagnostic minimal évitant les allocations supplémentaires. Le coordinateur rejoint tous les threads démarrés avant de libérer leurs données, y compris si la création d’un worker échoue.

Le plafond temporel peut changer l’ensemble des résultats terminés selon le nombre de workers. Ne pas promettre un classement identique sous un budget mural saturé. Pour les tests de déterminisme, utiliser des tâches terminées sans expiration ou un budget de travail fixe.

Si le piano, ses données ou les paramètres changent pendant le calcul, annuler le calcul courant et demander l’arrêt des workers. L’instantané reste valide jusqu’à leur jonction. Identifier chaque calcul par une génération et ignorer ses messages tardifs. Aucun résultat de l’ancien état ne doit être appliqué au nouveau piano. Une nouvelle exécution utilise un nouvel instantané.

## 7. Interface et journaux

Seul le coordinateur publie les messages vers l’application. Les workers remontent des événements légers par une file protégée. Ne pas envoyer de changement de note pour chaque essai. Préserver la sélection et la personnalisation existantes.

Afficher une progression globale fondée sur les tâches terminées et distinguer préparation, calcul et arrêt.

Pour la courbe en cours de calcul, proposer un seul droit d’affichage, représenté par un sémaphore de capacité 1 ou un mécanisme équivalent. Au début d’une tâche, le worker tente de le prendre sans attendre. S’il l’obtient, il peut publier des instantanés de sa courbe à fréquence limitée. Sinon, il calcule normalement sans publier de courbe.

Le propriétaire rend le droit à la fin de la tâche, y compris en cas d’annulation ou d’exception, au moyen d’un garde RAII. Une tâche suivante peut alors le prendre. Aucune attente d’affichage ne bloque les calculs. Le coordinateur transmet les instantanés au thread principal, seul autorisé à modifier les widgets. Chaque instantané porte l’identifiant du calcul et de la tâche pour écarter les messages périmés. Un changement de propriétaire peut changer la courbe visible, sans modifier la recherche ni son classement. En l’absence de propriétaire, conserver la dernière courbe affichée ou la vue initiale.

Une variante à évaluer consiste à faire désigner par le coordinateur la tâche active de plus petit identifiant. Elle stabilise le choix pour un ensemble donné de tâches actives. Le suivi des tâches et le transfert des instantanés nécessitent toujours une synchronisation sûre. Le sémaphore non bloquant reste la proposition initiale.

Les traces sont privées puis regroupées dans l’ordre des identifiants. Journaliser le nombre de workers, les temps de préparation, de calcul et de collecte, les durées par tâche, le nombre de tâches et le statut d’arrêt. Mesurer la mémoire maximale. Les journaux détaillés de balayage restent optionnels.

## 8. Mémoire

Mesurer la taille des banques par échelle, des accumulateurs et des traces sur Gaveau, ept3 et un piano atypique. Éviter la copie des gros spectres pour chaque tâche. Déterminer le nombre de workers admissible avant lancement à partir d’un budget mémoire explicite.

Au démarrage, relever la mémoire physique disponible du système et réserver une marge pour Windows et les autres applications. Sur Windows, `GlobalMemoryStatusEx` fournit notamment `ullAvailPhys`. Estimer le surcoût maximal par worker à partir des mesures du moteur, banques et traces comprises. Le nombre retenu est le minimum du plafond CPU, du plafond de 5 et du nombre de workers que permet le budget mémoire restant. Si les mesures manquent, commencer prudemment à 1 worker.

Sur la machine de test, la mesure ponctuelle a indiqué 6 cœurs, 12 processeurs logiques, environ 16 Gio de RAM visible et 5,2 Gio libres selon WMI. EPT utilisait environ 300 Mio en mémoire résidente au moment de la mesure. Ces valeurs varient et ne représentent pas le coût d’un worker. Mesurer ce surcoût avant de fixer le budget par défaut.

Pour les premiers calculs de capacité, 200 Mo supplémentaires par worker constituent une hypothèse à vérifier. Cinq workers représenteraient alors environ 1 Go supplémentaire, hors données partagées et marge système. Mesurer le pic de mémoire privée et le coût incrémental entre 1, 2, 4 et 5 workers, avec plusieurs échelles et les traces activées puis désactivées. Éviter de compter plusieurs fois les tables partagées. Les 200 Mo ne constituent pas une limite garantie.

Le retour de relecture cite des mesures antérieures de 1,5 à 11,8 Mo par niveau de banque et 44,1 Mo pour neuf niveaux. Confirmer leur méthode et leur périmètre sur les banques actuelles avant de les utiliser pour le budget. À 44,1 Mo par ensemble, passer de cinq copies à une économiserait environ 176 Mo pour les seules tables. Mesurer séparément accumulateurs et traces, notamment `mSweepTrace`.

Si le budget est dépassé, réduire le nombre de workers et l’annoncer. Ne pas modifier silencieusement les échelles, les candidats ou la précision. Libérer les contextes après jonction des workers.

## 9. Validation

1. Capturer des références séquentielles sur Gaveau, ept3 et un troisième piano, avec paramètres et version enregistrés.
2. Comparer les modes 1, 2 et 4 workers sans expiration. Vérifier les pitches, H moteur, H commun, R_break, J, ancrage et classement par identifiant.
3. Vérifier les branches Final, F2, M2, A+, M2 après A+, VarC et PC2. Tester les trois séquences multi-échelles et les deux ordres disponibles.
4. Répéter chaque configuration. Viser l’égalité bit à bit sur le même exécutable. Documenter toute différence et vérifier les accumulations avant d’accepter une tolérance numérique.
5. Tester annulation, expiration, exception, absence de mémoire disponible, ouverture d’un autre piano et retouche après calcul. Vérifier qu’aucun worker ne survit à la fin du calcul.
6. Contrôler les accès concurrents avec ThreadSanitizer sur une plateforme compatible, par exemple Linux avec Clang. MSVC ne fournit pas TSan. ASan peut compléter les tests mémoire sous MSVC et ne détecte pas les courses. Tester aussi le binaire Windows/MSVC avec des stress tests d’annulation, de changement de piano et de retouche pendant le calcul.
7. Mesurer temps mural, temps CPU et mémoire pour 1, 2, 4 workers puis davantage si utile. Comparer aussi un calcul court pour détecter le coût de lancement.
8. Mélanger la file avec une graine fixe et injecter des délais de test aux points de synchronisation. Comparer les résultats par identifiant avec la référence sans expiration. Tester 1, 2, 4 et 5 workers, puis 12 uniquement en stress si la mémoire le permet. Cette répétition accroît la confiance dans l’indépendance à l’ordonnancement sans prouver l’absence de courses.

## 10. Livraison progressive

- Étape A — Extraire les données figées et le contexte de recherche. Garder un seul worker et vérifier les références.
- Étape B — Ajouter la file, l’annulation et la collecte déterministe. Activer deux workers dans un mode de test.
- Étape C — Étendre aux comparaisons complètes, mesurer et régler les limites mémoire.
- Étape D — Après validation, proposer Automatique / Séquentiel / Nombre de workers dans les réglages avancés. Conserver un retour au séquentiel.

Comparer séquentiel et parallèle sans expiration sur un petit plan de référence, puis mesurer les grandes campagnes. Aucun objectif de 45 minutes n’est garanti avant mesure.

## 11. Points à vérifier pendant les essais

- Mesurer le gain du partage des tables et le coût des scratchs privés.
- Vérifier le nombre de tâches prêtes et l’occupation réelle pour les modes courts et complets.
- Fixer la marge mémoire automatique à partir des mesures sur les machines visées.
- Valider la fréquence de publication des aperçus et le comportement en cas d’échec récupérable.

L’élimination anticipée des recherches peu prometteuses reste hors périmètre. Elle modifierait la sélection et demanderait une validation acoustique séparée.
