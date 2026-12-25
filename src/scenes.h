// Deterministic procedural scenes rendered to reversed-Z device depth on the CPU.
//
// Depth contract: left-handed view space, +z forward, finite reversed-Z
// projection with near -> 1, far -> 0, clear (background) = 0. Pixel centres at
// (x + 0.5, y + 0.5), NDC y up. d = n*f/((f-n)*z) - n/(f-n).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace sss
{
struct Vec3
{
    float x, y, z;
};
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 normalize(Vec3 a) { return a * (1.0f / std::sqrt(dot(a, a))); }

struct Rng
{
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 1) {}
    float next() // [0, 1)
    {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return float(s >> 40) / float(1 << 24);
    }
    float range(float a, float b) { return a + (b - a) * next(); }
};

struct Box
{
    Vec3 lo, hi;
};

// Finite capped cylinder with an axis-aligned axis (0 = x, 1 = y, 2 = z).
struct Cylinder
{
    Vec3 centre;
    float radius, halfLength;
    int axis;
};

struct Scene
{
    std::vector<Box> boxes;
    std::vector<Cylinder> cylinders;
    bool ground = true;
    float slopeZ = 0;      // ground height = max(0, (z - 2) * slopeZ)
    float noise = 0;       // per-pixel relative view-depth noise
    uint32_t noiseSeed = 0;
};

inline void addBox(Scene& s, float cx, float cz, float sx, float sy, float sz, float y0 = 0)
{
    s.boxes.push_back({{cx - sx * 0.5f, y0, cz - sz * 0.5f}, {cx + sx * 0.5f, y0 + sy, cz + sz * 0.5f}});
}

inline float component(Vec3 v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

inline Box bounds(const Cylinder& c)
{
    float e[3] = {c.radius, c.radius, c.radius};
    e[c.axis] = c.halfLength;
    return {{c.centre.x - e[0], c.centre.y - e[1], c.centre.z - e[2]}, {c.centre.x + e[0], c.centre.y + e[1], c.centre.z + e[2]}};
}

// Returns the ray parameter of the nearest hit at t >= 0, or a negative value.
inline float intersectCylinder(const Cylinder& c, Vec3 o, Vec3 d)
{
    const int k = c.axis, i = (k + 1) % 3, j = (k + 2) % 3;
    const Vec3 r = o - c.centre;
    const float oi = component(r, i), oj = component(r, j), ok = component(r, k);
    const float di = component(d, i), dj = component(d, j), dk = component(d, k);
    float best = -1.0f;
    auto take = [&](float t) {
        if (t >= 0 && (best < 0 || t < best))
            best = t;
    };
    const float a = di * di + dj * dj, b = oi * di + oj * dj, q = oi * oi + oj * oj - c.radius * c.radius;
    if (a > 1e-12f && b * b - a * q >= 0)
    {
        const float root = std::sqrt(b * b - a * q);
        for (float t : {(-b - root) / a, (-b + root) / a})
            if (std::fabs(ok + dk * t) <= c.halfLength)
                take(t);
    }
    if (std::fabs(dk) > 1e-12f)
        for (float cap : {-c.halfLength, c.halfLength})
        {
            const float t = (cap - ok) / dk;
            const float x = oi + di * t, y = oj + dj * t;
            if (x * x + y * y <= c.radius * c.radius)
                take(t);
        }
    return best;
}

// Phase 6 scene families (configs/phase6). Geometry is original and seeded.
inline bool makePhase6Scene(const std::string& name, Rng& r, Scene& s)
{
    if (name == "stairs") // two flights with thin hand rails
    {
        for (int side = -1; side <= 1; side += 2)
        {
            const float x = side * r.range(1.2f, 2.0f), rise = r.range(0.09f, 0.16f), run = r.range(0.25f, 0.45f);
            for (int i = 0; i < 8; i++)
                addBox(s, x, 0.4f + run * i, 1.4f, rise * (i + 1), run);
            for (int i = 0; i < 8; i += 2)
                addBox(s, x + side * 0.75f, 0.4f + run * i, 0.035f, rise * (i + 1) + 0.6f, 0.035f);
        }
        return true;
    }
    if (name == "fence") // slats and rails
    {
        for (int row = 0; row < 3; row++)
        {
            const float z = r.range(-0.6f, 0.2f) + row * r.range(1.6f, 2.4f), pitch = r.range(0.16f, 0.3f), h = r.range(0.5f, 1.2f);
            const float width = r.range(0.02f, 0.06f);
            for (float x = -3.4f; x < 3.4f; x += pitch)
                addBox(s, x + r.range(-0.02f, 0.02f), z, width, h, 0.025f);
            addBox(s, 0.0f, z, 6.8f, 0.05f, 0.03f, h * 0.6f);
        }
        return true;
    }
    if (name == "pipes") // vertical posts and raised horizontal pipes
    {
        for (int i = 0; i < 16; i++)
        {
            const float radius = r.range(0.012f, 0.07f), h = r.range(0.5f, 1.8f);
            s.cylinders.push_back({{r.range(-3.2f, 3.2f), h * 0.5f, r.range(-0.8f, 5.0f)}, radius, h * 0.5f, 1});
        }
        for (int i = 0; i < 5; i++)
            s.cylinders.push_back({{r.range(-1.0f, 1.0f), r.range(0.25f, 1.1f), -0.2f + 1.1f * i + r.range(-0.2f, 0.2f)},
                                   r.range(0.02f, 0.09f), r.range(0.8f, 2.5f), i & 1 ? 2 : 0});
        return true;
    }
    if (name == "foliage") // cut-out clumps of small leaves on thin stems
    {
        for (int bush = 0; bush < 9; bush++)
        {
            const float x = r.range(-3.0f, 3.0f), z = r.range(-0.6f, 4.8f), h = r.range(0.35f, 1.1f);
            addBox(s, x, z, 0.03f, h, 0.03f);
            for (int leaf = 0; leaf < 45; leaf++)
                addBox(s, x + r.range(-0.35f, 0.35f), z + r.range(-0.35f, 0.35f), r.range(0.04f, 0.11f), 0.012f,
                       r.range(0.04f, 0.11f), h * r.range(0.55f, 1.25f));
        }
        return true;
    }
    if (name == "terrain") // uneven heightfield with rocks
    {
        const float phase = r.range(0.0f, 6.28f), fx = r.range(0.7f, 1.3f), fz = r.range(0.6f, 1.2f);
        for (int iz = 0; iz < 28; iz++)
            for (int ix = 0; ix < 32; ix++)
            {
                const float x = -4.0f + 0.25f * ix, z = -1.5f + 0.25f * iz;
                const float h = 0.18f * (1.0f + std::sin(x * fx + phase)) * (1.0f + std::cos(z * fz)) + r.range(0.0f, 0.04f);
                addBox(s, x, z, 0.251f, h + 0.01f, 0.251f);
            }
        for (int i = 0; i < 12; i++)
            addBox(s, r.range(-3.0f, 3.0f), r.range(-0.5f, 4.5f), r.range(0.1f, 0.3f), r.range(0.4f, 1.0f), r.range(0.1f, 0.3f));
        return true;
    }
    if (name == "interior") // room with tables on thin legs, shelves and clutter
    {
        addBox(s, 0.0f, 5.6f, 7.0f, 2.2f, 0.2f);
        addBox(s, -3.6f, 2.5f, 0.2f, 2.2f, 6.0f);
        for (int t = 0; t < 4; t++)
        {
            const float x = -2.4f + 1.6f * t + r.range(-0.2f, 0.2f), z = r.range(0.0f, 3.2f), h = r.range(0.45f, 0.8f);
            addBox(s, x, z, 1.0f, 0.05f, 0.7f, h);
            for (int leg = 0; leg < 4; leg++)
                addBox(s, x + (leg & 1 ? 0.45f : -0.45f), z + (leg & 2 ? 0.3f : -0.3f), 0.045f, h, 0.045f);
            for (int c = 0; c < 3; c++)
                addBox(s, x + r.range(-0.4f, 0.4f), z + r.range(-0.25f, 0.25f), r.range(0.06f, 0.18f), r.range(0.08f, 0.3f),
                       r.range(0.06f, 0.18f), h + 0.05f);
        }
        for (int shelf = 0; shelf < 3; shelf++)
            addBox(s, 1.2f, 5.3f, 3.0f, 0.04f, 0.4f, 0.5f + 0.5f * shelf);
        return true;
    }
    if (name == "contact") // small close occluders next to distant surfaces
    {
        addBox(s, 0.0f, 5.0f, 6.0f, 1.6f, 0.2f);
        for (int i = 0; i < 40; i++)
        {
            const float size = r.range(0.04f, 0.2f);
            addBox(s, r.range(-2.8f, 2.8f), r.range(-0.8f, 3.6f), size, size * r.range(0.3f, 1.5f), size);
        }
        for (int i = 0; i < 8; i++) // slabs hovering just above the ground
            addBox(s, r.range(-2.5f, 2.5f), r.range(-0.5f, 3.5f), 0.4f, 0.04f, 0.3f, r.range(0.03f, 0.12f));
        return true;
    }
    if (name == "stack") // stacked blocks and tall thick/thin blockers
    {
        for (int pile = 0; pile < 7; pile++)
        {
            const float x = r.range(-3.0f, 3.0f), z = r.range(-0.4f, 4.6f);
            float y = 0, size = r.range(0.35f, 0.7f);
            for (int i = 0; i < 4; i++)
            {
                const float h = r.range(0.1f, 0.3f);
                addBox(s, x + r.range(-0.08f, 0.08f), z + r.range(-0.08f, 0.08f), size, h, size, y);
                y += h;
                size *= 0.75f;
            }
        }
        for (int i = 0; i < 6; i++)
            addBox(s, r.range(-3.5f, 3.5f), r.range(1.0f, 6.0f), i & 1 ? 0.04f : 0.4f, r.range(1.4f, 2.4f), i & 1 ? 0.04f : 0.4f);
        return true;
    }
    if (name == "split") // thin posts: shadow lengths from a few pixels to far past the near/far split
    {
        for (int row = 0; row < 6; row++)
            for (int i = 0; i < 14; i++)
                addBox(s, -3.0f + 0.45f * i + r.range(-0.1f, 0.1f), -0.4f + 0.9f * row + r.range(-0.15f, 0.15f), i % 3 ? 0.012f : 0.1f,
                       r.range(0.04f, 0.6f), 0.015f);
        return true;
    }
    return false;
}

inline bool makeScene(const std::string& name, uint32_t seed, Scene& s)
{
    Rng r(seed + 17);
    s = Scene{};
    s.noiseSeed = seed;
    if (name == "plane")
        return true;
    if (name == "box")
    {
        addBox(s, 0.0f, 1.5f, 1.2f, 1.4f, 1.0f);
        return true;
    }
    if (name == "wall")
    {
        addBox(s, 0.0f, 3.0f, 4.0f, 1.8f, 0.2f);
        return true;
    }
    if (name == "thin")
    {
        for (int i = 0; i < 24; i++)
            addBox(s, -3.0f + 0.26f * i + r.range(-0.03f, 0.03f), r.range(0.5f, 4.0f), 0.015f + 0.002f * i, r.range(0.4f, 1.6f), 0.02f);
        for (int i = 0; i < 6; i++) // two slabs with a narrowing gap
        {
            addBox(s, -1.2f - 0.02f * i, -0.5f + i * 0.25f, 1.0f, 0.5f, 0.05f);
            addBox(s, -0.15f + 0.02f * i, -0.5f + i * 0.25f, 1.0f, 0.5f, 0.05f);
        }
        return true;
    }
    if (name == "steps")
    {
        for (int i = 0; i < 10; i++)
            addBox(s, 0.0f, 0.5f + 0.5f * i, 6.0f - 0.3f * i, 0.12f * (i + 1), 0.5f);
        return true;
    }
    if (name == "slope")
    {
        s.slopeZ = 0.35f;
        addBox(s, 0.8f, 1.0f, 0.4f, 1.2f, 0.4f);
        return true;
    }
    if (name == "sparse" || name == "dense")
    {
        const int count = name == "sparse" ? 12 : 180;
        for (int i = 0; i < count; i++)
        {
            const float x = r.range(-5.0f, 5.0f), z = r.range(-1.5f, 9.0f);
            const float w = r.range(0.1f, 0.45f), h = r.range(0.15f, 1.2f), d = r.range(0.1f, 0.45f);
            addBox(s, x, z, w, h, d);
        }
        return true;
    }
    if (name == "highfreq")
    {
        s.noise = 0.02f;
        addBox(s, 0.0f, 2.0f, 1.0f, 1.0f, 1.0f);
        return true;
    }
    if (name == "sky") // isolated floating geometry over background
    {
        s.ground = false;
        for (int i = 0; i < 20; i++)
        {
            const float x = r.range(-3.0f, 3.0f), z = r.range(0.0f, 6.0f), y = r.range(0.0f, 2.5f);
            addBox(s, x, z, r.range(0.2f, 0.8f), r.range(0.1f, 0.6f), r.range(0.2f, 0.8f), y);
        }
        return true;
    }
    return makePhase6Scene(name, r, s);
}

struct Camera
{
    Vec3 pos{0.0f, 3.0f, -5.0f};
    Vec3 target{0.0f, 0.3f, 2.0f};
    float fovY = 1.0471975512f;
    float nearZ = 0.1f;
    float farZ = 100.0f;
};

struct View
{
    Vec3 right, up, forward;
    float sx, sy, a, b; // ndc = v.x*sx/v.z, v.y*sy/v.z, depth = a/v.z - b
};

inline View makeView(const Camera& c, int w, int h)
{
    View v;
    v.forward = normalize(c.target - c.pos);
    v.right = normalize(cross({0, 1, 0}, v.forward));
    v.up = cross(v.forward, v.right);
    v.sy = 1.0f / std::tan(c.fovY * 0.5f);
    v.sx = v.sy * float(h) / float(w);
    v.a = c.nearZ * c.farZ / (c.farZ - c.nearZ);
    v.b = c.nearZ / (c.farZ - c.nearZ);
    return v;
}

// Homogeneous clip position of an infinite directional light (L points to the light).
inline void projectDirection(const View& v, Vec3 L, float out[4])
{
    const Vec3 vs{dot(L, v.right), dot(L, v.up), dot(L, v.forward)};
    out[0] = vs.x * v.sx;
    out[1] = vs.y * v.sy;
    out[2] = -v.b * vs.z; // w_in = 0
    out[3] = vs.z;
}

// Returns the ray parameter of the nearest hit, or a negative value.
inline float intersectBox(const Box& b, Vec3 o, Vec3 inv)
{
    float t0 = 0.0f, t1 = 1e30f;
    const float lo[3] = {b.lo.x, b.lo.y, b.lo.z}, hi[3] = {b.hi.x, b.hi.y, b.hi.z};
    const float org[3] = {o.x, o.y, o.z}, id[3] = {inv.x, inv.y, inv.z};
    for (int i = 0; i < 3; i++)
    {
        float a = (lo[i] - org[i]) * id[i], c = (hi[i] - org[i]) * id[i];
        if (a > c)
            std::swap(a, c);
        t0 = std::max(t0, a);
        t1 = std::min(t1, c);
    }
    return t0 <= t1 ? t0 : -1.0f;
}

inline float hashNoise(uint32_t x, uint32_t y, uint32_t seed)
{
    uint32_t h = x * 374761393u + y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFFFF) / float(1 << 24);
}

inline std::vector<float> renderDepth(const Scene& s, const Camera& c, int w, int h)
{
    const View v = makeView(c, w, h);
    std::vector<float> depth(size_t(w) * h, 0.0f);

    // Screen-space bounds of every box, to avoid testing all boxes per pixel.
    struct Rect
    {
        int x0, y0, x1, y1;
    };
    std::vector<Rect> rects;
    std::vector<Box> proxies = s.boxes;
    for (const Cylinder& cy : s.cylinders)
        proxies.push_back(bounds(cy));
    for (const Box& b : proxies)
    {
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        bool clipped = false;
        for (int i = 0; i < 8; i++)
        {
            const Vec3 p = Vec3{i & 1 ? b.hi.x : b.lo.x, i & 2 ? b.hi.y : b.lo.y, i & 4 ? b.hi.z : b.lo.z} - c.pos;
            const float z = dot(p, v.forward);
            if (z < c.nearZ)
            {
                clipped = true;
                break;
            }
            const float px = (dot(p, v.right) * v.sx / z * 0.5f + 0.5f) * w;
            const float py = (0.5f - dot(p, v.up) * v.sy / z * 0.5f) * h;
            x0 = std::min(x0, px);
            x1 = std::max(x1, px);
            y0 = std::min(y0, py);
            y1 = std::max(y1, py);
        }
        if (clipped)
            rects.push_back({0, 0, w - 1, h - 1});
        else
            rects.push_back({int(std::max(-1.0f, std::floor(x0) - 1)), int(std::max(-1.0f, std::floor(y0) - 1)),
                             int(std::min(float(w), std::ceil(x1) + 1)), int(std::min(float(h), std::ceil(y1) + 1))});
    }

    const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; t++)
    {
        pool.emplace_back([&, t] {
            std::vector<size_t> row;
            for (int y = int(t); y < h; y += int(threads))
            {
                row.clear();
                for (size_t i = 0; i < rects.size(); i++)
                    if (y >= rects[i].y0 && y <= rects[i].y1)
                        row.push_back(i);
                for (int x = 0; x < w; x++)
                {
                    const float nx = (x + 0.5f) / w * 2.0f - 1.0f;
                    const float ny = 1.0f - (y + 0.5f) / h * 2.0f;
                    // view-space z of the hit equals the ray parameter
                    const Vec3 d = v.forward + v.right * (nx / v.sx) + v.up * (ny / v.sy);
                    const Vec3 inv{1.0f / d.x, 1.0f / d.y, 1.0f / d.z};
                    float best = 1e30f;
                    if (s.ground && d.y < 0)
                    {
                        const float tg = -c.pos.y / d.y;
                        if (s.slopeZ == 0 || c.pos.z + d.z * tg <= 2.0f)
                            best = tg;
                    }
                    if (s.ground && s.slopeZ != 0)
                    {
                        const float denom = d.y - s.slopeZ * d.z;
                        const float tg = (s.slopeZ * (c.pos.z - 2.0f) - c.pos.y) / denom;
                        if (tg > 0 && c.pos.z + d.z * tg > 2.0f)
                            best = std::min(best, tg);
                    }
                    for (size_t i : row)
                    {
                        if (x < rects[i].x0 || x > rects[i].x1)
                            continue;
                        const float tb = i < s.boxes.size() ? intersectBox(s.boxes[i], c.pos, inv)
                                                            : intersectCylinder(s.cylinders[i - s.boxes.size()], c.pos, d);
                        if (tb >= 0)
                            best = std::min(best, tb);
                    }
                    if (best < c.farZ)
                    {
                        if (s.noise > 0)
                            best *= 1.0f + s.noise * (hashNoise(x, y, s.noiseSeed) - 0.5f);
                        if (best > c.nearZ)
                            depth[size_t(y) * w + x] = std::clamp(v.a / best - v.b, 0.0f, 1.0f);
                    }
                }
            }
        });
    }
    for (auto& th : pool)
        th.join();
    return depth;
}
} // namespace sss
