"""Phase 7.1 correctness: parallel rays, ownership, jitter.

  python tools/benchmark/phase71.py parallel | ownership | jitter

Exit status is nonzero on any failure. Policy: configs/phase7_1/policy.json.
"""
import json, math, subprocess, sys
from array import array

import parallel_oracle as oracle
from dispatch_model import dispatch_list, pixel, rays
from phase6_1 import scalar_value
from sssbench import HARNESS, ROOT, SHADERS, environment, job, out_dir, read_raw, run_jobs, vec

LSB = 1.0 / 255.0
# Clip-space directions (w = 0). z != 0 occurs with non-perspective projections.
CLIPS = {"+x": (1, 0, 0), "-x": (-1, 0, 0), "+y": (0, 1, 0), "-y": (0, -1, 0), "diag": (0.5625, 1, 0), "anti": (-0.5625, 1, 0),
         "down": (0.3, -0.8, 0), "shallow": (1, 0.01, 0), "steep": (0.013, -1, 0), "sink": (0.7, 0.4, -0.02), "rise": (-0.6, 0.5, 0.02)}


def records(path, n):
    """Writer-test records as (count, fetched) per pixel."""
    r = array("I")
    r.frombytes(path.read_bytes())
    return r[0:2 * n:2], r[1:2 * n:2]


def writer_failures(path, w, h, expected_zero=frozenset()):
    counts, fetched = records(path, w * h)
    bad_count = sum(1 for i, c in enumerate(counts) if c != 1 and not (c == 0 and i in expected_zero))
    bad_receiver = sum(1 for i, c in enumerate(counts) if c == 1 and fetched[i] != (i % w) | ((i // w) << 16))
    return bad_count, bad_receiver


def parallel():
    d = out_dir("phase7_1", "parallel")
    summary = {"cases": 0, "oracle_comparisons": 0, "max_outlier_fraction": 0.0, "max_error_lsb": 0.0, "shadowed_pixels": 0, "failures": []}
    fail = summary["failures"].append
    sizes = [(160, 90), (97, 131), (65, 63), (1, 70), (70, 1), (1, 1)]
    jobs, meta = [], []
    for n in (60, 128, 256):
        for scene in ("thin", "dense", "box"):
            for w, h in (sizes if scene == "dense" and n == 60 else sizes[:2]):
                for name, clip in CLIPS.items():
                    for flags in ((0, 2, 4) if name in ("diag", "sink") else (0,)):
                        cid = f"{scene}-{name}-{w}x{h}-{n}-{flags}"
                        variants = ["par"] + (["parmm16"] if n >= 128 else [])
                        for v in variants:
                            common = dict(sc=n, flags=flags, scene=scene, seed=1, w=w, h=h, clip=vec(clip))
                            jobs.append(job(type="mask", id=f"{cid}|{v}", variant=v, out=d / f"{cid}.{v}.raw", depth_out=d / f"{cid}.depth.raw", **common))
                            jobs.append(job(type="diag", id=f"{cid}|rec{v}", variant="rec" + v, canon_out=d / f"{cid}.{v}.rec", **common))
                        meta.append((cid, n, w, h, clip, flags, variants))
    run_jobs(d, jobs, debug=True, tag="matrix")
    for cid, n, w, h, clip, flags, variants in meta:
        summary["cases"] += 1
        depth = read_raw(d / f"{cid}.depth.raw")[2]
        masks = {v: read_raw(d / f"{cid}.{v}.raw")[2] for v in variants}
        for v in variants:
            bad_count, bad_receiver = writer_failures(d / f"{cid}.{v}.rec", w, h)
            if bad_count or bad_receiver or any(x == -1.0 for x in masks[v]):
                fail({"id": cid, "variant": v, "writer_count": bad_count, "receiver": bad_receiver})
        if "parmm16" in masks and masks["parmm16"].tobytes() != masks["par"].tobytes():
            fail({"id": cid, "minmax_differs": sum(a != b for a, b in zip(masks["par"], masks["parmm16"]))})
        reference = oracle.mask(depth, w, h, clip + (0,), n, flags=flags)
        summary["oracle_comparisons"] += 1
        errors = [abs(a - b) for a, b in zip(masks["par"], reference)]
        outliers = sum(e > 2 * LSB for e in errors) / len(errors)
        summary["max_outlier_fraction"] = max(summary["max_outlier_fraction"], outliers)
        summary["max_error_lsb"] = max(summary["max_error_lsb"], max(errors) / LSB)
        summary["shadowed_pixels"] += sum(x < 0.5 for x in reference)
        if outliers > 0.0002 and sum(e > 2 * LSB for e in errors) > 1:
            fail({"id": cid, "oracle_outlier_fraction": outliers, "max_lsb": max(errors) / LSB})
        for f in d.glob(f"{cid}.*"):
            f.unlink()

    # Ten identical repeats at a large size.
    jobs = []
    for r in range(10):
        for v in ("par", "parmm16"):
            jobs.append(job(type="mask", id=f"{v}{r}", variant=v, sc=256, scene="dense", seed=1, w=1920, h=1080, clip=vec(CLIPS["diag"]), out=d / f"rep-{v}-{r}.raw"))
    run_jobs(d, jobs, tag="repeats")
    blobs = {(d / f"rep-{v}-{r}.raw").read_bytes() for v in ("par", "parmm16") for r in range(10)}
    if len(blobs) != 1:
        fail({"repeats_distinct": len(blobs)})
    for f in d.glob("rep-*.raw"):
        f.unlink()
    finish(d, summary)


def ownership():
    d = out_dir("phase7_1", "ownership")
    summary = {"cases": 0, "failures": [], "scalar_checked": 0, "scalar_max_lsb": 0.0, "scalar_outliers": 0,
               "not_an_upstream_value": 0, "pixels_compared": 0, "negative_control_double_writes": 0}
    fail = summary["failures"].append
    lights = {"diag": (0.6, 0.6, 0.5), "side": (1.0, 0.35, 0.02), "behind": (0.2, 0.7, -0.6), "onscreen": (0.1, 0.12, 1.0),
              "behindon": (-0.1, -0.12, -1.0), "grazing": (0.01, 1.0, 0.05)}
    cases = [(f"{s}-{n}-{w}x{h}", s, light, w, h) for s in ("thin", "dense", "fence") for n, light in lights.items() for w, h in ((960, 540),)]
    cases += [(f"dense-{n}-{w}x{h}", "dense", lights[n], w, h) for n in ("diag", "onscreen", "behindon")
              for w, h in ((1920, 1080), (3840, 2160), (641, 361), (65, 63), (37, 23), (7, 300), (1, 1))]
    for sc in (16, 60, 63, 128, 256):
        variants = ["sown"] + (["sownmm16"] if sc >= 128 else [])
        subset = cases if sc in (60, 256) else cases[::3]
        jobs = []
        for cid, scene, light, w, h in subset:
            common = dict(sc=sc, scene=scene, seed=1, light=vec(light), w=w, h=h)
            base = d / f"{cid}-{sc}"
            for v in variants:
                jobs.append(job(type="mask", id=f"{cid}|{v}", variant=v, out=f"{base}.{v}.raw", depth_out=f"{base}.depth.raw", **common))
                jobs.append(job(type="diag", id=f"{cid}|rec{v}", variant="rec" + v, canon_out=f"{base}.{v}.rec", **common))
                jobs.append(job(type="diag", id=f"{cid}|up-{v}", variant="rec0", mask_check=f"{base}.{v}.raw", **common))
        _, rows = run_jobs(d, jobs, debug=True, tag=f"n{sc}")
        by = {r["id"]: r for r in rows}
        for cid, scene, light, w, h in subset:
            base = d / f"{cid}-{sc}"
            summary["cases"] += 1
            coordinate = by[f"{cid}|sown"]["light_coordinate"]
            projected = (math.floor(coordinate[0]), math.floor(coordinate[1]))
            light_pixel = {projected[1] * w + projected[0]} if 0 <= projected[0] < w and 0 <= projected[1] < h else set()
            masks = {v: read_raw(f"{base}.{v}.raw")[2] for v in variants}
            for v in variants:
                bad_count, bad_receiver = writer_failures(d / f"{cid}-{sc}.{v}.rec", w, h, light_pixel)
                holes = sum(1 for i, x in enumerate(masks[v]) if x == -1.0 and i not in light_pixel)
                if bad_count or bad_receiver or holes:
                    fail({"id": f"{cid}-{sc}", "variant": v, "writer_count": bad_count, "receiver": bad_receiver, "unwritten": holes})
                summary["not_an_upstream_value"] += by[f"{cid}|up-{v}"]["mask_outside"]
                summary["pixels_compared"] += w * h
            if "sownmm16" in masks and masks["sownmm16"].tobytes() != masks["sown"].tobytes():
                fail({"id": f"{cid}-{sc}", "minmax_differs": sum(a != b for a, b in zip(masks["sown"], masks["sownmm16"]))})
            # Independent scalar evaluation of receivers on small images and on the edge-hole case.
            if w * h <= 65 * 63 or cid == "dense-diag-960x540":
                depth = read_raw(f"{base}.depth.raw")[2]
                lw = (coordinate[0], coordinate[1], coordinate[3])
                wanted = range(0, w * h) if w * h <= 65 * 63 else [y * w + (w - 1) for y in range(h)]
                errors = {i: None for i in wanted if i not in light_pixel and depth[i] > 0}
                for _, ring in rays(dispatch_list(lw, (w, h), lo=(-1, -1), hi=(w + 1, h + 1))):
                    for s in range(64):
                        q = pixel(lw, ring, s)
                        i = q[1] * w + q[0]
                        if 0 <= q[0] < w and 0 <= q[1] < h and i in errors:
                            value = scalar_value(depth, w, h, coordinate, ring, s, sc)
                            if value is not None:
                                e = abs(value - masks["sown"][i])
                                errors[i] = e if errors[i] is None else min(errors[i], e)
                values = [e for e in errors.values() if e is not None]
                summary["scalar_checked"] += len(values)
                summary["scalar_max_lsb"] = max([summary["scalar_max_lsb"]] + [e / LSB for e in values])
                summary["scalar_outliers"] += sum(e > 2 * LSB for e in values)
            for f in d.glob(f"{cid}-{sc}.*"):
                f.unlink()

    # A light outside the owned range (w close to 0) must be refused, not approximated.
    refused = d / "refused.jobs.txt"
    refused.write_text(job(type="mask", id="refused", variant="sown", sc=60, scene="dense", seed=1, light=vec((0.8, 0.56, 0.216)), w=960, h=540) + "\n")
    proc = subprocess.run([str(HARNESS), "run", str(refused), "--out", str(d / "refused.jsonl"), "--shaders", str(SHADERS), "--adapter", "NVIDIA"], cwd=ROOT, capture_output=True, text=True)
    summary["out_of_range_refused"] = proc.returncode != 0 and "outside the owned range" in proc.stdout + proc.stderr + (d / "refused.jsonl").read_text()
    if not summary["out_of_range_refused"]:
        fail({"out_of_range_light_accepted": proc.returncode})

    # Negative control: the same counter must see the upstream kernel's overlapping stores.
    control = d / "control.rec"
    run_jobs(d, [job(type="diag", id="control", variant="recsss", sc=60, scene="dense", seed=1, light=vec(lights["onscreen"]), w=960, h=540, canon_out=control)], tag="control")
    summary["negative_control_double_writes"] = sum(c > 1 for c in records(control, 960 * 540)[0])
    control.unlink()
    if not summary["negative_control_double_writes"]:
        fail({"negative_control": "no double writes detected"})

    jobs = []
    for r in range(10):
        for v in ("sown", "sownmm16"):
            jobs.append(job(type="mask", id=f"{v}{r}", variant=v, sc=256, scene="dense", seed=1, w=1920, h=1080, light=vec(lights["onscreen"]), out=d / f"rep-{v}-{r}.raw"))
    run_jobs(d, jobs, tag="repeats")
    blobs = {(d / f"rep-{v}-{r}.raw").read_bytes() for v in ("sown", "sownmm16") for r in range(10)}
    if len(blobs) != 1:
        fail({"repeats_distinct": len(blobs)})
    for f in d.glob("rep-*.raw"):
        f.unlink()
    if summary["scalar_outliers"] > 0.0002 * summary["scalar_checked"]:
        fail({"scalar_outliers": summary["scalar_outliers"]})
    finish(d, summary)


def jitter():
    d = out_dir("phase7_1", "jitter")
    summary = {"cases": 0, "failures": [], "changed_pixels": 0}
    fail = summary["failures"].append
    jobs, meta = [], []
    for scene in ("thin", "dense", "fence", "plane"):
        for name, light in (("diag", (0.6, 0.6, 0.5)), ("onscreen", (0.1, 0.12, 1.0))):
            for n in (128, 256):
                cid = f"{scene}-{name}-{n}"
                common = dict(sc=n, scene=scene, seed=1, light=vec(light), w=960, h=540, jitter=0.5)
                for tag, frame in (("a", 0), ("b", 0), ("c", 1)):
                    jobs.append(job(type="mask", id=f"{cid}|jit{tag}", variant="jit", frame=frame, out=d / f"{cid}.{tag}.raw", **common))
                jobs.append(job(type="mask", id=f"{cid}|mm", variant="jitmm16", frame=0, out=d / f"{cid}.mm.raw", **common))
                common["jitter"] = 0
                jobs.append(job(type="mask", id=f"{cid}|zero", variant="jit", frame=3, out=d / f"{cid}.zero.raw", **common))
                meta.append(cid)
    # Parallel rays have one writer per pixel: jittered min/max must equal the exhaustive kernel.
    exact = []
    for scene in ("thin", "dense", "box"):
        for name, clip in CLIPS.items():
            cid = f"par-{scene}-{name}"
            common = dict(sc=128, scene=scene, seed=1, w=640, h=360, clip=vec(clip), jitter=1.0, frame=5)
            for tag, v in (("x", "parjit"), ("y", "parjit"), ("mm", "parjitmm16")):
                jobs.append(job(type="mask", id=f"{cid}|{tag}", variant=v, out=d / f"{cid}.{tag}.raw", **common))
            exact.append(cid)
    run_jobs(d, jobs, debug=True, tag="matrix")
    for cid in exact:
        summary["cases"] += 1
        x, y, mm = (read_raw(d / f"{cid}.{t}.raw")[2].tobytes() for t in ("x", "y", "mm"))
        if x != y or x != mm:
            fail({"id": cid, "repeat_equal": x == y, "minmax_equal": x == mm})
        for f in d.glob(f"{cid}.*"):
            f.unlink()
    for cid in meta:
        summary["cases"] += 1
        m = {t: read_raw(d / f"{cid}.{t}.raw")[2] for t in ("a", "b", "c", "mm", "zero")}
        # Finite-ray stores overlap, so run-to-run noise is inherited; compare shares, not bytes.
        different = {t: sum(x != y for x, y in zip(m["a"], m[t])) for t in ("b", "c", "mm")}
        repeat_noise = different["b"] + max(100, len(m["a"]) // 2000)
        if different["mm"] > repeat_noise:
            fail({"id": cid, "minmax_differs": different["mm"], "repeat": different["b"]})
        if different["c"] <= repeat_noise:
            fail({"id": cid, "frame_index_has_no_effect": different["c"]})
        summary["changed_pixels"] += sum(x != y for x, y in zip(m["a"], m["zero"]))
        for f in d.glob(f"{cid}.*"):
            f.unlink()
    finish(d, summary)


def finish(d, summary):
    summary["environment"] = environment("NVIDIA")
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    shown = {k: v for k, v in summary.items() if k not in ("environment", "failures")}
    print(json.dumps(shown | {"failure_count": len(summary["failures"]), "failures": summary["failures"][:8]}, indent=1))
    print(d)
    if summary["failures"]:
        sys.exit(1)


if __name__ == "__main__":
    {"parallel": parallel, "ownership": ownership, "jitter": jitter}[sys.argv[1]]()
