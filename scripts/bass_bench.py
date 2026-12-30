"""Independent bass-objective experiments. Requires numpy and scipy.

This is a numerical prototype, not a byte-for-byte port of Qt V2.
Input is an EPT XML file. See --help and bass_bench.md.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import xml.etree.ElementTree as ET

import numpy as np
from scipy.ndimage import correlate1d

M = 10800
F = 20.601722 * np.exp2(np.arange(M) / 1200.0)
GRID = np.arange(M, dtype=float)
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def note(k):
    midi = 21 + k
    return NAMES[midi % 12] + str(midi // 12 - 1)


def entropy(x):
    v = x[x > 0]
    return math.log(v.sum()) - np.dot(v, np.log(v)) / v.sum() if v.size else 0.0


def interaction(a, b):
    # Only the intersection contributes. Spectra have unit mass.
    mask = (a > 0) & (b > 0)
    x, y = a[mask], b[mask]
    return float(np.sum((x + y) * np.log(x + y) - x * np.log(x) - y * np.log(y)))


def spl_weights():
    f2 = F * F
    ra = 12200**2 * F**4 / (f2 + 20.6**2) / np.sqrt(
        (f2 + 107.7**2) * (f2 + 737.9**2)) / (f2 + 12200**2)
    # Standard C weighting, normalized at 1 kHz.
    rc = 12200**2 * f2 / ((f2 + 20.6**2) * (f2 + 12200**2))
    return 2 + 20 * np.log10(ra), 0.06 + 20 * np.log10(rc)


def partial(f1, b, n):
    return f1 * n * np.sqrt((1 + b * n * n) / (1 + b))


def load_piano(path, break_key, upper_hz):
    keys = ET.parse(path).findall(".//keyboard/key")
    if not keys:
        raise ValueError("No keyboard/key elements")
    f1 = np.array([float(k.get("recordedFrequency", "0")) for k in keys])
    if np.any(f1 <= 0):
        raise ValueError("Missing recordedFrequency")
    raw_b = np.array([float(k.get("measuredInharmonicity", "0")) for k in keys])
    valid = np.flatnonzero(raw_b > 0)
    if not len(valid):
        raise ValueError("No positive B values")
    # Prototype fallback, deliberately distinct from the C++ B extrapolator.
    b = np.exp(np.interp(np.arange(len(keys)), valid, np.log(raw_b[valid])))
    et = 440 * np.exp2((np.arange(len(keys)) - 48) / 12)
    recorded = 1200 * np.log2(f1 / et)
    peaks = []
    for k in keys:
        peaks.append([(float(p.get("frequency", "0")), float(p.get("intensity", "0")))
                      for p in k.findall("peak") if float(p.get("frequency", "0")) > 0])
    raw = [np.fromstring(k.findtext("spectrum", ""), sep=" ") for k in keys]
    if any(len(s) != M for s in raw):
        raise ValueError("Expected 10800 bins per spectrum")
    if not 0 < break_key < len(keys):
        raise ValueError("Invalid break key")
    return f1, b, recorded, peaks, raw


def initial_curve(b):
    n = len(b)
    a = 48
    p = np.zeros(n)
    def c(k, rank):
        return 600 / math.log(2) * math.log((1 + rank**2 * b[k]) / (1 + b[k]))
    a5, a3 = c(a, 2), c(a, 2) - c(a - 12, 4)
    for k in range(a - 12, a):
        p[k] = a3 * (a - k) / 12
    for k in range(a + 1, min(n, a + 13)):
        p[k] = a5 * (k - a) / 12
    for k in range(a + 13, n):
        p[k] = .3 * (p[k-12] + c(k-12, 4) - c(k, 2)) + .7 * (p[k-12] + c(k-12, 2))
    for k in range(a - 13, -1, -1):
        t = k / (a - 12)
        p[k] = t * (p[k+12] + c(k+12, 3) - c(k, 6)) + (1-t) * (
            p[k+12] + c(k+12, 4) - c(k, 8))
    return p


def tolerance(n, scale):
    k = np.arange(n) - 48
    a1, b1 = (-30 + 8*15 - 7*5)/2304, (-30 + 4*15 - 3*5)/55296
    a2, b2 = (-19*5 + 27*15 - 8*30)/5184, (5*5 - 9*15 + 4*30)/62208
    return scale * (5 + np.where(k < 0, a1*k*k + b1*k**3, a2*k*k + b2*k**3))


def prepare(raw, f1, b, mode, break_key, upper_hz, scale, rank_weights=None):
    a, c = spl_weights()
    widths = np.clip(np.floor(1200*np.log2((F + 55/F + F/2000)/20.601722) + .5).astype(int)
                     - np.arange(M), 1, 50)
    widths = np.clip(np.floor(widths * scale + .5).astype(int), 1, 150)
    upper = min(M, int(1200 * math.log2(upper_hz / 20.601722) + .5))
    out = []
    for k, s in enumerate(raw):
        s = np.maximum(s, 0).copy()
        if s.sum() <= 0:
            out.append(np.zeros(M))
            continue
        s /= s.sum()
        x = F / f1[k]
        rank = .7071067811865475 * np.sqrt(np.maximum(0, (-1 + np.sqrt(1 + 4*b[k]*(1+b[k])*x*x))/b[k]))
        s *= np.abs(np.cos(np.pi * rank)) ** (200 / x**1.5)
        s[F < 5*f1[k]/6] = 0
        # Assign bins to nearest predicted partial for rank experiments.
        partial_rank = np.maximum(1, np.floor(rank + .5).astype(int))
        if k >= break_key or mode not in ("C0", "C0free", "C6", "C8"):
            db = a
        elif mode in ("C0", "C0free"):
            db = c
        elif mode == "C6":
            if rank_weights is None:
                w = 1 / (1 + ((partial_rank - 7) / 2)**2)
            else:
                weights = np.asarray(rank_weights, dtype=float)
                w = np.where(partial_rank <= len(weights),
                             weights[np.minimum(partial_rank, len(weights))-1], 0.)
            db = a
        else:
            # Example rank-dependent interpolation in dB, not calibrated.
            alpha = np.where(partial_rank <= 4, 0., np.where(partial_rank <= 8, .25, 1.))
            db = alpha*a + (1-alpha)*c
        spl = 10*np.log10(np.maximum(s, 1e-300)/1e-7) + db
        s = np.where(spl >= 0, 1e-7 * np.power(10., np.minimum(spl, 300)/10), 0.)
        if mode == "C6" and k < break_key:
            s *= w
        smooth = np.zeros(M)
        # Same variable-width Gaussian idea as V2, with zero fractional phase.
        for width in np.unique(widths):
            offsets = np.arange(-3*width, 3*width+1)
            kernel = np.exp(-(offsets/width)**2)
            vals = correlate1d(s, kernel, mode="constant")
            norm = correlate1d(np.ones(M), kernel, mode="constant")
            ix = widths == width
            smooth[ix] = vals[ix] / norm[ix]
        smooth[0] = 0
        smooth[smooth < smooth.max()*1e-12] = 0
        out.append(smooth)
    return np.array(out), upper


def fit_partials(f1, b, peaks):
    """Robust linear fit of effective B(n) versus n² from matched peaks."""
    ratios = np.zeros((len(f1), 9))
    for k, base in enumerate(f1):
        observations = []
        for n in range(2, 9):
            expected = partial(base, b[k], n)
            choices = [(abs(1200*math.log2(f/expected)), f) for f, amp in peaks[k] if amp > 0]
            if not choices:
                continue
            err, measured = min(choices)
            if err > 20:
                continue
            r2 = (measured/(n*base))**2
            denom = n*n - r2
            if denom > 0:
                effective = (r2 - 1) / denom
                if 0 < effective < .02:
                    observations.append((n*n, effective))
        slope = 0.
        intercept = b[k]
        if len(observations) >= 3:
            x, y = np.array(observations).T
            slope = np.median([(y[j]-y[i])/(x[j]-x[i]) for i in range(len(x)) for j in range(i+1, len(x))])
            intercept = np.median(y - slope*x)
        ratios[k, 1] = base
        for n in range(2, 9):
            bn = np.clip(intercept + slope*n*n, 0., .02)
            ratios[k, n] = partial(base, bn, n)
    return ratios


def measured_beats(p, recorded, f1, b, peaks, br):
    """Mean absolute beats on matched measured peaks; report coverage."""
    pairs = ((2, 1, 12), (4, 2, 12), (6, 3, 12), (8, 4, 12),
             (4, 1, 24), (8, 2, 24), (3, 1, 19))
    result = {}
    def peak(k, n):
        expected = partial(f1[k], b[k], n)
        choices = [(abs(1200*math.log2(f/expected)), f) for f, amp in peaks[k] if amp > 0]
        if not choices:
            return None
        err, f = min(choices)
        return f * 2**((p[k]-recorded[k])/1200) if err <= 20 else None
    for n, m, offset in pairs:
        values = []
        for k in range(min(br, len(p)-offset)):
            lo, hi = peak(k, n), peak(k+offset, m)
            if lo is not None and hi is not None:
                values.append(abs(lo-hi))
        result[f"{n}:{m}"] = {"meanHz": float(np.mean(values)) if values else None,
                                "count": len(values)}
    return result


def roughness(p, br):
    d = np.diff(p, n=2)
    w = np.ones(len(d))
    for center in (br-1, br):
        if 1 <= center < len(p)-1:
            w[center-1] = .1
    return float(np.dot(w, d*d))


class Bench:
    def __init__(self, sources, upper, recorded, initial, br, partials, args):
        self.src, self.upper, self.rec = sources, upper, recorded
        self.initial, self.br, self.partials, self.args = initial, br, partials, args
        self.n = len(initial)
        self.bounds = tolerance(self.n, args.tolerance)
        self.pairs = [(k, k+offset, weight) for k in range(br)
                      for offset, weight in ((12, 1.), (19, args.weight19), (24, 1.))
                      if k+offset < self.n and weight > 0]

    def spectrum(self, k, pitch):
        shift = pitch - self.rec[k]
        s = np.interp(GRID-shift, GRID, self.src[k], left=0., right=0.)
        s[:101] = 0
        s[self.upper:] = 0
        return s

    def run(self, start, mode):
        p = start.copy()
        src = [self.spectrum(k, p[k]) for k in range(self.n)]
        total = np.sum(src, axis=0)
        pairs = self.pairs if mode == "C5b" else [(i,j,w) for i,j,w in self.pairs if j-i != 19]
        incident = [[] for _ in range(self.n)]
        for idx, (i,j,w) in enumerate(pairs):
            incident[i].append(idx)
            incident[j].append(idx)
        def pairval(idx, changed=-1, replacement=None):
            i,j,w = pairs[idx]
            a = replacement if i == changed else src[i]
            b = replacement if j == changed else src[j]
            sa, sb = a.sum(), b.sum()
            return w * interaction(a/sa, b/sb) if sa > 0 and sb > 0 else 0.
        pv = [pairval(i) for i in range(len(pairs))] if mode in ("C5a", "C5b") else []
        pairnorm = sum(w for _,_,w in pairs) or 1.
        # Only the bass is optimized; all upper keys remain at the shared start.
        def beatcost(key, pitch):
            result = 0.
            for n,m in ((6,3), (8,4)):
                if key+12 >= self.n:
                    continue
                lo = self.partials[key,n] * 2**((pitch-self.rec[key])/1200)
                hi = self.partials[key+12,m] * 2**((p[key+12]-self.rec[key+12])/1200)
                result += .005 * abs(lo-hi)
            return result
        def anchor(q):
            return self.args.mu * float(np.sum((q[:self.br]-self.initial[:self.br])**2))
        def objective(q, agg, vals):
            r = roughness(q, self.br)
            if mode in ("C5a", "C5b"):
                return -sum(vals)/pairnorm + self.args.lam*r + anchor(q)
            h = entropy(agg)
            if mode == "C7":
                h += sum(beatcost(k, q[k]) for k in range(self.br))
            return h + self.args.lam*r + anchor(q)
        current = objective(p, total, pv)
        for step, radius in ((1., 3.), (.1, 1.)):
            for sweep in range(self.args.sweeps):
                changed = False
                for k in range(self.br):
                    if k == 48:
                        continue
                    old = p[k]
                    lo = max(self.initial[k]-self.bounds[k], old-radius)
                    hi = min(self.initial[k]+self.bounds[k], old+radius)
                    best, bestj, bests, bestvals = old, current, None, None
                    for v in np.arange(math.ceil(lo/step-1e-8), math.floor(hi/step+1e-8)+1)*step:
                        replacement = self.spectrum(k, v)
                        p[k] = v
                        agg = np.maximum(total - src[k] + replacement, 0)
                        vals = pv.copy()
                        for idx in incident[k] if pv else ():
                            vals[idx] = pairval(idx, k, replacement)
                        j = objective(p, agg, vals)
                        if j < bestj - 1e-10 or (abs(j-bestj) <= 1e-12 and v < best):
                            best, bestj, bests, bestvals = float(v), j, replacement, vals
                    p[k] = best
                    if bests is not None and best != old:
                        total = np.maximum(total - src[k] + bests, 0)
                        src[k], pv, current = bests, bestvals, bestj
                        changed = True
                    else:
                        p[k] = old
                if not changed:
                    break
        return p, current


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("piano", type=Path)
    ap.add_argument("--break-key", type=int, required=True, help="first key at/above break, zero-based")
    ap.add_argument("--upper-hz", type=float, default=8000)
    ap.add_argument("--lambda", dest="lam", type=float, default=2e-5)
    ap.add_argument("--mu", type=float, default=0., help="optional anchor for non-C0 modes, default off")
    ap.add_argument("--weight19", type=float, default=1.)
    ap.add_argument("--tolerance", type=float, default=1.)
    ap.add_argument("--scale", type=float, default=1.)
    ap.add_argument("--sweeps", type=int, default=2)
    ap.add_argument("--modes", default="C0,C0free,C5a,C5b,C6,C7,C8")
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    modes = args.modes.split(",")
    if any(m not in ("C0", "C0free", "C5a", "C5b", "C6", "C7", "C8") for m in modes):
        ap.error("Unknown mode")
    if args.mu < 0 or args.lam < 0 or args.weight19 < 0 or args.scale <= 0 or args.sweeps < 1:
        ap.error("Invalid weight, scale or sweeps")
    f1, b, rec, peaks, raw = load_piano(args.piano, args.break_key, args.upper_hz)
    initial = initial_curve(b)
    partials = fit_partials(f1, b, peaks)
    args.out.mkdir(parents=True, exist_ok=True)
    results = {}
    source_cache = {}
    common, common_upper = prepare(raw, f1, b, "C5b", args.break_key, args.upper_hz, 1.)
    common_bench = Bench(common, common_upper, rec, initial, args.break_key, partials, args)
    for mode in modes:
        print("Running", mode, flush=True)
        # C0free is the same dBC-bass objective with no special anchor.
        saved_mu = args.mu
        if mode == "C0":
            args.mu = 5e-5
        elif mode == "C0free":
            args.mu = 0.
        source_mode = "C5b" if mode in ("C5a", "C5b", "C7") else mode
        if source_mode not in source_cache:
            source_cache[source_mode] = prepare(raw, f1, b, source_mode, args.break_key, args.upper_hz, args.scale)
        sources, upper = source_cache[source_mode]
        bench = Bench(sources, upper, rec, initial, args.break_key, partials, args)
        p, j = bench.run(initial, mode)
        used_mu = args.mu
        args.mu = saved_mu
        common_h = entropy(np.sum([common_bench.spectrum(k, p[k]) for k in range(len(p))], axis=0))
        results[mode] = {"pitches": p.tolist(), "objective": j,
                         "mu": used_mu, "H_commonA": common_h,
                         "beats": measured_beats(p, rec, f1, b, peaks, args.break_key),
                         "max10": float(np.max(p[:10])),
                         "pin10": int(np.sum(np.abs(np.abs(p[:10]-initial[:10])-bench.bounds[:10]) < 0.051)),
                         "RMS10_vs_C13": float(np.sqrt(np.mean((p[:10]-initial[:10])**2))),
                         "A0": float(p[0]), "R_bass": float(np.sum(np.diff(p[:args.break_key], n=2)**2)),
                         "R_break": roughness(p, args.break_key)}
        print(mode, "A0", round(float(p[0]), 3), "R_bass", round(results[mode]["R_bass"], 3), flush=True)
    payload = {"input": str(args.piano), "breakKey": args.break_key, "upperHz": args.upper_hz,
               "lambda": args.lam, "mu": args.mu, "weight19": args.weight19,
               "scale": args.scale, "tolerance": args.tolerance, "sweeps": args.sweeps,
               "initial": initial.tolist(), "recorded": rec.tolist(), "results": results,
               "note": "Prototype: bass-only optimization, upper keys fixed at C13; approximate B, smoothing and search."}
    (args.out / "results.json").write_text(json.dumps(payload, indent=2), encoding="utf-8")
    with (args.out / "curves.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(["key", "note", "C13", "recorded", *modes])
        for k in range(len(initial)):
            writer.writerow([k, note(k), initial[k], rec[k], *(results[m]["pitches"][k] for m in modes)])


if __name__ == "__main__":
    main()
