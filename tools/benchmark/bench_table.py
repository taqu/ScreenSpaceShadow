"""Per-resolution complete-pass table of benchmark runs: python tools/benchmark/bench_table.py RUN_DIR..."""
import csv, json, math, sys
from pathlib import Path

for run in map(Path, sys.argv[1:]):
    d = json.loads((run / "summary.json").read_text())
    base = d["base"]
    t = {(r["id"], r["variant"]): float(r["complete_median_us"]) for r in csv.DictReader(open(run / "summary.csv"))}
    print(run.name, base, "load", d["gpu_load_before_after"], "contaminated", d["contaminated"])
    for v, r in d["ratios"].items():
        line = f"  {v:48} all {r['geomean_vs_base']:.3f} worst {r['worst']:.3f} noisy {r['noisy_cases']}"
        for res in ("1920x1080", "3840x2160"):
            cs = [c for c, x in t if x == base and c.endswith(res)]
            if not cs:
                line += f" | {res[-4:]}    n/a"
                continue
            gm = lambda a: math.exp(sum(math.log(a(c)) for c in cs) / len(cs))
            line += f" | {res[-4:]} {gm(lambda c: t[c, v]):6.0f}us {gm(lambda c: t[c, v] / t[c, base]):.2f}"
        print(line)
