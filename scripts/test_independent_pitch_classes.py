"""Experimental independent pitch-class search. Requires numpy, scipy, matplotlib.

Each class sees only its own spectra. No central partition is fixed except A4.
The adjacent-key curvature term is zero on a class mask, so it is measured
after assembly and is not optimized during the independent searches.
"""
import argparse
import csv
import json
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

from bass_bench import GRID, M, initial_curve, load_piano, note, prepare, tolerance


def xlogx(x):
    v = x[x > 0]
    return float(np.dot(v, np.log(v)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("piano", type=Path)
    parser.add_argument("--reference-log", type=Path, required=True)
    parser.add_argument("--break-key", type=int, required=True)
    parser.add_argument("--upper-hz", type=float, default=8000.)
    parser.add_argument("--mu", type=float, default=2e-6)
    parser.add_argument("--sweeps", type=int, default=3)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    log = json.loads(args.reference_log.read_text(encoding="utf-8-sig"))
    f1, b, rec, _, raw = load_piano(args.piano, args.break_key, args.upper_hz)
    if not np.allclose(rec, log["recordedPitchesET440"], atol=1e-6):
        raise ValueError("The log and piano do not have the same recorded pitches")
    # Use the actual C++ initial curve and bounds reference from the log.
    initial = np.asarray(log["initialPitchC13"], dtype=float)
    bounds = tolerance(len(initial), float(log["parameters"].get("toleranceScale", 1)))
    src, upper = prepare(raw, f1, b, "C5b", args.break_key, args.upper_hz, 1.)
    del raw
    n = len(initial)
    a4 = int(log.get("a4Index", 48))
    # Sparse linear interpolation of each prepared spectrum after a pitch shift.
    supports = []
    for row in src:
        nz = np.flatnonzero(row > 0)
        ix = np.union1d(nz, nz + 1)
        ix = ix[ix < M]
        supports.append((ix, row[ix], np.where(ix > 0, row[np.maximum(ix-1, 0)], 0.)))

    def shifted(k, pitch):
        shift = pitch - rec[k]
        q = int(np.floor(shift))
        frac = shift - q
        ix, a, prev = supports[k]
        dest = ix + q
        keep = (dest > 100) & (dest < upper)
        return dest[keep], ((1-frac)*a + frac*prev)[keep]

    def add(total, spectrum, sign=1.):
        ix, values = spectrum
        total[ix] += sign * values
        np.maximum(total, 0., out=total)

    def full_h(p):
        agg = np.zeros(M)
        for k in range(n):
            add(agg, shifted(k, p[k]))
        mass = agg.sum()
        return float(np.log(mass) - xlogx(agg) / mass) if mass else 0.

    p = np.round(initial, 1)
    p[a4] = initial[a4]
    stages = []
    for pc in range(12):
        keys = [k for k in range(n) if (k-a4) % 12 == pc]
        movable = [k for k in keys if k != a4]
        total = np.zeros(M)
        spectra = {k: shifted(k, p[k]) for k in keys}
        for spectrum in spectra.values():
            add(total, spectrum)
        for sweep in range(args.sweeps):
            changed = False
            for k in movable:
                old = p[k]
                add(total, spectra[k], -1.)
                mass0, log0 = float(total.sum()), xlogx(total)
                def score(value, spec):
                    ix, v = spec
                    before = total[ix]
                    mass = mass0 + float(v.sum())
                    logsum = log0 + xlogx(before + v) - xlogx(before)
                    h = np.log(mass) - logsum/mass if mass > 0 else 0.
                    anchor = args.mu * (value-initial[k])**2 if k < args.break_key else 0.
                    return float(h + anchor)
                best, bestspec = old, spectra[k]
                bestscore = score(old, bestspec)
                lo, hi = initial[k]-bounds[k], initial[k]+bounds[k]
                for tick in range(int(np.ceil(lo*10-1e-8)), int(np.floor(hi*10+1e-8))+1):
                    value = tick/10.
                    spec = shifted(k, value)
                    s = score(value, spec)
                    tie = abs(s-bestscore) <= 1e-12
                    if s < bestscore-1e-10 or (tie and (abs(value-initial[k]), value) < (abs(best-initial[k]), best)):
                        best, bestspec, bestscore = value, spec, s
                p[k], spectra[k] = best, bestspec
                add(total, bestspec)
                changed |= abs(best-old) > 1e-8
            if not changed:
                break
        stages.append({"pitchClassFromA": pc, "keys": keys, "sweeps": sweep+1})
        print("Class", pc, "keys", len(keys), "sweeps", sweep+1, flush=True)

    curves = {"C13": initial, "Independent": p}
    for candidate in log["candidates"]:
        if candidate["candidateId"] in ("C2pc", "C3pc"):
            curves[candidate["candidateId"]] = np.asarray(candidate["finalCurveCents"])
    transitions = [args.break_key, log.get("extraCurvatureBreak1", 0), log.get("extraCurvatureBreak2", 0)]
    alpha = float(log["parameters"].get("breakAttenuation", .1))
    def metrics(curve):
        d = np.diff(curve, n=2)
        weights = np.ones(len(d))
        for boundary in transitions:
            for center in (boundary-1, boundary):
                if 1 <= center < n-1:
                    weights[center-1] = alpha
        return {"H_full_python": full_h(curve), "R_break": float(weights @ (d*d)),
                "max_abs_d2": float(np.max(np.abs(d))),
                "RMS_bass_vs_C13": float(np.sqrt(np.mean((curve[:args.break_key]-initial[:args.break_key])**2)))}
    result = {"input": str(args.piano), "referenceLog": str(args.reference_log), "mu": args.mu,
              "note": "Independent classes; H only within class plus bass anchor. No curvature triplets within a class. Python spectral preprocessing is approximate.",
              "metrics": {name: metrics(q) for name, q in curves.items()}, "stages": stages}
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out/"results.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    with (args.out/"curves.csv").open("w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerow(["key", "note", *curves])
        for k in range(n): writer.writerow([k, note(k), *(q[k] for q in curves.values())])
    fig, axes = plt.subplots(2, 1, figsize=(12, 7), constrained_layout=True)
    for ax, end in zip(axes, (n, min(args.break_key+4, n))):
        for name, q in curves.items(): ax.plot(np.arange(end), q[:end], '.-', label=name, alpha=.85)
        ax.set_ylabel("Cents vs ET 440")
        ax.set_xlabel("Key index")
        ax.grid(alpha=.25)
    axes[0].legend(ncol=4)
    fig.savefig(args.out/"curves.png", dpi=150)
    plt.close(fig)
    print(json.dumps(result["metrics"], indent=2))


if __name__ == "__main__":
    main()
