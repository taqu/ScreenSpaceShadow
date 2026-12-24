// Shared resource bindings for all shadow kernels.
#ifndef COMMON_HLSLI
#define COMMON_HLSLI

cbuffer Params : register(b0)
{
    float4 g_LightCoordinate;
    int2 g_WaveOffset;
    float g_FarDepth;
    float g_NearDepth;
    float2 g_InvDepthSize;
    float g_SurfaceThickness;
    float g_BilinearThreshold;
    float g_ShadowContrast;
    uint g_Flags; // 1: early out, 2: ignore edge pixels, 4: bilinear offset mode
    int2 g_Size;
    uint g_WriterBase; // diagnostics: first writer slot of this dispatch
    uint g_GroupsX;
    uint g_GroupsY;
    float g_BiasConstant; // ADAPT: receiver bias, fraction of device depth
    float g_BiasSlope;    // ADAPT: additional bias per relative depth step
    float g_BiasMax;
};

Texture2D<float> g_Depth : register(t0);
RWTexture2D<float> g_Output : register(u0);
SamplerState g_Border : register(s0); // point, border = far depth (0, reversed-Z)

#endif
