// Reprojected shadow history. Static-geometry reprojection from camera transforms
// only (no motion vectors); moving objects are handled by depth rejection and, with
// CLAMP=1, by clamping history to the current 3x3 neighbourhood.
cbuffer TemporalParams : register(b0)
{
    row_major float4x4 g_Reproject; // (ndc.xy, device depth, 1) -> previous clip
    int2 g_Size;
    float g_Alpha;          // weight of the current frame
    float g_DepthTolerance; // relative device-depth difference
    uint g_Reset;           // 1: history invalid
};

Texture2D<float> g_Depth : register(t0);
RWTexture2D<float> g_Mask : register(u0);              // current spatial mask (read only)
RWStructuredBuffer<float2> g_Current : register(u1);   // (visibility, device depth)
RWStructuredBuffer<float2> g_Previous : register(u2);

[WaveSize(32)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 xy = int2(id.xy);
    if (any(xy >= g_Size))
        return;
    const uint index = uint(xy.y) * uint(g_Size.x) + uint(xy.x);
    const float depth = g_Depth.Load(int3(xy, 0));
    const float current = g_Mask[xy];
    float result = current;

    if (g_Reset == 0 && depth > 0)
    {
        const float2 uv = (float2(xy) + 0.5) / float2(g_Size);
        const float4 clip = mul(float4(uv.x * 2 - 1, 1 - uv.y * 2, depth, 1), g_Reproject);
        if (clip.w > 0)
        {
            const float3 prev = clip.xyz / clip.w;
            const float2 pp = float2(prev.x * 0.5 + 0.5, 0.5 - prev.y * 0.5) * float2(g_Size) - 0.5;
            const int2 base = int2(floor(pp));
            const float2 f = pp - float2(base);
            float sum = 0, weight = 0;
            [unroll] for (int i = 0; i < 4; i++)
            {
                const int2 q = base + int2(i & 1, i >> 1);
                if (any(q < 0) || any(q >= g_Size))
                    continue;
                const float2 h = g_Previous[uint(q.y) * uint(g_Size.x) + uint(q.x)];
                if (abs(h.y - prev.z) > g_DepthTolerance * prev.z)
                    continue; // disocclusion or another surface
                const float w = ((i & 1) ? f.x : 1 - f.x) * ((i >> 1) ? f.y : 1 - f.y);
                sum += h.x * w;
                weight += w;
            }
            if (weight > 0.25)
            {
                float history = sum / weight;
#if CLAMP
                float lo = current, hi = current;
                [unroll] for (int y = -1; y <= 1; y++)
                    [unroll] for (int x = -1; x <= 1; x++)
                    {
                        const float v = g_Mask[clamp(xy + int2(x, y), int2(0, 0), g_Size - 1)];
                        lo = min(lo, v);
                        hi = max(hi, v);
                    }
                history = clamp(history, lo, hi);
#endif
                result = lerp(history, current, g_Alpha);
            }
        }
    }
    g_Current[index] = float2(result, depth);
}
