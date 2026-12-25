"""CPU model of Bend's BuildDispatchList and ComputeWavefrontExtents, for design and
root-cause work (double precision; GPU writer records are the verification).

  python tools/benchmark/dispatch_model.py
"""
import collections
import math

WAVE = 64


def c_div(a, b):  # C integer division truncates toward zero
    q = abs(a) // b
    return q if a >= 0 else -q


def dispatch_list(light, size, lo=None, hi=None, floor_light=False):
    """Port of Bend::BuildDispatchList. light = (x, y, w sign) in pixels."""
    lo = lo or (0, 0)
    hi = hi or size
    if floor_light:  # match the shader's floor(LightCoordinate) convention
        light_xy = (math.floor(light[0]), math.floor(light[1]))
    else:
        light_xy = (int(light[0] + 0.5), int(light[1] + 0.5))
    b = (lo[0] - light_xy[0], -(hi[1] - light_xy[1]), hi[0] - light_xy[0], -(lo[1] - light_xy[1]))
    out = []
    for q in range(4):
        vertical = q in (0, 3)
        bounds = [
            c_div(max(0, b[0] if q & 1 else -b[2]), WAVE),
            c_div(max(0, b[1] if q & 2 else -b[3]), WAVE),
            c_div(max(0, (b[2] if q & 1 else -b[0]) + WAVE * (1 if vertical else 2) - 1), WAVE),
            c_div(max(0, (b[3] if q & 2 else -b[1]) + WAVE * (2 if vertical else 1) - 1), WAVE),
        ]
        if bounds[2] - bounds[0] <= 0 or bounds[3] - bounds[1] <= 0:
            continue
        bias = (1 if q in (2, 3) else 0, 1 if q in (1, 3) else 0)
        d = [bounds[2] - bounds[0], bounds[3] - bounds[1], (-bounds[2] if not q & 1 else bounds[0]) + bias[0],
             (-bounds[3] if q & 2 else bounds[1]) + bias[1]]  # countY, countZ, offX, offY
        out.append(d)
        delta = [b[0] - b[1], b[2] + b[1], -b[0] - b[3], -b[2] + b[3]][q]
        delta = c_div(delta + WAVE - 1, WAVE)
        if delta <= 0:
            continue
        e = list(d)
        out.append(e)
        if q == 0:
            e[1] = min(d[1], delta)
            d[1] -= e[1]
            e[3] = d[3] + d[1]
            e[2] -= 1
            e[0] += 1
        elif q == 1:
            e[0] = min(d[0], delta)
            d[0] -= e[0]
            e[2] = d[2] + d[0]
            e[1] += 1
        elif q == 2:
            e[0] = min(d[0], delta)
            d[0] -= e[0]
            d[2] += e[0]
            e[1] += 1
            e[3] -= 1
        else:
            e[1] = min(d[1], delta)
            d[1] -= e[1]
            d[3] += e[1]
            e[0] += 1
        if e[0] <= 0 or e[1] <= 0:
            last = out.pop()
            if last is not e:
                out[next(i for i, x in enumerate(out) if x is e)] = last
        if d[0] <= 0 or d[1] <= 0:
            last = out.pop()
            if last is not d:
                out[next(i for i, x in enumerate(out) if x is d)] = last
    return [(c[0], c[1], c[2] * WAVE, c[3] * WAVE) for c in out]


def sign(v):
    return (v > 0) - (v < 0)


def rays(dispatches):
    """Every dispatched ray as its integer ring point, in writer-slot order of its group."""
    for di, (cy, cz, ox, oy) in enumerate(dispatches):
        for gz in range(cz):
            for gy in range(cy):
                x, y = gy * WAVE + ox, gz * WAVE + oy
                if abs(x + sign(y)) < abs(y - sign(x)):
                    ax, ay = sign(y), 0
                else:
                    ax, ay = 0, -sign(x)
                for gx in range(WAVE):
                    yield di, (x + ax * gx, y + ay * gx)


def pixel(light, p, step):
    """floor(pixel_xy) written by ring point p at thread_step `step`."""
    lx, ly = math.floor(light[0]) + 0.5, math.floor(light[1]) + 0.5
    x_major = abs(p[0]) > abs(p[1])
    major = p[0] if x_major else p[1]
    start, end = abs(major), abs(major) - WAVE
    frac = light[0] - lx if x_major else light[1] - ly
    frac = -frac if major > 0 else frac
    sx, sy = p[0] + lx, p[1] + ly
    t = (end + frac) / (start + frac)
    ex, ey = light[0] * (1 - t) + sx * t, light[1] * (1 - t) + sy * t
    u = step / WAVE
    return math.floor(sx * (1 - u) + ex * u), math.floor(sy * (1 - u) + ey * u)


def writers(light, size, **kw):
    """pixel -> list of (ring point, step) in writer-slot order."""
    out = collections.defaultdict(list)
    for _, p in rays(dispatch_list(light, size, **kw)):
        for step in range(WAVE):
            q = pixel(light, p, step)
            if 0 <= q[0] < size[0] and 0 <= q[1] < size[1]:
                out[q].append((p, step))
    return out


def owns(light, p, step):
    """Analytic output eligibility: exactly one dispatched thread per written pixel.
    Rings have radius 64k, so the candidate rays of a pixel are known from its
    distance to the light."""
    x, y = p
    x_major = abs(x) > abs(y)
    q = pixel(light, p, step)
    # 1. yield to the previous ray of the same ring and orientation
    prev = (x, y - 1) if x_major else (x - 1, y)
    if (abs(x) > abs(prev[1])) if x_major else (abs(prev[0]) <= abs(y)):
        if pixel(light, prev, step) == q:
            return False
    if x_major:
        return True
    # 2. seam: y-major yields wherever an x-major ray reaches the pixel
    dx = q[0] - math.floor(light[0])
    if dx == 0:
        return True
    d = abs(dx)
    m = (d + WAVE - 1) // WAVE * WAVE
    side = m if dx > 0 else -m
    lo = pixel(light, (side, -(m - 1)), m - d)[1]
    hi = pixel(light, (side, m - 1), m - d)[1]
    return not (min(lo, hi) <= q[1] <= max(lo, hi))


def ownership_defects(light, size, pad=1):
    """(pixels without owner, pixels with several owners), light pixel excluded."""
    w = writers(light, size, lo=(-pad, -pad), hi=(size[0] + pad, size[1] + pad))
    own = (math.floor(light[0]), math.floor(light[1]))
    none = many = 0
    for y in range(size[1]):
        for x in range(size[0]):
            n = sum(owns(light, p, step) for p, step in w.get((x, y), ()))
            if (x, y) != own:
                none += n == 0
            many += n > 1
    return none, many


def holes(light, size, **kw):
    w = writers(light, size, **kw)
    own = (math.floor(light[0]), math.floor(light[1]))
    return [(x, y) for y in range(size[1]) for x in range(size[0]) if (x, y) not in w and (x, y) != own]


if __name__ == "__main__":
    # The Phase 6 coverage failure: 960x540, light (0.6, 0.6, 0.5), default camera.
    light, size = (1599.78, -1110.57, 1), (960, 540)
    for name, kw in (("upstream", {}), ("floor(light) bounds", {"floor_light": True})):
        h = holes(light, size, **kw)
        print(name, "holes:", len(h), h[:14])
