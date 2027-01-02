"""Compare two V2 run logs, excluding timings and run identifiers.

Usage: python scripts/compare_multithreading_reference.py reference.json test.json
"""
import argparse
import json
import struct
from pathlib import Path


def load(path):
    with Path(path).open(encoding="utf-8-sig") as stream:
        return json.load(stream)


def equal(a, b):
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return struct.pack("!d", float(a)) == struct.pack("!d", float(b))
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(equal(x, y) for x, y in zip(a, b))
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(equal(a[k], b[k]) for k in a)
    return a == b


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference")
    parser.add_argument("test")
    args = parser.parse_args()
    a, b = load(args.reference), load(args.test)
    differences = []
    for label, run in (("référence", a), ("test", b)):
        if run.get("stopStatus") != "completed":
            differences.append(f"{label} incomplet : {run.get('stopStatus')}")
    for field in ("keyCount", "a4Index", "initialPitchC13", "recordedPitchesET440", "inharmonicityB"):
        if not equal(a.get(field), b.get(field)):
            differences.append(f"Entrée différente : {field}")
    def settings(run):
        return {k: v for k, v in run.get("parameters", {}).items() if k != "entropy"}
    if not equal(settings(a), settings(b)):
        differences.append("Paramètres différents (hors entropie calculée)")
    def candidates(run):
        return {c["candidateId"]: c for c in run["candidates"]}
    x, y = candidates(a), candidates(b)
    if x.keys() != y.keys():
        differences.append(f"Identifiants différents : absents {sorted(x.keys() - y.keys())}, ajoutés {sorted(y.keys() - x.keys())}")
    fields = ("completed", "evaluated", "finalCurveCents", "H_moteur", "H_commun", "R_Break", "J",
              "J_optimization", "bassAnchorPenalty", "bassAnchorWeight", "H_by_lambdaPass",
              "R_Break_by_lambdaPass", "lambdaPasses", "mollifierScalesByPass")
    for key in sorted(x.keys() & y.keys()):
        for field in fields:
            if not equal(x[key].get(field), y[key].get(field)):
                differences.append(f"{key} : {field}")
    if a.get("selectedCandidate") != b.get("selectedCandidate"):
        differences.append("Sélection différente")
    if differences:
        print("\n".join(differences))
        return 1
    print(f"Identiques sur les champs comparés, {len(x)} résultats.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
