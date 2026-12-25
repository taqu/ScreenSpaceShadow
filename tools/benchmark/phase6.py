"""Phase 6 experiments. Gates and datasets are frozen in configs/phase6.

  python tools/benchmark/phase6.py correctness
  python tools/benchmark/phase6.py quality --set tuning --variants 'orig/256,det/64+hiz/256+skip0'
  python tools/benchmark/phase6.py bench   --set tuning --variants 'orig/256,det/256' [--cases N]
"""
import argparse, csv, json, math, random, struct, zlib
from array import array
from pathlib import Path

from sssbench import (POLICY, adapter_name, environment, gpu_load, job, out_dir, read_raw, run_jobs, summarize, vec, visualize, ROOT)

P6 = json.loads((ROOT / "configs" / "phase6" / "policy.json").read_text())


def cases(name):
    if name == "matrix":  # timing only: fixed scenes at the four standard resolutions
        return [(f"{s}-{w}x{h}", s, dict(scene=s, seed=1, light=vec([0.6, 0.6, 0.5]), w=w, h=h))
                for w, h in ((1280, 720), (1920, 1080), (2560, 1440), (3840, 2160)) for s in ("sparse", "dense", "fence", "box")]
    # "61_<set>" selects the fresh Phase 6.1 corpora.
    folder, stem = ("phase6_1", name[3:]) if name.startswith("61_") else ("phase6", name)
    manifest = json.loads((ROOT / "configs" / folder / f"{stem}_manifest.json").read_text())
    return [(c["id"], c["family"], dict(scene=c["scene"], seed=c["seed"], cam=vec(c["cam"]), target=vec(c["target"]),
                                         light=vec(c["light"]), w=c["w"], h=c["h"])) for c in manifest["cases"]]


def fields(spec):
    """Job fields for a variant; '@key=value' suffixes set shader parameters."""
    name, *params = spec.split("@")
    return dict(variant=name, **dict(p.split("=") for p in params))


# ---------------------------------------------------------------- correctness

def lowest_writer_mask(canon_path, pixels):
    """Expected deterministic mask: the lowest writer slot of each pixel, quantised to 8 bit."""
    records = array("I")
    records.frombytes(canon_path.read_bytes())
    expected = [None] * pixels
    for i in range(0, len(records), 2):
        p = records[i]
        if p and expected[p - 1] is None:
            value = struct.unpack("<f", struct.pack("<I", records[i + 1]))[0]
            # float32 at every step, as the shader evaluates saturate(x) * 255 + 0.5
            f32 = lambda x: struct.unpack("<f", struct.pack("<f", x))[0]
            expected[p - 1] = int(f32(f32(min(max(value, 0.0), 1.0) * 255.0) + 0.5))
    return expected


def correctness():
    d = out_dir("phase6", "coverage")
    lights = {"diag": [0.6, 0.6, 0.5], "side": [1.0, 0.35, 0.02], "behind": [0.2, 0.7, -0.6], "onscreen": [0.1, 0.12, 1.0],
              "w0": [0.8, 0.56, 0.216], "wsmall": [0.8, 0.56, 0.2155]}
    set_ = []
    for scene in ("thin", "dense", "fence"):
        for name, light in lights.items():
            set_.append((f"{scene}-{name}", dict(scene=scene, seed=1, light=vec(light), w=960, h=540)))
    for w, h in ((1279, 719), (641, 361), (65, 63), (37, 23)):
        set_.append((f"dense-onscreen-{w}x{h}", dict(scene="dense", seed=1, light=vec(lights["onscreen"]), w=w, h=h)))
    summary = {"cases": len(set_), "coverage": {}, "failures": []}

    # B: writer coverage of the upstream store set, determinism, lowest-writer rule.
    for sc in (60, 64, 256):
        jobs = []
        for cid, f in set_:
            base = d / f"{cid}-{sc}"
            jobs += [job(type="mask", id=f"{cid}|orig", variant="orig", sc=sc, out=f"{base}.orig.raw", **f),
                     job(type="diag", id=f"{cid}|rec", variant="rec0", sc=sc, canon_out=f"{base}.canon", mask_check=f"{base}.orig.raw", **f),
                     job(type="mask", id=f"{cid}|det", variant="det", sc=sc, out=f"{base}.det.raw", **f),
                     job(type="mask", id=f"{cid}|det2", variant="det", sc=sc, compare=f"{base}.det.raw", **f),
                     job(type="mask", id=f"{cid}|detmm16", variant="detmm16", sc=sc, compare=f"{base}.det.raw", **f),
                     job(type="mask", id=f"{cid}|det-edges", variant="det+edges", sc=sc, out=f"{base}.edges.raw", **f),
                     job(type="mask", id=f"{cid}|detmm16-edges", variant="detmm16+edges", sc=sc, compare=f"{base}.edges.raw", **f)]
        _, rows = run_jobs(d, jobs, debug=True, tag=f"near{sc}")
        by = {r["id"]: r for r in rows}
        for cid, f in set_:
            base = d / f"{cid}-{sc}"
            key = f"{cid}-{sc}"
            rec = by[f"{cid}|rec"]
            _, _, det = read_raw(f"{base}.det.raw")
            _, _, orig = read_raw(f"{base}.orig.raw")
            expected = lowest_writer_mask(d / f"{cid}-{sc}.canon", len(det))
            # -1 marks pixels orig never wrote; det resolves those to the lit clear value.
            wrong = sum(1 for v, e, o in zip(det, expected, orig)
                        if (abs(v - 1.0) > 1e-6 if e is None else abs(v * 255.0 - e) > 0.01) or (e is None) != (o == -1.0))
            entry = {k: rec[k] for k in ("writers_zero", "writers_one", "writers_many", "ambiguous_pixels", "ambiguous_binary")}
            entry.update(det_repeat_changed=by[f"{cid}|det2"]["compare"]["changed"],
                         detmm16_changed=by[f"{cid}|detmm16"]["compare"]["changed"],
                         detmm16_edges_changed=by[f"{cid}|detmm16-edges"]["compare"]["changed"],
                         det_not_lowest_writer=wrong)
            summary["coverage"][key] = entry
            if entry["det_repeat_changed"] or entry["detmm16_changed"] or entry["detmm16_edges_changed"] or wrong:
                summary["failures"].append({"id": key, **entry})
            for suffix in ("orig.raw", "det.raw", "edges.raw", "canon"):
                (d / f"{cid}-{sc}.{suffix}").unlink()

    # D2/D4: exact far-pass work removal and traversal, plus the independent march oracle.
    jobs, raws = [], []
    for cid, f in set_:
        for near, reach in ((32, 256), (64, 128)):
            base = d / f"{cid}-{near}-{reach}"
            raws.append(base)
            jobs += [job(type="mask", id=f"{cid}|{reach}|lin", variant=f"det/{near}+lin/{reach}", out=f"{base}.lin.raw", **f),
                     job(type="mask", id=f"{cid}|{reach}|hiz", variant=f"det/{near}+hiz/{reach}", compare=f"{base}.lin.raw", **f),
                     job(type="mask", id=f"{cid}|{reach}|skip-lin", variant=f"det/{near}+lin/{reach}+skip0", compare=f"{base}.lin.raw", **f),
                     job(type="mask", id=f"{cid}|{reach}|skip-hiz", variant=f"det/{near}+hiz/{reach}+skip0", compare=f"{base}.lin.raw", **f),
                     job(type="mask", id=f"{cid}|{reach}|half-lin", variant=f"det/{near}+lin/{reach}+half", out=f"{base}.half.raw", **f),
                     job(type="mask", id=f"{cid}|{reach}|half-hiz", variant=f"det/{near}+hiz/{reach}+half", compare=f"{base}.half.raw", **f),
                     job(type="mask", id=f"{cid}|{reach}|oracle", variant=f"none+lin/{reach}", march_oracle=1, **f)]
    _, rows = run_jobs(d, jobs, debug=True, tag="far")
    changed = {}
    oracle = []
    for r in rows:
        kind = r["id"].split("|")[2]
        if "compare" in r:
            changed[kind] = changed.get(kind, 0) + r["compare"]["changed"]
        if kind == "oracle":
            oracle.append((r["id"], r["march_oracle_differ"], r["w"] * r["h"], r["march_oracle32_differ"]))
    for base in raws:
        for suffix in ("lin.raw", "half.raw"):
            base.with_name(base.name + "." + suffix).unlink()
    summary["far_changed_pixels"] = changed
    summary["march_oracle"] = {"differing_pixels": sum(o[1] for o in oracle), "pixels": sum(o[2] for o in oracle), "differing_pixels_float32": sum(o[3] for o in oracle),
                               "worst": sorted(oracle, key=lambda o: -o[1])[:6]}
    summary["environment"] = environment("NVIDIA")
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    many = sum(e["writers_many"] for e in summary["coverage"].values())
    amb = sum(e["ambiguous_binary"] for e in summary["coverage"].values())
    print(json.dumps({"near_failures": summary["failures"][:8], "failure_count": len(summary["failures"]),
                      "multi_writer_pixels": many, "binary_ambiguous_pixels": amb, "far_changed": changed,
                      "march_oracle": summary["march_oracle"]}, indent=1))
    print(d)
    if summary["failures"] or any(changed.values()):
        raise SystemExit("FAIL")


# ---------------------------------------------------------------- quality

METRIC_REGIONS = ("contact", "far", "thin", "within_reach", "depth_edge", "flat")


def rates(c):
    div = lambda a, b: a / b if b else None
    tp, fp, fn = c["tp"], c["fp"], c["fn"]
    out = {"recall": div(tp, tp + fn), "precision": div(tp, tp + fp)}
    if "tn" in c:
        out["fpr"] = div(fp, fp + c["tn"])
    return out


def aggregate(rows):
    """Macro averages over cases with a defined denominator, plus micro counts."""
    mean = lambda v: sum(v) / len(v) if v else None
    out = {}
    for region in ("all",) + METRIC_REGIONS:
        counts = [r["reference"] if region == "all" else r["reference"][region] for r in rows]
        if region == "all":
            counts = [dict(c, tn=c["valid"] - c["tp"] - c["fp"] - c["fn"]) for c in counts]
        micro = {k: sum(c[k] for c in counts) for k in ("tp", "fp", "fn", "tn")}
        per = [rates(c) for c in counts]
        out[region] = {"micro": {**micro, **rates(micro)},
                       "macro": {k: mean([p[k] for p in per if p[k] is not None]) for k in ("recall", "precision", "fpr")}}
    out["mae"] = mean([r["reference"]["mae"] for r in rows])
    return out


def recall_of(c):
    return c["tp"] / (c["tp"] + c["fn"]) if c["tp"] + c["fn"] else None


def fpr_of(c):
    n = c["valid"] - c["tp"] - c["fn"]
    return c["fp"] / n if n else None


def bootstrap(rows, base, families, metric, seed=6, samples=2000):
    """95 % CI of the macro-average paired difference, resampling scene families."""
    diffs = {}
    for cid, fam in families.items():
        a, b = metric(rows[cid]["reference"]), metric(base[cid]["reference"])
        if a is not None and b is not None:
            diffs.setdefault(fam, []).append(a - b)
    if not diffs:
        return None
    keys, rng, means = sorted(diffs), random.Random(seed), []
    for _ in range(samples):
        pick = [v for _ in keys for v in diffs[keys[rng.randrange(len(keys))]]]
        means.append(sum(pick) / len(pick))
    means.sort()
    flat = [v for k in keys for v in diffs[k]]
    return {"mean": sum(flat) / len(flat), "lo": means[int(0.025 * samples)], "hi": means[int(0.975 * samples)]}


def quality(set_name, variants, base):
    d = out_dir("phase6", "quality")
    set_ = cases(set_name)
    jobs = [job(type="mask", id=f"{cid}|{v}", reference="-", **f, **fields(v)) for cid, _, f in set_ for v in variants]
    _, rows = run_jobs(d, jobs, tag=set_name)
    by = {v: {} for v in variants}
    for r in rows:
        cid, v = r["id"].split("|", 1)
        by[v][cid] = r
    families = {cid: fam for cid, fam, _ in set_}
    base = base or variants[0]
    summary = {"set": set_name, "variants": variants, "base": base, "table": {}, "paired": {}, "family": {}}
    for v in variants:
        summary["table"][v] = aggregate(list(by[v].values()))
        summary["family"][v] = {fam: {region: recall_of(total(by[v], families, fam, region)) for region in ("contact", "thin")}
                                for fam in sorted(set(families.values()))}
        if v != base:
            summary["paired"][v] = {"recall": bootstrap(by[v], by[base], families, recall_of),
                                    "fpr": bootstrap(by[v], by[base], families, fpr_of)}
    summary["environment"] = environment("NVIDIA")
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    fmt = lambda x: "   n/a" if x is None else f"{x:6.3f}"
    print(f"{'variant':34} recall  prec    fpr     contact thin    far     mae")
    for v in variants:
        t = summary["table"][v]
        print(f"{v:34}", *(fmt(x) for x in (t["all"]["macro"]["recall"], t["all"]["macro"]["precision"], t["all"]["macro"]["fpr"],
                                             t["contact"]["macro"]["recall"], t["thin"]["macro"]["recall"], t["far"]["macro"]["recall"], t["mae"])))
    for v, p in summary["paired"].items():
        print(v, {k: {a: round(b, 4) for a, b in q.items()} if q else None for k, q in p.items()})
    print(d)


def total(rows, families, family, region):
    counts = [rows[cid]["reference"][region] for cid, f in families.items() if f == family]
    return {k: sum(c[k] for c in counts) for k in ("tp", "fn")}


# ---------------------------------------------------------------- images

def write_rgb(path, w, h, rgb):
    chunk = lambda tag, body: struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))
    raw = b"".join(b"\x00" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def images(set_name, variants, ids):
    """Mask, composite and error map per variant, identical display mapping.
    Error map: red false shadow, blue missed shadow, black correct shadow,
    white correct lit, yellow hidden-only occluder, grey excluded."""
    d = out_dir("phase6", "final")
    chosen = [c for c in cases(set_name) if c[0] in ids]
    for cid, _, f in chosen:
        for n, v in enumerate(variants):
            stem = d / f"{cid}.v{n}"
            run_jobs(d, [job(type="mask", id=cid, out=f"{stem}.raw", depth_out=f"{stem}.depth", reference=f"{stem}.ref", **f, **fields(v))], tag="img")
            w, h, mask = read_raw(f"{stem}.raw")
            depth, ref = read_raw(f"{stem}.depth")[2], read_raw(f"{stem}.ref")[2]
            visualize(stem, f"{stem}.depth", f"{stem}.raw")
            rgb = bytearray()
            for m, z, r in zip(mask, depth, ref):
                if z <= 0 or r == 0.25:
                    rgb += bytes((128, 128, 128))
                elif r == 0.5:
                    rgb += bytes((230, 200, 0))
                elif (m < 0.5) == (r < 0.5):
                    rgb += bytes((0, 0, 0) if m < 0.5 else (255, 255, 255))
                else:
                    rgb += bytes((220, 0, 0) if m < 0.5 else (0, 60, 220))
            write_rgb(Path(f"{stem}_error.png"), w, h, rgb)
            for suffix in ("raw", "depth", "ref"):
                Path(f"{stem}.{suffix}").unlink()
    (d / "variants.json").write_text(json.dumps({f"v{n}": v for n, v in enumerate(variants)}, indent=1))
    print(d)


# ---------------------------------------------------------------- motion

def sequence(variants):
    """Spatial stability without temporal filtering: scripted camera and light motion."""
    d = out_dir("phase6", "quality")
    scenes = ("fence", "foliage", "interior")
    motions = ("static", "subpixel", "pan", "light")
    jobs = [job(type="seq", id=f"{s}|{m}|{v}", scene=s, seed=9101, w=1280, h=720, light=vec([0.6, 0.6, 0.5]), motion=m, frames=24,
                **fields(v)) for s in scenes for m in motions for v in variants]
    _, rows = run_jobs(d, jobs, tag="motion", debug=True)
    out = {}
    for v in variants:
        for m in motions:
            mine = [r for r in rows if r["id"].split("|")[1:] == [m, v]]
            n = sum(r["stable_pixels"] for r in mine)
            out.setdefault(v, {})[m] = {"residual_stable": sum(r["residual_stable"] * r["stable_pixels"] for r in mine) / max(1, n),
                                        "error_mae": sum(r["error_mae"] for r in mine) / len(mine)}
    (d / "summary.json").write_text(json.dumps({"table": out, "environment": environment("NVIDIA")}, indent=1))
    print(json.dumps(out, indent=1))
    print(d)


# ---------------------------------------------------------------- timing

def bench(set_name, variants, limit, runs, force, iters, maxlevel=None):
    d = out_dir("phase6", "benchmarks")
    set_ = cases(set_name)
    if set_name == "matrix":
        limit = None
    if limit:
        set_ = set_[::max(1, len(set_) // limit)][:limit]
    timed = [variants[0], variants[0] + "#aa", *variants[1:]]
    env = environment("NVIDIA")
    name = adapter_name("NVIDIA")
    load = gpu_load(name)
    if load is not None and load > POLICY["noise"]["max_idle_gpu_utilization"] and not force:
        raise SystemExit(f"GPU is busy ({load}%); pass --force to run anyway (result marked contaminated)")
    if any("@" in v for v in variants):
        raise SystemExit("bench variants cannot carry per-variant parameters")
    jobs = [job(type="bench", id=cid, variants=",".join(timed), batch=10, warmup=100, iters=iters, runs=runs, order_seed=2000 + i, maxlevel=maxlevel, **f)
            for i, (cid, _, f) in enumerate(set_)]
    caps, res = run_jobs(d, jobs, "NVIDIA", tag=set_name)
    rows = summarize(res)
    load_after = gpu_load(name)
    with open(d / "summary.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    value = {(r["id"], r["variant"]): r["complete_median_us"] for r in rows}
    spread = {(r["id"], r["variant"]): r["complete_run_spread"] for r in rows}
    ids = [c[0] for c in set_]
    geo = lambda v: math.exp(sum(map(math.log, v)) / len(v))
    table = {}
    for v in timed[1:]:
        ratios = [value[i, v] / value[i, variants[0]] for i in ids]
        table[v] = {"geomean_vs_base": round(geo(ratios), 4), "best": round(min(ratios), 4), "worst": round(max(ratios), 4),
                    "noisy_cases": sum(max(spread[i, v], spread[i, variants[0]]) > 0.05 for i in ids)}
    medians = {v: round(geo([value[i, v] for i in ids]), 2) for v in timed}
    # A busy or unreadable adapter makes the ratios characterisation only.
    contaminated = any(x is None or x > POLICY["noise"]["max_idle_gpu_utilization"] for x in (load, load_after))
    for t in table.values():
        t["validated"] = not contaminated and not t["noisy_cases"]
    summary = {"set": set_name, "base": variants[0], "cases": ids, "geomean_us": medians, "ratios": table,
               "gpu_load_before_after": [load, load_after], "contaminated": contaminated, "maxlevel": maxlevel, "caps": caps, "environment": env}
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps({"geomean_us": medians, "ratios": table, "gpu_load": [load, load_after], "contaminated": contaminated}, indent=1))
    print(d)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["correctness", "quality", "bench", "images", "sequence"])
    ap.add_argument("--set", default="tuning", choices=["tuning", "heldout", "final_regression", "matrix", "61_tuning", "61_heldout", "61_final_regression", "61_uhd"])
    ap.add_argument("--variants", default="orig/256,det/256")
    ap.add_argument("--base")
    ap.add_argument("--ids", default="", help="images: comma separated case ids")
    ap.add_argument("--cases", type=int)
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--iters", type=int, default=200)
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--maxlevel", type=int, help="coarsest HiZ level (exact: changes cost only)")
    a = ap.parse_args()
    if a.command == "correctness":
        correctness()
    elif a.command == "sequence":
        sequence(a.variants.split(","))
    elif a.command == "images":
        images(a.set, a.variants.split(","), a.ids.split(","))
    elif a.command == "quality":
        quality(a.set, a.variants.split(","), a.base)
    else:
        bench(a.set, a.variants.split(","), a.cases, a.runs, a.force, a.iters, a.maxlevel)
