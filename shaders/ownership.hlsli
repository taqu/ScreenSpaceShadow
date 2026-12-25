// Analytic output ownership: exactly one dispatched thread stores each pixel, with no
// atomics or extra resources (docs/phase6_1_design.md). Every thread lies on a ray
// through a ring point P of Chebyshev radius 64k around floor(light); thread_step s
// reaches major-axis distance M - s. The geometry is exact integer arithmetic (the light
// is snapped down to 1/1024 pixel), so a neighbour's position recomputed here is by
// construction what that neighbour computes for itself, on any compiler. `precise` is
// not used: it propagated into shared subexpressions and changed the compiled upstream
// arithmetic. The stored value is still the thread's unmodified upstream value; where
// the float ray position and the snapped one round differently it lands one pixel over.
// Ties are resolved toward the first ray along the ring (x-major before y-major).
#ifndef OWNERSHIP_HLSLI
#define OWNERSHIP_HLSLI

#ifndef OWNED_BREAK
#define OWNED_BREAK 0 // negative control: drop the seam test
#endif

// Upstream's ring point for this thread (same integer code as ComputeWavefrontExtents).
int2 RingPoint(int3 groupId)
{
    int2 xy = groupId.yz * WAVE_SIZE + g_WaveOffset;
    const int2 sign_xy = sign(xy);
    const bool horizontal = abs(xy.x + sign_xy.y) < abs(xy.y - sign_xy.x);
    const int2 axis = horizontal ? int2(sign_xy.y, 0) : int2(0, -sign_xy.x);
    return axis * groupId.x + xy;
}

#define LIGHT_ONE 1024 // fixed-point units per pixel; |light| <= 2^20 keeps int32 valid

int2 OwnedPixel(int2 P, int s)
{
    // Scaling by a power of two is exact, so floor() is the only rounding step.
    const int2 lightFixed = int2(floor(g_LightCoordinate.xy * float(LIGHT_ONE)));
    const int2 base = lightFixed >> 10; // equals floor(light)
    const bool xMajor = abs(P.x) > abs(P.y);
    const int major = xMajor ? P.x : P.y;
    const int M = abs(major);
    const int majorBase = xMajor ? base.x : base.y;
    int frac_ = (xMajor ? lightFixed.x : lightFixed.y) - (majorBase * LIGHT_ONE + LIGHT_ONE / 2);
    frac_ = major > 0 ? -frac_ : frac_;
    const int D = M * LIGHT_ONE + frac_; // major distance from the ring point to the light, > 0

    const int minorStart = (xMajor ? P.y : P.x) + (xMajor ? base.y : base.x); // pixel of the ring point
    const int delta = (xMajor ? lightFixed.y : lightFixed.x) - (minorStart * LIGHT_ONE + LIGHT_ONE / 2);
    // offset = floor(0.5 + delta * s / D), |offset| <= 65. The float estimate is within
    // 1e-4 of the exact value (three correctly rounded operations, one divide), so away
    // from an integer its floor is already exact; only near one is it settled in integers.
    const float estimate = 0.5 + float(delta) * float(s) / float(D);
    int k = int(floor(estimate));
    [branch] if (abs(estimate - round(estimate)) < 1e-3)
    {
        const int64_t num = int64_t(2 * s) * delta + D;
        const int64_t den = int64_t(2) * D;
        k = int(round(estimate));
        k -= int64_t(k) * den > num ? 1 : 0; // the exact value is within 1e-3 of round(estimate)
    }

    const int m = majorBase + (major > 0 ? M - s : s - M);
    return xMajor ? int2(m, minorStart + k) : int2(minorStart + k, m);
}

bool Owns(int2 P, int s, int2 q)
{
    if (all(P == 0))
        return false;
    const bool xMajor = abs(P.x) > abs(P.y);

    // 1. Yield to the previous ray of the same ring and orientation.
    const int2 prev = P - (xMajor ? int2(0, 1) : int2(1, 0));
    const bool samePart = xMajor ? abs(P.x) > abs(prev.y) : abs(prev.x) <= abs(P.y);
    if (samePart && all(OwnedPixel(prev, s) == q))
        return false;
#if !OWNED_BREAK
    // 2. Seam: a y-major thread yields wherever an x-major ray reaches the pixel.
    const int dx = q.x - (int(floor(g_LightCoordinate.x * float(LIGHT_ONE))) >> 10);
    if (!xMajor && dx != 0)
    {
        const int d = abs(dx);
        const int m = (d + WAVE_SIZE - 1) / WAVE_SIZE * WAVE_SIZE;
        const int side = dx > 0 ? m : -m;
        const int a = OwnedPixel(int2(side, -(m - 1)), m - d).y;
        const int b = OwnedPixel(int2(side, m - 1), m - d).y;
        if (q.y >= min(a, b) && q.y <= max(a, b))
            return false;
    }
#endif
    return true;
}

#endif
