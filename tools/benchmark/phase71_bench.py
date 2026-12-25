"""Phase 7.1 timing.

  python tools/benchmark/phase71_bench.py parallel [adapter]   parallel kernels vs the finite
      dispatch at the same w == 0 light (with the host's light-side correction)
  python tools/benchmark/phase71_bench.py table RUN...          medians of phase6.py bench runs
"""
import csv, json, math, statistics, sys
from pathlib import Path

from sssbench import ROOT, gpu_load, job, out_dir, run_jobs, vec

# World light (0.4, 7, 2.7) is perpendicular to the default view direction.
LIGHT = (0.4, 7.0, 2.7)


def parallel(adapter="NVIDIA"):
    d = out_dir("phase7_1", "benchmarks")
    n_ = math.sqrt(sum(v * v for v in LIGHT))
    light = [v / n_ for v in LIGHT]
    sy = 1 / math.tan(1.0471975512 / 2)
    up = (7 / math.hypot(2.7, 7), 2.7 / math.hypot(2.7, 7))
    jobs = []
    for scene in ("dense", "fence", "thin", "sparse"):
        for w, h in ((1280, 720), (1920, 1080), (3840, 2160)):
            clip = (light[0] * sy * h / w, (light[1] * up[0] + light[2] * up[1]) * sy, 0.0)
            for n in (60, 128, 256):
                variants = [f"sss/{n}", f"par/{n}"] + ([f"sssmm16/{n}", f"parmm16/{n}"] if n >= 128 and adapter == "NVIDIA" else [])
                jobs.append(job(type="bench", id=f"{scene}-{w}x{h}-{n}", variants=",".join(variants + [f"sss/{n}#aa"]), sc=n, batch=10,
                                warmup=100, iters=200, runs=5, scene=scene, seed=1, light=vec(light), clip=vec(clip), clip_w=0, light_side=1, w=w, h=h))
    before = gpu_load("RTX 4060 Ti")
    run_jobs(d, jobs, adapter, tag="parallel")
    rows = [json.loads(l) for l in (d / "parallel.jsonl").read_text().splitlines()][1:]
    ratios, out = {}, {}
    for r in rows:
        runs = {v: [statistics.median(x) for x in s["complete_us"]] for v, s in r["samples"].items()}
        med = {v.split("/")[0] + ("#aa" if "#" in v else ""): statistics.median(x) for v, x in runs.items()}
        out[r["id"]] = med | {"spread": max((max(x) - min(x)) / statistics.median(x) for x in runs.values())}
        for a, b in (("par", "sss"), ("parmm16", "sssmm16"), ("sss#aa", "sss")):
            if a in med and b in med:
                ratios.setdefault(f"{a}/{b} n{r['sc']}", []).append(med[a] / med[b])
    summary = {"adapter": adapter, "load": [before, gpu_load("RTX 4060 Ti")],
               "ratios": {k: {"geomean": math.exp(sum(map(math.log, v)) / len(v)), "worst": max(v)} for k, v in ratios.items()}, "cases": out}
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps(summary["ratios"], indent=1), summary["load"])
    print(d)


def table(*runs):
    for run in runs:
        rows = list(csv.DictReader(open(ROOT / "outputs" / "phase6" / "benchmarks" / run / "summary.csv")))
        t = {(r["id"], r["variant"]): float(r["complete_median_us"]) for r in rows}
        variants = sorted({v for _, v in t})
        print(run)
        for res in ("1280x720", "1920x1080", "2560x1440", "3840x2160"):
            ids = sorted({c for c, _ in t if c.endswith(res)})
            g = {v: math.exp(sum(math.log(t[c, v]) for c in ids) / len(ids)) for v in variants}
            print(" ", res, {v: round(x, 1) for v, x in g.items()})


if __name__ == "__main__":
    {"parallel": parallel, "table": table}[sys.argv[1]](*sys.argv[2:])
