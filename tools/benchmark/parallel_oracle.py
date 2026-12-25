"""Independent double-precision reference of the parallel-ray path (docs/phase7_1_design.md).

It does not use the shader's lattice: a receiver's ray is derived from the light direction alone,
and every receiver is evaluated on its own. Only the 16.16 slope quantisation is shared, because
it defines which ray a pixel is on.
"""
import math

HARD, FADE = 4, 8


def setup(light, w, h):
    """light = (X, Y, Z, 0). Returns (x_major, direction, slope16, depth_step) or None."""
    vx, vy = light[0] * w / 2.0, -light[1] * h / 2.0
    x_major = abs(vx) > abs(vy)
    major, minor = (vx, vy) if x_major else (vy, vx)
    if major == 0:
        return None
    slope16 = int(math.floor(minor / major * 65536.0 + 0.5))
    return x_major, (1 if major > 0 else -1), slope16, light[2] / abs(major)


def mask(depth, w, h, light, samples, thickness=0.005, bilinear_threshold=0.02, contrast=4.0, far=0.0, flags=0):
    x_major, direction, slope16, step = setup(light, w, h)
    z_sign = -1.0
    ignore_edges, offset_mode = bool(flags & 2), bool(flags & 4)

    def at(x, y):
        return depth[y * w + x] if 0 <= x < w and 0 <= y < h else 0.0  # point, border = far

    def sample(a, c):
        off = slope16 * a + 32768
        b = c + (off >> 16)
        bilinear = (off & 0xFFFF) / 65536.0 - 0.5
        bias = 1 if bilinear > 0 else -1
        d0 = at(a, b) if x_major else at(b, a)
        d1 = at(a, b + bias) if x_major else at(b + bias, a)
        point = abs(d0 - d1) > abs(far - d0) * bilinear_threshold
        if offset_mode:
            start = d0 + (d1 - d0) * (0.0 if point else abs(bilinear))
            shadow = 1e20 if ignore_edges and point else start
        else:
            start = d0
            shadow = (1e20 if ignore_edges else d0) if point else d0 + abs(d0 - d1) * z_sign
        # Far-plane and off-screen samples never cast (design revision 1).
        return start, (None if d0 == far else shadow), abs(far - d0)

    out = [1.0] * (w * h)
    for y in range(h):
        for x in range(w):
            a, b = (x, y) if x_major else (y, x)
            c = b - ((slope16 * a + 32768) >> 16)
            start, _, thickness_scale = sample(a, c)  # upstream scales by the texel depth
            if thickness_scale == 0:
                continue  # receiver at the far plane: infinite scale, stays lit
            scale = 1.0 / (thickness * thickness_scale)
            reference = start * scale - z_sign
            values, hard = [1.0] * 4, 1.0
            for k in range(1, samples + 1):
                s = k - 1
                shadow = sample(a + direction * k, c)[1]
                delta = math.inf if shadow is None else abs(reference - (shadow - step * k) * scale)
                if s < HARD:
                    hard = min(hard, delta)
                else:
                    if s >= samples - FADE:
                        delta += (s + 1 - (samples - FADE)) / (FADE + 1) * 0.75
                    values[s & 3] = min(values[s & 3], delta)
            sat = lambda v: min(1.0, max(0.0, v * contrast + 1 - contrast))
            out[y * w + x] = min(sat(hard), sum(sat(v) for v in values) * 0.25)
    return out
