"""Compare les journaux V2 et produit des tableaux par piano et un bilan commun.

Exemple PowerShell
  python scripts/analyse_window_comparisons.py --run "Pleyel=chemin.json" --run "Gaveau=chemin.json" --output docs-v2/results-window-sweeps

Le bilan commun utilise uniquement les identifiants présents dans tous les journaux.
NumPy est utilisé pour reproduire le filtre de similarité de l’interface.
"""

import argparse
import csv
import json
import re
from collections import defaultdict
from pathlib import Path

import numpy as np


SUFFIX = re.compile(r"_L(\d+)_O(1|5b)_S(\d+)_W(\d+)$")
EPS = 1e-10
METHODS = {"F2_W10_Post": "F2", "M2-PostCD": "M2", "M2-PostA+": "M2 après A+"}
SCALES = {1: "×1", 3: "×3 → ×1", 4: "×4 → ×2 → ×1"}


def load_run(name, path):
    with Path(path).open(encoding="utf-8-sig") as f:
        data = json.load(f)
    rows = []
    for c in data["candidates"]:
        m = SUFFIX.search(c["candidateId"])
        if not m or not c.get("completed") or not c.get("evaluated"):
            continue
        rows.append(dict(c, seed=c["candidateId"].split("_")[0],
                         lam=int(m[1]), order="O" + m[2], scale=int(m[3]), window=int(m[4])))
    if not rows:
        raise ValueError(f"Aucun résultat de comparaison terminé pour {name}")
    return {"name": name, "path": str(path), "data": data, "rows": rows}


def similar(a, b, pa, pb, anchor):
    if abs(a["R_Break"] - b["R_Break"]) > 50 + 1e-9 or len(pa) != len(pb):
        return False
    diff = pa - pb
    if np.sqrt(np.mean(diff * diff)) <= .3 + 1e-9 and np.max(np.abs(diff)) <= 1 + 1e-9:
        return True
    if len(diff) < 3 or not 0 <= anchor < len(diff) or abs(diff[anchor]) > 1e-9:
        return False
    residual = np.delete(diff, anchor)
    residual -= residual.mean()
    return np.sqrt(np.mean(residual * residual)) <= .3 + 1e-9 and np.max(np.abs(residual)) <= 1.5 + 1e-9


def filter_rows(run):
    rows = sorted(run["rows"], key=lambda c: c["J"])
    reps, mapping = [], {}
    anchor = run["data"]["a4Index"]
    for c in rows:
        pitch = np.asarray(c["finalCurveCents"])
        for rank, (other, op) in enumerate(reps, 1):
            if similar(c, other, pitch, op, anchor):
                mapping[c["candidateId"]] = rank
                break
        else:
            reps.append((c, pitch))
            mapping[c["candidateId"]] = len(reps)
    return [c for c, _ in reps], mapping


def fmt(value):
    return f"{value:.9f}".replace(".", ",")


def method_name(value):
    return METHODS.get(value, value)


def best_groups(rows, dimension):
    groups = defaultdict(list)
    for c in rows:
        groups[c[dimension]].append(c)
    out = []
    for key, group in groups.items():
        best = min(group, key=lambda c: c["J"])
        ties = [c for c in group if abs(c["J"] - best["J"]) <= EPS]
        out.append((key, best, ties))
    return sorted(out, key=lambda x: x[1]["J"])


def table(rows, dimension, mapping, all_rows=None):
    lines = ["| Rang | Réglage | Candidat | Méthodes ex æquo | J | Représentant |",
             "|---:|---|---|---|---:|---:|"]
    last, rank = None, 0
    for pos, (key, c, ties) in enumerate(best_groups(rows, dimension), 1):
        if last is None or abs(c["J"] - last) > EPS:
            rank = pos
        last = c["J"]
        label = (f"±{key}" if dimension == "window" else SCALES.get(key, str(key)) if dimension == "scale"
                 else {1: "1e-5", 2: "2e-5", 5: "5e-5"}.get(key, str(key)) if dimension == "lam"
                 else method_name(key) if dimension == "method" else str(key))
        if all_rows is not None:
            ties = [t for t in all_rows if t[dimension] == key and t["seed"] == c["seed"]
                    and abs(t["J"] - c["J"]) <= EPS]
        methods = ", ".join(sorted({method_name(t["method"]) for t in ties}))
        lines.append(f"| {rank} | {label} | {c['seed']} | {methods} | {fmt(c['J'])} | {mapping.get(c['candidateId'], '—')} |")
    return "\n".join(lines)


def report_run(run, output):
    reps, mapping = filter_rows(run)
    run["mapping"] = mapping
    data = run["data"]
    lines = [f"# {run['name']} — comparaisons V2", "",
             f"Journal `{Path(run['path']).name}`. {len(run['rows'])} résultats terminés, {len(reps)} représentants selon le filtre de similarité reconstitué. Statut `{data.get('stopStatus')}`.",
             "", "Les tableaux utilisent J de sélection. Les égalités sont regroupées à 1e-10 près. Le rang du représentant vient du filtre RMS/max/R_break de l’interface."]
    lines += ["", "## Candidats distincts — rang initial des courbes affichées", "",
              "| Rang initial | Candidat | Méthodes ex æquo | J |", "|---:|---|---|---:|"]
    seen = set()
    for rank, c in enumerate(reps, 1):
        if c["seed"] in seen:
            continue
        seen.add(c["seed"])
        methods = sorted({method_name(t["method"]) for t in run["rows"]
                          if t["seed"] == c["seed"] and abs(t["J"] - c["J"]) <= EPS},
                         key=lambda m: ({"Final": 0, "F2": 1, "M2": 2}.get(m, 3), m))
        lines.append(f"| {rank} | {c['seed']} | {', '.join(methods)} | {fmt(c['J'])} |")
    for dim, title in [("seed", "Candidats"), ("window", "Fenêtres W"), ("scale", "Multi-échelles"),
                       ("method", "Méthodes"), ("lam", "Lambda"), ("order", "Ordres")]:
        lines += ["", f"## {title} — tous les résultats", "", table(run["rows"], dim, mapping)]
        if dim in ("seed", "window", "scale"):
            lines += ["", f"### {title} — représentants affichés", "", table(reps, dim, mapping, run["rows"])]
    lines += ["", "## Courbes représentantes", "", "| Rang | Candidat | Méthode | J | Identifiant |", "|---:|---|---|---:|---|"]
    for i, c in enumerate(reps, 1):
        lines.append(f"| {i} | {c['seed']} | {method_name(c['method'])} | {fmt(c['J'])} | `{c['candidateId']}` |")
    (output / f"{run['name']}-tableaux.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def cumulative(runs, output):
    indexed = [{c["candidateId"]: c for c in r["rows"]} for r in runs]
    common = set.intersection(*(set(i) for i in indexed))
    if not common:
        raise ValueError("Aucun identifiant de configuration commun aux journaux")
    lines = ["# Bilan cumulatif des pianos", "",
             f"Pianos {', '.join(r['name'] for r in runs)}. {len(common)} configurations communes par piano.",
             "", "Seules les configurations terminées présentes dans tous les journaux sont comparées. Pour chaque rubrique, prendre le meilleur J de chaque piano dans ce périmètre. Le regret est l’écart au meilleur J de ce piano dans le périmètre commun. Le classement cumule les regrets, sans additionner les entropies brutes de pianos différents. Les minima par rubrique peuvent provenir de configurations différentes."]
    for dim, title in [("seed", "Candidats"), ("window", "Fenêtres W"), ("scale", "Multi-échelles"),
                       ("method", "Méthodes"), ("lam", "Lambda"), ("order", "Ordres")]:
        regrets = []
        for idx in indexed:
            subset = [idx[k] for k in sorted(common)]
            baseline = min(c["J"] for c in subset)
            regrets.append({key: c["J"] - baseline for key, c, _ in best_groups(subset, dim)})
        keys = set.intersection(*(set(r) for r in regrets))
        ordered = sorted(keys, key=lambda k: (sum(r[k] for r in regrets), str(k)))
        lines += ["", f"## {title}", "", "| Rang | Réglage | " + " | ".join(r["name"] for r in runs) + " | Regret moyen |",
                  "|---:|---|" + "---:|" * (len(runs) + 1)]
        last, rank = None, 0
        for pos, key in enumerate(ordered, 1):
            score = sum(r[key] for r in regrets) / len(regrets)
            if last is None or abs(score - last) > EPS:
                rank = pos
            last = score
            label = (f"±{key}" if dim == "window" else SCALES.get(key, str(key)) if dim == "scale"
                     else method_name(key) if dim == "method" else {1: "1e-5", 2: "2e-5", 5: "5e-5"}.get(key, str(key)) if dim == "lam" else str(key))
            values = [r[key] for r in regrets]
            lines.append(f"| {rank} | {label} | " + " | ".join(fmt(v) for v in values) + f" | {fmt(sum(values) / len(values))} |")
        if dim == "seed":
            lines += ["", "### Méthodes au meilleur J par piano", "",
                      "| Candidat | " + " | ".join(r["name"] for r in runs) + " |",
                      "|---|" + "---|" * len(runs)]
            for key in ordered:
                cells = []
                for idx in indexed:
                    candidates = [idx[k] for k in sorted(common) if idx[k]["seed"] == key]
                    best = min(c["J"] for c in candidates)
                    methods = {method_name(c["method"]) for c in candidates if abs(c["J"] - best) <= EPS}
                    cells.append(", ".join(sorted(methods, key=lambda m: ({"Final": 0, "F2": 1, "M2": 2}.get(m, 3), m))))
                lines.append(f"| {key} | " + " | ".join(cells) + " |")
    lines += ["", "Les méthodes absentes d’un journal restent dans son rapport individuel et sont exclues du bilan commun. Les paramètres acoustiques peuvent différer selon le piano. Vérifier les réglages de chaque journal avant de comparer."]
    (output / "bilan-cumulatif.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", action="append", required=True, help="Nom=chemin du journal JSON")
    parser.add_argument("--output", type=Path, default=Path("docs-v2/results-window-sweeps"))
    args = parser.parse_args()
    runs = [load_run(*item.split("=", 1)) for item in args.run]
    args.output.mkdir(parents=True, exist_ok=True)
    for run in runs:
        report_run(run, args.output)
    if len(runs) > 1:
        cumulative(runs, args.output)


if __name__ == "__main__":
    main()
