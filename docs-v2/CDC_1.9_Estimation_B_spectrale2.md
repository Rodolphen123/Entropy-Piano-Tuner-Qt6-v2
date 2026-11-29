================================================================================
CDC V2 — CHAPITRE 1.9 : ESTIMATION SPECTRALE DE L'INHARMONICITÉ B PAR TOUCHE
(Voie B principale) — version 1.1, révisée après revue technique
================================================================================

1.9  Estimation spectrale de l'inharmonicité B par touche

EN BREF
Estimer conjointement l'inharmonicité B et la fondamentale effective f1 de
chaque touche à partir d'une FFT haute résolution du signal PCM brut capturé
lors du scan (Voie B), plutôt que depuis le spectre log-binné stocké dans les
fichiers .ept (Voie A, reléguée en annexe rétrospective, cf. 1.9.7).
L'estimation repose sur une linéarisation algébrique exacte, pondérée selon
l'incertitude fréquentielle des pics (le SNR ne sert de proxy qu'après
calibration). Elle produit un score de confiance destiné à la section 9.1 et reste soumise
à une validation expérimentale stricte (section 7.2) avant toute substitution
du B utilisé par le moteur.

--------------------------------------------------------------------------------
1.9.1  Justification architecturale : Voie B (PCM brut) vs Voie A (.ept)

  Critère            Voie A (.ept, annexe)          Voie B (PCM brut, principale)
  Source             Spectre log-binné (10 800      Signal temporel PCM brut
                     bins, pas de 1 cent,           capturé pendant le scan,
                     fmin = 20,601722 Hz)           avant tout prétraitement
  Résolution         Grille de représentation       Résolution physique fixée
                     à 1 cent ; interpolation       par durée d'observation et
                     possible mais limitée          fenêtre ; interpolation
                                                    sous-bin possible si pic isolé
  Biais              Biais du mapping log-binné +   Biais de mapping éliminé ;
                     interpolation sous-bin sur     biais résidual d'interpolation
                     ln(amplitude) + mollification  de fenêtre, à quantifier en 7.2
  Usage              Diagnostic rétrospectif        Calculée à la volée lors de
                     d'anciens fichiers uniquement  l'acquisition ; pics persistés
                                                    dans le .ept (cf. 1.9.4)

Note de cadrage : le plancher de résolution lié au pas de 1 cent ne concerne
que la Voie A. La Voie B ne conserve pas le PCM brut dans le .ept (stockage
prohibitif et inutile) : elle extrait immédiatement la liste des pics haute
résolution (f_n, A_n, SNR_n), qui, elle, est persistée (cf. 1.9.4).

--------------------------------------------------------------------------------
1.9.2  Hook dans le code partagé et paramètres de la FFT

Intégration dans signalanalyzer.cpp (règle directrice n°3) :
  - À chaque nouveau scan de touche, extraire les candidats haute résolution
    depuis les échantillons PCM avant le prétraitement audio, quel que soit le
    moteur de calcul qui sera choisi ensuite. Le choix du moteur peut intervenir
    après le scan ou après réouverture du fichier ; les pics doivent donc être
    disponibles dans le .ept pour V2 même si le moteur historique a servi.
  - Cette extraction additionnelle ne change pas les valeurs ni le flux de
    calcul de l'analyse historique ; elle ajoute du travail pendant le scan et
    une petite quantité de métadonnées au .ept. Mesurer ce coût et valider la
    non-régression des résultats historiques.
  - Ne pas conditionner la capture au moteur actif au moment du scan : cela
    créerait des fichiers incomplets si l'utilisateur sélectionne V2 plus tard.
    Les anciens .ept sans `<highrespeaks>` restent valides et utilisent la voie
    spectrale ou l'estimation inter-touches prévue en 1.3.

Paramètres de la FFT haute résolution :
  - Fenêtrage : Hann ou Blackman-Harris (réduisant les fuites spectrales du
    fondu linéaire de 2 % actuel, cf. constat C11), sur une durée
    d'enregistrement suffisante pour que le sustain domine le transitoire
    d'attaque.
  - Zero-padding : facteur 4x à 8x, à évaluer, pour densifier la grille
    fréquentielle interpolée avant affinage local. Le zero-padding n'ajoute
    pas d'information et n'améliore pas la résolution physique : celle-ci
    dépend de la durée analysée, de la fenêtre, du SNR et de la séparation
    des composantes. Le sous-bin concerne l'estimation d'un pic isolé, pas la
    séparation de deux raies que la durée ne permet pas de résoudre.

Protocole physique de scan :
  - Le jeu de référence comprend des scans dans les conditions d'utilisation
    normales. Sur un sous-ensemble contrôlé, utiliser aussi une bande
    d'étouffe (strip mute) pour isoler une corde du chœur et étudier l'effet
    du battement d'unisson. Ne pas considérer les mesures avec étouffe comme
    directement interchangeables avec les scans normaux : elles peuvent
    représenter une corde plutôt que le chœur utilisé à l'accord.
  - Profils contrastés par registre à ventiler dans les tests :
    1. Graves (cordes simples filées) : pas d'effet de chœur, B très faible
       (~1e-4) mais spectre très riche (n jusqu'à 15-25).
    2. Médiums (chœurs de 2-3 cordes avec étouffe) : les cordes étouffées
       vibrent encore faiblement par résonance sympathique à leurs fréquences
       propres (proches mais légèrement désaccordées) ; de plus une corde
       unique possède deux plans de polarisation (perpendiculaire et parallèle
       à la table) légèrement décalés en fréquence. Le confondant générique
       associé est donc « une raie parasite de faible amplitude légèrement
       désaccordée », et non un unisson non étouffé.
    3. Aigus (au-delà de C6 ≈ 1050 Hz, à titre d'illustration seulement :
       le garde-fou réel est structurel, cf. 1.9.3.C) : décroissance rapide,
       seuls n = 1, 2, parfois 3 émergent du bruit.

--------------------------------------------------------------------------------
1.9.3  Extraction des partiels et estimation conjointe (f1, B)

A.  Extraction des pics et estimation du bruit local
Pour chaque rang de partiel attendu n dans [1, N_max] :
  1. Prédiction d'une fenêtre de recherche autour de
     f_n_init = n * f1_init * sqrt((1 + B_init*n^2) / (1 + B_init)),
     avec f1_init issu de la fréquence stockée et B_init issu de
     getExpectedInharmonicity.
  2. LARGEUR DE FENÊTRE : la largeur croît avec le stretch prédit, sinon les
     partiels des graves sont manqués ou confondus. Exemple : B réel = 4e-4,
     B_init = 2e-4, à n = 20 l'erreur de prédiction vaut environ
     866 * 2e-4 * (400 - 1) ≈ 69 cents. Mise en oeuvre : demi-largeur
     ≈ stretch estimé (866 * |B_init| * (n^2 - 1) cents) + marge fixe.
  3. Détecter et conserver un ensemble de pics candidats (pas seulement le
     maximum unique), puis affiner leurs fréquences sous-bin. Estimer le bruit
     local dans les mêmes unités spectrales, hors des bins de pics. Définir
     explicitement SNR_n (rapport linéaire amplitude/bruit, ou dB) et son
     calcul. Le seuil minimal (ex. SNR_n < 6 en rapport linéaire) est à
     calibrer ; ne pas mélanger SNR en dB et rapport linéaire.
  4. Comme les fenêtres initiales utilisent f1_init et B_init, leur
     sélection peut biaiser l'ajustement vers le modèle initial. Garder les
     candidats alternatifs dans une fenêtre suffisamment large et documenter
     les limites de cette fenêtre ; ne pas sauvegarder uniquement le pic déjà
     choisi comme « partiel n ».
  5. RECHERCHE EN DEUX PASSES (recommandée) : premier ajustement sur les
     partiels bas (peu sensibles à B), ré-estimation de (f1, B), puis
     recherche des partiels hauts avec la prédiction affinée. Évite un biais
     de sélection par registre quand B_init est imprécis.

B.  Linéarisation algébrique exacte
Plutôt qu'une optimisation non linéaire sensible aux minima locaux sur
  f_n = n * f1 * sqrt((1 + B*n^2) / (1 + B)),
on pose y_n = (f_n / n)^2, ce qui donne exactement :
  y_n = alpha + beta * n^2,   avec   alpha = f1^2 / (1 + B)
                                    beta  = f1^2 * B / (1 + B)
Régression linéaire pondérée (poids w_n, cf. C) en forme close, puis :
  B  = beta / alpha
  f1 = sqrt(alpha + beta)
(Transformation vérifiée : alpha + beta = f1^2.)

C.  Garde-fous physiques, pondération et filtrage des outliers
  - Rejet des faux partiels (modes longitudinaux, résonances de table et de
    chevalet, notamment autour du Break, touches 20 à 35) : premier
    ajustement robuste (Huber ou Theil-Sen), puis exclusion de tout partiel
    s'écartant de plus de 15 cents (en cents sur f_n par rapport à la courbe
    prédite) avant le calcul final de (alpha, beta).
  - PONDÉRATION : propager l'incertitude de fréquence dans la variable
    ajustée y_n = (f_n/n)^2 : Var(y_n) ≈ (2*f_n/n^2)^2 * Var(f_n), puis
    utiliser un poids inverse de cette variance. SNR_n peut servir de proxy
    pour Var(f_n) seulement si sa relation à l'incertitude est calibrée. Un
    plancher de poids (par exemple 0,1 du poids maximal) est une hypothèse à
    tester : il ne doit pas redonner trop d'influence à un pic bruité.
  - CONDITION DE LEVIER : l'ajustement n'est déclaré identifiable que si
    K >= 4 partiels valides ET n_max >= 6 ET (n_max^2 - n_min^2) >= 30.
    Justification : la matrice de conception [1, n^2] devient quasi
    colinéaire quand les partiels valides sont concentrés aux bas rangs ;
    un fit peut alors produire un résidu excellent et un B absurde.
    Si la condition échoue (typiquement dans l'extrême aigu), l'estimation
    directe est déclarée non identifiable (confiance = 0) et le système
    bascule automatiquement sur l'extrapolation inter-touches (section 1.3).
  - INCERTITUDE : estimer la matrice de covariance complète de (alpha, beta)
    depuis la régression pondérée. Pour B = beta/alpha, utiliser la méthode
    delta avec g = (-beta/alpha^2, 1/alpha) et Var(B) ≈ g^T Cov(alpha,beta) g.
    Ne pas omettre le terme de covariance entre alpha et beta. Si l'ajustement
    final est robuste, utiliser une estimation d'incertitude compatible avec
    cette méthode (par exemple covariance robuste ou bootstrap des fenêtres),
    plutôt que la covariance classique des moindres carrés. Calibrer le
    résultat sur les scans.
  - Bornes physiques : tout résultat hors de B dans [1e-6, 0,05] est rejeté.
  - Les valeurs numériques (6, 30, 0,1, seuil SNR, 15 cents) sont des points
    de départ, à calibrer sur les scans de référence de la section 7.2.

--------------------------------------------------------------------------------
1.9.4  Persistance des pics haute résolution dans le .ept

  - Le PCM brut reste volatil et n'est pas écrit dans le .ept. Les candidats
    de pics extraits pendant le scan sont persistés pour permettre de refaire
    l'ajustement après fermeture du programme. Plusieurs candidats peuvent
    être conservés pour un même rang n afin de réduire le biais de sélection.
  - SCHÉMA XML DISTINCT : utiliser un conteneur versionné `<highrespeaks>` et
    des enfants `<highrespeak>` ; ne pas réutiliser le nom `<peak>`, utilisé
    par la V1 pour l'affichage et la reconnaissance de touche.
    Exemple :

        <highrespeaks version="1" extractorVersion="1"
                      samplingRateHz="48000" analysisSamples="32768"
                      fftSize="131072" window="hann"
                      zeroPaddingFactor="4" f1SeedHz="220.0" bSeed="0.0002">
          <highrespeak n="2" frequencyHz="440.123" intensity="0.0123"
                       snrLinear="18.4" candidate="1"/>
        </highrespeaks>

    `intensity` est le module linéaire de la FFT avec la normalisation de
    fenêtre documentée ; `snrLinear` est un rapport amplitude/bruit linéaire.
    Les noms d'attributs et unités sont fixes et documentés. Le lecteur doit
    consommer ou ignorer le conteneur complet sans interpréter ses enfants
    comme les `<peak>` V1. Le nouveau lecteur doit enregistrer et charger les
    candidats sous `<highrespeak>` ; il ne doit ni fusionner ni réinterpréter
    la liste `<peak>` existante.
  - Persister aussi les paramètres nécessaires pour interpréter/reproduire
    l'extraction : version de l'extracteur, fréquence d'échantillonnage,
    durée/longueur réelle analysée, taille FFT réellement calculée, fenêtre,
    facteur de zero-padding et valeurs initiales `f1SeedHz` / `bSeed` utilisées
    pour limiter la recherche des candidats. Ainsi, les pics stockés ne sont
    pas présentés comme une détection indépendante du modèle initial. Une
    modification de l'extracteur ou de ces paramètres peut invalider les pics ;
    prévoir un mécanisme de versionnement.
  - La taille exacte dépend du nombre de candidats conservés et doit être
    mesurée sur des scans représentatifs. Cas d'usage : scan en plusieurs
    sessions ; les touches non scannées ou sans candidats valides n'ont pas
    de conteneur.
  - RESTE VOLATIL : les résultats du fit (alpha, beta, B, f1, score de
    confiance), recalculés depuis les candidats au chargement. Le coût doit
    être mesuré, même s'il est attendu faible.
  - TOLÉRANCE : un .ept mélangeant touches avec et sans pics (scan partiel,
    aigu sans partiels exploitables) est un état normal, pas une erreur ; le
    calcul bascule sur la section 1.3 pour les touches sans pics, sans
    jamais bloquer.

--------------------------------------------------------------------------------
1.9.5  Validation croisée stratifiée et score de confiance (vers 9.1)

  - Validation croisée stratifiée sur partiels hauts : l'écart
    d'inharmonicité d'un partiel de rang n vaut approximativement
    delta_c(n) ≈ 866 * B * (n^2 - 1) cents ; la sensibilité à B croît en n^2.
    Pour valider le fit joint (f1, B) (qui a un degré de liberté de plus
    qu'un fit à f1 fixé), on ajuste (alpha, beta) sur les partiels
    bas/intermédiaires (n <= n_pivot) et on mesure l'erreur de prédiction en
    cents sur les partiels hauts (n > n_pivot).
  - Score de confiance C_k dans [0, 1] combinant : le nombre de partiels
    valides K, l'étendue des rangs couverts (n_max^2 - n_min^2), l'erreur
    quadratique moyenne pondérée des résidus (en cents), ET une pénalité sur
    SE(B)/B : une estimation au dénominateur instable est déclassée même
    avec un beau résidu. Les composantes et leur calibration doivent être
    documentées ; C_k n'est pas interprété comme une probabilité tant que sa
    calibration ne le justifie pas.
  - Interface envisagée avec 9.1 : après validation du 1.9 et décision
    explicite d'intégration, C_k pourra contribuer à la détection d'outliers
    ou à la pondération de la tendance robuste inter-touches. Le 1.9 seul
    n'active aucune pénalisation automatique de B_mesure.
  - Sanity check croisée (quasi gratuite) : comparer le B estimé par la
    Voie B au B stocké par touche dans le .ept ; un écart systématique par
    registre est un signal de diagnostic.

--------------------------------------------------------------------------------
1.9.6  Socle épistémique

  - Aucune mesure acoustique sur un piano réel ne donne accès à un « B vrai »
    absolu ; l'estimation spectrale mesure un B effectif, dépendant de la
    corde, du chevalet et de l'étouffe.
  - Par conséquent, l'estimation du 1.9 ne remplace jamais automatiquement le
    B utilisé par le moteur d'optimisation (section 1.3) tant que son gain
    sur la courbe d'accordage finale n'a pas été démontré expérimentalement
    (protocole 7.2).

--------------------------------------------------------------------------------
1.9.7  Annexe : Voie A rétrospective (optionnelle)

  - Objet : diagnostic rétrospectif sur d'anciens fichiers .ept uniquement.
  - Limites documentées : plancher de résolution lié aux bins de 1 cent ;
    biais du mapping log-binné (interpolation sous-bin sur ln(amplitude),
    cf. findAccuratePeakFrequency) ; spectre déjà prétraité.
  - Usage : comparaison croisée avec la Voie B et les B stockés, jamais
    source de vérité.

================================================================================
AJOUT À LA SECTION 7.2 (protocole de validation, OBLIGATOIRE)
================================================================================

  - Les anciens fichiers .ept ne peuvent pas servir de banc d'essai
    principal pour la Voie B (ni PCM brut, ni données propres : 8 touches à
    B = 0 identifiées sur spectres déjà traités).
  - Scans de référence obligatoires : jeu de scans dédiés comprenant
    plusieurs touches représentatives par registre (graves filées, zone du
    Break, médiums étouffés, aigus), chaque touche enregistrée 2 à 3 fois
    consécutivement dans les mêmes conditions (même étouffe, même frappe)
    afin de mesurer la répétabilité (écart-type de B et de f1 entre prises).
  - Tests synthétiques de sensibilité :
    1. Doublets / résonances sympathiques : injecter une raie parasite de
       faible amplitude (-20 à -40 dB), légèrement désaccordée (1 à 8
       cents), à côté des partiels du médium, et mesurer la dérive induite
       sur B et f1.
    2. Profil basses filées : signal synthétique à très faible B (~1e-4)
       avec 15 à 20 partiels décroissants, pour vérifier l'extraction à
       n élevé et la largeur de fenêtre de recherche (1.9.3.A).
  - Vérifier qu'un ancien fichier sans `<highrespeaks>` s'ouvre et se calcule
    comme avant. Vérifier aussi le comportement d'une ancienne version qui
    ouvre puis réenregistre un fichier contenant ce conteneur : ne pas
    supposer qu'elle le préserve.
  - Critère de migration du hook (false -> true) : résultats du chemin legacy
    inchangés quand le hook est désactivé, répétabilité démontrée sur scans de
    référence, dérive caractérisée sur tests synthétiques et validation
    croisée stratifiée concluante.
================================================================================
