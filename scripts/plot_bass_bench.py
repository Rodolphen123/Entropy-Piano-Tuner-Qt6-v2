"""Plot saved bass benchmark curves. Requires matplotlib."""
import argparse
import json
from pathlib import Path

import matplotlib.pyplot as plt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    data = json.loads((args.folder / "results.json").read_text(encoding="utf-8"))
    end = min(len(data["initial"]), data["breakKey"] + 3)
    fig, axes = plt.subplots(2, 1, figsize=(12, 8), constrained_layout=True)
    for ax, limit in zip(axes, (min(16, end), end)):
        ax.plot(range(limit), data["initial"][:limit], "--", color="gray", label="C13-bis-B approx.")
        for name, result in data["results"].items():
            ax.plot(range(limit), result["pitches"][:limit], marker=".", linewidth=1.3, label=name)
        if limit > data["breakKey"]:
            ax.axvline(data["breakKey"] - .5, color="gray", linestyle=":")
        ax.set_xlabel("Indice de touche")
        ax.set_ylabel("Cents vs ET 440")
        ax.grid(alpha=.25)
    axes[0].set_title("Premières touches")
    axes[1].set_title("Graves et raccord au Break")
    axes[1].legend(ncol=4, fontsize="small")
    fig.savefig(args.folder / "curves.png", dpi=150)
    plt.close(fig)


if __name__ == "__main__":
    main()
