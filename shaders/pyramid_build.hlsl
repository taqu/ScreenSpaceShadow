#include "pyramid.hlsli"

[WaveSize(32)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 cell = int2(id.xy);
    const int2 size = LevelSize(g_Level);
    if (any(cell >= size))
        return;
    const int2 childSize = LevelSize(g_Level - 1);
    const uint childOffset = g_Level > 1 ? LevelOffset(g_Level - 1) : 0;
    float2 bounds = float2(1.0, 0.0);
    [unroll] for (int i = 0; i < 4; i++)
    {
        const int2 c = cell * 2 + int2(i & 1, i >> 1);
        if (any(c >= childSize))
            continue;
        float2 v;
        if (g_Level == 1)
            v = g_Depth.Load(int3(c, 0)).xx;
        else
            v = g_Pyramid[childOffset + uint(c.y) * uint(childSize.x) + uint(c.x)];
        bounds = float2(min(bounds.x, v.x), max(bounds.y, v.y));
    }
    g_Pyramid[LevelOffset(g_Level) + uint(cell.y) * uint(size.x) + uint(cell.x)] = bounds;
}
