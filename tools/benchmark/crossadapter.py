"""Upstream baseline on a second adapter (no Wave32 kernels), compared with a primary-GPU run.

  python tools/benchmark/crossadapter.py <primary correctness run dir> [adapter substring]
Differences between vendors are reported, not gated.
"""
import json, sys
from sssbench import correctness_cases, environment, job, out_dir, run_jobs

ref, adapter = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else "Intel"
d = out_dir("phase0", "crossadapter")
cases = correctness_cases()
jobs = [job(type="mask", id=c, variant="orig", compare=f"{ref}/masks/{c}.orig.raw", **f) for c, f in cases]
caps, res = run_jobs(d, jobs, adapter, debug=True)
flags = {c: int(f.get("flags", 0)) & 1 for c, f in cases}
failures = [r["id"] for r in res if r["invalid"] or (r["unwritten"] > 1 and not flags[r["id"]])]
pixels = sum(r["w"] * r["h"] for r in res)
summary = {"caps": caps, "environment": environment(adapter), "cases": len(res), "failures": failures,
           "pixels": pixels, "pixels_differing_from_primary": sum(r["compare"]["changed"] for r in res),
           "pixels_above_1lsb": sum(r["compare"]["above_1lsb"] for r in res),
           "worst_case": max(((r["compare"]["above_1lsb"] / (r["w"] * r["h"]), r["id"]) for r in res))}
(d / "summary.json").write_text(json.dumps(summary, indent=1))
print(json.dumps({k: v for k, v in summary.items() if k != "environment"}, indent=1))
print(d)
