"""Phase 7: the consolidated shader against the frozen pre-consolidation controls.

  python tools/benchmark/phase7.py correctness

"sss" / "sssmm16" are shaders/ScreenSpaceShadows.hlsl; "orig", "mm16" and "rec0" are the
research controls. Exit status is nonzero on any failure.
"""
import json, sys

from sssbench import environment, job, out_dir, read_raw, run_jobs, vec

LIGHTS = {"diag": [0.6, 0.6, 0.5], "side": [1.0, 0.35, 0.02], "behind": [0.2, 0.7, -0.6], "onscreen": [0.1, 0.12, 1.0],
          "behindon": [-0.1, -0.12, -1.0], "grazing": [0.01, 1.0, 0.05], "w0": [0.8, 0.56, 0.216]}


def case_list():
    out = []
    for i, scene in enumerate(("thin", "dense", "fence", "sparse", "box", "slope", "wall", "plane")):
        for name, light in LIGHTS.items():
            if (i < 3) or name in ("diag", "onscreen"):
                out.append((f"{scene}-{name}", dict(scene=scene, seed=1, light=vec(light), w=960, h=540)))
    for w, h in ((1280, 720), (1920, 1080), (2560, 1440), (3840, 2160), (1279, 719), (641, 361), (65, 63), (37, 23), (1, 1), (7, 300)):
        for name in ("diag", "onscreen"):
            out.append((f"dense-{name}-{w}x{h}", dict(scene="dense", seed=1, light=vec(LIGHTS[name]), w=w, h=h)))
    return out


def correctness():
    d = out_dir("phase7", "correctness")
    summary = {"cases": 0, "comparisons": 0, "failures": [], "unwritten_receivers_inherited": {}}
    # (sample count, shader variants under test, flags)
    plan = [(n, ["sss"], [0]) for n in (12, 13, 16, 32, 60, 63)] + [(n, ["sss", "sssmm16"], [0]) for n in (128, 256)]
    plan += [(60, ["sss"], [1, 2, 4, 7]), (128, ["sss", "sssmm16"], [1, 2, 4, 7]), (256, ["sss", "sssmm16"], [1, 2, 4, 7])]
    cases = case_list()
    for n, variants, flag_list in plan:
        for flags in flag_list:
            # The 4K and option sweeps use a subset to bound the run time.
            subset = [c for c in cases if flags == 0 or c[0].startswith(("thin", "dense-diag", "fence"))]
            jobs = []
            for cid, f in subset:
                base = d / f"{cid}-{n}-{flags}"
                for v in variants:
                    jobs.append(job(type="mask", id=f"{cid}|{v}", variant=v, sc=n, flags=flags, out=f"{base}.{v}.raw", depth_out=f"{base}.depth.raw", **f))
                    jobs.append(job(type="diag", id=f"{cid}|rec-{v}", variant="rec0", sc=n, flags=flags, mask_check=f"{base}.{v}.raw", **f))
            _, rows = run_jobs(d, jobs, debug=True, tag=f"n{n}-f{flags}")
            by = {r["id"]: r for r in rows}
            for cid, f in subset:
                base = d / f"{cid}-{n}-{flags}"
                summary["cases"] += 1
                holes = None
                for v in variants:
                    summary["comparisons"] += 1
                    rec = by[f"{cid}|rec-{v}"]
                    # Every value must be one an upstream writer produced for that pixel.
                    if rec["mask_outside"]:
                        summary["failures"].append({"id": base.name, "variant": v, "mask_outside": rec["mask_outside"]})
                    mask = read_raw(f"{base}.{v}.raw")[2]
                    depth = read_raw(f"{base}.depth.raw")[2]
                    unwritten = {i for i, x in enumerate(mask) if x == -1.0}
                    # The unwritten set must be exactly the pixels without an upstream writer.
                    if len(unwritten) != rec["writers_zero"]:
                        summary["failures"].append({"id": base.name, "variant": v, "unwritten": len(unwritten), "upstream": rec["writers_zero"]})
                    valid = sum(1 for i in unwritten if depth[i] > 0)
                    if holes is not None and unwritten != holes:
                        summary["failures"].append({"id": base.name, "variant": v, "unwritten_set_differs": True})
                    holes = unwritten
                    if valid and n == 60 and flags == 0:
                        summary["unwritten_receivers_inherited"][cid] = valid
                    (d / f"{base.name}.{v}.raw").unlink()
                (d / f"{base.name}.depth.raw").unlink()
    summary["environment"] = environment("NVIDIA")
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps({k: summary[k] for k in ("cases", "comparisons", "unwritten_receivers_inherited")} |
                     {"failure_count": len(summary["failures"]), "failures": summary["failures"][:10]}, indent=1))
    print(d)
    if summary["failures"]:
        sys.exit(1)


if __name__ == "__main__":
    {"correctness": correctness}[sys.argv[1]]()
