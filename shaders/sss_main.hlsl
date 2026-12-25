// Entry point for every variant. Compile-time options:
//   SAMPLE_COUNT   shadow samples per pixel
//   UPSTREAM=1     call the unmodified Bend WriteScreenSpaceShadow()
//   REQUIRE_WAVE32 force a 32-lane hardware wave
//   BLOCK_SIZE     0 (none) or 4/8/16: wave-local 1D min/max block rejection
//   COHERENT=1     uniform per-wave block decision (WaveActiveAnyTrue)
//   DIAG=1         write per-pixel counters (never used for timing)
#define WAVE_SIZE 64 // logical sharing width; NOT the hardware wave width
#define HARD_SHADOW_SAMPLES 4
#define FADE_OUT_SAMPLES 8

#ifndef UPSTREAM
#define UPSTREAM 0
#endif
#ifndef REQUIRE_WAVE32
#define REQUIRE_WAVE32 0
#endif
#ifndef BLOCK_SIZE
#define BLOCK_SIZE 0
#endif
#ifndef COHERENT
#define COHERENT 0
#endif
#ifndef ADAPT
#define ADAPT 0
#endif
#ifndef DETERMINISTIC
#define DETERMINISTIC 0
#endif
#ifndef OWNED
#define OWNED 0
#endif
#ifndef DIAG
#define DIAG 0
#endif

#include "../third_party/bend_sss/bend_sss_gpu.h"
#include "common.hlsli"

#if !UPSTREAM
#include "sss_minmax.hlsli"
#endif

#if REQUIRE_WAVE32
[WaveSize(32)]
#endif
[numthreads(WAVE_SIZE, 1, 1)]
void main(uint3 groupId : SV_GroupID, uint threadId : SV_GroupThreadID)
{
    DispatchParameters p;
    p.SetDefaults();
    p.SurfaceThickness = g_SurfaceThickness;
    p.BilinearThreshold = g_BilinearThreshold;
    p.ShadowContrast = g_ShadowContrast;
    p.UseEarlyOut = (g_Flags & 1) != 0;
    p.IgnoreEdgePixels = (g_Flags & 2) != 0;
    p.BilinearSamplingOffsetMode = (g_Flags & 4) != 0;
    p.LightCoordinate = g_LightCoordinate;
    p.WaveOffset = g_WaveOffset;
    p.FarDepthValue = g_FarDepth;
    p.NearDepthValue = g_NearDepth;
    p.InvDepthTextureSize = g_InvDepthSize;
    p.DepthTexture = g_Depth;
    p.OutputTexture = g_Output;
    p.PointBorderSampler = g_Border;

#if UPSTREAM
    WriteScreenSpaceShadow(p, int3(groupId), int(threadId));
#else
    WriteShadowVariant(p, int3(groupId), int(threadId));
#endif
}
