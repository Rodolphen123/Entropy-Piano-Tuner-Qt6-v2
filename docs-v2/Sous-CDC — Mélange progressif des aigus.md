# Sous-CDC — Mélange progressif des aigus

## 1. Objectif et statut

Deux variantes expérimentales du traitement des pics sont disponibles dans
Entropy minimizer V2. Elles cherchent à limiter le rabattement de l’extrême
aigu tout en préservant les mesures fiables autour de A4.

Les variantes sont implémentées. Leur validation sur plusieurs pianos et à
l’écoute reste à faire. Le réglage par défaut reste inchangé.

## 2. Sélection

Dans « Traitement des pics de haute fréquence » :

- « Mélange progressif + filtre étendu (expérimental) » utilise
  `progressive`.
- « Mélange progressif + filtre étendu + T4 (expérimental) » utilise
  `progressive_t4`.

Les anciens choix restent disponibles. La seconde variante applique le même
traitement, puis le renforcement T4 de la fondamentale si nécessaire.

## 3. Traitement spectral

Le traitement intervient après la normalisation initiale, le nettoyage,
la coupure basse, SPLA et la pondération des graves, avant mollification.
Il concerne les touches à partir de A4 inclus. Les touches inférieures
restent inchangées par cette option.

1. Utiliser la fréquence enregistrée et le B effectif pour déterminer la
   fondamentale et les partiels 2 à 6. Ignorer les partiels hors de
   20–10 000 Hz. Si la fréquence, B ou la fondamentale utilisable manque,
   laisser le spectre inchangé.
2. Entre 5/6 de la fondamentale et la coupure du moteur, conserver les bins
   situés à moins de 15 cents de la fondamentale ou d’un partiel prévu.
   Mettre les autres à zéro. Cette règle étend le filtre sous 5 kHz.
3. Dans les fenêtres de ±10 bins des partiels 2 à 6, mélanger le spectre
   filtré et un pic synthétique. Le pic est centré sur le bin théorique
   arrondi, avec une enveloppe `exp(-0.1 × distance²)` et une hauteur
   `fondamentale mesurée × 4^(-n)`. La fondamentale reste mesurée à
   cette étape.
4. Le poids synthétique varie linéairement en demi-tons. Il vaut 0 à A4,
   0,20 à A5 et 1 à A7, puis reste à 1. Entre A5 et A7, interpoler de
   0,20 à 1. À A6, le poids vaut 0,60. Les ancres sont relatives à
   `mKeyNumberOfA4`.
5. Pour `progressive_t4` seulement, appliquer ensuite T4 avec son poids
   configurable. T4 compare la fraction brute dans ±40 bins à 0,20 et
   renforce la fondamentale par maximum si elle est faible. Le total de
   référence est pris avant le traitement des pics. T4 peut donc modifier
   la fondamentale, y compris à A4 si la mesure y est faible.

Le filtre et le mélange modifient H moteur. H commun conserve sa chaîne
sur les spectres bruts. Aucune renormalisation supplémentaire n’est ajoutée.

## 4. Cache et journalisation

La politique, la coupure et, pour la variante T4, son poids entrent dans la
signature de prétraitement. Le moteur et l’évaluateur utilisent les mêmes
options. Le journal indique le nombre de touches modifiées et de
fondamentales renforcées.

## 5. Essais et validation

Le prototype `scripts/hf_filter_probe.py` a comparé les traitements sur
Gaveau avec les autres touches figées et un ajustement local des cinq
dernières. À poids T4 = 0,20, les dernières valeurs du mélange sont passées
de 15,9 / 14,8 / 16,0 / 20,0 / 24,0 à
16,0 / 14,9 / 16,0 / 20,0 / 24,1 cents depuis la courbe filtrée.
Ces valeurs sont indicatives. Le prototype utilise le B journalisé comme
approximation et ne reproduit pas toute l’optimisation native.

Après compilation, comparer ancien remplacement, filtre actuel, mélange
progressif et mélange progressif + T4 à paramètres identiques. Examiner
la fin de courbe, H commun, R_break, les butées et l’écoute. Répéter sur
plusieurs pianos avant de changer le défaut. H moteur et J dépendent du
traitement spectral choisi.
