// Far-field binary shadow march along the projected ray, one sample per major-axis
// pixel. The far result is only ever 0 (shadowed) or neutral, so it composes with a
// near-field mask as min() without double counting.
//   HIZ=0   brute force reference
//   HIZ=1   skips pyramid cells that provably contain no hit; same sample set
//   DIAG=1  per-pixel counters (legacy compose mode only)
//   DET=0   legacy: write 0 over an existing near mask, leave the rest untouched
//   DET=1   the near result is in g_Owner; this pass writes the final mask and
//           resets the owner entry for the next frame
//   FAR=0   DET only: resolve the near result, no far march
//   SKIP0=1 DET only: do not march where the near result is already exactly 0
//   HALF=1  DET only: march one representative receiver per 2x2 block
//   HALF=2  DET only: full-resolution composite of the HALF=1 results
//   FALLBACK=1  HALF=2: march pixels whose depth differs from the representative
#include "pyramid.hlsli"

#ifndef DET
#define DET 0
#endif
#ifndef FAR
#define FAR 1
#endif
#ifndef SKIP0
#define SKIP0 0
#endif
#ifndef HALF
#define HALF 0
#endif
#ifndef FALLBACK
#define FALLBACK 1
#endif

RWTexture2D<float> g_Output : register(u0);
#if DET
// [0, w*h): near owner entries; [w*h, ...): half-resolution far results (1 = shadowed).
RWStructuredBuffer<uint> g_Owner : register(u1);
#define OWNER_EMPTY 0xFFFFFFFFu
#endif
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

// True if any sample of the receiver's ray in [g_FirstStep, g_LastStep] occludes it.
bool March(int2 xy, float receiver, out uint4 counters)
{
    counters = uint4(0, 0, 0, 0);
    Ray r;
    r.origin = float2(xy) + 0.5;
    const float2 toLight = g_FarLight.xy - r.origin * g_FarLight.w;
    const float major = max(abs(toLight.x), abs(toLight.y));
    if (major < 1e-6)
        return false;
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

    counters = uint4(visits, rejects, leaves, fallbacks);
    return shadowed;
}

#if DET
float NearValue(uint owner) { return owner == OWNER_EMPTY ? 1.0 : float(owner & 0xFFu) / 255.0; }
uint OwnerIndex(int2 xy) { return uint(xy.y) * uint(g_Size.x) + uint(xy.x); }

// Nearest (largest reversed-Z) valid texel of the 2x2 block; ties keep the lowest
// (y, x). needed: some valid member could still be changed by a far result.
int2 Representative(int2 block, out float depth, out bool needed)
{
    int2 best = block * 2;
    depth = 0;
    needed = false;
    [unroll] for (int i = 0; i < 4; i++)
    {
        const int2 q = block * 2 + int2(i & 1, i >> 1);
        if (any(q >= g_Size))
            continue;
        const float d = g_Depth.Load(int3(q, 0));
        if (d <= 0)
            continue;
#if HALF == 1
        needed = needed || !SKIP0 || (g_Owner[OwnerIndex(q)] & 0xFFu) != 0;
#endif
        if (d > depth)
        {
            depth = d;
            best = q;
        }
    }
    return best;
}

uint HalfIndex(int2 block) { return uint(g_Size.x) * uint(g_Size.y) + uint(block.y) * uint((g_Size.x + 1) / 2) + uint(block.x); }
#endif

[WaveSize(32)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 xy = int2(id.xy);
    uint4 counters = uint4(0, 0, 0, 0);
#if HALF == 1
    if (any(xy >= (g_Size + 1) / 2))
        return;
    float depth;
    bool needed;
    const int2 rep = Representative(xy, depth, needed);
    g_Owner[HalfIndex(xy)] = needed && March(rep, depth, counters) ? 1 : 0;
#elif DET
    if (any(xy >= g_Size))
        return;
    const uint index = OwnerIndex(xy);
    float value = NearValue(g_Owner[index]);
    g_Owner[index] = OWNER_EMPTY;
#if FAR
    const float receiver = g_Depth.Load(int3(xy, 0));
    if (receiver > 0 && !(SKIP0 && value == 0.0))
    {
        bool shadowed;
#if HALF == 2
        float repDepth;
        bool needed;
        Representative(xy >> 1, repDepth, needed);
        if (!FALLBACK || abs(receiver - repDepth) <= g_Tau * max(receiver, repDepth))
            shadowed = g_Owner[HalfIndex(xy >> 1)] != 0;
        else
            shadowed = March(xy, receiver, counters);
#else
        shadowed = March(xy, receiver, counters);
#endif
        if (shadowed)
            value = 0.0;
    }
#endif
    g_Output[xy] = value;
#else
    if (any(xy >= g_Size))
        return;
    const float receiver = g_Depth.Load(int3(xy, 0));
    if (receiver <= 0)
        return;
    if (March(xy, receiver, counters))
        g_Output[xy] = 0.0;
#if DIAG
    const uint base = (uint(xy.y) * uint(g_Size.x) + uint(xy.x)) * 4;
    g_Diag[base + 0] = counters.x;
    g_Diag[base + 1] = counters.y;
    g_Diag[base + 2] = counters.z;
    g_Diag[base + 3] = counters.w;
#endif
#endif
}
