# Référence multithreading

`gaveau-sequentiel-A.json` est le journal séquentiel du Gaveau, terminé en 66,5 s avec 8 résultats. Il sert de référence pour l’étape A et les futurs essais à plusieurs workers.

Après compilation, relancer le même piano avec les mêmes paramètres et comparer le nouveau journal.

```powershell
python scripts/compare_multithreading_reference.py docs-v2/references-multithreading/gaveau-sequentiel-A.json "CHEMIN_DU_NOUVEAU_JOURNAL.json"
```

Le script compare les hauteurs et les indicateurs numériques sérialisés par identifiant. Les durées et identifiants de lancement sont ignorés. Une égalité après lecture du JSON ne garantit pas une égalité bit à bit des données binaires internes. Vérifier également que les deux essais sont terminés sans expiration et utilisent les mêmes réglages et options de compilation.
