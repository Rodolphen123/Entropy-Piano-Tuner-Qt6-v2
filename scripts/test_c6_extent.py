"""Compare C6 key ranges using the independent bass prototype."""
import argparse
import json
from pathlib import Path
from types import SimpleNamespace
import xml.etree.ElementTree as ET

import matplotlib.pyplot as plt
import numpy as np
from scipy.signal import find_peaks
from bass_bench import (Bench, entropy, fit_partials, initial_curve, load_piano,
                        prepare, roughness)

ROOT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pianos", default="gaveau,ept3,bord,sauter")
    parser.add_argument("--mu", type=float, default=5e-5)
    parser.add_argument("--sweeps", type=int, default=3)
    args = parser.parse_args()
    xml = ET.parse(ROOT.parent/"modules/algorithms/entropyminimizerv2/entropyminimizerv2.xml")
    profile = xml.find(".//param[@id='bassPartialWeightProfile']/entry[2]")
    weights = [float(v) for v in profile.get("value").split(",")]
    settings = SimpleNamespace(mu=args.mu, lam=2e-5, tolerance=1., weight19=1., sweeps=args.sweeps)
    summary = {}
    for name in args.pianos.split(","):
        meta = json.loads((ROOT/"bass_bench_results"/name/"results.json").read_text(encoding="utf-8"))
        path = Path(meta["input"])
        if not path.is_absolute():
            path = ROOT.parent/path
        br, hz = meta["breakKey"], meta["upperHz"]
        f1, b, rec, peaks, raw = load_piano(path, br, hz)
        initial = initial_curve(b)
        partials = fit_partials(f1, b, peaks)
        normal, upper = prepare(raw, f1, b, "C5b", br, hz, 1.)
        weighted, _ = prepare(raw, f1, b, "C6", br, hz, 1., weights)
        del raw
        k = np.arange(len(initial))
        def fade(n):
            t = np.clip((k-n+1)/5., 0, 1)
            return 1 - (3*t*t - 2*t*t*t)
        scopes = {"V2": np.zeros(len(k)), "10 touches": (k < 10).astype(float),
                  "12 touches": (k < 12).astype(float), "10 + fondu 4": fade(10),
                  "12 + fondu 4": fade(12), "jusqu'au Break": (k < br).astype(float)}
        curves, stats = {}, {}
        for label, alpha in scopes.items():
            print(name, label, flush=True)
            src = normal + alpha[:, None] * (weighted-normal)
            bench = Bench(src, upper, rec, initial, br, partials, settings)
            p, j = bench.run(initial, "C6")
            curves[label] = p
            peaks_i, props = find_peaks(p[:min(16, br)], prominence=0)
            d2 = np.diff(p[:br], n=2)
            stats[label] = {"J": float(j), "H_commonA": float(entropy(np.sum(
                [Bench.spectrum(bench, i, p[i]) for i in range(len(p))], axis=0)))
                if label == "V2" else None,
                "R_bass": float(d2 @ d2), "max_abs_d2": float(np.max(np.abs(d2))),
                "peak_prominence_first16": float(max(props["prominences"], default=0)),
                "pitches": p.tolist()}
        out = ROOT/"c6_extent_results"/name
        out.mkdir(parents=True, exist_ok=True)
        (out/"results.json").write_text(json.dumps(stats, indent=2), encoding="utf-8")
        fig, axes = plt.subplots(2, 1, figsize=(12, 8), constrained_layout=True)
        for ax, end in zip(axes, (min(16, br), min(br+3, len(k)))):
            ax.plot(k[:end], initial[:end], "--", color="gray", label="C13 approx.")
            for label, p in curves.items():
                ax.plot(k[:end], p[:end], ".-", label=label)
            ax.set_xlabel("Indice de touche")
            ax.set_ylabel("Cents vs ET 440")
            ax.grid(alpha=.25)
        axes[0].set_title(name + " — premières touches")
        axes[1].set_title("Graves et raccord au Break")
        axes[1].legend(ncol=3, fontsize="small")
        fig.savefig(out/"curves.png", dpi=150)
        plt.close(fig)
        summary[name] = {label: {key: val for key, val in s.items() if key != "pitches"}
                         for label, s in stats.items()}
    (ROOT/"c6_extent_results"/"summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
