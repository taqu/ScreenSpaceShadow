// Min/max depth pyramid in a buffer. Level 0 is the depth texture itself; level L
// has ceil(size / 2^L) cells and covers every valid texel (odd sizes included).
// Depth is finite reversed-Z in [0, 1]; background is 0 (farthest), so it needs no
// special case: min/max stay conservative.
#ifndef PYRAMID_HLSLI
#define PYRAMID_HLSLI

cbuffer FarParams : register(b0)
{
    float4 g_FarLight;   // homogeneous light in pixel units: (x, y, device z, w)
    float g_Thickness;   // occluder thickness, fraction of the sample's device depth
    float g_Bias;        // receiver bias, fraction of the sample's device depth
    uint g_FirstStep;    // first ray step (pixels along the major axis)
    uint g_LastStep;     // configured reach
    int2 g_Size;
    uint g_Level;        // level being built
    uint g_MaxLevel;     // coarsest level used by traversal
    float g_Tau;         // half-resolution far: relative device-depth tolerance
};

Texture2D<float> g_Depth : register(t0);
RWStructuredBuffer<float2> g_Pyramid : register(u2); // (min, max)

int2 LevelSize(uint level) { return (g_Size + ((1u << level) - 1u)) >> level; }

uint LevelOffset(uint level)
{
    uint offset = 0;
    [loop] for (uint l = 1; l < level; l++)
    {
        const int2 s = LevelSize(l);
        offset += uint(s.x) * uint(s.y);
    }
    return offset;
}
#endif
