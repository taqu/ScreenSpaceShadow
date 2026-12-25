"""Phase 6.1 tests. Gates and datasets are frozen in configs/phase6_1.

  python tools/benchmark/phase6_1.py correctness

Exit status is nonzero on any unwritten valid receiver, conflicting store, unstable or
wrong output of the owned modes, or if the negative control goes undetected.
"""
import json, math, sys
from array import array

from sssbench import environment, job, out_dir, read_raw, run_jobs, vec

LIGHTS = {"diag": [0.6, 0.6, 0.5], "side": [1.0, 0.35, 0.02], "behind": [0.2, 0.7, -0.6], "onscreen": [0.1, 0.12, 1.0],
          "behindon": [-0.1, -0.12, -1.0], "down": [0.01, 1.0, 0.05], "left": [-1.0, 0.2, 0.1], "up": [0.0, -0.3, 1.0],
          "w0": [0.8, 0.56, 0.216], "wsmall": [0.8, 0.56, 0.2155]}


def case_list():
    out = []
    for scene in ("thin", "dense", "fence"):
        for name, light in LIGHTS.items():
            out.append((f"{scene}-{name}", dict(scene=scene, seed=1, light=vec(light), w=960, h=540)))
    for w, h in ((1279, 719), (641, 361), (65, 63), (37, 23), (1, 1), (7, 300), (300, 7), (64, 64), (129, 65)):
        for name in ("diag", "onscreen", "behind"):
            out.append((f"dense-{name}-{w}x{h}", dict(scene="dense", seed=1, light=vec(LIGHTS[name]), w=w, h=h)))
    return out


def light_on_screen(coordinate, w, h):
    return 0 <= math.floor(coordinate[0]) < w and 0 <= math.floor(coordinate[1]) < h


def scalar_value(depth, w, h, light, ring, s, sc, thickness=0.005, bilinear_threshold=0.02, contrast=4.0):
    """Independent scalar evaluation (double precision) of one receiver of Bend's ray:
    the receiver at thread_step s on the ray through ring point `ring`, default flags."""
    lx, ly = math.floor(light[0]) + 0.5, math.floor(light[1]) + 0.5
    x_major = abs(ring[0]) > abs(ring[1])
    major = ring[0] if x_major else ring[1]
    frac = light[0] - lx if x_major else light[1] - ly
    frac = -frac if major > 0 else frac
    sx, sy = ring[0] + lx, ring[1] + ly
    t = (abs(major) - 64 + frac) / (abs(major) + frac)
    ex, ey = light[0] * (1 - t) + sx * t, light[1] * (1 - t) + sy * t
    reverse = light[3] > 0
    direction = -light[3]

    def texel(x, y):
        x, y = math.floor(x), math.floor(y)
        return depth[y * w + x] if 0 <= x < w and 0 <= y < h else 0.0

    def load(entry):
        lane, i = entry % 64, entry // 64
        step = lane ^ (0 if reverse else 63)
        px = sx + (ex - sx) * step / 64 + i * (sx - ex) * direction
        py = sy + (ey - sy) * step / 64 + i * (sy - ey) * direction
        rx, ry = math.floor(px), math.floor(py)
        minor = py if x_major else px
        bias = 1 if minor - math.floor(minor) - 0.5 > 0 else -1
        a = texel(rx + 0.5, ry + 0.5)
        b = texel(rx + 0.5 + (0 if x_major else bias), ry + 0.5 + (bias if x_major else 0))
        point = abs(a - b) > a * bilinear_threshold
        distance = abs(major) - step + frac + 64 * i * direction
        stored = (a if point else a - abs(a - b)) - light[2]
        stored = stored / distance if distance else math.inf
        if i and not distance > 0:
            stored = 1e10
        return a, distance, stored

    lane = s ^ (0 if reverse else 63)
    receiver, distance, _ = load(lane)
    if receiver <= 0:
        return None  # background receiver: the upstream arithmetic divides by zero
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
    return min(sat(hard), sum(sat(v) for v in shadow) / 4)


def verify_repaired(depth_path, mask_path, upstream, light, w, h, sc):
    """Checks every valid receiver the upstream kernel never wrote against scalar_value()."""
    from dispatch_model import dispatch_list, pixel, rays
    depth = read_raw(depth_path)[2]
    mask = read_raw(mask_path)[2]
    missing = [i for i, v in enumerate(upstream) if v == -1.0 and depth[i] > 0
               and (i % w, i // w) != (math.floor(light[0]), math.floor(light[1]))]
    if not missing:
        return dict(repaired=0, checked=0, max_error=0.0)
    wanted = {(i % w, i // w): None for i in missing}
    lw = (light[0], light[1], light[3])
    for _, ring in rays(dispatch_list(lw, (w, h), lo=(-1, -1), hi=(w + 1, h + 1))):
        for s in range(64):
            q = pixel(lw, ring, s)
            if q in wanted:
                value = scalar_value(depth, w, h, light, ring, s, sc)
                error = abs(value - mask[q[1] * w + q[0]])
                if wanted[q] is None or error < wanted[q]:  # the owner is one of these rays
                    wanted[q] = error
    errors = [e for e in wanted.values() if e is not None]
    return dict(repaired=len(missing), checked=len(errors), max_error=max(errors, default=0.0))


def placement(canon_path, mask_path, w, h):
    """Owned values that no upstream writer produced at that pixel. They are accepted only
    as the identical value of an upstream writer of an adjacent pixel (the float ray
    position and the exact ownership geometry round differently); anything else fails."""
    records = array("I")
    records.frombytes(canon_path.read_bytes())
    writers = {}
    for i in range(0, len(records), 2):
        if records[i]:
            writers.setdefault(records[i] - 1, []).append(records[i + 1])
    values, bits = read_raw(mask_path)[2], array("I")
    bits.frombytes(array("f", values).tobytes())
    moved = unexplained = flips = 0
    largest = 0.0
    as_float = lambda b: array("f", array("I", [b]).tobytes())[0]
    for p, mine in writers.items():
        if bits[p] in mine:
            continue
        moved += 1
        x, y = p % w, p // w
        near = [(y + dy) * w + x + dx for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                if (dx or dy) and 0 <= x + dx < w and 0 <= y + dy < h]
        unexplained += not any(bits[p] in writers.get(n, ()) for n in near)
        closest = min(mine, key=lambda b: abs(as_float(b) - values[p]))
        largest = max(largest, abs(as_float(closest) - values[p]))
        flips += all((as_float(b) < 0.5) != (values[p] < 0.5) for b in mine)
    return dict(moved=moved, moved_unexplained=unexplained, moved_binary=flips, moved_max_abs=largest)


def correctness():
    d = out_dir("phase6_1", "coverage")
    cases = case_list()
    summary = {"cases": len(cases), "owned": {}, "failures": [], "negative_control_detections": 0, "range_fallbacks": []}
    totals = dict(upstream_unwritten=0, owned_unwritten=0, owned_conflicts=0)

    def fail(key, what, value):
        summary["failures"].append({"id": key, "what": what, "value": value})

    for sc in (60, 64, 128, 256):
        jobs = []
        for cid, f in cases:
            base = d / f"{cid}-{sc}"
            jobs += [job(type="mask", id=f"{cid}|orig", variant="orig", sc=sc, out=f"{base}.orig.raw", **f),
                     job(type="mask", id=f"{cid}|owned", variant="owned", sc=sc, sentinel=1, out=f"{base}.owned.raw", depth_out=f"{base}.depth.raw", **f),
                     job(type="diag", id=f"{cid}|rec", variant="rec0", sc=sc, mask_check=f"{base}.owned.raw", canon_out=f"{base}.canon", **f),
                     job(type="diag", id=f"{cid}|own", variant="recown", sc=sc, mask_check=f"{base}.owned.raw", **f),
                     job(type="diag", id=f"{cid}|neg", variant="recownneg", sc=sc, mask_check=f"{base}.owned.raw", **f),
                     job(type="mask", id=f"{cid}|mm16", variant="ownedmm16", sc=sc, sentinel=1, compare=f"{base}.owned.raw", **f),
                     job(type="mask", id=f"{cid}|det", variant="det", sc=sc, out=f"{base}.det.raw", **f)]
            jobs += [job(type="mask", id=f"{cid}|rep{i}", variant="owned", sc=sc, sentinel=1, compare=f"{base}.owned.raw", **f)
                     for i in range(10 if cid.endswith("-diag") else 1)]
            jobs.append(job(type="mask", id=f"{cid}|neutral", variant="owned", sc=sc, compare=f"{base}.owned.raw", **f))
            jobs.append(job(type="mask", id=f"{cid}|rep-serial", variant="owned", sc=sc, sentinel=1, serialize=1, compare=f"{base}.owned.raw", **f))
        _, rows = run_jobs(d, jobs, debug=True, tag=f"own{sc}")
        by = {r["id"]: r for r in rows}
        for cid, f in cases:
            key = f"{cid}-{sc}"
            base = d / key
            owned = by[f"{cid}|owned"]
            light = owned["light_coordinate"]
            w, h = f["w"], f["h"]
            if max(abs(light[0]), abs(light[1])) > 1 << 20:
                summary["range_fallbacks"].append(key)  # outside the declared range: det, tested by phase6.py
                continue
            own, rec, neg = by[f"{cid}|own"], by[f"{cid}|rec"], by[f"{cid}|neg"]
            lit_pixel = 1 if light_on_screen(light, w, h) else 0
            entry = dict(unwritten=own["writers_zero"] - lit_pixel, conflicts=own["writers_many"], outside=own["mask_outside"],
                         upstream_unwritten=rec["writers_zero"],
                         repeat_changed=sum(r["compare"]["changed"] for i, r in by.items() if i.startswith(f"{cid}|rep")),
                         mm16_changed=by[f"{cid}|mm16"]["compare"]["changed"],
                         )
            entry.update(placement(d / f"{key}.canon", f"{base}.owned.raw", w, h))
            # det stores the lowest writer in 8 bits; report real differences only.
            mine, det = read_raw(f"{base}.owned.raw")[2], read_raw(f"{base}.det.raw")[2]
            written = [(a, b) for a, b in zip(mine, det) if a >= 0]
            entry["det_over_1lsb"] = sum(1 for a, b in written if abs(a - b) > 1.001 / 255)
            entry["det_binary"] = sum(1 for a, b in written if (a < 0.5) != (b < 0.5))
            entry["det_pixels"] = len(written)
            for name in ("unwritten", "conflicts", "outside", "repeat_changed", "mm16_changed", "moved_unexplained"):
                if entry[name]:
                    fail(key, name, entry[name])
            summary["negative_control_detections"] += neg["writers_many"] > 0
            # Without the sentinel only the projected-light pixel may differ (-1 -> 1).
            if by[f"{cid}|neutral"]["compare"]["changed"] != lit_pixel:
                fail(key, "neutral_light_pixel", by[f"{cid}|neutral"]["compare"]["changed"])
            orig = read_raw(f"{base}.orig.raw")[2]
            if entry["upstream_unwritten"] > lit_pixel:
                entry.update(verify_repaired(f"{base}.depth.raw", f"{base}.owned.raw", orig, light, w, h, sc))
                if entry["max_error"] > 1.5 / 255 or entry["checked"] != entry["repaired"]:
                    fail(key, "repaired_value", [entry["repaired"], entry["checked"], entry["max_error"]])
            totals["upstream_unwritten"] += entry.get("repaired", 0)
            totals["owned_unwritten"] += entry["unwritten"]
            totals["owned_conflicts"] += entry["conflicts"]
            for name in ("moved", "moved_binary", "det_over_1lsb", "det_binary", "det_pixels"):
                totals[name] = totals.get(name, 0) + entry[name]
            summary["owned"][key] = entry
            for suffix in ("orig.raw", "owned.raw", "depth.raw", "det.raw", "canon"):
                base.with_name(f"{key}.{suffix}").unlink()
    # Known upstream defect (Phase 6): kept as an expected failure of the untouched kernel.
    known = [summary["owned"][f"{s}-diag-{sc}"].get("repaired") for s in ("thin", "dense", "fence") for sc in (60, 64, 128, 256)]
    summary["known_upstream_defect_receivers"] = known
    if any(k != 12 for k in known):
        fail("diag-960x540", "expected_upstream_defect_not_reproduced", known)
    if not summary["negative_control_detections"]:
        fail("all", "negative_control_not_detected", 0)

    # Disjoint split: the composite must equal min(near, far-from-33) computed independently.
    jobs, names = [], []
    for cid, f in cases:
        base = d / cid
        names.append(cid)
        jobs += [job(type="mask", id=f"{cid}|near", variant="owned/32", sentinel=1, out=f"{base}.near.raw", **f),
                 job(type="mask", id=f"{cid}|far", variant="none+lin/256", far_first=33, out=f"{base}.far.raw", **f),
                 job(type="mask", id=f"{cid}|lin", variant="owned/32+lin/256+from33", sentinel=1, out=f"{base}.lin.raw", **f),
                 job(type="mask", id=f"{cid}|hiz", variant="owned/32+hiz/256+from33", sentinel=1, compare=f"{base}.lin.raw", **f)]
    _, rows = run_jobs(d, jobs, debug=True, tag="split")
    by = {r["id"]: r for r in rows}
    split = dict(composite_mismatch=0, hiz_changed=0)
    for cid in names:
        base = d / cid
        near, far, lin = (read_raw(f"{base}.{k}.raw")[2] for k in ("near", "far", "lin"))
        wrong = sum(1 for n, f_, c in zip(near, far, lin) if c != (0.0 if f_ == 0.0 else n))
        hiz = by[f"{cid}|hiz"]["compare"]["changed"]
        split["composite_mismatch"] += wrong
        split["hiz_changed"] += hiz
        if wrong or hiz:
            fail(cid, "split", [wrong, hiz])
        for k in ("near", "far", "lin"):
            base.with_name(f"{cid}.{k}.raw").unlink()

    summary.update(totals=totals, split=split, environment=environment("NVIDIA"))
    (d / "summary.json").write_text(json.dumps(summary, indent=1))
    print(json.dumps({"cases": len(cases), "totals": totals, "split": split, "failure_count": len(summary["failures"]),
                      "failures": summary["failures"][:12], "negative_control_detections": summary["negative_control_detections"],
                      "range_fallbacks": len(summary["range_fallbacks"])}, indent=1))
    print(d)
    if summary["failures"]:
        sys.exit(1)


if __name__ == "__main__":
    {"correctness": correctness}[sys.argv[1]]()
