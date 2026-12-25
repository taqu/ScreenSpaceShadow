// One-time initialisation of the deterministic-output owner buffer. Later frames are
// reset by the composite pass as it consumes each entry.
#include "pyramid.hlsli"

RWStructuredBuffer<uint> g_Owner : register(u1);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (all(int2(id.xy) < g_Size))
        g_Owner[uint(id.y) * uint(g_Size.x) + id.x] = 0xFFFFFFFFu;
}
