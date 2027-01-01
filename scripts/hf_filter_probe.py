"""Offline HF treatment probe. Approximation of V2 preprocessing, not the native optimizer.

Usage: python scripts/hf_filter_probe.py piano.ept legacy-log.json filtered-log.json [modes...]
Requires numpy. Only the last five notes are optimized, with all other notes fixed.
The logged curve B is used as a proxy for preprocessing B.
"""
import json
import math
import sys
import xml.etree.ElementTree as ET

import numpy as np

M = 10800
G = np.arange(M)
F = 20.601722 * np.exp2(G / 1200)
BASE_MODES = ("legacy", "current", "full", "replaced", "blend", "blend_unfiltered", "measured")


def cent(f):
    return 1200 * np.log2(f / 20.601722)


def rnd(x):
    return int(math.floor(x + 0.5))


def entropy(a):
    x = a[a > 0]
    return float(np.log(x.sum()) - np.dot(x, np.log(x)) / x.sum())


def base_sources(key, b, k, a4, count, upper):
    raw = np.fromstring(key.findtext("spectrum", ""), sep=" ")
    f1 = float(key.get("recordedFrequency", "0"))
    if len(raw) != M or raw.sum() <= 0 or f1 <= 0 or b <= 0:
        raise ValueError(f"Invalid spectrum or B at key {k}")
    s = np.maximum(raw, 0)
    s /= s.sum()
    rank = np.sqrt(np.maximum(0, (-1 + np.sqrt(1 + 4*b*(1+b)*(F/f1)**2))/(2*b)))
    s *= np.abs(np.cos(np.pi*rank)) ** (200/(F/f1)**1.5)
    s[:max(0, int(cent(5*f1/6)))] = 0
    f2 = F*F
    db = 2 + 20*np.log10(12200**2*F**4/(f2+20.6**2) /
                          np.sqrt((f2+107.7**2)*(f2+737.9**2))/(f2+12200**2))
    with np.errstate(divide="ignore"):
        spl = 10*np.log10(s/1e-7) + db
    s = np.where(spl >= 0, 1e-7*np.power(10, np.minimum(spl, 300)/10), 0)
    if k < a4:
        return {name: s.copy() for name in BASE_MODES}
    m = rnd(cent(f1))
    if not 0 <= m < M or s[m] <= 0:
        return {name: s.copy() for name in BASE_MODES}
    factor = (k-a4)/(count-a4)
    parts = []
    for n in range(2, 7):
        fn = f1*n*math.sqrt((1+b*n*n)/(1+b))
        if 20 <= fn <= 10000:
            parts.append((n, cent(fn)))
    legacy = s.copy()
    current = s.copy()
    band = (F >= 5000) & (G < upper)
    centers = [c for _, c in parts if c+15 >= cent(5000) and c-15 < upper]
    if centers:
        near = np.zeros(M, dtype=bool)
        for c in centers:
            near |= np.abs(G-c) <= 15
        current[band & ~near] = 0
    for n, c in parts:
        ix = np.arange(max(0, rnd(c)-10), min(M, rnd(c)+11))
        shape = 4.0**(-n)*np.exp(-0.1*(ix-rnd(c))**2)
        legacy[ix] = s[m]*factor*shape
        high = ix[F[ix] >= 5000]
        current[high] = np.maximum(current[high],
            s[m]*4.0**(-n)*np.exp(-0.1*(high-rnd(c))**2))
    # Extend the current frequency mask below 5 kHz, retaining the fundamental.
    near = np.abs(G-cent(f1)) <= 15
    for _, c in parts:
        near |= np.abs(G-c) <= 15
    full = current.copy()
    low = (F >= 5*f1/6) & (F < 5000) & (G < upper)
    full[low & ~near] = 0
    # Same mask, followed by legacy amplitude replacement in partial windows.
    replaced = full.copy()
    for n, c in parts:
        ix = np.arange(max(0, rnd(c)-10), min(M, rnd(c)+11))
        replaced[ix] = s[m]*factor*4.0**(-n)*np.exp(-0.1*(ix-rnd(c))**2)
    # User's proposed progressive mix in the replacement windows only.
    alpha = np.interp(k, [a4, a4+12, a4+36], [0, .2, 1])
    measured = s.copy()
    measured[(low | band) & ~near] = 0
    blend = measured.copy()
    blend_unfiltered = s.copy()
    for n, c in parts:
        ix = np.arange(max(0, rnd(c)-10), min(M, rnd(c)+11))
        synthetic = s[m]*4.0**(-n)*np.exp(-0.1*(ix-rnd(c))**2)
        blend[ix] = (1-alpha)*measured[ix] + alpha*synthetic
        blend_unfiltered[ix] = (1-alpha)*s[ix] + alpha*synthetic
    return dict(legacy=legacy, current=current, full=full, replaced=replaced,
                blend=blend, blend_unfiltered=blend_unfiltered, measured=s.copy())


def sources(key, b, k, a4, count, upper):
    result = base_sources(key, b, k, a4, count, upper)
    requested = [mode for mode in MODES if mode.endswith("_t4")]
    if not requested:
        return result
    raw = np.fromstring(key.findtext("spectrum", ""), sep=" ")
    f1 = float(key.get("recordedFrequency", "0"))
    center = rnd(cent(f1)) if f1 > 0 else -1
    total_raw = raw[raw > 0].sum()
    fraction = (np.maximum(raw[max(0, center-40):min(M, center+41)], 0).sum()
                / total_raw if total_raw > 0 and center >= 0 else 1)
    for mode in requested:
        base = mode[:-3]
        out = result[base].copy()
        if k >= a4 and 0 <= center < upper and fraction < .20:
            # T4 uses the total before HF processing, with max rather than addition.
            amplitude = .20 * result["measured"].sum() / (2 * math.sqrt(2*math.pi))
            ix = np.arange(max(0, center-6), min(upper, M, center+7))
            out[ix] = np.maximum(out[ix], amplitude*np.exp(-.5*((ix-center)/2)**2))
        result[mode] = out
    return result


MODES = BASE_MODES


def mollify(s, phi, widths):
    out = np.zeros(M)
    nz = np.flatnonzero(s > 1e-15)
    if not len(nz):
        return out
    ids = np.arange(max(0, nz[0]-151), min(M, nz[-1]+152))
    off = np.arange(-151, 152)[None, :]
    for chunk in np.array_split(ids, max(1, math.ceil(len(ids)/500))):
        dm = widths[chunk, None]
        ix = chunk[:, None]+off
        valid = (ix >= 1) & (ix < M) & (off >= -3*dm-(phi > 0)) & (off <= 3*dm)
        w = np.exp(-((off+phi)/dm)**2)*valid
        val = (s[np.clip(ix, 0, M-1)]*w).sum(axis=1)/np.maximum(w.sum(axis=1), 1e-300)
        out[chunk] = np.where(val > 1e-15, val, 0)
    return out


def contribution(s, delta, widths, upper):
    q = math.floor(delta)
    phi = delta-q
    if phi >= 1-1e-12:
        q += 1
        phi = 0
    if phi < 1e-12:
        phi = 0
    v = mollify(s, phi, widths)
    out = np.zeros(M)
    src = np.arange(max(0, 101-q), min(M, upper-q))
    out[src+q] = v[src]
    return out


def main():
    global MODES
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    if len(sys.argv) > 4:
        selected = tuple(sys.argv[4:])
        if any(m.removesuffix("_t4") not in MODES for m in selected):
            raise SystemExit(f"Available modes: {MODES}")
        MODES = selected
    keys = ET.parse(sys.argv[1]).findall(".//keyboard/key")
    legacy, filtered = [json.load(open(p, encoding="utf-8")) for p in sys.argv[2:4]]
    winner = next(c for c in legacy["candidates"] if c["candidateId"] == legacy["selectedCandidate"])
    p = np.array(winner["finalCurveCents"])
    rec = np.array(legacy["recordedPitchesET440"])
    b = legacy["inharmonicityB"]
    a4 = legacy["a4Index"]
    upper = rnd(cent(legacy["parameters"].get("upperCutoffHz", 8000)))
    widths = np.clip(np.floor(cent(F + 55/F + F/2000)+0.5).astype(int)-G,
                     1, int(legacy["parameters"].get("maxBassWidth", 50)))
    # The same bass preprocessing is used for every comparison.
    # Apply C6 below the logged Gaveau Break (29); other policies are unchanged.
    c6 = np.array([.10,.14,.20,.31,.50,.80,1,.80,.50,.31,.20,.14,.10,.08,.06,.05,.04,.03,.03,.02])
    src = []
    for k, key in enumerate(keys):
        ss = sources(key, b[k], k, a4, len(keys), upper)
        if k < 29:
            f1 = float(key.get("recordedFrequency"))
            rank = np.sqrt(np.maximum(0, (-1+np.sqrt(1+4*b[k]*(1+b[k])*(F/f1)**2))/(2*b[k])))
            n = np.maximum(1, np.floor(rank+0.5).astype(int))
            w = np.zeros(M)
            w[n <= len(c6)] = c6[n[n <= len(c6)]-1]
            for name in ss:
                ss[name] *= w
        src.append(ss)
    totals = {}
    for mode in MODES:
        total = np.zeros(M)
        for k in range(len(keys)):
            total += contribution(src[k][mode], p[k]-rec[k], widths, upper)
        totals[mode] = total
        print(f"Fixed legacy curve: {mode:9s} H={entropy(total):.6f}", flush=True)
    print(f"Native legacy H={winner['H_moteur']:.6f}", flush=True)
    fw = next(c for c in filtered["candidates"] if c["candidateId"] == filtered["selectedCandidate"])
    pf = np.array(fw["finalCurveCents"])
    for mode in (m for m in ("legacy", "current") if m in MODES):
        total = sum((contribution(src[k][mode], pf[k]-rec[k], widths, upper)
                     for k in range(len(keys))), np.zeros(M))
        print(f"Fixed filtered curve: {mode:9s} H={entropy(total):.6f}", flush=True)
    print(f"Native filtered H={fw['H_moteur']:.6f}", flush=True)
    # Local coordinate descent on the last five keys only. Keep the rest fixed.
    # The anchor is bass-only and constant here. Compare H + lambda*R.
    lam = 2e-5
    def curvature(x):
        d = np.diff(x, n=2)
        weights = np.ones(len(d))
        weights[[27, 28]] = legacy["parameters"].get("breakAttenuation", .1)
        return float(np.dot(weights, d*d))
    for seed_name, seed in (("legacy", p), ("filtered", pf)):
        if seed_name == "legacy":
            seed_totals = totals
        else:
            seed_totals = {}
            for mode in MODES:
                seed_totals[mode] = sum((contribution(src[k][mode], seed[k]-rec[k], widths, upper)
                    for k in range(len(keys))), np.zeros(M))
        for mode in MODES:
            x = seed.copy()
            total = seed_totals[mode].copy()
            cache = {}
            phases = {}
            def part(k, pitch):
                key = (k, round(float(pitch), 1))
                if key not in cache:
                    delta = key[1]-rec[k]
                    q = math.floor(delta)
                    phi = round(delta-q, 8)
                    if phi >= 1:
                        q += 1
                        phi = 0
                    phase_key = (k, phi)
                    if phase_key not in phases:
                        phases[phase_key] = mollify(src[k][mode], phi, widths)
                    v = phases[phase_key]
                    result = np.zeros(M)
                    ix = np.arange(max(0, 101-q), min(M, upper-q))
                    result[ix+q] = v[ix]
                    cache[key] = result
                return cache[key]
            for sweep in range(3):
                changed = 0
                for k in range(len(keys)-5, len(keys)):
                    old = x[k]
                    base = total-part(k, old)
                    best = (entropy(np.maximum(total, 0))+lam*curvature(x), old)
                    for step in range(-30, 31):
                        v = round(float(seed[k]+step/10), 1)
                        x[k] = v
                        trial = base+part(k, v)
                        score = entropy(np.maximum(trial, 0))+lam*curvature(x)
                        if score < best[0]-1e-10:
                            best = (score, v)
                    x[k] = best[1]
                    total = base+part(k, x[k])
                    changed += abs(x[k]-old) > 1e-8
                if not changed:
                    break
            print(f"Tail-only {seed_name:8s} {mode:9s} H={entropy(np.maximum(total, 0)):.6f} "
                  f"R~={curvature(x):.1f} last5={np.round(x[-5:], 1).tolist()}", flush=True)


if __name__ == "__main__":
    main()
