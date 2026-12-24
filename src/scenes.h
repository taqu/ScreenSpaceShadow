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

struct Scene
{
    std::vector<Box> boxes;
    bool ground = true;
    float slopeZ = 0;      // ground height = max(0, (z - 2) * slopeZ)
    float noise = 0;       // per-pixel relative view-depth noise
    uint32_t noiseSeed = 0;
};

inline void addBox(Scene& s, float cx, float cz, float sx, float sy, float sz, float y0 = 0)
{
    s.boxes.push_back({{cx - sx * 0.5f, y0, cz - sz * 0.5f}, {cx + sx * 0.5f, y0 + sy, cz + sz * 0.5f}});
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
    return false;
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
    for (const Box& b : s.boxes)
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
                        const float tb = intersectBox(s.boxes[i], c.pos, inv);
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
