"""Explore discontinuities in measured log(B) in EPT files.

Usage: python scripts/analyze_b_transitions.py [directory ...]
The search is exploratory. A B discontinuity cannot identify a bridge or
string count without independent evidence about the instrument.
"""
import argparse
import glob
import os
import xml.etree.ElementTree as ET
import numpy as np
from scipy.optimize import least_squares


def read_piano(path):
    piano = ET.parse(path).getroot().find("piano")
    if piano is None:
        return None
    keyboard = piano.find("keyboard")
    if keyboard is None:
        return None
    keys = keyboard.findall("key")
    b = np.full(int(keyboard.get("numberOfKeys", len(keys))), np.nan)
    quality = np.zeros_like(b)
    for key in keys:
        i = int(key.get("key", -1))
        if not 0 <= i < len(b):
            continue
        value = float(key.get("measuredInharmonicity", 0))
        quality[i] = float(key.get("quality", 0))
        if np.isfinite(value) and 0 < value < 0.1:
            b[i] = value
    return dict(path=path, name=piano.findtext("name", ""),
                serial=piano.findtext("serialNumber", ""),
                bass=int(keyboard.get("numberOfBassKeys", 0)),
                a4=int(keyboard.get("keyNumberOfA", 48)), b=b, q=quality)


def fit_score(x, y, columns):
    matrix = np.column_stack(columns)
    initial = np.linalg.lstsq(matrix, y, rcond=None)[0]
    fit = least_squares(lambda p: matrix @ p - y, initial,
                        loss="soft_l1", f_scale=0.15)
    residual = matrix @ fit.x - y
    # Same bounded-influence loss for every model, with a complexity penalty.
    loss = np.sum(2 * 0.15**2 * (np.sqrt(1 + (residual / 0.15)**2) - 1))
    score = len(x) * np.log(max(loss / len(x), 1e-10)) + len(fit.x) * np.log(len(x))
    return score, fit.x


def scan(piano, lo, hi, radius=8, min_quality=0.2):
    b, q = piano["b"], piano["q"]
    results = []
    for boundary in range(lo, min(hi + 1, len(b) - 1)):
        indices = np.arange(max(0, boundary-radius), min(len(b), boundary+radius))
        indices = indices[np.isfinite(b[indices]) & (q[indices] >= min_quality)]
        if sum(indices < boundary) < 5 or sum(indices >= boundary) < 5:
            continue
        x = indices.astype(float) - (boundary - 0.5)
        y = np.log(b[indices])
        ones = np.ones_like(x)
        hinge = np.maximum(0, x)
        step = (x > 0).astype(float)
        straight, _ = fit_score(x, y, [ones, x])
        continuous, _ = fit_score(x, y, [ones, x, hinge])
        split, p = fit_score(x, y, [ones, x, step, hinge])
        results.append(dict(k=boundary, gain=straight-split,
                            jump_gain=continuous-split,
                            jump=float(p[2]), slope_left=float(p[1]),
                            slope_right=float(p[1]+p[3])))
    return sorted(results, key=lambda r: r["gain"], reverse=True)


def same_measurement(a, b):
    if len(a["b"]) != len(b["b"]):
        return False
    valid = np.isfinite(a["b"]) & np.isfinite(b["b"])
    if sum(valid) < 35:
        return False
    return np.median(np.abs(np.log(a["b"][valid] / b["b"][valid]))) < 0.025


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directories", nargs="+")
    args = parser.parse_args()
    paths = sorted(p for directory in args.directories
                   for p in glob.glob(os.path.join(directory, "*.ept")))
    pianos = []
    for path in paths:
        try:
            piano = read_piano(path)
        except (ET.ParseError, OSError, ValueError):
            continue
        if piano is None:
            continue
        duplicate = next((p for p in pianos if same_measurement(p, piano)), None)
        if duplicate:
            print("Copy:", os.path.basename(path), "~", os.path.basename(duplicate["path"]))
            continue
        pianos.append(piano)
    for p in pianos:
        print("\n", os.path.basename(p["path"]), p["name"],
              "A4", p["a4"], "bass metadata", p["bass"])
        for label, lo, hi in [("bass", 7, 40), ("upper", 41, 74)]:
            candidates = scan(p, lo, hi)
            print(label, [(r["k"], round(r["gain"], 1), round(r["jump_gain"], 1),
                           round(r["jump"], 2), round(r["slope_left"], 3),
                           round(r["slope_right"], 3)) for r in candidates[:3]])


if __name__ == "__main__":
    main()
