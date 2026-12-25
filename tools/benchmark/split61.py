"""Phase 6.1 D: response against the reference occluder distance across the near/far split.

  python tools/benchmark/split61.py

For receivers whose reference ray is blocked, bins by projected blocker distance (2 px
bins around s = 32) and reports mean mask visibility (lower is darker) and recall.
"""
import json
from sssbench import environment, job, out_dir, read_raw, run_jobs, vec

VARIANTS = {"orig/256": "orig/256", "near only (owned/32)": "owned/32", "split b=0": "owned/32+hiz/256+from33",
            "split b=2": "owned/32+hiz/256+from31", "split b=8": "owned/32+hiz/256+from25", "full overlap (from4)": "det/32+hiz/256+skip0+edges+from4"}
EDGES = [1, 9, 17, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 49, 65, 129, 257]
LIGHTS = ([0.75, 0.4, 0.2], [-0.5, 0.55, 0.65], [0.1, 0.22, 1.0], [0.3, 0.5, -0.6], [-0.85, 0.45, -0.3])


def main():
    d = out_dir("phase6_1", "split")
    cases = [(f"split-{seed}-{i}", dict(scene="split", seed=seed, light=vec(light), w=1280, h=720))
             for seed in (1, 2, 3) for i, light in enumerate(LIGHTS)]
    totals = {v: [[0, 0.0, 0] for _ in EDGES[:-1]] for v in VARIANTS}
    for cid, f in cases:
        jobs = [job(type="mask", id=f"v{i}", variant=variant, reach=256, out=str(d / f"m{i}.raw"), reference=str(d / "ref.raw"),
                    distance_out=str(d / "dist.raw"), **f) for i, (name, variant) in enumerate(VARIANTS.items())]
        run_jobs(d, jobs, tag=cid)
        ref, dist = read_raw(str(d / "ref.raw"))[2], read_raw(str(d / "dist.raw"))[2]
        blocked = [(i, k) for i, (r, x) in enumerate(zip(ref, dist)) if r == 0.0
                   for k in range(len(EDGES) - 1) if EDGES[k] <= x < EDGES[k + 1]]
        for n, name in enumerate(VARIANTS):
            mask = read_raw(str(d / f"m{n}.raw"))[2]
            for i, k in blocked:
                if mask[i] >= 0:
                    t = totals[name][k]
                    t[0] += 1
                    t[1] += mask[i]
                    t[2] += mask[i] < 0.5
    for path in d.glob("*.raw"):
        path.unlink()
    table = {name: [dict(lo=EDGES[k], hi=EDGES[k + 1], receivers=n, visibility=v / n if n else None, recall=h / n if n else None)
                    for k, (n, v, h) in enumerate(t)] for name, t in totals.items()}
    (d / "summary.json").write_text(json.dumps(dict(table=table, environment=environment("NVIDIA")), indent=1))
    print("bin(px)    receivers " + " | ".join(f"{n:>22}" for n in VARIANTS))
    for k in range(len(EDGES) - 1):
        rows = [table[n][k] for n in VARIANTS]
        print(f"{EDGES[k]:3}-{EDGES[k + 1] - 1:<3} {rows[0]['receivers']:10} " +
              " | ".join(f"vis {r['visibility']:.3f} rec {r['recall']:.3f}" if r["receivers"] else " " * 22 for r in rows))
    print(d)


if __name__ == "__main__":
    main()
