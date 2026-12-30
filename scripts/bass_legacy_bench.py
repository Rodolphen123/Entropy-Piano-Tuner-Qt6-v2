"""Exploratory retests of the nine previously rejected bass approaches.

Uses the independent numerical prototype in bass_bench.py. Several legacy
methods lack exact coefficients; the output records the assumptions.
"""
import argparse
import csv
import json
import math
from pathlib import Path

import numpy as np
from scipy.ndimage import correlate1d, gaussian_filter1d

from bass_bench import (F, GRID, M, Bench, entropy, initial_curve, load_piano,
                        measured_beats, partial, roughness, spl_weights, tolerance,
                        fit_partials)


def sources_for(raw, f1, b, peaks, br, upper_hz, variant):
    a, c = spl_weights()
    widths = np.clip(np.floor(1200*np.log2((F + 55/F + F/2000)/20.601722) + .5).astype(int)
                     - np.arange(M), 1, 50)
    upper = min(M, int(1200*math.log2(upper_hz/20.601722) + .5))
    out = []
    for k, original in enumerate(raw):
        s = np.maximum(original, 0).copy()
        if variant == "peaks" and k < br:
            s[:] = 0
            for f, amp in peaks[k]:
                if f <= 0 or amp <= 0:
                    continue
                center = 1200*math.log2(f/20.601722)
                lo, hi = max(0, int(center)-6), min(M, int(center)+7)
                if hi > lo:
                    s[lo:hi] = np.maximum(s[lo:hi], amp*np.exp(-((GRID[lo:hi]-center)**2)/8))
        if s.sum() <= 0:
            out.append(np.zeros(M))
            continue
        s /= s.sum()
        x = F/f1[k]
        rank = .7071067811865475*np.sqrt(np.maximum(0, (-1+np.sqrt(1+4*b[k]*(1+b[k])*x*x))/b[k]))
        s *= np.abs(np.cos(np.pi*rank))**(200/x**1.5)
        s[F < 5*f1[k]/6] = 0
        db = c if variant == "dbc" and k < br else a
        if variant != "no_spla" or k >= br:
            spl = 10*np.log10(np.maximum(s, 1e-300)/1e-7)+db
            s = np.where(spl >= 0, 1e-7*np.power(10., np.minimum(spl, 300)/10), 0.)
        if k < br and variant.startswith("inject"):
            m0 = int(math.floor(1200*math.log2(f1[k]/20.601722)+.5))
            total = raw[k].sum()
            ratio = raw[k][max(0,m0-40):min(M,m0+41)].sum()/total if total > 0 else 1.
            if ratio < .2:
                total = s.sum()
                for n in range(1, int(variant[6])+1):
                    center = 1200*math.log2(partial(f1[k], b[k], n)/20.601722)
                    lo, hi = max(0,int(center)-6), min(M,int(center)+7)
                    if hi > lo:
                        w = .2/n**1.4*total/(2*math.sqrt(2*math.pi))
                        s[lo:hi] = np.maximum(s[lo:hi], w*np.exp(-(GRID[lo:hi]-center)**2/8))
        if k < br:
            n = np.maximum(1, np.floor(rank+.5).astype(int))
            weights = {
                "lt8": lambda: n < 8,
                "le8": lambda: n <= 8,
                "n4_8": lambda: (n >= 4) & (n <= 8),
                "11sq": lambda: np.minimum(1., (11/n)**2),
                "11four": lambda: np.minimum(1., (11/n)**4),
                "taper": lambda: np.clip(12-n, 0, 1),
                "8sq": lambda: np.minimum(1., (8/n)**2),
            }
            if variant in weights:
                s *= weights[variant]()
            elif variant.endswith("_lt8"):
                s *= n < 8
            elif variant.endswith("_le8"):
                s *= n <= 8
        smooth = np.zeros(M)
        for width in np.unique(widths):
            offsets = np.arange(-3*width, 3*width+1)
            kernel = np.exp(-(offsets/width)**2)
            val = correlate1d(s, kernel, mode="constant")
            norm = correlate1d(np.ones(M), kernel, mode="constant")
            ix = widths == width
            smooth[ix] = val[ix]/norm[ix]
        smooth[0] = 0
        smooth[smooth < smooth.max()*1e-12] = 0
        out.append(smooth)
    return np.array(out), upper


def legacy_initial(b):
    p = initial_curve(b)
    def c(k, n):
        return 600/math.log(2)*math.log((1+n*n*b[k])/(1+b[k]))
    for k in range(35, -1, -1):
        t = k/36
        p[k] = t*(p[k+12]+c(k+12,3)-c(k,6))+(1-t)*(p[k+12]+c(k+12,5)-c(k,10))
    return p


def optimize(bench, start, variant, expected, sweeps):
    p = start.copy()
    spectra = [bench.spectrum(k, p[k]) for k in range(bench.n)]
    total = np.sum(spectra, axis=0)
    br = bench.br
    lam = 2e-5
    def cost(q, agg):
        r = roughness(q, br)
        d = np.diff(q, n=2)
        if variant in ("curv1", "curv2", "curv10"):
            factor = {"curv1": 1, "curv2": 2, "curv10": 10}[variant]
            r += factor*float(np.sum((d[:br-1]-expected[:br-1])**2))
        if variant == "asym":
            # Illustrative sign gate and slope penalty, coefficients uncalibrated.
            gate = (d[:br-1]*expected[:br-1] < 0)
            r += float(np.sum(d[:br-1][gate]**2))
            wrong_slope = np.minimum(0, np.diff(q[:br]))
            r += float(np.dot(wrong_slope, wrong_slope))
        return entropy(agg) + lam*r
    current = cost(p, total)
    for step, radius in ((1., 3.), (.1, 1.)):
        for _ in range(sweeps):
            changed = False
            for k in range(br):
                if k == 48:
                    continue
                old = p[k]
                lo = max(bench.initial[k]-bench.bounds[k], old-radius)
                hi = min(bench.initial[k]+bench.bounds[k], old+radius)
                best, bestj, bests = old, current, None
                for v in np.arange(math.ceil(lo/step-1e-8), math.floor(hi/step+1e-8)+1)*step:
                    s = bench.spectrum(k, v)
                    agg = np.maximum(total-spectra[k]+s, 0)
                    p[k] = v
                    j = cost(p, agg)
                    if j < bestj-1e-10 or (abs(j-bestj) <= 1e-12 and v < best):
                        best, bestj, bests = float(v), j, s
                p[k] = best
                if bests is not None and best != old:
                    total = np.maximum(total-spectra[k]+bests, 0)
                    spectra[k], current, changed = bests, bestj, True
            if not changed:
                break
    return p, current


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("piano", type=Path)
    ap.add_argument("--break-key", type=int, required=True)
    ap.add_argument("--upper-hz", type=float, default=3979)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--sweeps", type=int, default=3)
    ap.add_argument("--complete", action="store_true",
                    help="Add missing strict-rank and injection combinations to existing results")
    args = ap.parse_args()
    f1, b, rec, peaks, raw = load_piano(args.piano, args.break_key, args.upper_hz)
    initial = initial_curve(b)
    smooth_b = np.exp(gaussian_filter1d(np.log(b), 2))
    expected_b = np.diff(initial_curve(smooth_b), n=2)
    expected_initial = np.diff(initial, n=2)
    common, upper = sources_for(raw, f1, b, peaks, args.break_key, args.upper_hz, "base")
    bounds = tolerance(len(b), 1.)
    partials = fit_partials(f1, b, peaks)
    variants = ["base", "inject1", "inject2", "inject3", "lt8", "inject1_lt8", "inject3_lt8",
                "inject3_le8", "curv1", "curv2", "curv10",
                "curv_initial", "asym", "cutoff8000", "le8", "n4_8", "11sq", "11four",
                "taper", "8sq", "dbc", "no_spla", "legacy", "peaks"]
    results = {}
    if args.complete:
        previous = json.loads((args.out/"results.json").read_text(encoding="utf-8"))
        if (previous["input"] != str(args.piano) or previous["breakKey"] != args.break_key
                or previous["upperHz"] != args.upper_hz or previous["sweeps"] != args.sweeps):
            raise ValueError("Existing results do not match benchmark settings")
        results = previous["results"]
    for variant in variants:
        if args.complete and variant in results:
            continue
        print("Running", variant, flush=True)
        src, up = (common, upper) if variant not in (
            "inject1", "inject2", "inject3", "lt8", "inject1_lt8", "inject3_lt8", "inject3_le8", "le8", "n4_8", "11sq", "11four",
            "taper", "8sq", "dbc", "no_spla", "peaks", "cutoff8000") else sources_for(
                raw, f1, b, peaks, args.break_key,
                8000 if variant == "cutoff8000" else args.upper_hz, variant)
        init = legacy_initial(b) if variant == "legacy" else initial
        bench = Bench(src, up, rec, init, args.break_key, partials,
                      argparse.Namespace(tolerance=1., weight19=1.))
        exp = expected_initial if variant == "curv_initial" else expected_b
        tag = "curv1" if variant == "curv_initial" else variant
        p, j = optimize(bench, init, tag, exp, args.sweeps)
        ref = Bench(common, upper, rec, initial, args.break_key, partials,
                    argparse.Namespace(tolerance=1., weight19=1.))
        h = entropy(np.sum([ref.spectrum(k, p[k]) for k in range(len(p))], axis=0))
        results[variant] = {"pitches": p.tolist(), "A0": float(p[0]), "objective": j,
                            "H_commonA": h, "R_bass": float(np.sum(np.diff(p[:args.break_key], n=2)**2)),
                            "beats": measured_beats(p, rec, f1, b, peaks, args.break_key)}
        print(variant, "A0", round(float(p[0]), 2), "R_bass", round(results[variant]["R_bass"], 2), flush=True)
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out/"results.json").write_text(json.dumps({
        "input": str(args.piano), "breakKey": args.break_key, "upperHz": args.upper_hz,
        "sweeps": args.sweeps, "results": results,
        "limitations": "Independent bass-only prototype. Curvature target from Gaussian-smoothed log B (sigma 2 keys); asymmetric penalties use unit multipliers. Peak reconstruction uses Gaussian sigma 2 bins. No exact historical coefficients available. Legacy initialization changes the bounds. dbc uses C weighting in bass; no_spla uses no frequency weighting. Other methods use dBA."
    }, indent=2), encoding="utf-8")
    with (args.out/"curves.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["key", "C13", *variants])
        for k in range(len(initial)):
            writer.writerow([k, initial[k], *(results[v]["pitches"][k] for v in variants)])


if __name__ == "__main__":
    main()
