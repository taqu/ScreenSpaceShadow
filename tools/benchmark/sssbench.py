"""Phase orchestration for sss_harness. Standard library only.

  python tools/benchmark/sssbench.py correctness --phase phase0
  python tools/benchmark/sssbench.py bench --phase phase0 --variants orig,ref32
"""
import argparse, csv, hashlib, json, math, os, platform, statistics, struct, subprocess, sys, time, zlib
from array import array
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HARNESS = ROOT / "build" / "sss_harness.exe"
SHADERS = ROOT / "build" / "shaders"
CASES = json.loads((ROOT / "configs" / "phase0" / "cases.json").read_text())
POLICY = json.loads((ROOT / "configs" / "research_policy.json").read_text())


def vec(v):
    return ",".join(repr(float(x)) for x in v)


def job(**kv):
    return " ".join(f"{k}={v}" for k, v in kv.items() if v is not None)


def out_dir(phase, name):
    d = ROOT / "outputs" / phase / name
    n = 1
    while (d / f"run{n:03d}").exists():  # never overwrite earlier evidence
        n += 1
    d = d / f"run{n:03d}"
    d.mkdir(parents=True)
    return d


def environment(adapter):
    def cmd(args):
        try:
            return subprocess.run(args, capture_output=True, text=True, cwd=ROOT).stdout.strip()
        except OSError:
            return None

    hashes = {p.stem: hashlib.sha256(p.read_bytes()).hexdigest()[:16] for p in sorted(SHADERS.glob("*.cso"))}
    sources = sorted([*ROOT.glob("shaders/*"), *ROOT.glob("src/*"), *ROOT.glob("third_party/bend_sss/*.h")])
    return {
        "os": platform.platform(),
        "adapter_filter": adapter,
        "git_head": cmd(["git", "rev-parse", "HEAD"]),
        "source_sha256": {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()[:16] for p in sources},
        "shader_sha256": hashes,
        "dxc": cmd(["dxc", "--version"]),
        "gpu_state": cmd(["nvidia-smi", "--query-gpu=name,driver_version,clocks.sm,clocks.mem,temperature.gpu,power.draw,utilization.gpu", "--format=csv,noheader"]),
    }


def adapter_name(adapter):
    out = subprocess.run([str(HARNESS), "caps", "--adapter", adapter, "--shaders", str(SHADERS)], capture_output=True, text=True, check=True).stdout
    return json.loads(out)["adapter"]


def gpu_load(name):
    """Utilisation of the named adapter while this process is not using it, or None if unknown."""
    time.sleep(3)
    try:
        out = subprocess.run(["nvidia-smi", "--query-gpu=name,utilization.gpu", "--format=csv,noheader,nounits"], capture_output=True, text=True).stdout
        loads = [int(l.rsplit(",", 1)[1]) for l in out.splitlines() if l.rsplit(",", 1)[0].strip() == name]
        return loads[0] if len(loads) == 1 else None  # identical cards cannot be told apart
    except (OSError, ValueError, IndexError):
        return None


def run_jobs(directory, jobs, adapter="NVIDIA", debug=False, gbv=False, tag="results"):
    jobfile = directory / f"{tag}.jobs.txt"
    results = directory / f"{tag}.jsonl"
    jobfile.write_text("\n".join(jobs) + "\n")
    args = [str(HARNESS), "run", str(jobfile), "--out", str(results), "--shaders", str(SHADERS), "--adapter", adapter]
    if debug:
        args.append("--debug")
    if gbv:
        args.append("--gbv")
    proc = subprocess.run(args, cwd=ROOT)
    if proc.returncode:
        raise SystemExit(f"harness failed ({proc.returncode}); see {results}")
    lines = [json.loads(l) for l in results.read_text().splitlines()]
    return lines[0]["data"], lines[1:]


# ---------------------------------------------------------------- images

def read_raw(path):
    data = Path(path).read_bytes()
    w, h = struct.unpack_from("<II", data)
    values = array("f")
    values.frombytes(data[8:])
    return w, h, values


def write_png(path, w, h, gray):
    raw = b"".join(b"\x00" + gray[y * w:(y + 1) * w] for y in range(h))

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))

    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def visualize(prefix, depth_path, mask_path):
    w, h, depth = read_raw(depth_path)
    _, _, mask = read_raw(mask_path)
    top = max(depth) or 1.0
    d8 = bytes(int(255 * min(1.0, math.sqrt(v / top))) for v in depth)
    m8 = bytes(int(255 * min(1.0, max(0.0, v))) for v in mask)
    composite = bytes(0 if d <= 0 else int((60 + 150 * math.sqrt(d / top)) * (0.35 + 0.65 * min(1.0, max(0.0, m))))
                      for d, m in zip(depth, mask))
    write_png(f"{prefix}_depth.png", w, h, d8)
    write_png(f"{prefix}_mask.png", w, h, m8)
    write_png(f"{prefix}_composite.png", w, h, composite)


# ---------------------------------------------------------------- suites

def correctness_cases():
    """(case id, job fields) for the tuning and held-out mask corpora."""
    lights = CASES["lights"]
    out = []
    for scene in CASES["scenes"]:
        for light in ("diag", "behind", "onscreen", "side"):
            out.append((f"{scene}-{light}-720p", dict(scene=scene, seed=CASES["tuning_seed"], light=vec(lights[light]), w=1280, h=720, sc=60)))
    for light in ("overhead", "left"):
        for scene in ("box", "thin", "dense"):
            out.append((f"{scene}-{light}-720p", dict(scene=scene, seed=1, light=vec(lights[light]), w=1280, h=720, sc=60)))
    for k in range(16):  # azimuth sweep: quadrant seams and offset signs
        a = 2 * math.pi * k / 16
        out.append((f"box-azimuth{k:02d}", dict(scene="box", seed=1, light=vec([math.cos(a), 0.6, math.sin(a)]), w=960, h=540, sc=60)))
    for w, h in CASES["odd_sizes"]:
        for light in ("diag", "onscreen"):
            out.append((f"dense-{light}-{w}x{h}", dict(scene="dense", seed=1, light=vec(lights[light]), w=w, h=h, sc=60)))
    for sc in CASES["sample_counts"]:
        for scene in ("box", "dense", "thin"):
            out.append((f"{scene}-diag-sc{sc}", dict(scene=scene, seed=1, light=vec(lights["diag"]), w=1280, h=720, sc=sc)))
    for flags in (1, 2, 4, 7):  # upstream runtime options
        out.append((f"dense-diag-flags{flags}", dict(scene="dense", seed=1, light=vec(lights["diag"]), w=1280, h=720, sc=60, flags=flags)))
        out.append((f"sky-diag-flags{flags}", dict(scene="sky", seed=1, light=vec(lights["diag"]), w=1280, h=720, sc=60, flags=flags)))
    for f in range(8):  # fixed camera motion sequence
        out.append((f"thin-motion{f}", dict(scene="thin", seed=1, light=vec(lights["diag"]), w=1280, h=720, sc=60,
                                            cam=vec([0.03 * f, 3, -5]), target=vec([0.03 * f, 0.3, 2]))))
    held = CASES["held_out"]
    for scene in held["scenes"]:
        for light in held["lights"]:
            out.append((f"heldout-{scene}-{light}", dict(scene=scene, seed=held["seed"], light=vec(lights[light]), w=held["resolution"][0],
                                                         h=held["resolution"][1], sc=60, cam=vec(held["camera"]["cam"]),
                                                         target=vec(held["camera"]["target"]))))
    return out


VISUAL = {f"{s}-{l}-720p" for s in CASES["scenes"] for l in ("diag", "onscreen")}
REFERENCE = {c for c, f in correctness_cases() if f["scene"] != "highfreq" and f["sc"] == 60 and not f.get("flags") and f["w"] >= 960}


def cmd_correctness(a):
    """Mask corpus for every variant, compared race-free against the upstream-equivalent kernel.

    canon_differ: pixels whose (writers, min, max) differ from rec0. Exact gate.
    mask_outside: pixels of a production mask outside rec0's [min, max]. Exact gate.
    """
    d = out_dir(a.phase, "correctness")
    (d / "masks").mkdir()
    cases = correctness_cases()
    variants = a.variants.split(",")
    jobs = []
    for cid, f in cases:
        base = d / "masks" / cid
        jobs.append(job(type="mask", id=cid, variant="orig", out=f"{base}.orig.raw", depth_out=f"{base}.depth.raw" if cid in VISUAL else None,
                        reference=f"{base}.ref.raw" if cid in REFERENCE else None, **f))
        jobs.append(job(type="mask", id=cid + ":repeat", variant="orig", out=f"{base}.repeat.raw", compare=f"{base}.orig.raw", **f))
        jobs.append(job(type="diag", id=cid + ":rec0", variant="rec0", canon_out=f"{base}.canon", mask_check=f"{base}.orig.raw", **f))
        jobs.append(job(type="diag", id=cid + ":rec0-repeat", variant="rec0", canon_compare=f"{base}.canon", mask_check=f"{base}.repeat.raw", **f))
        for v in variants:
            if v == "orig":
                continue
            jobs.append(job(type="mask", id=f"{cid}:{v}", variant=v, out=f"{base}.{v}.raw", **f))
            jobs.append(job(type="diag", id=f"{cid}:{v}-mask", variant="rec0", mask_check=f"{base}.{v}.raw", **f))
            if v != "ref32":
                n = v.replace("mm", "rec").replace("co", "recco")
                jobs.append(job(type="diag", id=f"{cid}:{v}-rec", variant=n, canon_compare=f"{base}.canon", **f))
                # exhaustive skip-safety check of this variant's own decision
                jobs.append(job(type="diag", id=f"{cid}:{v}-diag", variant=v.replace("mm", "diag").replace("co", "diagco"),
                                canon_compare=f"{base}.canon", **f))
    caps, res = run_jobs(d, jobs, a.adapter, debug=True)
    by = {r["id"]: r for r in res}
    summary = {"caps": caps, "environment": environment(a.adapter), "cases": len(cases), "variants": variants, "failures": [],
               "mismatches": [], "raw_repeat_changed": {}, "ambiguous_pixels": {}, "reference": {}, "stats": {}, "blocks": {}}
    for cid, f in cases:
        r = by[cid]
        early = int(f.get("flags", 0)) & 1
        summary["stats"][cid] = {k: r[k] for k in ("shadowed", "mean", "unwritten", "invalid", "dispatches")}
        # The pixel containing the light itself is never written by upstream.
        if r["invalid"] or (r["unwritten"] > 1 and not early):
            summary["failures"].append({"id": cid, "unwritten": r["unwritten"], "invalid": r["invalid"]})
        summary["raw_repeat_changed"][cid] = by[cid + ":repeat"]["compare"]["changed"]
        summary["ambiguous_pixels"][cid] = by[cid + ":rec0"]["ambiguous_pixels"]
        if "reference" in r:
            summary["reference"][cid] = r["reference"]
        for key, row in by.items():
            if key.split(":")[0] != cid:
                continue
            if row.get("canon_differ") or row.get("mask_outside"):
                summary["mismatches"].append({"id": key, "canon_differ": row.get("canon_differ"), "mask_outside": row.get("mask_outside")})
            if ":" in key and key.endswith("-diag"):
                v = key.split(":")[1][:-5]
                t = summary["blocks"].setdefault(v, {"queries": 0, "rejects": 0, "wave_rejects": 0, "violations": 0, "evaluated": 0, "pixels": 0})
                g = row["diag"]
                t["queries"] += g["block_queries"]
                t["rejects"] += g["block_rejects"]
                t["violations"] += g["violations"]
                t["wave_rejects"] += g["wave_rejects"]
                t["evaluated"] += g["evaluated"]
                t["pixels"] += g["pixels"]
    for cid, _ in cases:
        base = d / "masks" / cid
        if cid in VISUAL:
            visualize(base, f"{base}.depth.raw", f"{base}.orig.raw")
        for p in [*(d / "masks").glob(f"{cid}.*.raw"), d / "masks" / f"{cid}.canon"]:
            if not (cid in VISUAL and p.name.split(".")[-2] in ("orig", "depth")) and not p.name.endswith((".orig.raw", ".ref.raw")):
                p.unlink()
    # GPU-based validation on a representative subset.
    subset = [job(type="mask", id=f"{c}:{v}", variant=v, **f) for c, f in cases for v in variants
              if c in ("box-diag-720p", "dense-onscreen-720p", "dense-diag-37x23", "dense-diag-flags7")]
    run_jobs(d, subset, a.adapter, gbv=True, tag="gbv")
    summary["gpu_validation"] = "passed"
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps({k: summary[k] for k in ("cases", "failures", "gpu_validation", "blocks")}, indent=1))
    print("mismatches", len(summary["mismatches"]), summary["mismatches"][:12])
    print("max raw repeat changed", max(summary["raw_repeat_changed"].values()))
    print(d)
    violations = sum(t["violations"] for t in summary["blocks"].values())
    if summary["failures"] or summary["mismatches"] or violations:
        raise SystemExit(f"FAIL: {len(summary['failures'])} coverage failures, {len(summary['mismatches'])} mismatches, {violations} violations")


def bench_cases(quick=False):
    b, lights = CASES["bench"], CASES["lights"]
    out = []
    if quick:
        for w, h in ([1920, 1080], [2560, 1440]):
            for scene, light in (("sparse", "diag"), ("dense", "diag"), ("highfreq", "diag"), ("box", "onscreen")):
                for sc in (60, 256):
                    out.append((f"{scene}-{light}-{w}x{h}-sc{sc}", dict(scene=scene, seed=1, light=vec(lights[light]), w=w, h=h, sc=sc)))
        return out
    for w, h in b["resolutions"]:
        for scene in b["scenes"]:
            for sc in CASES["sample_counts"]:
                out.append((f"{scene}-{b['light']}-{w}x{h}-sc{sc}", dict(scene=scene, seed=1, light=vec(lights[b["light"]]), w=w, h=h, sc=sc)))
    w, h = b["extra_resolution"]
    for light in b["extra_lights"]:
        for scene in ("sparse", "dense"):
            for sc in (60, 256):
                out.append((f"{scene}-{light}-{w}x{h}-sc{sc}", dict(scene=scene, seed=1, light=vec(lights[light]), w=w, h=h, sc=sc)))
    w, h = CASES["held_out"]["resolution"]
    held = CASES["held_out"]
    for scene in ("sparse", "dense"):
        for sc in (60, 256):
            out.append((f"heldout-{scene}-sc{sc}", dict(scene=scene, seed=held["seed"], light=vec(lights["left"]), w=w, h=h, sc=sc,
                                                       cam=vec(held["camera"]["cam"]), target=vec(held["camera"]["target"]))))
    return out


def pipeline_cases():
    """Cases for multi-pass pipelines, whose reach is part of the variant name."""
    seen = {}
    for cid, f in bench_cases(False):
        if f["sc"] == 60 or cid.endswith("-sc60"):
            seen[cid] = f
    return list(seen.items())


def pct(values, q):
    s = sorted(values)
    return s[min(len(s) - 1, int(q * len(s)))]


def summarize(records):
    rows = []
    for r in records:
        for variant, series in r["samples"].items():
            row = {"id": r["id"], "variant": variant, "w": r["w"], "h": r["h"], "sc": r["sc"], "dispatches": r["dispatches"]}
            for scope in ("dispatch_us", "complete_us"):
                runs = series[scope]
                allv = [x for run in runs for x in run]
                medians = [statistics.median(run) for run in runs]
                mid = statistics.median(medians)
                key = scope[:-3]
                row[f"{key}_median_us"] = round(mid, 3)
                row[f"{key}_p10_us"] = round(pct(allv, 0.10), 3)
                row[f"{key}_p95_us"] = round(pct(allv, 0.95), 3)
                row[f"{key}_min_us"] = round(min(allv), 3)
                row[f"{key}_max_us"] = round(max(allv), 3)
                row[f"{key}_run_spread"] = round((max(medians) - min(medians)) / mid, 4) if mid else None
            rows.append(row)
    return rows


def compare_variants(rows, base, candidate, unstable_keys, contaminated, control=None):
    """Frozen speed gate. Contended or unstable data can never pass; it can fail only
    when the candidate misses the gate by more than the measured A/A noise."""
    b = {r["id"]: r for r in rows if r["variant"] == base}
    ratios = {r["id"]: r["complete_median_us"] / b[r["id"]]["complete_median_us"] for r in rows if r["variant"] == candidate}
    geomean = lambda values: math.exp(sum(math.log(v) for v in values) / len(values))
    stable = [v for i, v in ratios.items() if (i, base) not in unstable_keys and (i, candidate) not in unstable_keys]
    geo, worst, best = geomean(ratios.values()), max(ratios, key=ratios.get), min(ratios, key=ratios.get)
    limit = 1 + POLICY["speed"]["max_case_regression"]
    target = 1 - POLICY["speed"]["min_geomean_improvement"]
    noisy = len(ratios) - len(stable)
    result = {"base": base, "candidate": candidate, "cases": len(ratios), "geomean_ratio": round(geo, 4),
              "geomean_ratio_stable": round(geomean(stable), 4) if stable else None,
              "best": [best, round(ratios[best], 4)], "worst": [worst, round(ratios[worst], 4)],
              "cases_regressed": sum(v > limit for v in ratios.values()), "unstable_cases": noisy}
    meets = geo <= target and ratios[worst] <= limit
    if not contaminated and not noisy:
        result["verdict"] = "pass" if meets else "fail"
    else:
        noise = control["max_abs_geomean_deviation"] if control else None
        clear_miss = noise is not None and stable and geomean(stable) - noise > target
        result["verdict"] = "fail (beyond A/A noise)" if clear_miss else "inconclusive"
    return result


def control_noise(rows, base, unstable_keys):
    """A/A: the same kernel timed under two names."""
    a = {r["id"]: r["complete_median_us"] for r in rows if r["variant"] == base}
    ratios = {r["id"]: r["complete_median_us"] / a[r["id"]] for r in rows if r["variant"] == base + "#aa"}
    if not ratios:
        return None
    stable = [v for i, v in ratios.items() if (i, base) not in unstable_keys and (i, base + "#aa") not in unstable_keys] or list(ratios.values())
    geo = math.exp(sum(map(math.log, stable)) / len(stable))
    dev = sorted(abs(v - 1) for v in stable)
    return {"geomean_ratio": round(geo, 4), "max_abs_geomean_deviation": round(abs(geo - 1), 4),
            "median_abs_case_deviation": round(dev[len(dev) // 2], 4), "max_abs_case_deviation": round(dev[-1], 4)}


def cmd_bench(a):
    d = out_dir(a.phase, "bench-" + ("pipeline" if a.pipeline else "quick" if a.quick else "full"))
    cfg = CASES["bench"]
    variants = a.variants.split(",")
    variants.insert(1, variants[0] + "#aa")
    cases = pipeline_cases() if a.pipeline else bench_cases(a.quick)
    env = environment(a.adapter)
    name = adapter_name(a.adapter)
    load = gpu_load(name)
    if load is not None and load > POLICY["noise"]["max_idle_gpu_utilization"] and not a.force:
        raise SystemExit(f"GPU is busy ({load}% utilisation before the run); timings would be invalid. Free the GPU or pass --force.")
    jobs = [job(type="bench", id=cid, variants=",".join(variants), batch=10, warmup=cfg["warmup"], iters=cfg["iterations"],
                runs=a.runs or cfg["runs"], order_seed=1000 + i, **f) for i, (cid, f) in enumerate(cases)]
    caps, res = run_jobs(d, jobs, a.adapter or "NVIDIA")
    env["gpu_state_after"] = environment(a.adapter)["gpu_state"]
    rows = summarize(res)
    with open(d / "summary.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    floor = POLICY["noise"]["tiny_timing_floor_us"]
    unstable = [(r["id"], r["variant"], r["complete_run_spread"]) for r in rows
                if r["complete_run_spread"] > POLICY["noise"]["max_relative_spread_between_run_medians"] and r["complete_median_us"] > floor]
    keys = {(i, v) for i, v, _ in unstable}
    load_after = gpu_load(name)
    contaminated = any(x is None or x > POLICY["noise"]["max_idle_gpu_utilization"] for x in (load, load_after))
    control = control_noise(rows, variants[0], keys)
    candidates = variants[2:]
    comparisons = [compare_variants(rows, variants[0], v, keys, contaminated, control) for v in candidates]
    if "auto/256" in candidates:  # accepted predecessor at equal reach
        comparisons += [compare_variants(rows, "auto/256", v, keys, contaminated, control) for v in candidates if v.endswith("/256") and v != "auto/256"]
    if "orig/60" in candidates:  # incremental cost of optional passes
        comparisons += [compare_variants(rows, "orig/60", v, keys, contaminated, control) for v in candidates if v.startswith("orig/60+")]
    if "ref32" in candidates:  # isolate the algorithm from the forced wave size
        comparisons += [compare_variants(rows, "ref32", v, keys, contaminated, control) for v in candidates if v != "ref32"]
    summary = {"caps": caps, "environment": env, "variants": variants, "cases": len(cases), "unstable": unstable,
               "comparisons": comparisons, "rows": rows, "gpu_load_before_after": [load, load_after], "contaminated": contaminated, "aa_control": control,
               "cpu_dispatch_list_us_max": max(r["cpu_dispatch_list_us"] for r in res)}
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps({"cases": len(cases), "unstable": len(unstable), "contaminated": contaminated, "aa_control": control, "comparisons": comparisons}, indent=1))
    print(d)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["correctness", "bench"])
    ap.add_argument("--phase", required=True)
    ap.add_argument("--adapter", default="NVIDIA")
    ap.add_argument("--variants", default="orig,ref32")
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--pipeline", action="store_true", help="one case per scene/resolution; variants carry their own sample counts")
    ap.add_argument("--runs", type=int)
    ap.add_argument("--force", action="store_true", help="time even on a busy GPU (result is marked inconclusive)")
    a = ap.parse_args()
    {"correctness": cmd_correctness, "bench": cmd_bench}[a.command](a)
