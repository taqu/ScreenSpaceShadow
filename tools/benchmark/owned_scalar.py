"""Explains the owned-mode scalar outliers: evaluates each recorded receiver the way the owned
kernel defines it (sample positions snapped to the stored texel), in double precision.

  python tools/benchmark/owned_scalar.py outputs/final_release/validation/outliers/runNNN
"""
import json, math, sys
from fractions import Fraction
from pathlib import Path

from phase6_1 import scalar_value
from sssbench import job, out_dir, read_raw, run_jobs, vec


def owned_position(light_fixed, ring, s):
    """SssOwnedPixel in exact arithmetic: texel and minor-axis fraction of step s on ray `ring`."""
    base = (light_fixed[0] >> 10, light_fixed[1] >> 10)
    x_major = abs(ring[0]) > abs(ring[1])
    a, b = (0, 1) if x_major else (1, 0)
    major = ring[a]
    frac = light_fixed[a] - (base[a] * 1024 + 512)
    d = abs(major) * 1024 + (-frac if major > 0 else frac)
    minor_start = ring[b] + base[b]
    delta = light_fixed[b] - (minor_start * 1024 + 512)
    exact = Fraction(1, 2) + Fraction(delta * s, d)
    k = math.floor(exact)
    pixel = [0, 0]
    pixel[a] = base[a] + (abs(major) - s if major > 0 else s - abs(major))
    pixel[b] = minor_start + k
    return pixel, min(max(float(exact - k), 0.0), 0.999)


def owned_value(depth, w, h, light, ring, s, sc, thickness=0.005, threshold=0.02, contrast=4.0):
    light_fixed = (math.floor(light[0] * 1024), math.floor(light[1] * 1024))
    lx, ly = math.floor(light[0]) + 0.5, math.floor(light[1]) + 0.5
    x_major = abs(ring[0]) > abs(ring[1])
    major = ring[0] if x_major else ring[1]
    frac = light[0] - lx if x_major else light[1] - ly
    frac = -frac if major > 0 else frac
    sx, sy = ring[0] + lx, ring[1] + ly
    t = (abs(major) - 64 + frac) / (abs(major) + frac)
    ex, ey = light[0] * (1 - t) + sx * t, light[1] * (1 - t) + sy * t
    reverse, direction = light[3] > 0, -light[3]

    def texel(x, y):
        x, y = math.floor(x), math.floor(y)
        return depth[y * w + x] if 0 <= x < w and 0 <= y < h else 0.0

    def load(entry):
        lane, i = entry % 64, entry // 64
        step = lane ^ (0 if reverse else 63)
        pixel, f = owned_position(light_fixed, ring, step)
        px = (pixel[0] + 0.5 if x_major else pixel[0] + f) + i * (sx - ex) * direction
        py = (pixel[1] + f if x_major else pixel[1] + 0.5) + i * (sy - ey) * direction
        rx, ry = (pixel if i == 0 else (math.floor(px), math.floor(py)))
        bilinear = f - 0.5 if i == 0 else (py if x_major else px) % 1.0 - 0.5
        bias = 1 if bilinear > 0 else -1
        a = texel(rx + 0.5, ry + 0.5)
        b = texel(rx + 0.5 + (0 if x_major else bias), ry + 0.5 + (bias if x_major else 0))
        point = abs(a - b) > a * threshold
        distance = abs(major) - step + frac + 64 * i * direction
        stored = (a if point else a - abs(a - b)) - light[2]
        stored = stored / distance if distance else math.inf
        if i and not distance > 0:
            stored = 1e10
        return a, distance, stored, pixel

    lane = s ^ (0 if reverse else 63)
    receiver, distance, _, pixel = load(lane)
    scale = min(distance + direction, 1 / thickness) * distance / receiver
    start = (receiver - light[2]) / distance * scale + 1
    hard, shadow = 1.0, [1.0] * 4
    for j in range(sc):
        delta = abs(start - load(lane + 1 + j)[2] * scale)
        if j < 4:
            hard = min(hard, delta)
        else:
            if j >= sc - 8:
                delta += (j + 1 - (sc - 8)) / 9 * 0.75
            shadow[j & 3] = min(shadow[j & 3], delta)
    sat = lambda v: min(max(v * contrast + 1 - contrast, 0.0), 1.0)
    return min(sat(hard), sum(sat(v) for v in shadow) / 4), pixel


def main(run):
    source = json.loads((Path(run) / "summary.json").read_text())
    d = out_dir("final_release", "validation/outliers_explained")
    results, failures = [], []
    for o in source["outliers"]:
        w, h = o["size"]
        base = d / f"{o['case']}-{o['samples']}"
        _, rows = run_jobs(d, [job(type="mask", id="x", variant="sown", sc=o["samples"], scene=o["scene"], seed=1,
                                   light=vec(o["light"]), w=w, h=h, depth_out=f"{base}.depth.raw", out=f"{base}.raw")],
                           "RTX 4070 Ti SUPER", tag="work")
        depth, mask = read_raw(f"{base}.depth.raw")[2], read_raw(f"{base}.raw")[2]
        light = rows[0]["light_coordinate"]
        observed = mask[o["pixel"][1] * w + o["pixel"][0]]
        owner = next(r for r in o["rays"] if r["owner"])
        value, stored_at = owned_value(depth, w, h, light, owner["ring"], owner["step"], o["samples"])
        upstream = scalar_value(depth, w, h, light, owner["ring"], owner["step"], o["samples"])
        row = {"case": o["case"], "samples": o["samples"], "pixel": o["pixel"], "owner_ring": owner["ring"], "step": owner["step"],
               "observed": observed, "owned_definition": value, "upstream_positions": upstream,
               "error_to_owned_definition_lsb": abs(observed - value) * 255, "receiver_texel": stored_at,
               "receiver_is_stored_pixel": stored_at == o["pixel"]}
        results.append(row)
        if not (row["receiver_is_stored_pixel"] and row["error_to_owned_definition_lsb"] <= 2):
            failures.append(row)
    for f in d.glob("*.raw"):
        f.unlink()
    summary = {"source_run": str(run), "outliers": results, "failures": failures}
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps(summary, indent=1))
    print(d)
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main(sys.argv[1])
