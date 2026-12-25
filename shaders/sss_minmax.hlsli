// Derived from bend_sss_gpu.h WriteScreenSpaceShadow()
// Copyright 2023 Sony Interactive Entertainment, Apache License 2.0.
// Modifications: wave-local 1D min/max block rejection and diagnostics.
// Sample layout, fetch sharing, predicate, accumulation and output are unchanged.
//
// Rejection proof: every accumulator starts at 1 and only takes
// min(acc, |start - d*scale| + fade), fade >= 0. A sample with
// |start - d*scale| >= 1 is therefore neutral. For a fixed scale, d*scale is
// monotonic in d, so [min(d)*scale, max(d)*scale] (either order) encloses all
// candidate products. NaN samples are neutral (min() discards NaN). The margin
// covers contraction (FMA) differences between the bound test and evaluation.

#if BLOCK_SIZE > 0
#define TOTAL_ENTRIES (READ_COUNT * WAVE_SIZE)
#define NUM_BLOCKS (TOTAL_ENTRIES / BLOCK_SIZE)
#define NUM_CHUNKS ((SAMPLE_COUNT + BLOCK_SIZE - 1) / BLOCK_SIZE)
groupshared float BlockMin[NUM_BLOCKS];
groupshared float BlockMax[NUM_BLOCKS];

bool RejectBounds(float boundMin, float boundMax, float start, float scale)
{
    float a = boundMin * scale;
    float b = boundMax * scale;
    float lo = min(a, b);
    float hi = max(a, b);
    float margin = 4.8e-7 * (abs(start) + max(abs(a), abs(b)));
    return (start - hi >= 1.0 + margin) || (start - lo <= -(1.0 + margin));
}
#endif

#if DETERMINISTIC
// Ownership over the stores that actually happen: the lowest writer slot wins. Slots
// are unique per thread (< 2^24, checked on the CPU), so the value bits never decide.
RWStructuredBuffer<uint> g_Owner : register(u1);
#endif

#if OWNED
#include "ownership.hlsli"
#endif

#if DIAG
// Every thread records its own result in a slot that is unique and deterministic
// (dispatch, group, thread). Several threads may write the same pixel (upstream
// behaviour), so the mask itself is not reproducible but the writer records are.
// DIAG=1: counters, exhaustive evaluation. DIAG=2: records only, production traversal.
RWStructuredBuffer<uint2> g_Writers : register(u2); // pixel index + 1 (0: none), result bits
#endif
#if DIAG == 1
// Per pixel: writes, evaluated samples (by the production traversal), contributing
// samples, block queries, lane rejections, violations (contributing sample that was
// rejected or would be skipped), wave-unanimous rejections.
#define DIAG_STRIDE 7
RWStructuredBuffer<uint> g_Diag : register(u1);
#endif

void WriteShadowVariant(DispatchParameters inParameters, int3 inGroupID, int inGroupThreadID)
{
    float2 xy_delta;
    float2 pixel_xy;
    float pixel_distance;
    bool x_axis_major;

    ComputeWavefrontExtents(inParameters, inGroupID, inGroupThreadID, xy_delta, pixel_xy, pixel_distance, x_axis_major);

    float sampling_depth[READ_COUNT];
    float shadowing_depth[READ_COUNT];
    float depth_thickness_scale[READ_COUNT];
    float sample_distance[READ_COUNT];

    const float direction = -inParameters.LightCoordinate.w;
    const float z_sign = inParameters.NearDepthValue > inParameters.FarDepthValue ? -1 : +1;

    int i;
    bool is_edge = false;
    bool skip_pixel = false;
#if ADAPT
    float receiver_step = 0; // relative depth difference across the ray at the receiver
#endif
    float2 write_xy = floor(pixel_xy);

    [unroll] for (i = 0; i < READ_COUNT; i++)
    {
        float2 read_xy = floor(pixel_xy);
        float minor_axis = x_axis_major ? pixel_xy.y : pixel_xy.x;

        const float edge_skip = 1e20;

        float2 depths;
        float bilinear = frac(minor_axis) - 0.5;

        read_xy += 0.5;

        float bias = bilinear > 0 ? 1 : -1;
        float2 offset_xy = float2(x_axis_major ? 0 : bias, x_axis_major ? bias : 0);

        depths.x = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, read_xy * inParameters.InvDepthTextureSize, 0);
        depths.y = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, (read_xy + offset_xy) * inParameters.InvDepthTextureSize, 0);

        depth_thickness_scale[i] = abs(inParameters.FarDepthValue - depths.x);

        bool use_point_filter = abs(depths.x - depths.y) > depth_thickness_scale[i] * inParameters.BilinearThreshold;

        if (i == 0) is_edge = use_point_filter;
#if ADAPT
        if (i == 0 && !use_point_filter)
            receiver_step = abs(depths.x - depths.y) / max(depth_thickness_scale[0], 1e-6);
#endif

        if (inParameters.BilinearSamplingOffsetMode)
        {
            bilinear = use_point_filter ? 0 : bilinear;
            sampling_depth[i] = lerp(depths.x, depths.y, abs(bilinear));
            shadowing_depth[i] = (inParameters.IgnoreEdgePixels && use_point_filter) ? edge_skip : sampling_depth[i];
        }
        else
        {
            sampling_depth[i] = depths.x;
            float edge_depth = inParameters.IgnoreEdgePixels ? edge_skip : depths.x;
            float shadow_depth = depths.x + abs(depths.x - depths.y) * z_sign;
            shadowing_depth[i] = use_point_filter ? edge_depth : shadow_depth;
        }

        sample_distance[i] = pixel_distance + (WAVE_SIZE * i) * direction;

        pixel_xy += xy_delta * direction;
    }

    if (inParameters.UseEarlyOut)
    {
        skip_pixel = EarlyOutPixel(inParameters, (int2)write_xy, sampling_depth[0]);

        bool early_out = WaveActiveAnyTrue(!skip_pixel) == false;

        if (WaveGetLaneCount() == WAVE_SIZE)
        {
            if (early_out == true)
                return;
        }
        else
        {
            LdsEarlyOut = true;

            GroupMemoryBarrierWithGroupSync();

            [branch] if (early_out == false)
                LdsEarlyOut = false;

            GroupMemoryBarrierWithGroupSync();

            [branch] if (LdsEarlyOut)
                return;
        }
    }

    [unroll] for (i = 0; i < READ_COUNT; i++)
    {
        float stored_depth = (shadowing_depth[i] - inParameters.LightCoordinate.z) / sample_distance[i];

        if (i != 0)
        {
            stored_depth = sample_distance[i] > 0 ? stored_depth : 1e10;
        }

        int idx = (i * WAVE_SIZE) + inGroupThreadID;
        DepthData[idx] = stored_depth;
    }

    GroupMemoryBarrierWithGroupSync();

#if BLOCK_SIZE > 0
    // Every thread of the group reaches both barriers (uniform control flow).
    [loop] for (uint block = uint(inGroupThreadID); block < NUM_BLOCKS; block += WAVE_SIZE)
    {
        float blockMin = DepthData[block * BLOCK_SIZE];
        float blockMax = blockMin;
        [unroll] for (uint j = 1; j < BLOCK_SIZE; j++)
        {
            float v = DepthData[block * BLOCK_SIZE + j];
            blockMin = min(blockMin, v);
            blockMax = max(blockMax, v);
        }
        BlockMin[block] = blockMin;
        BlockMax[block] = blockMax;
    }

    GroupMemoryBarrierWithGroupSync();
#endif

    if (skip_pixel)
        return;

    float start_depth = sampling_depth[0];
#if ADAPT
    // Lift the receiver toward the camera (reversed-Z) by a bounded amount that grows
    // with the local depth step. Applied before the block test, so skipping stays exact.
    start_depth *= 1.0 + min(g_BiasConstant + g_BiasSlope * receiver_step, g_BiasMax);
#endif

    start_depth = (start_depth - inParameters.LightCoordinate.z) / sample_distance[0];

    int sample_index = inGroupThreadID + 1;

    float4 shadow_value = 1;
    float hard_shadow = 1;

    float depth_scale = min(sample_distance[0] + direction, 1.0 / inParameters.SurfaceThickness) * sample_distance[0] / depth_thickness_scale[0];

    start_depth = start_depth * depth_scale - z_sign;

#if DIAG == 1
    uint evaluated = 0, contributing = 0, queries = 0, rejected = 0, violations = 0, waveRejected = 0;
#endif

#if BLOCK_SIZE == 0
    [unroll] for (i = 0; i < SAMPLE_COUNT; i++)
    {
        float depth_delta = abs(start_depth - DepthData[sample_index + i] * depth_scale);
#if DIAG == 1
        evaluated++;
        contributing += depth_delta < 1.0 ? 1 : 0;
#endif
        if (i < HARD_SHADOW_SAMPLES)
        {
            hard_shadow = min(hard_shadow, depth_delta);
        }
        else if (i < SAMPLE_COUNT - FADE_OUT_SAMPLES)
        {
            shadow_value[i & 3] = min(shadow_value[i & 3], depth_delta);
        }
        else
        {
            const float fade_out = (float)(i + 1 - (SAMPLE_COUNT - FADE_OUT_SAMPLES)) / (float)(FADE_OUT_SAMPLES + 1) * 0.75;
            shadow_value[i & 3] = min(shadow_value[i & 3], depth_delta + fade_out);
        }
    }
#else
    [unroll] for (int chunk = 0; chunk < NUM_CHUNKS; chunk++)
    {
        // A chunk of the lane's samples overlaps at most two aligned blocks.
        const int first = chunk * BLOCK_SIZE;
        const int last = min(first + BLOCK_SIZE, SAMPLE_COUNT) - 1;
        const uint b0 = uint(sample_index + first) / BLOCK_SIZE;
        const uint b1 = uint(sample_index + last) / BLOCK_SIZE;
        const float boundMin = min(BlockMin[b0], BlockMin[b1]);
        const float boundMax = max(BlockMax[b0], BlockMax[b1]);
        const bool reject = RejectBounds(boundMin, boundMax, start_depth, depth_scale);
#if DIAG == 1
        // Diagnostics evaluate every sample to prove the decision is safe.
        queries++;
        rejected += reject ? 1 : 0;
        waveRejected += WaveActiveAllTrue(reject) ? 1 : 0;
#if COHERENT
        const bool productionTraverse = WaveActiveAnyTrue(!reject);
#else
        const bool productionTraverse = !reject;
#endif
        const bool traverse = true;
#elif COHERENT
        const bool traverse = WaveActiveAnyTrue(!reject);
#else
        const bool traverse = !reject;
#endif
        [branch] if (traverse)
        {
            [unroll] for (int m = 0; m < BLOCK_SIZE; m++)
            {
                const int s = first + m;
                if (s < SAMPLE_COUNT)
                {
                    float depth_delta = abs(start_depth - DepthData[sample_index + s] * depth_scale);
#if DIAG == 1
                    evaluated += productionTraverse ? 1 : 0;
                    contributing += depth_delta < 1.0 ? 1 : 0;
                    violations += ((reject || !productionTraverse) && depth_delta < 1.0) ? 1 : 0;
#endif
                    if (s < HARD_SHADOW_SAMPLES)
                    {
                        hard_shadow = min(hard_shadow, depth_delta);
                    }
                    else if (s < SAMPLE_COUNT - FADE_OUT_SAMPLES)
                    {
                        shadow_value[s & 3] = min(shadow_value[s & 3], depth_delta);
                    }
                    else
                    {
                        const float fade_out = (float)(s + 1 - (SAMPLE_COUNT - FADE_OUT_SAMPLES)) / (float)(FADE_OUT_SAMPLES + 1) * 0.75;
                        shadow_value[s & 3] = min(shadow_value[s & 3], depth_delta + fade_out);
                    }
                }
            }
        }
    }
#endif

    shadow_value = saturate(shadow_value * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));
    hard_shadow = saturate(hard_shadow * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));

    float result = dot(shadow_value, 0.25);
    result = min(hard_shadow, result);

#if DETERMINISTIC
    const int2 store = (int2)write_xy;
    // Root UAVs have no bounds checking: off-screen stores must be dropped here.
    if (all(store >= 0) && all(store < g_Size))
    {
        const uint writer = g_WriterBase
            + ((uint(inGroupID.z) * g_GroupsY + uint(inGroupID.y)) * g_GroupsX + uint(inGroupID.x)) * WAVE_SIZE
            + uint(inGroupThreadID);
        InterlockedMin(g_Owner[uint(store.y) * uint(g_Size.x) + uint(store.x)],
                       (writer << 8) | uint(saturate(result) * 255.0 + 0.5));
    }
#elif OWNED
    // All lanes did the shared loads and barriers above; only the store is gated.
    const int2 ringPoint = RingPoint(inGroupID);
    const int threadStep = inGroupThreadID ^ (inParameters.LightCoordinate.w > 0 ? 0 : WAVE_SIZE - 1);
    const int2 ownedXY = OwnedPixel(ringPoint, threadStep);
    const bool stores = all(ownedXY >= 0) && all(ownedXY < g_Size) && Owns(ringPoint, threadStep, ownedXY);
    if (stores)
        inParameters.OutputTexture[ownedXY] = result;
#else
    inParameters.OutputTexture[(int2)write_xy] = result;
#endif

#if DIAG
#if OWNED
    const int2 xy = ownedXY;
#else
    const int2 xy = (int2)write_xy;
#endif
    const bool inside = all(xy >= 0) && all(xy < g_Size);
    const uint pixel = inside ? uint(xy.y) * uint(g_Size.x) + uint(xy.x) : 0;
    const uint slot = g_WriterBase
        + ((uint(inGroupID.z) * g_GroupsY + uint(inGroupID.y)) * g_GroupsX + uint(inGroupID.x)) * WAVE_SIZE
        + uint(inGroupThreadID);
#if OWNED
    const bool recorded = stores;
#else
    const bool recorded = inside;
#endif
    g_Writers[slot] = uint2(recorded ? pixel + 1 : 0, recorded ? asuint(result) : 0);
#endif
#if DIAG == 1
    if (inside)
    {
        const uint base = pixel * DIAG_STRIDE;
        InterlockedAdd(g_Diag[base + 0], 1);
        InterlockedMax(g_Diag[base + 1], evaluated);
        InterlockedMax(g_Diag[base + 2], contributing);
        InterlockedMax(g_Diag[base + 3], queries);
        InterlockedMax(g_Diag[base + 4], rejected);
        InterlockedAdd(g_Diag[base + 5], violations);
        InterlockedMax(g_Diag[base + 6], waveRejected);
    }
#endif
}
