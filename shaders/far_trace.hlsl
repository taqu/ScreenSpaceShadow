// Far-field binary shadow march along the projected ray, one sample per major-axis
// pixel. Writes 0 into pixels it finds shadowed and leaves the rest untouched, so
// it composes with a near-field mask as min() without double counting.
//   HIZ=0  brute force reference
//   HIZ=1  skips pyramid cells that provably contain no hit; same sample set
//   DIAG=1 per-pixel counters
#include "pyramid.hlsli"

RWTexture2D<float> g_Output : register(u0);
#if DIAG
// cell visits, cells rejected, leaf tests, iteration-limit fallbacks
RWStructuredBuffer<uint> g_Diag : register(u1);
#endif

#define MAX_ITERATIONS 192

struct Ray
{
    float2 origin;
    float2 dir;   // one major-axis pixel per step
    float depth0;
    float depthStep;
    int last;
};

int2 TexelAt(Ray r, int k)
{
    precise float2 p = r.origin + r.dir * float(k);
    return int2(floor(p));
}

float DepthAt(Ray r, int k)
{
    precise float d = r.depth0 + r.depthStep * float(k);
    return d;
}

bool Ended(Ray r, int k)
{
    const int2 t = TexelAt(r, k);
    const float d = DepthAt(r, k);
    return k > r.last || any(t < 0) || any(t >= g_Size) || d > 1.0 || d < 0.0;
}

// The occluder covers device depths (s * (1 - thickness), s * (1 - bias)).
bool Hit(float s, float rayDepth)
{
    precise float nearSide = s * (1.0 - g_Bias);
    precise float farSide = s * (1.0 - g_Thickness);
    return rayDepth < nearSide && rayDepth > farSide;
}

#if HIZ
// A step after k such that every step in [k, result) maps into `cell`.
int CellExit(Ray r, int k, int2 cell, uint level)
{
    float exit = float(r.last + 1);
    [unroll] for (int a = 0; a < 2; a++)
    {
        if (r.dir[a] > 0)
            exit = min(exit, ceil((float((cell[a] + 1) * int(1u << level)) - r.origin[a]) / r.dir[a]));
        else if (r.dir[a] < 0)
            exit = min(exit, floor((r.origin[a] - float(cell[a] * int(1u << level))) / -r.dir[a]) + 1);
    }
    int e = max(int(exit), k + 1);
    // Texels are monotonic along the ray, so checking the last step is sufficient.
    [loop] while (e > k + 1 && any((TexelAt(r, e - 1) >> level) != cell))
        e--;
    return e;
}
#endif

[WaveSize(32)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 xy = int2(id.xy);
    if (any(xy >= g_Size))
        return;
    const float receiver = g_Depth.Load(int3(xy, 0));
    if (receiver <= 0)
        return;

    Ray r;
    r.origin = float2(xy) + 0.5;
    const float2 toLight = g_FarLight.xy - r.origin * g_FarLight.w;
    const float major = max(abs(toLight.x), abs(toLight.y));
    if (major < 1e-6)
        return;
    r.dir = toLight / major;
    r.depth0 = receiver;
    r.depthStep = (g_FarLight.z - receiver * g_FarLight.w) / major;
    r.last = int(g_LastStep);
    if (g_FarLight.w > 0) // never march past the light's vanishing point
        r.last = int(min(float(r.last), major / g_FarLight.w));

    uint visits = 0, rejects = 0, leaves = 0, fallbacks = 0;
    bool shadowed = false;
    int k = int(g_FirstStep);

#if HIZ
    uint level = min(1u, g_MaxLevel);
    uint iteration = 0;
    [loop] for (; iteration < MAX_ITERATIONS && !Ended(r, k); iteration++)
    {
        const int2 t = TexelAt(r, k);
        if (level > 0)
        {
            const int2 cell = t >> level;
            const float2 bounds = g_Pyramid[LevelOffset(level) + uint(cell.y) * uint(LevelSize(level).x) + uint(cell.x)];
            const int e = CellExit(r, k, cell, level);
            const float a = DepthAt(r, k), b = DepthAt(r, e - 1);
            precise float nearSide = bounds.y * (1.0 - g_Bias);
            precise float farSide = bounds.x * (1.0 - g_Thickness);
            visits++;
            if (min(a, b) >= nearSide || max(a, b) <= farSide)
            {
                rejects++;
                k = e;
                level = min(level + 1, g_MaxLevel);
            }
            else
                level--;
        }
        else
        {
            leaves++;
            if (Hit(g_Depth.Load(int3(t, 0)), DepthAt(r, k)))
            {
                shadowed = true;
                break;
            }
            k++;
            level = min(1u, g_MaxLevel);
        }
    }
    // Running out of iterations is not evidence of visibility: finish linearly.
    const bool finishLinearly = !shadowed && iteration == MAX_ITERATIONS;
    fallbacks = finishLinearly ? 1 : 0;
#else
    const bool finishLinearly = true;
#endif
    if (finishLinearly)
    {
        [loop] for (; !Ended(r, k); k++)
        {
            leaves++;
            if (Hit(g_Depth.Load(int3(TexelAt(r, k), 0)), DepthAt(r, k)))
            {
                shadowed = true;
                break;
            }
        }
    }

    if (shadowed)
        g_Output[xy] = 0.0;
#if DIAG
    const uint base = (uint(xy.y) * uint(g_Size.x) + uint(xy.x)) * 4;
    g_Diag[base + 0] = visits;
    g_Diag[base + 1] = rejects;
    g_Diag[base + 2] = leaves;
    g_Diag[base + 3] = fallbacks;
#endif
}
