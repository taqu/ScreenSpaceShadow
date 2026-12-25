"""Phase 7.1 quality measurements (reported, not pass/fail).

  python tools/benchmark/phase71_quality.py samples | jitter | parallel_edge

Error = mean |mask - geometric reference| over receivers the reference classifies as lit or
shadowed (its 0.25 and 0.5 markers are excluded); the reference is the harness ray-cast.
"""
import json, sys
from array import array

from sssbench import job, out_dir, read_raw, run_jobs, vec

LIGHTS = {"diag": (0.6, 0.6, 0.5), "onscreen": (0.1, 0.12, 1.0), "side": (1.0, 0.35, 0.02)}
SCENES = ("thin", "dense", "fence", "sparse", "slope")
CASES = [(f"{s}-{n}", s, light) for s in SCENES for n, light in LIGHTS.items()]


def error(mask, ref, depth):
    valid = [i for i, d in enumerate(depth) if d > 0 and ref[i] in (0.0, 1.0)]
    return sum(abs(mask[i] - ref[i]) for i in valid) / max(1, len(valid))


def squared(mask, ref, depth):
    """Mean squared error. Unlike the absolute error against a 0/1 reference, it can improve
    when frames are averaged (|mean - ref| equals the mean of |frame - ref| there)."""
    valid = [i for i, d in enumerate(depth) if d > 0 and ref[i] in (0.0, 1.0)]
    return sum((mask[i] - ref[i]) ** 2 for i in valid) / max(1, len(valid))


def samples():
    d = out_dir("phase7_1", "samples")
    groups = {63: [("sss", 60), ("sss", 63)], 128: [("sss", 127), ("sss", 128)], 256: [("sss", 255), ("sss", 256)]}
    totals = {}
    for reach, kernels in groups.items():
        for cid, scene, light in CASES:
            common = dict(scene=scene, seed=1, light=vec(light), w=960, h=540)
            jobs = [job(type="mask", id=f"{v}{n}", variant=v, sc=n, out=d / f"{n}.raw", depth_out=d / "depth.raw",
                        reference=d / "ref.raw", reach=reach, **common) for v, n in kernels]
            run_jobs(d, jobs, tag="work")
            ref, depth = read_raw(d / "ref.raw")[2], read_raw(d / "depth.raw")[2]
            masks = {n: read_raw(d / f"{n}.raw")[2] for _, n in kernels}
            a, b = (n for _, n in kernels)
            for n in (a, b):
                t = totals.setdefault(n, {"error": 0.0, "cases": 0})
                t["error"] += error(masks[n], ref, depth)
                t["cases"] += 1
            diff = totals.setdefault(f"{a}_vs_{b}", {"pixels_over_2lsb": 0, "max": 0.0})
            diff["pixels_over_2lsb"] += sum(abs(x - y) > 2 / 255 for x, y in zip(masks[a], masks[b]))
            diff["max"] = max(diff["max"], max(abs(x - y) for x, y in zip(masks[a], masks[b])))
    for k, t in totals.items():
        if "cases" in t:
            t["mean_error"] = t.pop("error") / t["cases"]
    report(d, totals)


def jitter():
    d = out_dir("phase7_1", "jitter_quality")
    out = {}
    for n in (60, 128):
        for strength in (0.5, 1.0):
            single = accumulated = plain = 0.0
            mse = {"no_jitter": 0.0, "single_frame": 0.0, "accumulated_8": 0.0}
            for cid, scene, light in CASES:
                common = dict(sc=n, scene=scene, seed=1, light=vec(light), w=960, h=540)
                jobs = [job(type="mask", id="plain", variant="sss", out=d / "plain.raw", depth_out=d / "depth.raw",
                            reference=d / "ref.raw", reach=n, **common)]
                jobs += [job(type="mask", id=f"f{f}", variant="jit", jitter=strength, frame=f, out=d / f"f{f}.raw", **common) for f in range(8)]
                run_jobs(d, jobs, tag="work")
                ref, depth = read_raw(d / "ref.raw")[2], read_raw(d / "depth.raw")[2]
                frames = [read_raw(d / f"f{f}.raw")[2] for f in range(8)]
                plain += error(read_raw(d / "plain.raw")[2], ref, depth)
                single += sum(error(f, ref, depth) for f in frames) / 8
                mean = array("f", [sum(v) / 8 for v in zip(*frames)])
                accumulated += error(mean, ref, depth)
                mse["no_jitter"] += squared(read_raw(d / "plain.raw")[2], ref, depth)
                mse["single_frame"] += sum(squared(f, ref, depth) for f in frames) / 8
                mse["accumulated_8"] += squared(mean, ref, depth)
            k = len(CASES)
            out[f"n{n}-strength{strength}"] = {"no_jitter": plain / k, "single_frame": single / k, "accumulated_8": accumulated / k,
                                              "single_vs_plain": single / plain, "accumulated_vs_plain": accumulated / plain,
                                              "mse_single_vs_plain": mse["single_frame"] / mse["no_jitter"],
                                              "mse_accumulated_vs_plain": mse["accumulated_8"] / mse["no_jitter"]}
    report(d, out)


def parallel_edge():
    """Upstream finite dispatch at w == 0 and near it, against the parallel path."""
    d = out_dir("phase7_1", "parallel_edge")
    import parallel_oracle
    out = {}
    w, h = 320, 180
    for name, clip in (("diag", (0.5625, 1, 0)), ("shallow", (1, 0.07, 0)), ("down", (0.3, -0.8, 0))):
        common = dict(scene="dense", seed=1, w=w, h=h, sc=60)
        jobs = [job(type="mask", id="par", variant="par", clip=vec(clip), out=d / "par.raw", depth_out=d / "depth.raw", **common),
                job(type="mask", id="up", variant="sss", clip=vec(clip), clip_w=0, out=d / "up.raw", **common)]
        for label, eps in (("w=+1e-3", 1e-3), ("w=+1e-4", 1e-4), ("w=+1e-6", 1e-6)):
            jobs.append(job(type="mask", id=label, variant="sss", clip=vec(clip), clip_w=eps, out=d / f"{label}.raw", **common))
        run_jobs(d, jobs, tag="work")
        par = read_raw(d / "par.raw")[2]
        depth = read_raw(d / "depth.raw")[2]
        ref = parallel_oracle.mask(depth, w, h, clip + (0,), 60)
        row = {}
        for label, file in (("parallel", "par"), ("upstream w=0", "up"), ("upstream w=+1e-3", "w=+1e-3"),
                            ("upstream w=+1e-4", "w=+1e-4"), ("upstream w=+1e-6", "w=+1e-6")):
            mask = read_raw(d / f"{file}.raw")[2]
            row[label] = {"mean_error_to_parallel_reference": sum(abs(a - b) for a, b in zip(mask, ref)) / len(ref),
                          "pixels_off_by_half": sum(abs(a - b) > 0.5 for a, b in zip(mask, par)),
                          "unwritten": sum(a == -1.0 for a in mask)}
        out[name] = row
    report(d, out)


def report(d, data):
    (d / "summary.json").write_text(json.dumps(data, indent=1))
    print(json.dumps(data, indent=1))
    print(d)
    for f in d.glob("*.raw"):
        f.unlink()


if __name__ == "__main__":
    {"samples": samples, "jitter": jitter, "parallel_edge": parallel_edge}[sys.argv[1]]()
