"""Phase 3-5 correctness and quality experiments. Selection rules are the frozen
ones in configs/research_policy.json; tuning uses the tuning corpus only.

  python tools/benchmark/phases.py hiz | adaptive | temporal
"""
import json, sys

from sssbench import CASES, POLICY, environment, job, out_dir, run_jobs, vec

L = CASES["lights"]
HELD = CASES["held_out"]
QUALITY = POLICY["quality_stage"]


def corpus(held):
    """Cases with an analytic reference (no depth noise)."""
    if held:
        cam, target = vec(HELD["camera"]["cam"]), vec(HELD["camera"]["target"])
        return {f"heldout-{s}-{l}": dict(scene=s, seed=HELD["seed"], light=vec(L[l]), w=HELD["resolution"][0], h=HELD["resolution"][1],
                                         cam=cam, target=target) for s in HELD["scenes"] for l in HELD["lights"]}
    scenes = [s for s in CASES["scenes"] if s != "highfreq"]
    return {f"{s}-{l}": dict(scene=s, seed=CASES["tuning_seed"], light=vec(L[l]), w=1280, h=720)
            for s in scenes for l in ("diag", "side", "behind", "onscreen")}


def totals(rows):
    """Pooled binary confusion over front-facing receivers with representable occluders."""
    t = {k: sum(r["reference"][k] for r in rows) for k in ("tp", "fp", "fn", "valid", "hidden_occluder")}
    t["precision"] = t["tp"] / max(1, t["tp"] + t["fp"])
    t["recall"] = t["tp"] / max(1, t["tp"] + t["fn"])
    t["error_rate"] = (t["fp"] + t["fn"]) / max(1, t["valid"])
    return t


def reference_table(d, variants, cases, tag, extra=None):
    """variants: {name: job fields}. Returns {name: totals} and the raw rows."""
    jobs = []
    for name, fields in variants.items():
        for cid, f in cases.items():
            jobs.append(job(type="mask", id=f"{cid}|{name}", reference=d / f"{tag}.ref.tmp", **{**f, **fields}))
    _, rows = run_jobs(d, jobs, tag=tag)
    (d / f"{tag}.ref.tmp").unlink(missing_ok=True)
    by = {name: [r for r in rows if r["id"].split("|")[1] == name] for name in variants}
    return {name: totals(v) for name, v in by.items()}, by


def save(d, summary):
    summary["environment"] = environment("NVIDIA")
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    summary.pop("environment")
    print(json.dumps(summary, indent=1))
    print(d)


# ------------------------------------------------------------------ Phase 3

def hiz():
    d = out_dir("phase3", "correctness")
    summary = {}
    # 1. pyramid against exhaustive reduction
    jobs = [job(type="pyramid", id=f"{s}-{w}x{h}-{seed}", scene=s, seed=seed, w=w, h=h)
            for s in ("dense", "highfreq", "sky", "slope") for seed in (1, 2)
            for w, h in [(1920, 1080), (1279, 719), (641, 361), (65, 63), (37, 23), (3, 2), (1, 5), (5, 1), (1, 16384), (16384, 1)]]
    _, rows = run_jobs(d, jobs, debug=True, tag="pyramid")
    summary["pyramid"] = {"cases": len(rows), "wrong_cells": sum(r["wrong_cells"] for r in rows)}

    # 2. hierarchical march must equal the brute-force march on the same samples
    cases = {**corpus(False), **corpus(True)}
    for w, h in CASES["odd_sizes"]:
        cases[f"dense-{w}x{h}"] = dict(scene="dense", seed=1, light=vec(L["onscreen"]), w=w, h=h)
    for k in range(8):
        a = 6.283185307 * k / 8 + 0.01
        import math
        cases[f"azimuth{k}"] = dict(scene="thin", seed=1, light=vec([math.cos(a), 0.4, math.sin(a)]), w=960, h=540)
    jobs, checks = [], []
    settings = [(64, 6, 0.01, 0.002), (256, 6, 0.01, 0.002), (256, 2, 0.05, 0.0), (1024, 31, 0.01, 0.002)]
    for cid, f in cases.items():
        for reach, level, th, bias in settings:
            key = f"{cid}|{reach}-{level}-{th}"
            raw = d / f"{cid}-{reach}-{level}.raw"
            common = dict(maxlevel=level, far_thickness=th, far_bias=bias, **f)
            jobs.append(job(type="mask", id=key + "|lin", variant=f"none+lin/{reach}", out=raw, **common))
            jobs.append(job(type="mask", id=key + "|hiz", variant=f"none+hiz/{reach}", compare=raw, **common))
            checks.append((key, raw))
    _, rows = run_jobs(d, jobs, debug=True, tag="equivalence")
    bad = [{"id": r["id"], **r["compare"]} for r in rows if "compare" in r and r["compare"]["changed"]]
    summary["equivalence"] = {"pairs": len(checks), "mismatching": len(bad), "examples": bad[:10],
                              "shadowed_pixels": sum(r["shadowed"] for r in rows if r["id"].endswith("|hiz"))}
    for _, raw in checks:
        raw.unlink(missing_ok=True)

    # 3. traversal work counters
    jobs = [job(type="diag", id=f"{cid}|{k}-{reach}", variant=f"none+{k}/{reach}", **f)
            for cid, f in corpus(False).items() for reach in (64, 256) for k in ("lind", "hizd")]
    _, rows = run_jobs(d, jobs, tag="counters")
    counters = {}
    for r in rows:
        c = counters.setdefault(r["id"].split("|")[1], {k: 0 for k in r["far"]})
        for k, v in r["far"].items():
            c[k] += v
    summary["counters"] = counters

    # 4. quality and coverage against geometric visibility (split/reach screening: 9 configurations)
    variants = {f"orig/{n}": dict(variant=f"orig/{n}") for n in (16, 32, 60, 64, 128, 256)}
    for near in (16, 32, 64):
        for reach in (64, 128, 256):
            if reach > near:
                variants[f"orig/{near}+hiz/{reach}"] = dict(variant=f"orig/{near}+hiz/{reach}")
    summary["quality_tuning"], _ = reference_table(d, variants, corpus(False), "quality")
    summary["quality_heldout"], _ = reference_table(d, variants, corpus(True), "quality_heldout")
    save(d, summary)
    if summary["pyramid"]["wrong_cells"] or summary["equivalence"]["mismatching"]:
        raise SystemExit("FAIL: pyramid or traversal equivalence")


# ------------------------------------------------------------------ Phase 4

PRESETS = {
    "constant": dict(variant="ref32"),
    "bias-c0.0005": dict(variant="adapt", bias_const=0.0005),
    "bias-c0.001": dict(variant="adapt", bias_const=0.001),
    "bias-c0.002": dict(variant="adapt", bias_const=0.002),
    "slope-s0.25": dict(variant="adapt", bias_slope=0.25),
    "slope-s0.5": dict(variant="adapt", bias_slope=0.5),
    "slope-s1": dict(variant="adapt", bias_slope=1.0),
    "slope-c0.0005-s0.5": dict(variant="adapt", bias_const=0.0005, bias_slope=0.5),
    "thick-0.0025": dict(variant="ref32", thickness=0.0025),
    "thick-0.01": dict(variant="ref32", thickness=0.01),
    "ignore-edges": dict(variant="ref32", flags=2),
    "bilinear-offset": dict(variant="ref32", flags=4),
}


def gate(base, cand):
    """>= 10% lower primary artifact (false positives) and no material loss of true shadow."""
    fp_gain = 1 - cand["fp"] / max(1, base["fp"])
    recall_loss = 1 - cand["recall"] / max(1e-9, base["recall"])
    return {"fp_reduction": round(fp_gain, 4), "relative_recall_loss": round(recall_loss, 4),
            "passes": fp_gain >= QUALITY["min_relative_error_reduction"] and recall_loss <= QUALITY["max_protected_metric_regression_relative"]}


def adaptive():
    d = out_dir("phase4", "quality")
    tuning = {k: {**v, "sc": 60} for k, v in corpus(False).items()}
    table, rows = reference_table(d, PRESETS, tuning, "tuning")
    # Protected contact/thin cases are gated separately so a pooled gain cannot hide them.
    def full_gate(table, rows, name):
        protected = lambda n: totals([r for r in rows[n] if r["id"].split("|")[0].removeprefix("heldout-").split("-")[0] in ("box", "thin", "wall")])
        g = gate(table["constant"], table[name])
        loss = 1 - protected(name)["recall"] / protected("constant")["recall"]
        g["protected_recall_loss"] = round(loss, 5)
        g["passes"] = g["passes"] and loss <= QUALITY["max_protected_metric_regression_relative"]
        return g

    gates = {n: full_gate(table, rows, n) for n in table if n != "constant"}
    passing = sorted((n for n in gates if gates[n]["passes"]), key=lambda n: table[n]["error_rate"])
    finalists = passing[:2]
    summary = {"tuning": table, "tuning_gates": gates, "finalists": finalists}
    held = {k: {**v, "sc": 60} for k, v in corpus(True).items()}
    summary["heldout"], held_rows = reference_table(d, {n: PRESETS[n] for n in ["constant", *finalists]}, held, "heldout")
    summary["heldout_gates"] = {n: full_gate(summary["heldout"], held_rows, n) for n in finalists}
    # bias 0 must be the unmodified shader, writer for writer
    f = tuning["dense-diag"]
    _, res = run_jobs(d, [job(type="diag", id="ref", variant="rec0", canon_out=d / "zero.canon", **f),
                          job(type="mask", id="zero", variant="adapt", out=d / "zero.raw", **f),
                          job(type="diag", id="check", variant="rec0", mask_check=d / "zero.raw", **f)], tag="zero", debug=True)
    summary["zero_bias_mask_outside"] = res[-1]["mask_outside"]
    (d / "zero.canon").unlink()
    (d / "zero.raw").unlink()
    save(d, summary)
    if summary["zero_bias_mask_outside"]:
        raise SystemExit("FAIL: zero bias differs from the unmodified kernel")


# ------------------------------------------------------------------ Phase 5

CONFIGS = {"none": ("", None)}
for kind in ("reproj", "clamp"):
    for alpha in (0.1, 0.2, 0.4):
        CONFIGS[f"{kind}-a{alpha}"] = ("+" + kind, alpha)
MOTIONS = ["static", "subpixel", "pan", "object", "light", "cut"]


def run_sequences(d, scenes, names, tag):
    jobs = []
    for sname, f in scenes.items():
        for motion in MOTIONS:
            for name in names:
                suffix, alpha = CONFIGS[name]
                jobs.append(job(type="seq", id=f"{sname}|{motion}|{name}", variant="orig" + suffix, alpha=alpha, motion=motion, frames=24, **f))
    _, rows = run_jobs(d, jobs, tag=tag, debug=True)
    out = {}
    for name in names:
        mine = [r for r in rows if r["id"].endswith("|" + name)]
        weighted = lambda key, count: sum(r[key] * r[count] for r in mine) / max(1, sum(r[count] for r in mine))
        out[name] = {
            "residual_stable": weighted("residual_stable", "stable_pixels"),
            "error_changed": weighted("error_changed", "changed_pixels"),
            "error_mae": sum(r["error_mae"] for r in mine) / len(mine),
            "max_lag_frames": max(r["max_lag_frames"] for r in mine),
            "runs_longer_than_2": sum(r["runs_longer_than_2"] for r in mine),
            "reset_max_diff": max(r["reset_max_diff"] for r in mine),
            "by_motion": {m: {k: sum(r[k] for r in mine if r["id"].split("|")[1] == m) / len(scenes)
                              for k in ("residual_stable", "error_mae", "error_changed", "runs_longer_than_2")} for m in MOTIONS},
        }
    return out


def temporal_gate(base, cand):
    t = POLICY["temporal"]
    gain = 1 - cand["residual_stable"] / max(1e-12, base["residual_stable"])
    error = cand["error_mae"] / max(1e-12, base["error_mae"]) - 1
    return {"residual_reduction": round(gain, 4), "relative_error_change": round(error, 4), "max_lag_frames": cand["max_lag_frames"],
            "passes": gain >= t["min_relative_residual_reduction"] and error <= QUALITY["max_protected_metric_regression_relative"]
            and cand["max_lag_frames"] <= t["max_lag_frames"] and cand["reset_max_diff"] == 0}


def temporal():
    d = out_dir("phase5", "sequences")
    tuning = {s: dict(scene=s, seed=1, w=1280, h=720, light=vec(L["diag"])) for s in ("box", "thin", "dense")}
    table = run_sequences(d, tuning, list(CONFIGS), "tuning")
    gates = {n: temporal_gate(table["none"], t) for n, t in table.items() if n != "none"}
    finalists = sorted((n for n in gates if gates[n]["passes"]), key=lambda n: table[n]["residual_stable"])[:2]
    summary = {"tuning": table, "tuning_gates": gates, "finalists": finalists}
    held = {s: dict(scene=s, seed=HELD["seed"], w=1600, h=900, light=vec(L["left"]), cam=vec(HELD["camera"]["cam"]),
                    target=vec(HELD["camera"]["target"])) for s in ("sparse", "sky")}
    names = ["none", *(finalists or sorted(gates, key=lambda n: table[n]["residual_stable"])[:2])]
    summary["heldout"] = run_sequences(d, held, names, "heldout")
    summary["heldout_gates"] = {n: temporal_gate(summary["heldout"]["none"], summary["heldout"][n]) for n in names[1:]}
    save(d, summary)
    if any(v["reset_max_diff"] for t in (table, summary["heldout"]) for v in t.values()):
        raise SystemExit("FAIL: history reset did not produce the current-frame output")


if __name__ == "__main__":
    {"hiz": hiz, "adaptive": adaptive, "temporal": temporal}[sys.argv[1]]()
