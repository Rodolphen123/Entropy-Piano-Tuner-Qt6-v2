"""Plot bass experiments by family, emphasizing bass shape."""
import argparse
import json
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np
from scipy.signal import find_peaks


ROOT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--piano", choices=["sauter", "gaveau", "ept3", "bord"], default="sauter")
    piano = parser.parse_args().piano
    main = json.loads((ROOT/"bass_bench_results"/piano/"results.json").read_text(encoding="utf-8"))
    legacy = json.loads((ROOT/"bass_legacy_results"/piano/"results.json").read_text(encoding="utf-8"))
    output = ROOT/"bass_bench_results"/piano
    initial = main["initial"]
    br = main["breakKey"]
    families = [
        ("Méthodes principales", main["results"],
         ["C0", "C0free", "C5a", "C5b", "C6", "C7", "C8"]),
        ("Injection et filtre", legacy["results"],
         ["base", "inject3", "lt8", "inject1_lt8", "inject3_lt8", "inject3_le8"]),
        ("Spectres reconstruits depuis les pics", legacy["results"],
         ["base", "peaks", "dbc", "no_spla"]),
    ]
    report = {}
    for index, (title, results, names) in enumerate(families):
        fig, axes = plt.subplots(2, 1, figsize=(12, 8), constrained_layout=True)
        for ax, end in zip(axes, (min(16, br), min(br+3, len(initial)))):
            ax.plot(range(end), initial[:end], "--", color="gray", label="C13-bis-B approx.")
            for name in names:
                ax.plot(range(end), results[name]["pitches"][:end], marker=".", label=name)
            if end > br:
                ax.axvline(br-.5, color="gray", linestyle=":")
            ax.set_xlabel("Indice de touche")
            ax.set_ylabel("Cents vs ET 440")
            ax.grid(alpha=.25)
        fig.suptitle(piano.capitalize())
        axes[0].set_title(title + " — premières touches")
        axes[1].set_title("Graves et raccord au Break")
        axes[1].legend(ncol=4, fontsize="small")
        fig.savefig(output/f"shape_{index+1}.png", dpi=150)
        plt.close(fig)
        for name in names:
            p = np.array(results[name]["pitches"][:min(16, br)])
            peaks, props = find_peaks(p, prominence=0)
            report[f"{index+1}:{name}"] = [
                {"key": int(k), "prominenceCents": float(v)}
                for k, v in zip(peaks, props["prominences"])]
    (output/"local_peaks.json").write_text(json.dumps(report, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
