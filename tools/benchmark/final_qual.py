"""Final release qualification (RESEARCH_PLAN5.md). Complements the Phase 7 / 7.1 scripts.

  python tools/benchmark/final_qual.py shipping | ortho | short | readcount | range | outliers | negative
  python tools/benchmark/final_qual.py bench [--groups g1,g2] [--force]

Evidence goes to outputs/final_release/{validation,benchmarks}/<name>/runNNN. Every command exits
nonzero on failure. --adapter selects the GPU by name substring (default: the RTX 4070 Ti SUPER).
"""
import argparse, csv, hashlib, json, math, os, statistics, subprocess, sys
from array import array
from pathlib import Path

import parallel_oracle as oracle
from dispatch_model import dispatch_list, owns, pixel, rays
from phase6_1 import scalar_value
from phase71 import CLIPS, LSB, records, writer_failures
from sssbench import (POLICY, ROOT, SHADERS, adapter_name, environment, gpu_load, job, out_dir, read_raw,
                      run_jobs, summarize, vec)

ADAPTER = "RTX 4070 Ti SUPER"
SOURCE = ROOT / "shaders" / "ScreenSpaceShadows.hlsl"
WRITERS = ROOT / "tests" / "shaders" / "writers.hlsl"
MANIFEST = json.loads((ROOT / "release" / "compile_manifest.json").read_text())
DXC = str(Path(os.environ["VULKAN_SDK"]) / "Bin" / "dxc.exe") if os.environ.get("VULKAN_SDK") else "dxc"


def pin_validator():
    """The Vulkan SDK's dxc has no dxil.dll of its own and loads the first one on PATH. Use the Windows
    SDK's, as the build does in the VS developer shell (a third-party dxil.dll may precede it)."""
    kits = Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)")) / "Windows Kits" / "10" / "bin"
    found = sorted(kits.glob("10.*/x64/dxil.dll"), key=lambda p: [int(x) for x in p.parent.parent.name.split(".")])
    if found:
        front = [str(Path(DXC).parent), str(found[-1].parent)]
        os.environ["PATH"] = os.pathsep.join(front + [os.environ["PATH"]])


pin_validator()
PRE_TIGHT = ("#define READ_COUNT ((SAMPLE_COUNT + WAVE_SIZE - 1) / WAVE_SIZE + 1)",
             "#define READ_COUNT (SAMPLE_COUNT / WAVE_SIZE + 2)")


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def dxc(name, source, defines, profile="cs_6_0"):
    """Compiles one test binary into build/shaders."""
    args = [DXC, "-nologo", "-T", profile, "-E", "main", "-WX", "-O3"]
    for d in defines:
        args += ["-D", d]
    subprocess.run(args + ["-Fo", str(SHADERS / f"{name}.cso"), str(source)], check=True, cwd=ROOT)


def run(d, jobs, **kw):
    return run_jobs(d, jobs, ADAPTER, **kw)


def finish(d, summary):
    summary["environment"] = environment(ADAPTER)
    summary["adapter_selected"] = adapter_name(ADAPTER)
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    shown = {k: v for k, v in summary.items() if k not in ("environment", "failures")}
    print(json.dumps(shown | {"failure_count": len(summary["failures"]), "failures": summary["failures"][:8]}, indent=1))
    print(d)
    if summary["failures"]:
        sys.exit(1)


def cleanup(d, pattern):
    for f in d.glob(pattern):
        f.unlink()


# ---------------------------------------------------------------- shipping binaries

def manifest_entries():
    """(file stem, variant, sample count, parallel, owned, minmax) of every packaged binary."""
    out = []
    for s in MANIFEST["shaders"]:
        stem = s["output"][:-4]
        variant, n = stem.rsplit("_s", 1)
        out.append((stem, variant, int(n), "_par" in stem, "_own" in stem, "mm16" in stem))
    return out


def twin(variant, n):
    """The test-compiled binary the Phase 7.1 suites run for a parallel or owned product file."""
    table = {"sss_par": "par", "sssmm16_par": "parmm16", "sss_own": "sown", "sssmm16_own": "sownmm16"}
    return f"{table[variant]}_s{n}" if variant in table else None


def shipping():
    d = out_dir("final_release", "validation/shipping")
    summary = {"binaries": {}, "gbv_jobs": 0, "debug_jobs": 0, "failures": []}
    fail = summary["failures"].append
    for stem, variant, n, par, own, mm in manifest_entries():
        path = SHADERS / f"{stem}.cso"
        entry = {"sha256": sha(path)}
        other = twin(variant, n)
        if other:
            entry["identical_to"] = other
            if sha(SHADERS / f"{other}.cso") != entry["sha256"]:
                fail({"binary_differs_from_tested_twin": stem, "twin": other})
        summary["binaries"][stem] = entry

    early = {}

    def jobs_for(sizes, scenes, flag_list, tag):
        out = []
        for stem, variant, n, par, own, mm in manifest_entries():
            for w, h in sizes:
                for scene in scenes:
                    for flags in flag_list:
                        common = dict(variant=variant, sc=n, flags=flags, scene=scene, seed=1, w=w, h=h, host=1)
                        lights = [("par", dict(clip=vec((0.5625, 1, 0)), clip_w=0)), ("parx", dict(clip=vec((-1, 0.2, 0)), clip_w=0))] if par else \
                                 [("diag", dict(light=vec((0.6, 0.6, 0.5)))), ("onscreen", dict(light=vec((0.1, 0.12, 1.0)))),
                                  ("grazing", dict(light=vec((0.01, 1.0, 0.05))))]
                        for name, light in lights:
                            cid = f"{stem}|{scene}|{w}x{h}|{flags}|{name}"
                            files = {}
                            if flags & 1:  # early out: background receivers stay at the clear value
                                base = d / f"{tag}{len(out)}"
                                files = dict(out=f"{base}.raw", depth_out=f"{base}.depth.raw")
                                early[cid] = base
                            out.append((cid, par, own, job(type="mask", id=cid, **common, **light, **files)))
        return out

    plans = {"gbv": jobs_for([(65, 63), (641, 361)], ["thin"], [0, 7], "gbv")
                    + jobs_for([(1280, 720)], ["dense"], [0], "gbv"),
             "debug": jobs_for([(1280, 720), (1920, 1080), (2560, 1440), (3840, 2160), (1279, 719), (37, 23), (1, 1)],
                               ["sparse", "dense", "plane", "thin", "stack"], [0], "debug")}
    for tag, plan in plans.items():
        _, rows = run(d, [p[3] for p in plan], debug=True, gbv=tag == "gbv", tag=tag)
        summary[f"{tag}_jobs"] = len(rows)
        by = {r["id"]: r for r in rows}
        for cid, par, own, _ in plan:
            r = by[cid]
            # Parallel writes every pixel; owned all but the light pixel; default finite keeps upstream holes.
            limit = 0 if par else 1 if own else None
            if cid in early:
                mask, depth = read_raw(f"{early[cid]}.raw")[2], read_raw(f"{early[cid]}.depth.raw")[2]
                missing = sum(1 for m, z in zip(mask, depth) if m == -1.0 and z > 0)
                summary["early_out_cases"] = summary.get("early_out_cases", 0) + 1
                # Parallel: exactly the background is skipped. Owned: the light pixel may remain.
                if (par and (missing or r["unwritten"] != sum(z <= 0 for z in depth))) or (own and missing > 1):
                    fail({"id": cid, "unwritten_valid_receivers": missing, "unwritten": r["unwritten"]})
                limit = None
            if r["debug_messages"] or r["invalid"] or (limit is not None and r["unwritten"] > limit):
                fail({"id": cid, "messages": r["debug_messages"], "invalid": r["invalid"], "unwritten": r["unwritten"]})

    # Static and moving camera / light under the debug layer.
    jobs = [job(type="seq", id=f"{v}/{n}|{scene}|{m}", variant=v, sc=n, scene=scene, seed=9101, w=1280, h=720,
                light=vec((0.6, 0.6, 0.5)), motion=m, frames=24)
            for v, n in (("sss", 60), ("sssmm16", 128), ("sssmm16", 256), ("sss_own", 60), ("sssmm16_own", 256))
            for scene in ("fence", "foliage") for m in ("static", "pan", "light")]
    _, rows = run(d, jobs, debug=True, tag="motion")
    cleanup(d, "gbv*.raw")
    summary["motion_sequences"] = len(rows)
    for r in rows:
        if r["debug_messages"]:
            fail({"id": r["id"], "messages": r["debug_messages"]})
    finish(d, summary)


# ---------------------------------------------------------------- orthographic light direction

def blocker_scene(w, h, place, direction):
    """Screen-aligned receiver plane (depth 0.5) with a nearer rectangle; returns depth and rectangle."""
    bw, bh = max(8, w // 6), max(8, h // 6)
    if place == "center":
        x0, y0 = (w - bw) // 2, (h - bh) // 2
    else:  # flush with the edge the light comes from
        x0 = w - bw if direction[0] > 0 else 0 if direction[0] < 0 else (w - bw) // 2
        y0 = h - bh if direction[1] > 0 else 0 if direction[1] < 0 else (h - bh) // 2
    rect = (x0, y0, x0 + bw, y0 + bh)
    depth = array("f", [0.5]) * (w * h)
    for y in range(y0, y0 + bh):
        for x in range(x0, x0 + bw):
            depth[y * w + x] = 0.5025  # middle of the thickness window (0.005 of the receiver depth)
    return depth, rect


def expected_side(w, h, rect, u, n):
    """Geometric classification from the light direction alone: receivers whose ray towards the light
    crosses the rectangle well inside are shadowed, those whose ray stays well clear are lit."""
    x0, y0, x1, y1 = rect

    def crosses(px, py, margin, first, last):
        """Does an integer step k in [first, last] of the ray lie in the rectangle shrunk by margin?"""
        lo, hi = first, last
        for p, step, a, b in ((px, u[0], x0 + margin, x1 - margin), (py, u[1], y0 + margin, y1 - margin)):
            if a > b:
                return False
            if step == 0:
                if not a <= p <= b:
                    return False
                continue
            t0, t1 = sorted(((a - p) / step, (b - p) / step))
            lo, hi = max(lo, t0), min(hi, t1)
        return math.ceil(lo) <= math.floor(hi)

    shadow, lit = [], []
    for y in range(h):
        for x in range(w):
            if x0 <= x < x1 and y0 <= y < y1:
                continue
            px, py = x + 0.5, y + 0.5
            if crosses(px, py, 2.0, 2, n - 17):
                shadow.append(y * w + x)
            elif not crosses(px, py, -2.5, 0, n + 2):
                lit.append(y * w + x)
    return shadow, lit


def screen_step(clip, w, h):
    vx, vy = clip[0] * w / 2.0, -clip[1] * h / 2.0
    m = max(abs(vx), abs(vy))
    return vx / m, vy / m


def ortho():
    d = out_dir("final_release", "validation/ortho")
    summary = {"cases": 0, "expected_shadow_receivers": 0, "expected_lit_receivers": 0, "failures": [],
               "owned_refused_at_w0": False, "defect_reproduction": {}, "boundary_sweep": {}}
    fail = summary["failures"].append
    dirs = {k: v for k, v in CLIPS.items() if k not in ("sink", "rise")}
    finite = [("sss", 60), ("sss", 128), ("sss", 256), ("sssmm16", 128), ("sssmm16", 256)]
    parallel = [("sss_par", 60), ("sss_par", 128), ("sss_par", 256), ("sssmm16_par", 128), ("sssmm16_par", 256)]
    ws = {"w=0": 0.0, "w=-0": -0.0, "w=+1e-3": 1e-3, "w=-1e-3": -1e-3, "w=+1e-4": 1e-4, "w=-1e-4": -1e-4,
          "w=+1e-6": 1e-6, "w=-1e-6": -1e-6}
    sizes = [(320, 180), (97, 131), (65, 63), (37, 23), (641, 361)]
    for w, h in sizes:
        for place in ("center", "edge"):
            jobs, meta = [], []
            for name, clip in dirs.items():
                u = screen_step(clip, w, h)
                depth, rect = blocker_scene(w, h, place, (clip[0], -clip[1]))
                tag = f"{name}-{place}-{w}x{h}"
                path = d / f"{tag}.depth"
                with open(path, "wb") as f:
                    array("I", [w, h]).tofile(f)
                    depth.tofile(f)
                for wname, cw in ws.items():
                    kernels = finite + (parallel if cw == 0 else [])
                    for v, n in kernels:
                        cid = f"{tag}|{wname}|{v}/{n}"
                        jobs.append(job(type="mask", id=cid, variant=v, sc=n, depth_in=path, w=w, h=h, scene="plane", host=1,
                                        clip=vec((clip[0], clip[1], 0.5 * cw)), clip_w=repr(cw), out=d / f"{len(meta)}.raw"))
                        meta.append((cid, u, rect, n, "_par" in v, False, tag))
                # The unfixed host (rc.1 and the upstream CPU code): same kernel, no light-side correction.
                cid = f"{tag}|w=0|unfixed"
                jobs.append(job(type="mask", id=cid, variant="sss", sc=60, depth_in=path, w=w, h=h, scene="plane",
                                clip=vec(clip), clip_w=0, out=d / f"{len(meta)}.raw"))
                meta.append((cid, u, rect, 60, False, True, tag))
            _, rows = run(d, jobs, debug=True, tag=f"plane-{place}-{w}x{h}")
            by = {r["id"]: r for r in rows}
            cache = {}
            for index, (cid, u, rect, n, par, unfixed, tag) in enumerate(meta):
                key = (u, rect, n)
                if key not in cache:
                    cache[key] = expected_side(w, h, rect, u, n)
                shadow, lit = cache[key]
                mask = read_raw(d / f"{index}.raw")[2]
                missed = sum(mask[i] >= 0.5 for i in shadow if mask[i] != -1.0)
                wrong = sum(0 <= mask[i] < 0.5 for i in lit)
                holes = sum(x == -1.0 for x in mask)
                invalid = by[cid]["invalid"]
                if unfixed:
                    t = summary["defect_reproduction"].setdefault("unfixed_host", {"cases": 0, "cases_with_wrong_side": 0, "expected_shadow_missed": 0, "lit_shadowed": 0})
                    t["cases"] += 1
                    t["cases_with_wrong_side"] += bool(shadow and missed > 0.5 * len(shadow))
                    t["expected_shadow_missed"] += missed
                    t["lit_shadowed"] += wrong
                else:
                    summary["cases"] += 1
                    summary["expected_shadow_receivers"] += len(shadow)
                    summary["expected_lit_receivers"] += len(lit)
                    if missed or wrong or invalid or by[cid]["debug_messages"] or (par and holes):
                        fail({"id": cid, "missed": missed, "wrong_side": wrong, "holes": holes, "invalid": invalid, "expected": len(shadow)})
                    if holes:
                        t = summary.setdefault("finite_path_unwritten", {})
                        t[cid] = holes
                (d / f"{index}.raw").unlink()
            cleanup(d, "*.depth")
    if not summary["defect_reproduction"]["unfixed_host"]["cases_with_wrong_side"]:
        fail({"negative_control": "the unfixed host did not show the wrong-side defect"})

    # Owned kernels cannot take a light at infinity: the host must refuse, not approximate.
    refused = d / "refused.jobs.txt"
    refused.write_text(job(type="mask", id="refused", variant="sss_own", sc=60, scene="dense", seed=1, w=960, h=540, host=1,
                           clip=vec((1, 0.5, 0)), clip_w=0) + "\n")
    proc = subprocess.run([str(ROOT / "build" / "sss_harness.exe"), "run", str(refused), "--out", str(d / "refused.jsonl"),
                           "--shaders", str(SHADERS), "--adapter", ADAPTER], cwd=ROOT, capture_output=True, text=True)
    text = proc.stdout + proc.stderr + (d / "refused.jsonl").read_text()
    summary["owned_refused_at_w0"] = proc.returncode != 0 and "2^20" in text
    if not summary["owned_refused_at_w0"]:
        fail({"owned_at_w0": proc.returncode})

    boundary_sweep(d, summary)
    finish(d, summary)


def boundary_sweep(d, summary):
    """A perspective light swept through the view-perpendicular plane, against the harness ray cast."""
    w, h = 960, 540
    # The harness default camera: pos (0,3,-5), target (0,0.3,2), 60 degrees vertical.
    fy, fz = -2.7 / math.hypot(2.7, 7), 7 / math.hypot(2.7, 7)
    sy = 1 / math.tan(1.0471975512 / 2)
    sx = sy * h / w
    b = 0.1 / (100 - 0.1)
    eps = (1e-2, 1e-3, 1e-4, 1e-5, 1e-6)
    steps = [(f"+{e:g}", e) for e in eps] + [("0", 0.0)] + [(f"-{e:g}", -e) for e in reversed(eps)]
    for scene in ("box", "thin", "sparse"):
        for base_name, (ax, au) in {"left": (-0.8, 0.6), "right": (0.7, 0.7), "up": (0.1, 1.0)}.items():
            jobs, meta = [], []
            for label, t in steps:
                right, up, forward = (1, 0, 0), (0, fz, -fy), (0, fy, fz)
                light = [ax * right[i] + au * up[i] + t * forward[i] for i in range(3)]
                norm = math.sqrt(sum(v * v for v in light))
                L = [v / norm for v in light]
                vz = t / norm
                clip = (ax / norm * sx, au / norm * sy, -b * vz)
                kernels = [("sss", 60), ("sssmm16", 128)] + ([("sss_par", 60), ("sssmm16_par", 128)] if t == 0 else [])
                for v, n in kernels:
                    cid = f"{scene}-{base_name}|{label}|{v}/{n}"
                    jobs.append(job(type="mask", id=cid, variant=v, sc=n, scene=scene, seed=1, w=w, h=h, host=1, light=vec(L),
                                    clip=vec(clip), clip_w=repr(vz), reference="-"))
                    meta.append((cid, v, n, label))
            _, rows = run(d, jobs, tag=f"sweep-{scene}-{base_name}")
            by = {r["id"]: r for r in rows}
            for cid, v, n, label in meta:
                ref = by[cid]["reference"]
                summary["boundary_sweep"][cid] = {"mae": ref["mae"], "recall": ref["tp"] / max(1, ref["tp"] + ref["fn"]),
                                                  "fp": ref["fp"], "tp": ref["tp"], "light_side": by[cid]["light_coordinate"][3]}
            # No step may be far worse than the typical step of the same kernel: a wrong side is.
            for v, n in {(m[1], m[2]) for m in meta}:
                values = {m[3]: summary["boundary_sweep"][m[0]] for m in meta if (m[1], m[2]) == (v, n)}
                typical = statistics.median(x["mae"] for x in values.values())
                for label, x in values.items():
                    if x["mae"] > 1.5 * typical + 0.01:
                        fail = summary["failures"].append
                        fail({"id": f"{scene}-{base_name}|{label}|{v}/{n}", "mae": x["mae"], "typical": typical})


# ---------------------------------------------------------------- short counts

def short():
    """Parallel and owned kernels at the short counts the Phase 7.1 suites do not reach."""
    d = out_dir("final_release", "validation/short")
    for n in (12,):
        base = [f"SSS_SAMPLE_COUNT={n}"]
        dxc(f"par_s{n}", SOURCE, base + ["SSS_PARALLEL=1"])
        dxc(f"recpar_s{n}", WRITERS, base + ["SSS_PARALLEL=1"])
        dxc(f"sown_s{n}", SOURCE, base + ["SSS_OWNED=1"])
        dxc(f"recsown_s{n}", WRITERS, base + ["SSS_OWNED=1"])
    summary = {"parallel_cases": 0, "owned_cases": 0, "max_oracle_error_lsb": 0.0, "shadowed_pixels": 0, "failures": []}
    fail = summary["failures"].append
    sizes = [(160, 90), (97, 131), (65, 63), (1, 70), (70, 1), (1, 1)]
    for n in (12, 16, 32, 63):
        jobs, meta = [], []
        for scene in ("thin", "dense", "box"):
            for w, h in (sizes if scene == "dense" else sizes[:2]):
                for name, clip in CLIPS.items():
                    for flags in ((0, 2, 4) if name in ("diag", "sink") else (0,)):
                        cid = f"{scene}-{name}-{w}x{h}-{n}-{flags}"
                        common = dict(sc=n, flags=flags, scene=scene, seed=1, w=w, h=h, clip=vec(clip))
                        jobs.append(job(type="mask", id=f"{cid}|par", variant="par", out=d / f"{cid}.raw", depth_out=d / f"{cid}.depth.raw", **common))
                        jobs.append(job(type="diag", id=f"{cid}|rec", variant="recpar", canon_out=d / f"{cid}.rec", **common))
                        meta.append((cid, w, h, clip, flags))
        run(d, jobs, debug=True, tag=f"par{n}")
        for cid, w, h, clip, flags in meta:
            summary["parallel_cases"] += 1
            depth = read_raw(d / f"{cid}.depth.raw")[2]
            mask = read_raw(d / f"{cid}.raw")[2]
            bad_count, bad_receiver = writer_failures(d / f"{cid}.rec", w, h)
            reference = oracle.mask(depth, w, h, clip + (0,), n, flags=flags)
            errors = [abs(a - b) for a, b in zip(mask, reference)]
            summary["max_oracle_error_lsb"] = max(summary["max_oracle_error_lsb"], max(errors) / LSB)
            summary["shadowed_pixels"] += sum(x < 0.5 for x in reference)
            over = sum(e > 2 * LSB for e in errors)
            if bad_count or bad_receiver or any(x == -1.0 for x in mask) or (over > 1 and over > 0.0002 * len(errors)):
                fail({"id": cid, "writer_count": bad_count, "receiver": bad_receiver, "over_2lsb": over})
            cleanup(d, f"{cid}.*")

        jobs, meta = [], []
        for scene in ("thin", "dense", "fence"):
            for name, light in (("diag", (0.6, 0.6, 0.5)), ("side", (1.0, 0.35, 0.02)), ("behind", (0.2, 0.7, -0.6)),
                                ("onscreen", (0.1, 0.12, 1.0)), ("grazing", (0.01, 1.0, 0.05))):
                for w, h in ((960, 540), (641, 361), (65, 63), (7, 300)):
                    cid = f"{scene}-{name}-{w}x{h}-{n}"
                    common = dict(sc=n, scene=scene, seed=1, light=vec(light), w=w, h=h)
                    jobs.append(job(type="mask", id=f"{cid}|own", variant="sown", out=d / f"{cid}.raw", **common))
                    jobs.append(job(type="diag", id=f"{cid}|rec", variant="recsown", canon_out=d / f"{cid}.rec", **common))
                    meta.append((cid, w, h))
        _, rows = run(d, jobs, debug=True, tag=f"own{n}")
        by = {r["id"]: r for r in rows}
        for cid, w, h in meta:
            summary["owned_cases"] += 1
            coordinate = by[f"{cid}|own"]["light_coordinate"]
            lx, ly = math.floor(coordinate[0]), math.floor(coordinate[1])
            light_pixel = {ly * w + lx} if 0 <= lx < w and 0 <= ly < h else set()
            mask = read_raw(d / f"{cid}.raw")[2]
            bad_count, bad_receiver = writer_failures(d / f"{cid}.rec", w, h, light_pixel)
            holes = sum(1 for i, x in enumerate(mask) if x == -1.0 and i not in light_pixel)
            if bad_count or bad_receiver or holes:
                fail({"id": cid, "writer_count": bad_count, "receiver": bad_receiver, "unwritten": holes})
            cleanup(d, f"{cid}.*")
    finish(d, summary)


# ---------------------------------------------------------------- tight READ_COUNT

def build_controls(d):
    """The same source with the upstream READ_COUNT: identical settings, one block more."""
    text = SOURCE.read_text()
    assert text.count(PRE_TIGHT[0]) == 1
    control = d / "ScreenSpaceShadows.pretight.hlsl"
    control.write_text(text.replace(*PRE_TIGHT))
    for n in (128, 256):
        for mm in (0, 1):
            base = [f"SSS_SAMPLE_COUNT={n}"] + (["SSS_USE_MINMAX=1"] if mm else [])
            profile = "cs_6_6" if mm else "cs_6_0"
            stem = "presssmm16" if mm else "presss"
            dxc(f"{stem}_s{n}", control, base, profile)
            dxc(f"{stem}_par_s{n}", control, base + ["SSS_PARALLEL=1"], profile)
            dxc(f"{stem}_own_s{n}", control, base + ["SSS_OWNED=1"], profile)
    return control


def readcount():
    d = out_dir("final_release", "validation/readcount")
    control = build_controls(d)
    summary = {"control_sha256": sha(control), "bounds": {}, "cases": 0, "writer_checks": 0, "failures": [],
               "negative_control_changed_pixels": 0}
    fail = summary["failures"].append
    for n in list(range(12, 64)) + [128, 256]:
        reads = (n + 63) // 64 + 1
        upstream = n // 64 + 2
        max_index = 63 + n  # lane + 1 + (n - 1)
        entries = reads * 64
        row = {"read_count": reads, "upstream": upstream, "entries": entries, "max_index": max_index,
               "blocks16": entries // 16, "max_block": max_index // 16}
        summary["bounds"][n] = row
        if not (max_index < entries and reads <= upstream and row["max_block"] < row["blocks16"]):
            fail({"bounds": n, **row})
    cases = []
    for scene in ("thin", "dense", "fence", "box"):
        for name, light in (("diag", (0.6, 0.6, 0.5)), ("onscreen", (0.1, 0.12, 1.0)), ("behind", (0.2, 0.7, -0.6))):
            for w, h in ((960, 540), (641, 361), (65, 63)):
                cases.append((f"{scene}-{name}-{w}x{h}", dict(scene=scene, seed=1, light=vec(light), w=w, h=h)))
    for n in (128, 256):
        jobs, meta = [], []
        for cid, f in cases:
            # One writer per pixel (owned, parallel): the two READ_COUNTs must agree bit for bit.
            for tight, pre in (("sss_own", "presss_own"), ("sssmm16_own", "presssmm16_own")):
                base = d / f"{cid}-{n}-{tight}"
                jobs.append(job(type="mask", id=f"{cid}|{tight}", variant=tight, sc=n, out=f"{base}.raw", **f))
                jobs.append(job(type="mask", id=f"{cid}|{pre}", variant=pre, sc=n, compare=f"{base}.raw", **f))
                meta.append((f"{cid}|{pre}", base))
            par = dict(scene=f["scene"], seed=1, w=f["w"], h=f["h"], clip=vec((0.5625, 1, 0)), clip_w=0, host=1)
            for tight, pre in (("sss_par", "presss_par"), ("sssmm16_par", "presssmm16_par")):
                base = d / f"{cid}-{n}-{tight}"
                jobs.append(job(type="mask", id=f"{cid}|{tight}", variant=tight, sc=n, out=f"{base}.raw", **par))
                jobs.append(job(type="mask", id=f"{cid}|{pre}", variant=pre, sc=n, compare=f"{base}.raw", **par))
                meta.append((f"{cid}|{pre}", base))
            # Overlapping writers (default finite): every output must be a value of an upstream writer.
            for v in ("sss", "sssmm16", "presss", "presssmm16"):
                base = d / f"{cid}-{n}-{v}"
                jobs.append(job(type="mask", id=f"{cid}|{v}", variant=v, sc=n, out=f"{base}.raw", **f))
                jobs.append(job(type="diag", id=f"{cid}|up-{v}", variant="rec0", sc=n, mask_check=f"{base}.raw", **f))
        _, rows = run(d, jobs, debug=True, tag=f"n{n}")
        by = {r["id"]: r for r in rows}
        for key, base in meta:
            summary["cases"] += 1
            if by[key]["compare"]["changed"]:
                fail({"id": key, "n": n, "changed": by[key]["compare"]["changed"]})
        for cid, _ in cases:
            for v in ("sss", "sssmm16", "presss", "presssmm16"):
                summary["writer_checks"] += 1
                if by[f"{cid}|up-{v}"]["mask_outside"]:
                    fail({"id": f"{cid}|{v}", "n": n, "mask_outside": by[f"{cid}|up-{v}"]["mask_outside"]})
        cleanup(d, "*.raw")

    # Negative control: one block too few must change the output, so the comparison above can fail.
    text = SOURCE.read_text()
    broken = d / "ScreenSpaceShadows.short-read.hlsl"
    broken.write_text(text.replace(PRE_TIGHT[0], "#define READ_COUNT ((SAMPLE_COUNT + WAVE_SIZE - 1) / WAVE_SIZE)"))
    dxc("brokensss_par_s128", broken, ["SSS_SAMPLE_COUNT=128", "SSS_PARALLEL=1"])
    par = dict(scene="dense", seed=1, w=960, h=540, clip=vec((0.5625, 1, 0)), clip_w=0, host=1, sc=128)
    _, rows = run(d, [job(type="mask", id="ok", variant="sss_par", out=d / "ok.raw", **par),
                      job(type="mask", id="broken", variant="brokensss_par", compare=d / "ok.raw", **par)], tag="negative")
    summary["negative_control_changed_pixels"] = rows[1]["compare"]["changed"]
    if not rows[1]["compare"]["changed"]:
        fail({"negative_control": "a short read was not detected"})
    cleanup(d, "*.raw")
    finish(d, summary)


# ---------------------------------------------------------------- owned range boundary

def owned_range():
    d = out_dir("final_release", "validation/range")
    summary = {"cases": 0, "refused": 0, "failures": []}
    fail = summary["failures"].append
    w, h, limit = 1024, 512, 1 << 20  # powers of two: the pixel position is exact in float

    def clip_for(px, py, cw):
        x, y = 2.0 * px / w - 1.0, 1.0 - 2.0 * py / h
        return (x * cw, y * cw, 0.001 * cw), cw

    accepted, rejected = [], []
    for name, px, py in (("+x", 1, 0), ("-x", -1, 0), ("+y", 0, 1), ("-y", 0, -1), ("++", 1, 1), ("--", -1, -1), ("+-", 1, -1), ("-+", -1, 1)):
        for label, value in (("below", limit - 1), ("at", limit), ("above", limit + 2)):
            for cw in (1.0, -1.0):
                x = px * value if px else 300.25
                y = py * value if py else 200.75
                entry = (f"{name}-{label}-w{cw:+.0f}", clip_for(x, y, cw))
                (rejected if label == "above" else accepted).append(entry)
    for n in (60, 256):
        variants = ["sss_own"] + (["sssmm16_own"] if n >= 128 else [])
        jobs, meta = [], []
        for cid, (clip, cw) in accepted:
            common = dict(sc=n, scene="dense", seed=1, w=w, h=h, clip=vec(clip), clip_w=repr(cw), host=1)
            for v in variants:
                jobs.append(job(type="mask", id=f"{cid}|{v}", variant=v, out=d / f"{cid}.{v}.raw", **common))
            jobs.append(job(type="diag", id=f"{cid}|rec", variant="recsown", canon_out=d / f"{cid}.rec", **common))
        _, rows = run(d, jobs, debug=True, tag=f"n{n}")
        by = {r["id"]: r for r in rows}
        for cid, _ in accepted:
            summary["cases"] += 1
            bad_count, bad_receiver = writer_failures(d / f"{cid}.rec", w, h)
            masks = {v: read_raw(d / f"{cid}.{v}.raw")[2] for v in variants}
            holes = max(sum(x == -1.0 for x in m) for m in masks.values())
            differ = len({m.tobytes() for m in masks.values()}) != 1
            if bad_count or bad_receiver or holes or differ or by[f"{cid}|rec"]["debug_messages"]:
                fail({"id": cid, "n": n, "writer_count": bad_count, "receiver": bad_receiver, "holes": holes, "minmax_differs": differ})
            cleanup(d, f"{cid}.*")
    for cid, (clip, cw) in rejected:
        path = d / "refused.jobs.txt"
        path.write_text(job(type="mask", id=cid, variant="sss_own", sc=60, scene="dense", seed=1, w=w, h=h, clip=vec(clip), clip_w=repr(cw), host=1) + "\n")
        proc = subprocess.run([str(ROOT / "build" / "sss_harness.exe"), "run", str(path), "--out", str(d / "refused.jsonl"),
                               "--shaders", str(SHADERS), "--adapter", ADAPTER], cwd=ROOT, capture_output=True, text=True)
        text = proc.stdout + proc.stderr + (d / "refused.jsonl").read_text()
        if proc.returncode and "2^20" in text:
            summary["refused"] += 1
        else:
            fail({"above_limit_accepted": cid, "code": proc.returncode})
    cleanup(d, "refused.*")
    finish(d, summary)


# ---------------------------------------------------------------- scalar outliers of owned mode

def outliers():
    """Repeats the Phase 7.1 scalar comparison and records every receiver above 2 LSB with its inputs."""
    d = out_dir("final_release", "validation/outliers")
    lights = {"diag": (0.6, 0.6, 0.5), "side": (1.0, 0.35, 0.02), "behind": (0.2, 0.7, -0.6), "onscreen": (0.1, 0.12, 1.0),
              "behindon": (-0.1, -0.12, -1.0), "grazing": (0.01, 1.0, 0.05)}
    cases = [(f"{s}-{n}-{w}x{h}", s, light, w, h) for s in ("thin", "dense", "fence") for n, light in lights.items() for w, h in ((960, 540),)]
    cases += [(f"dense-{n}-{w}x{h}", "dense", lights[n], w, h) for n in ("diag", "onscreen", "behindon")
              for w, h in ((1920, 1080), (3840, 2160), (641, 361), (65, 63), (37, 23), (7, 300), (1, 1))]
    summary = {"scalar_checked": 0, "outliers": [], "max_lsb": 0.0, "failures": []}
    for sc in (16, 60, 63, 128, 256):
        subset = cases if sc in (60, 256) else cases[::3]
        for cid, scene, light, w, h in subset:
            if not (w * h <= 65 * 63 or cid == "dense-diag-960x540"):
                continue
            base = d / f"{cid}-{sc}"
            _, rows = run(d, [job(type="mask", id=cid, variant="sown", sc=sc, scene=scene, seed=1, light=vec(light), w=w, h=h,
                                  out=f"{base}.raw", depth_out=f"{base}.depth.raw")], tag="work")
            coordinate = rows[0]["light_coordinate"]
            mask, depth = read_raw(f"{base}.raw")[2], read_raw(f"{base}.depth.raw")[2]
            lx, ly = math.floor(coordinate[0]), math.floor(coordinate[1])
            lw = (coordinate[0], coordinate[1], coordinate[3])
            wanted = range(0, w * h) if w * h <= 65 * 63 else [y * w + (w - 1) for y in range(h)]
            candidates = {i: [] for i in wanted if i != (ly * w + lx if 0 <= lx < w and 0 <= ly < h else -1) and depth[i] > 0}
            for _, ring in rays(dispatch_list(lw, (w, h), lo=(-1, -1), hi=(w + 1, h + 1))):
                for s in range(64):
                    q = pixel(lw, ring, s)
                    i = q[1] * w + q[0]
                    if 0 <= q[0] < w and 0 <= q[1] < h and i in candidates:
                        value = scalar_value(depth, w, h, coordinate, ring, s, sc)
                        if value is not None:
                            candidates[i].append((value, ring, s, owns(lw, ring, s)))
            for i, found in candidates.items():
                if not found:
                    continue
                summary["scalar_checked"] += 1
                error = min(abs(v - mask[i]) for v, *_ in found)
                summary["max_lsb"] = max(summary["max_lsb"], error / LSB)
                if error > 2 * LSB:
                    summary["outliers"].append({"case": cid, "samples": sc, "scene": scene, "light": light, "size": [w, h],
                                                "pixel": [i % w, i // w], "light_coordinate": coordinate, "receiver_depth": depth[i],
                                                "observed": mask[i], "error_lsb": error / LSB,
                                                "rays": [{"expected": v, "ring": r, "step": s, "owner": o} for v, r, s, o in found]})
            cleanup(d, f"{cid}-{sc}.*")
    cleanup(d, "work.*")
    summary["outlier_count"] = len(summary["outliers"])
    if summary["outlier_count"] > 0.0002 * summary["scalar_checked"]:  # frozen Phase 7.1 threshold
        summary["failures"].append({"outliers": summary["outlier_count"], "checked": summary["scalar_checked"]})
    finish(d, summary)


# ---------------------------------------------------------------- unsupported compile configurations

def negative():
    d = out_dir("final_release", "validation/negative")
    summary = {"rejected": [], "failures": []}
    bad = [[f"SSS_SAMPLE_COUNT={n}"] for n in (-1, 0, 11, 64, 96, 127, 129, 192, 255, 257)]
    bad += [[], ["SSS_SAMPLE_COUNT=60", "SSS_USE_MINMAX=1"], ["SSS_SAMPLE_COUNT=128", "SSS_USE_MINMAX=2"],
            ["SSS_SAMPLE_COUNT=128", "SSS_PARALLEL=1", "SSS_OWNED=1"], ["SSS_SAMPLE_COUNT=60", "SSS_PARALLEL=2"],
            ["SSS_SAMPLE_COUNT=60", "SSS_OWNED=2"], ["SSS_SAMPLE_COUNT=60", "SSS_ENABLE_JITTER=2"]]
    for defines in bad:
        args = [DXC, "-nologo", "-T", "cs_6_6", "-E", "main"]
        for x in defines:
            args += ["-D", x]
        proc = subprocess.run(args + ["-Fo", str(d / "bad.cso"), str(SOURCE)], capture_output=True, text=True)
        label = " ".join(defines) or "(no SSS_SAMPLE_COUNT)"
        # Rejected by the shader's own #error, not by a toolchain problem.
        if proc.returncode == 0 or not any(t in proc.stderr for t in ("SSS_SAMPLE_COUNT", "SSS_USE_MINMAX", "SSS_PARALLEL", "SSS_OWNED")):
            summary["failures"].append({"compiled": label})
        else:
            summary["rejected"].append(label)
    finish(d, summary)


# ---------------------------------------------------------------- timing

SCENES = ("sparse", "dense", "fence", "box", "thin")
RESOLUTIONS = ((1280, 720), (1920, 1080), (2560, 1440), (3840, 2160))
# name: (kind, sample count, variants; the first is the base)
GROUPS = {
    "short16": ("finite", 16, "orig,sss,sss_own"),
    "short32": ("finite", 32, "orig,sss,sss_own"),
    "short60": ("finite", 60, "orig,sss,sss_own"),
    "short63": ("finite", 63, "orig,sss"),
    "ext128": ("finite", 128, "orig,sss,presss,sssmm16,presssmm16,sss_own,sssmm16_own"),
    "ext256": ("finite", 256, "orig,sss,presss,sssmm16,presssmm16,sss_own,sssmm16_own"),
    "par60": ("parallel", 60, "sss,sss_par"),
    "par128": ("parallel", 128, "sss,sss_par,presss_par,sssmm16,sssmm16_par,presssmm16_par"),
    "par256": ("parallel", 256, "sss,sss_par,presss_par,sssmm16,sssmm16_par,presssmm16_par"),
}


def bench_jobs(group, alternate=False):
    kind, n, variants = GROUPS[group]
    names = [f"{v}/{n}" for v in variants.split(",")]
    names.insert(1, names[0] + "#aa")
    out = []
    light = (0.4, 7.0, 2.7)  # perpendicular to the default view direction
    norm = math.sqrt(sum(v * v for v in light))
    L = [v / norm for v in light]
    sy = 1 / math.tan(1.0471975512 / 2)
    up = (7 / math.hypot(2.7, 7), 2.7 / math.hypot(2.7, 7))
    i = 0
    for scene in SCENES:
        for w, h in RESOLUTIONS:
            extra = dict(light=vec((0.6, 0.6, 0.5)))
            if kind == "parallel":
                clip = (L[0] * sy * h / w, (L[1] * up[0] + L[2] * up[1]) * sy, 0.0)
                extra = dict(light=vec(L), clip=vec(clip), clip_w=0, host=1)
            out.append(job(type="bench", id=f"{group}|{scene}-{w}x{h}", variants=",".join(names), sc=n, batch=10, warmup=100, iters=200, runs=5,
                           order_seed=3000 + i, scene=scene, seed=1, w=w, h=h, alternate=1 if alternate else None, **extra))
            i += 1
    return names, out


def geomean(values):
    return math.exp(sum(map(math.log, values)) / len(values))


def analyse(rows, names):
    base = names[0]
    value = {(r["id"], r["variant"]): r["complete_median_us"] for r in rows}
    spread = {(r["id"], r["variant"]): r["complete_run_spread"] for r in rows}
    ids = sorted({r["id"] for r in rows})
    floor = POLICY["noise"]["tiny_timing_floor_us"]
    limit = POLICY["noise"]["max_relative_spread_between_run_medians"]
    noisy = {k for k, s in spread.items() if s > limit and value[k] > floor}
    out = {}
    for v in names[1:]:
        ratios = {i: value[i, v] / value[i, base] for i in ids}
        out[v] = {"geomean_vs_base": round(geomean(ratios.values()), 4), "best": round(min(ratios.values()), 4),
                  "worst": [max(ratios, key=ratios.get), round(max(ratios.values()), 4)],
                  "noisy_cases": sum((i, v) in noisy or (i, base) in noisy for i in ids)}
    medians = {v: {res: round(geomean([value[i, v] for i in ids if i.endswith(res)]), 2) for res in
                   (f"{w}x{h}" for w, h in RESOLUTIONS)} for v in names}
    return out, medians


def bench(groups, force, alternate):
    d = out_dir("final_release", "benchmarks/alternating" if alternate else "benchmarks/matrix")
    build_controls(d)
    dxc("orig_s63", ROOT / "shaders" / "sss_main.hlsl", ["SAMPLE_COUNT=63", "UPSTREAM=1"], "cs_6_6")
    name = adapter_name(ADAPTER)
    summary = {"adapter": name, "alternating_depth": alternate, "groups": {}, "failures": [],
               "binaries": {}}
    idle = POLICY["noise"]["max_idle_gpu_utilization"]
    for group in groups:
        names, jobs = bench_jobs(group, alternate)
        attempts = []
        for attempt in range(1, 4):  # bounded retries of a contaminated or noisy group
            before = gpu_load(name)
            if (before is None or before > idle) and not force:
                attempts.append({"attempt": attempt, "load": [before, None], "skipped": "GPU busy"})
                continue
            _, res = run(d, jobs, tag=f"{group}-a{attempt}")
            after = gpu_load(name)
            rows = summarize(res)
            with open(d / f"{group}-a{attempt}.csv", "w", newline="") as f:
                writer = csv.DictWriter(f, fieldnames=list(rows[0]))
                writer.writeheader()
                writer.writerows(rows)
            ratios, medians = analyse(rows, names)
            contaminated = any(x is None or x > idle for x in (before, after))
            noisy = max(r["noisy_cases"] for r in ratios.values())
            aa = ratios[names[1]]["geomean_vs_base"]
            attempts.append({"attempt": attempt, "load": [before, after], "contaminated": contaminated, "noisy_cases": noisy, "aa": aa,
                             "ratios": ratios, "geomean_us": medians,
                             "cpu_dispatch_list_us_max": max(r["cpu_dispatch_list_us"] for r in res)})
            if not contaminated and not noisy and abs(aa - 1) <= 0.02:
                break
        measured = [a for a in attempts if "ratios" in a]
        if not measured:
            summary["groups"][group] = {"verdict": "NOT RUN", "attempts": attempts}
            summary["failures"].append({"group": group, "not_run": "GPU busy"})
            continue
        best = min(measured, key=lambda a: (a["contaminated"], a["noisy_cases"], abs(a["aa"] - 1)))
        stable = not best["contaminated"] and not best["noisy_cases"] and abs(best["aa"] - 1) <= 0.02
        summary["groups"][group] = {"verdict": "STABLE" if stable else "INCONCLUSIVE", "base": names[0], "used_attempt": best["attempt"],
                                    "attempts": attempts}
        print(group, summary["groups"][group]["verdict"], "A/A", best["aa"],
              {v: r["geomean_vs_base"] for v, r in best["ratios"].items()}, "load", best["load"], "noisy", best["noisy_cases"], flush=True)
    summary["binaries"] = {p.stem: sha(p) for p in sorted(SHADERS.glob("*sss*.cso"))}
    summary["environment"] = environment(ADAPTER)
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(d)
    if summary["failures"]:
        sys.exit(1)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["shipping", "ortho", "short", "readcount", "range", "outliers", "negative", "bench"])
    ap.add_argument("--adapter", default=ADAPTER)
    ap.add_argument("--groups", default=",".join(GROUPS))
    ap.add_argument("--force", action="store_true", help="time even on a busy GPU (marked inconclusive)")
    ap.add_argument("--alternate", action="store_true", help="bench: alternate between two depth resources")
    a = ap.parse_args()
    ADAPTER = a.adapter
    if a.command == "bench":
        bench(a.groups.split(","), a.force, a.alternate)
    else:
        {"shipping": shipping, "ortho": ortho, "short": short, "readcount": readcount, "range": owned_range,
         "outliers": outliers, "negative": negative}[a.command]()
