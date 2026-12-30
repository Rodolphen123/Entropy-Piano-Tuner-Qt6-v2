# Banc expérimental des graves

Ce banc Python indépendant compare les objectifs décrits dans les essais C0, C5a, C5b, C6, C7 et C8. Il ne modifie aucun fichier EPT. Dépendances Python, NumPy et SciPy.

## Utilisation

Depuis la racine du dépôt, par exemple dans PowerShell

```powershell
python scripts/bass_bench.py "docs-v2/gaveau v2.ept" --break-key 29 --upper-hz 3979 --sweeps 1 --out scripts/bass_bench_results/gaveau
```

Le dossier de sortie contient `results.json` et `curves.csv`. Les notes sont exprimées en cents par rapport à ET 440. Le JSON contient les courbes complètes, le coût de chaque méthode, H commun dBA et les battements estimés sur les pics appariés avec leur nombre de mesures.

Options utiles

- `--modes C0,C0free,C5a,C5b,C6,C7,C8` choisit les méthodes.
- `--lambda 2e-5` règle la courbure.
- `--weight19 0.5` modifie le poids des douzièmes de C5b.
- `--mu 0` désactive le rappel pour les méthodes expérimentales. C0 reproduit volontairement le témoin dBC avec rappel à 5e-5, C0free le témoin sans rappel.
- `--sweeps 2` augmente le nombre maximal de balayages par étape.
- `--break-key` est l’indice de la première touche après la rupture, en partant de zéro.

## Méthodes

| Méthode | Objectif expérimental |
|---|---|
| C0 | Entropie globale, dBC dans les graves et rappel 5e-5 |
| C0free | Même entropie, rappel nul |
| C5a | Recouvrement des paires +12 et +24 |
| C5b | Recouvrement des paires +12, +19 et +24 |
| C6 | Entropie globale pondérée par rang, poids lorentzien centré sur 7 |
| C7 | Entropie dBA et battements 6:3 / 8:4 avec B(n) ajusté |
| C8 | Mélange dBA/dBC par rang, coefficients expérimentaux non calibrés |

Les familles C1 à C4 des anciens essais désignent des départs ou des configurations distinctes. Elles ne sont pas de nouveaux objectifs dans ce banc.

## Limites de comparaison

Le banc optimise les graves depuis une approximation de C13-bis-B, les touches supérieures restant fixes. Il utilise une interpolation logarithmique des B disponibles, un lissage à phase nulle suivi d’une interpolation linéaire et une recherche locale en deux étapes. Le prétraitement, les bornes, le calcul de B, les mouvements et les critères d’arrêt peuvent différer du C++ et du prototype Gemini. Ce banc ne reproduit pas toute la recherche V2 ni sa continuation multi-échelle. T4 est désactivé.

Le modèle B(n) est un ajustement robuste des pics appariés à ±20 cents du modèle. Les pics manquants entraînent un repli vers B constant. Les battements de contrôle utilisent uniquement des pics mesurés appariés. Une couverture faible limite leur interprétation.

C5a/C5b minimisent l’opposé de l’interaction moyenne des paires normalisées à masse 1, plus la courbure. L’échelle de leur coût diffère de celle de l’entropie globale. Les objectifs de méthodes différentes ne sont pas directement comparables. Les rangs de C6/C8 sont attribués aux bins selon le modèle B.

Pour une validation de production, comparer les résultats aux courbes C++ et aux courbes complètes exportées par le prototype de référence. Les écarts doivent être expliqués avant de conclure à une validation acoustique.

## Retests des pistes historiques

`bass_legacy_bench.py` explore les injections 1 à 3, les pénalités de courbure, la pente asymétrique, les coupures, les poids par rang, dBC et sans SPLA, le départ historique et les pics reconstruits.

```powershell
python scripts/bass_legacy_bench.py "docs-v2/gaveau v2.ept" --break-key 29 --upper-hz 3979 --out scripts/bass_legacy_results/gaveau
```

Les coefficients historiques complets ne sont pas disponibles. Les variantes de courbure et de pente sont des approximations explicites du banc. Les pics sont reconstruits avec des gaussiennes de largeur fixe. Les résultats servent à explorer les hypothèses, sans établir une reproduction exacte des anciens essais. Les fichiers JSON et CSV contiennent les courbes et les mesures de chaque variante.
