// ScreenSpaceShadows.hlsl - screen space directional shadows, single-file production shader.
//
// Derived from "Bend Studio Screen Space Shadows" (bend_sss_gpu.h),
// Copyright 2023 Sony Interactive Entertainment, licensed under the Apache License 2.0
// (http://www.apache.org/licenses/LICENSE-2.0). Section 2 below is the upstream file, unmodified
// apart from the removed "#pragma once", the tighter READ_COUNT and the blocks under SSS_* macros. Sections 1, 3 and 4 are modifications and additions
// (Copyright 2026 taqu): configuration, wave-local 1D min/max block rejection and the entry point.
//
// Compile-time configuration (nothing else is supported):
//   SSS_SAMPLE_COUNT  12..63 (short), 128 or 256
//   SSS_USE_MINMAX    0 (original traversal, default) or 1 (only with 128 or 256, Wave32)
//   SSS_PARALLEL      0 (default) or 1: light at infinity on screen (clip w == 0)
//   SSS_OWNED         0 (default) or 1: one writer per pixel for finite lights (Int64)
//   SSS_ENABLE_JITTER 0 (default) or 1: stateless depth jitter
//
//   dxc -T cs_6_0 -E main -O3 -D SSS_SAMPLE_COUNT=60  ScreenSpaceShadows.hlsl
//   dxc -T cs_6_6 -E main -O3 -D SSS_SAMPLE_COUNT=128 -D SSS_USE_MINMAX=1 ScreenSpaceShadows.hlsl
//
// Dispatch with the unmodified Bend CPU dispatch list (bend_sss_cpu.h, wave size 64).
// Output: 1 = lit, 0 = shadowed. Depth convention comes from g_FarDepth / g_NearDepth; only
// reversed-Z (far 0, near 1) is validated.

// ---------------------------------------------------------------- 1. configuration

#ifndef SSS_SAMPLE_COUNT
#error SSS_SAMPLE_COUNT must be defined: 12..63, 128 or 256
#endif
#ifndef SSS_USE_MINMAX
#define SSS_USE_MINMAX 0
#endif

#ifndef SSS_PARALLEL
#define SSS_PARALLEL 0
#endif
#ifndef SSS_OWNED
#define SSS_OWNED 0
#endif
#ifndef SSS_ENABLE_JITTER
#define SSS_ENABLE_JITTER 0
#endif
#if (SSS_PARALLEL != 0 && SSS_PARALLEL != 1) || (SSS_OWNED != 0 && SSS_OWNED != 1) || (SSS_ENABLE_JITTER != 0 && SSS_ENABLE_JITTER != 1)
#error SSS_PARALLEL, SSS_OWNED and SSS_ENABLE_JITTER must be 0 or 1
#endif
#if SSS_PARALLEL && SSS_OWNED
#error The parallel path already has one writer per pixel: do not define SSS_OWNED with SSS_PARALLEL
#endif

// SSS_TEST_COUNTS admits the sample-count experiments (127, 255); not a product configuration.
#if defined(SSS_TEST_COUNTS) && (SSS_SAMPLE_COUNT == 127 || SSS_SAMPLE_COUNT == 255)
#elif !((SSS_SAMPLE_COUNT >= 12 && SSS_SAMPLE_COUNT <= 63) || SSS_SAMPLE_COUNT == 128 || SSS_SAMPLE_COUNT == 256)
#error Unsupported SSS_SAMPLE_COUNT: use 12..63, 128 or 256
#endif
#if SSS_USE_MINMAX != 0 && SSS_USE_MINMAX != 1
#error SSS_USE_MINMAX must be 0 or 1
#endif
#if SSS_USE_MINMAX && SSS_SAMPLE_COUNT < 127
#error SSS_USE_MINMAX is only supported with SSS_SAMPLE_COUNT 128 or 256
#endif

#define SAMPLE_COUNT SSS_SAMPLE_COUNT
#define WAVE_SIZE 64 // logical sharing width; NOT the hardware wave width
#define HARD_SHADOW_SAMPLES 4
#define FADE_OUT_SAMPLES 8

// ---------------------------------------------------------------- 1b. optional helpers

// Test hook: a test wrapper may replace it to count stores. fetched is the receiver texel read.
#ifndef SSS_STORE
#define SSS_STORE(pixel, fetched, value) inParameters.OutputTexture[pixel] = value
#endif

#if SSS_ENABLE_JITTER
// Stateless per-pixel, per-frame noise in [-0.5, 0.5).
float SssJitterNoise(int2 pixel, uint frameIndex)
{
    uint h = uint(pixel.x) * 0x9E3779B1u ^ uint(pixel.y) * 0x85EBCA77u ^ frameIndex * 0xC2B2AE3Du;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return float(h >> 8) * (1.0 / 16777216.0) - 0.5;
}
#endif

#if SSS_OWNED
// One writer per pixel without atomics (docs/phase7_1_design.md). Every thread lies on a ray
// through a ring point P of Chebyshev radius 64k around floor(light); step s reaches major-axis
// distance M - s. The geometry is exact integer arithmetic (light snapped down to 1/1024 pixel),
// so a neighbour's pixel recomputed here is what that neighbour computes for itself.
// Supported for |light| <= 2^20 pixels; the host enforces the range.
#define SSS_LIGHT_ONE 1024

// Upstream's ring point for this thread (same integer code as ComputeWavefrontExtents).
int2 SssRingPoint(int3 groupId, int2 waveOffset)
{
    int2 xy = groupId.yz * WAVE_SIZE + waveOffset;
    const int2 sign_xy = sign(xy);
    const bool horizontal = abs(xy.x + sign_xy.y) < abs(xy.y - sign_xy.x);
    const int2 axis = horizontal ? int2(sign_xy.y, 0) : int2(0, -sign_xy.x);
    return axis * groupId.x + xy;
}

// Pixel of step s on ray P, and the minor-axis position inside it.
int2 SssOwnedPixel(int2 lightFixed, int2 P, int s, out float fraction)
{
    const int2 base = lightFixed >> 10; // floor(light)
    const bool xMajor = abs(P.x) > abs(P.y);
    const int major = xMajor ? P.x : P.y;
    const int M = abs(major);
    const int majorBase = xMajor ? base.x : base.y;
    int frac_ = (xMajor ? lightFixed.x : lightFixed.y) - (majorBase * SSS_LIGHT_ONE + SSS_LIGHT_ONE / 2);
    frac_ = major > 0 ? -frac_ : frac_;
    const int D = M * SSS_LIGHT_ONE + frac_; // major distance from the ring point to the light

    const int minorStart = (xMajor ? P.y : P.x) + (xMajor ? base.y : base.x);
    const int delta = (xMajor ? lightFixed.y : lightFixed.x) - (minorStart * SSS_LIGHT_ONE + SSS_LIGHT_ONE / 2);
    // offset = floor(0.5 + delta * s / D). Away from an integer the float floor is exact;
    // near one it is settled in integers.
    const float estimate = 0.5 + float(delta) * float(s) / float(D);
    int k = int(floor(estimate));
    [branch] if (abs(estimate - round(estimate)) < 1e-3)
    {
        const int64_t num = int64_t(2 * s) * delta + D;
        const int64_t den = int64_t(2) * D;
        k = int(round(estimate));
        k -= int64_t(k) * den > num ? 1 : 0;
    }
    fraction = clamp(estimate - float(k), 0.0, 0.999);

    const int m = majorBase + (major > 0 ? M - s : s - M);
    return xMajor ? int2(m, minorStart + k) : int2(minorStart + k, m);
}

bool SssOwns(int2 lightFixed, int2 P, int s, int2 q)
{
    if (all(P == 0))
        return false;
    const bool xMajor = abs(P.x) > abs(P.y);
    float unused;

    // 1. Yield to the previous ray of the same ring and orientation.
    const int2 prev = P - (xMajor ? int2(0, 1) : int2(1, 0));
    const bool samePart = xMajor ? abs(P.x) > abs(prev.y) : abs(prev.x) <= abs(P.y);
    if (samePart && all(SssOwnedPixel(lightFixed, prev, s, unused) == q))
        return false;
    // 2. Seam: a y-major thread yields wherever an x-major ray reaches the pixel.
    const int dx = q.x - (lightFixed.x >> 10);
    if (!xMajor && dx != 0)
    {
        const int d = abs(dx);
        const int m = (d + WAVE_SIZE - 1) / WAVE_SIZE * WAVE_SIZE;
        const int side = dx > 0 ? m : -m;
        const int a = SssOwnedPixel(lightFixed, int2(side, -(m - 1)), m - d, unused).y;
        const int b = SssOwnedPixel(lightFixed, int2(side, m - 1), m - d, unused).y;
        if (q.y >= min(a, b) && q.y <= max(a, b))
            return false;
    }
    return true;
}
#endif // SSS_OWNED

// ---------------------------------------------------------------- 2. upstream Bend Studio code

// Copyright 2023 Sony Interactive Entertainment.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// If you have feedback, or found this code useful, we'd love to hear from you.
// https://www.bendstudio.com
// https://www.twitter.com/bendstudio
// 
// We are *always* looking for talented graphics and technical programmers!
// https://www.bendstudio.com/careers


// Common screen space shadow projection code (GPU):
//--------------------------------------------------------------

// The main shadow generation function is WriteScreenSpaceShadow(), it will read a depth texture, and write to a shadow texture
// This code is setup to target DX12 DXC shader compiler, but has also been tested on PS5 with appropriate API remapping. 
// It can compile to DX11, but requires some modifications (e.g., early-out's use of wave intrinsics is not supported in DX11).
// Note; you can customize the 'EarlyOutPixel' function to perform custom early-out logic to optimize this shader.

// The following Macros must be defined in the compute shader file before including this header:
//		
//		
//		#define WAVE_SIZE 64						// Wavefront size of the compute shader running this code. 
//													// numthreads[WAVE_SIZE, 1, 1]
//													// Only tested with 64.
//		
//		#define SAMPLE_COUNT 60						// Number of shadow samples per-pixel.
//													// Determines overall cost, as this value controls the length of the shadow (in pixels).
//													// The number of texture-reads performed per-thread will be (SAMPLE_COUNT / WAVE_SIZE + 2) * 2.
//													// Recommended starting value is 60 (This would be 4 reads per thread if WAVE_SIZE is 64). A value of 64 would require 6 reads.
//		
//		// Not all shadow samples are treated the same:
//		//	The bulk of samples will average together in to groups of 4, to produce a slightly smoothed result (so one sample cannot fully show the pixel)
//		//	However, the samples very close to the start pixel can optionally be forced to disable this averaging, so a single sample can fully shadow the pixel (HardShadowSamples)
//		//	Plus, a number of the last (most distant) samples can (for a small cost) apply a fade-out effect to soften a hash shadow cutoff (FadeOutSamples)
//		
//		#define HARD_SHADOW_SAMPLES 4				// Number of initial shadow samples that will produce a hard shadow, and not perform sample-averaging.
//													// This trades aliasing for grounding pixels very close to the shadow caster.
//													// Recommended starting value: 4
//		
//		#define FADE_OUT_SAMPLES 8					// Number of samples that will fade out at the end of the shadow (for a minor cost).
//													// Recommended starting value: 8


#if defined(__HLSL_VERSION) || defined(__hlsl_dx_compiler)
	
	#define USE_HALF_PIXEL_OFFSET 1		// Apply a 0.5 texel offset when sampling a texture. Toggle this macro if the output shadow has odd, regular grid-like artefacts.

	// HLSL enforces that a pixel offset in a Sample() call must be a compile time constant, which isn't always required - and in some cases can give a small perf boost if used.
	#define USE_UV_PIXEL_BIAS 1			// Use Sample(uv + bias) instead of Sample(uv, bias)

#endif


// Forward declare:
// Generate the shadow
//	Call this function from a compute shader with thread dimensions: numthreads[WAVE_SIZE, 1, 1]
// 
//	(int3)	inGroupID:			Compute shader group id register (SV_GroupID)
//	(int)	inGroupThreadId:	Compute shader group thread id register (SV_GroupThreadID)
void WriteScreenSpaceShadow(struct DispatchParameters inParameters, int3 inGroupID, int inGroupThreadID);



// This is the list of runtime properties to pass to the shader
// Wherever possible, it is highly recommended to have these values be compile-time constants
struct DispatchParameters
{
	// Visual configuration:
	// These values will require manual tuning.
	// All shadow computation is performed in non-linear depth space (not in world space), so tuned value choices will depend on scene depth distribution (as determined by the Projection Matrix setup).

	float SurfaceThickness;				// This is the assumed thickness of each pixel for shadow-casting, measured as a percentage of the difference in non-linear depth between the sample and FarDepthValue.
										// Recommended starting value: 0.005 (0.5%)

	float BilinearThreshold;			// Percentage threshold for determining if the difference between two depth values represents an edge, and should not perform interpolation.
										// To tune this value, set 'DebugOutputEdgeMask' to true to visualize where edges are being detected.
										// Recommended starting value: 0.02 (2%)

	float ShadowContrast;				// A contrast boost is applied to the transition in/out of shadow.
										// Recommended starting value: 2 or 4. Values >= 1 are valid.

	bool IgnoreEdgePixels;				// If an edge is detected, the edge pixel will not contribute to the shadow.
										// If a very flat surface is being lit and rendered at an grazing angles, the edge detect may incorrectly detect multiple 'edge' pixels along that flat surface.
										// In these cases, the grazing angle of the light may subsequently produce aliasing artefacts in the shadow where these incorrect edges were detected.
										// Setting this value to true would mean that those pixels would not cast a shadow, however it can also thin out otherwise valid shadows, especially on foliage edges.
										// Recommended starting value: false, unless typical scenes have numerous large flat surfaces, in which case true.

	bool UsePrecisionOffset;			// A small offset is applied to account for an imprecise depth buffer (recommend off)


	bool BilinearSamplingOffsetMode;	// There are two modes to compute bilinear samples for shadow depth:
										// true = sampling points for pixels are offset to the wavefront shared ray, shadow depths and starting depths are the same. Can project more jagged/aliased shadow lines in some cases.
										// false = sampling points for pixels are not offset and start from pixel centers. Shadow depths are biased based on depth gradient across the current pixel bilinear sample. Has more issues in back-face / grazing areas.
										// Both modes have subtle visual differences, which may / may not exaggerate depth buffer aliasing that gets projected in to the shadow.
										// Evaluating the visual difference between each mode is recommended, then hard-coding the mode used to optimize the shader.
										// Recommended starting value: false

	// Debug views
	bool DebugOutputEdgeMask;			// Use this to visualize edges, for tuning the 'BilinearThreshold' value.
	bool DebugOutputThreadIndex;		// Debug output to visualize layout of compute threads
	bool DebugOutputWaveIndex;			// Debug output to visualize layout of compute wavefronts, useful to sanity check the Light Coordinate is being computed correctly.

	// Culling / Early out:
	float2 DepthBounds;					// Depth Bounds (min, max) for the on-screen volume of the light. Typically (0,1) for directional lights. Only used when 'UseEarlyOut' is true.

	bool UseEarlyOut;					// Set to true to early-out when depth values are not within [DepthBounds] - otherwise DepthBounds is unused
										// [Optionally customize the 'EarlyOutPixel()' function to perform your own early-out logic, e.g. skipping pixels that a shadow map indicates are already fully occluded]
										// This can dramatically reduce cost when only a small portion of the pixels need a shadow term (e.g., cull out sky pixels), however it does have some overhead (~15%) in worst-case where nothing early-outs
										// Note; Early-out is most efficient when WAVE_SIZE matches the hardware wavefront size - otherwise cross wave communication is required.


	// Set sensible starting tuning values
	void SetDefaults()
	{
		SurfaceThickness			= 0.005;
		BilinearThreshold			= 0.02;
		ShadowContrast				= 4;
		IgnoreEdgePixels			= false;
		UsePrecisionOffset			= false;
		BilinearSamplingOffsetMode	= false;
		DebugOutputEdgeMask			= false;
		DebugOutputThreadIndex		= false;
		DebugOutputWaveIndex		= false;
		DepthBounds					= float2(0,1);
		UseEarlyOut					= false;
	}

	// Runtime data returned from BuildDispatchList():
	float4 LightCoordinate;				// Values stored in DispatchList::LightCoordinate_Shader by BuildDispatchList()
	int2 WaveOffset;					// Values stored in DispatchData::WaveOffset_Shader by BuildDispatchList()

	// Renderer Specific Values:
	float FarDepthValue;				// Set to the Depth Buffer Value for the far clip plane, as determined by renderer projection matrix setup (typically 0).
	float NearDepthValue;				// Set to the Depth Buffer Value for the near clip plane, as determined by renderer projection matrix setup (typically 1).

	// Sampling data:
#if SSS_ENABLE_JITTER
	float JitterStrength;	// in units of the thickness window
	uint FrameIndex;
#endif

	float2 InvDepthTextureSize;			// Inverse of the texture dimensions for 'DepthTexture' (used to convert from pixel coordinates to UVs)
										// If 'PointBorderSampler' is an Unnormalized sampler, then this value can be hard-coded to 1.
										// The 'USE_HALF_PIXEL_OFFSET' macro might need to be defined if sampling at exact pixel coordinates isn't precise (e.g., if odd patterns appear in the shadow).

	Texture2D<float> DepthTexture;		// Depth Buffer Texture (rasterized non-linear depth)
	RWTexture2D<float> OutputTexture;	// Output screen-space shadow buffer (typically single-channel, 8bit)

	SamplerState PointBorderSampler;	// A point sampler, with Wrap Mode set to Clamp-To-Border-Color (D3D12_TEXTURE_ADDRESS_MODE_BORDER), and Border Color set to "FarDepthValue" (typically zero), or some other far-depth value out of DepthBounds.
										// If you have issues where invalid shadows are appearing from off-screen, it is likely that this sampler is not correctly setup
};


#if !defined(WAVE_SIZE) || !defined(SAMPLE_COUNT) || !defined(HARD_SHADOW_SAMPLES) || !defined(FADE_OUT_SAMPLES)
	#error Before including bend_sss_gpu.h, four macros must be defined to configure the shader compile: WAVE_SIZE, SAMPLE_COUNT, HARD_SHADOW_SAMPLES, and FADE_OUT_SAMPLES. See the top of this file for details.
#else

	static bool EarlyOutPixel(struct DispatchParameters inParameters, int2 pixel_xy, float depth)
	{
		//OPTIONAL TODO; customize this function to return true if the pixel should early-out for custom reasons. E.g., A shadow map pass already found the pixel was in shadow / backfaced, etc.
		// Recommended to keep this code very simple!

		// Example:
		// return inParameters.CustomShadowMapTerm[pixel_xy] == 0;

		(void)pixel_xy;	//unused by this implementation, avoid potential compiler warning.

		// The compiled code will be more optimal if the 'depth' value is not referenced.
		return depth >= inParameters.DepthBounds.y || depth <= inParameters.DepthBounds.x;
	}

	// Gets the start pixel coordinates for the pixels in the wavefront
	// Also returns the delta to get to the next pixel after WAVE_COUNT pixels along the ray
	static void ComputeWavefrontExtents(DispatchParameters inParameters, int3 inGroupID, uint inGroupThreadID, out float2 outDeltaXY, out float2 outPixelXY, out float outPixelDistance, out bool outMajorAxisX)
	{
		int2 xy = inGroupID.yz * WAVE_SIZE + inParameters.WaveOffset.xy;

		//integer light position / fractional component
		float2 light_xy = floor(inParameters.LightCoordinate.xy) + 0.5;
		float2 light_xy_fraction = inParameters.LightCoordinate.xy - light_xy;
		bool reverse_direction = inParameters.LightCoordinate.w > 0.0f;

		int2 sign_xy = sign(xy);
		bool horizontal = abs(xy.x + sign_xy.y) < abs(xy.y - sign_xy.x);

		int2 axis;
		axis.x = horizontal ? (+sign_xy.y) : (0);
		axis.y = horizontal ? (0) : (-sign_xy.x);

		// Apply wave offset
		xy = axis * (int)inGroupID.x + xy;
		float2 xy_f = (float2)xy;

		// For interpolation to the light center, we only really care about the larger of the two axis
		bool x_axis_major = abs(xy_f.x) > abs(xy_f.y);
		float major_axis = x_axis_major ? xy_f.x : xy_f.y;

		float major_axis_start = abs(major_axis);
		float major_axis_end = abs(major_axis) - (float)WAVE_SIZE;

		float ma_light_frac = x_axis_major ? light_xy_fraction.x : light_xy_fraction.y;
		ma_light_frac = major_axis > 0 ? -ma_light_frac : ma_light_frac;

		// back in to screen direction
		float2 start_xy = xy_f + light_xy;

		// For the very inner most ring, we need to interpolate to a pixel centered UV, so the UV->pixel rounding doesn't skip output pixels
		float2 end_xy = lerp(inParameters.LightCoordinate.xy, start_xy, (major_axis_end + ma_light_frac) / (major_axis_start + ma_light_frac));

		// The major axis should be a round number
		float2 xy_delta = (start_xy - end_xy);

		// Inverse the read order when reverse direction is true
		float thread_step = (float)(inGroupThreadID ^ (reverse_direction ? 0 : (WAVE_SIZE - 1)));

		float2 pixel_xy = lerp(start_xy, end_xy, thread_step / (float)WAVE_SIZE);
		float pixel_distance = major_axis_start - thread_step + ma_light_frac;

		outPixelXY = pixel_xy;
		outPixelDistance = pixel_distance;
		outDeltaXY = xy_delta;
		outMajorAxisX = x_axis_major;
	}

	// Number of bilinear sample reads performed per-thread
	// Modified: the highest index read is SAMPLE_COUNT + 63, so upstream's SAMPLE_COUNT / 64 + 2
	// allocates and loads one unused block when 64 divides SAMPLE_COUNT. Same output.
	#define READ_COUNT ((SAMPLE_COUNT + WAVE_SIZE - 1) / WAVE_SIZE + 1)

	// Common shared data
	groupshared float DepthData[READ_COUNT * WAVE_SIZE];
	groupshared bool LdsEarlyOut;

	// Generate the shadow
	//	Call this function from a compute shader with thread dimensions: numthreads[WAVE_SIZE, 1, 1]
	// 
	//	(int3)	inGroupID:			Compute shader group id register (SV_GroupID)
	//	(int)	inGroupThreadId:	Compute shader group thread id register (SV_GroupThreadID)
	void WriteScreenSpaceShadow(DispatchParameters inParameters, int3 inGroupID, int inGroupThreadID)
	{
		float2 xy_delta;
		float2 pixel_xy;
		float pixel_distance;
		bool x_axis_major;	// major axis is x axis? abs(xy_delta.x) > abs(xy_delta.y).

		ComputeWavefrontExtents(inParameters, (int3)inGroupID, inGroupThreadID.x, xy_delta, pixel_xy, pixel_distance, x_axis_major);

		// Read in the depth values
		float sampling_depth[READ_COUNT];
		float shadowing_depth[READ_COUNT];
		float depth_thickness_scale[READ_COUNT];
		float sample_distance[READ_COUNT];

		const float direction = -inParameters.LightCoordinate.w;
		const float z_sign = inParameters.NearDepthValue > inParameters.FarDepthValue ? -1 : +1;

		int i;
		bool is_edge = false;
		bool skip_pixel = false;
		float2 write_xy = floor(pixel_xy);
#if SSS_OWNED
		const int2 lightFixed = int2(floor(inParameters.LightCoordinate.xy * float(SSS_LIGHT_ONE)));
		const int2 ringPoint = SssRingPoint(inGroupID, inParameters.WaveOffset);
		const int ownedStep = inGroupThreadID ^ (inParameters.LightCoordinate.w > 0.0f ? 0 : (WAVE_SIZE - 1));
		float ownedFraction;
		const int2 ownedPixel = SssOwnedPixel(lightFixed, ringPoint, ownedStep, ownedFraction);
		// The receiver is evaluated at the texel it is stored in.
		write_xy = float2(ownedPixel);
		pixel_xy = x_axis_major ? float2(ownedPixel.x + 0.5, ownedPixel.y + ownedFraction) : float2(ownedPixel.x + ownedFraction, ownedPixel.y + 0.5);
#endif

		[unroll] for (i = 0; i < READ_COUNT; i++)
		{
			// We sample depth twice per pixel per sample, and interpolate with an edge detect filter
			// Interpolation should only occur on the minor axis of the ray - major axis coordinates should be at pixel centers
			float2 read_xy = floor(pixel_xy);
			float minor_axis = x_axis_major ? pixel_xy.y : pixel_xy.x;

			// If a pixel has been detected as an edge, then optionally (inParameters.IgnoreEdgePixels) don't include it in the shadow
			const float edge_skip = 1e20;	// if edge skipping is enabled, apply an extreme value/blend on edge samples to push the value out of range

			float2 depths;
			float bilinear = frac(minor_axis) - 0.5;
#if SSS_OWNED
			if (i == 0)
			{
				read_xy = write_xy; // exact, independent of float rounding of pixel_xy
				bilinear = ownedFraction - 0.5;
			}
#endif

		#if USE_HALF_PIXEL_OFFSET
			read_xy += 0.5;
		#endif

		#if USE_UV_PIXEL_BIAS
			float bias = bilinear > 0 ? 1 : -1;
			float2 offset_xy = float2(x_axis_major ? 0 : bias, x_axis_major ? bias : 0);

			// HLSL enforces that a pixel offset is a compile-time constant, which isn't strictly required (and can sometimes be a bit faster)
			// So this fallback will use a manual uv offset instead
			depths.x = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, read_xy * inParameters.InvDepthTextureSize, 0);
			depths.y = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, (read_xy + offset_xy) * inParameters.InvDepthTextureSize, 0);
		#else
			int bias = bilinear > 0 ? 1 : -1;
			int2 offset_xy = int2(x_axis_major ? 0 : bias, x_axis_major ? bias : 0);

			depths.x = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, read_xy * inParameters.InvDepthTextureSize, 0);
			depths.y = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, read_xy * inParameters.InvDepthTextureSize, 0, offset_xy);
		#endif

			// Depth thresholds (bilinear/shadow thickness) are based on a fractional ratio of the difference between sampled depth and the far clip depth
			depth_thickness_scale[i] = abs(inParameters.FarDepthValue - depths.x);

			// If depth variance is more than a specific threshold, then just use point filtering
			bool use_point_filter = abs(depths.x - depths.y) > depth_thickness_scale[i] * inParameters.BilinearThreshold;

			// Store for debug output when inParameters.DebugOutputEdgeMask is true
			if (i == 0) is_edge = use_point_filter;

			if (inParameters.BilinearSamplingOffsetMode)
			{
				bilinear = use_point_filter ? 0 : bilinear;
				//both shadow depth and starting depth are the same in this mode, unless shadow skipping edges
				sampling_depth[i] = lerp(depths.x, depths.y, abs(bilinear));
				shadowing_depth[i] = (inParameters.IgnoreEdgePixels && use_point_filter) ? edge_skip : sampling_depth[i];
			}
			else
			{
				// The pixel starts sampling at this depth
				sampling_depth[i] = depths.x;

				float edge_depth = inParameters.IgnoreEdgePixels ? edge_skip : depths.x;
				// Any sample in this wavefront is possibly interpolated towards the bilinear sample
				// So use should use a shadowing depth that is further away, based on the difference between the two samples
				float shadow_depth = depths.x + abs(depths.x - depths.y) * z_sign;

				// Shadows cast from this depth
				shadowing_depth[i] = use_point_filter ? edge_depth : shadow_depth;
			}

			// Store for later
			sample_distance[i] = pixel_distance + (WAVE_SIZE * i) * direction;

			// Iterate to the next pixel along the ray. This will be WAVE_SIZE pixels along the ray...
			pixel_xy += xy_delta * direction;
		}

		// Using early out, and no debug mode is enabled?
		if (inParameters.UseEarlyOut && (inParameters.DebugOutputWaveIndex == false && inParameters.DebugOutputThreadIndex == false && inParameters.DebugOutputEdgeMask == false))
		{
			// read the depth of the pixel we are shadowing, and early-out
			// The compiler will typically rearrange this code to put it directly after the first depth read
			skip_pixel = EarlyOutPixel(inParameters, (int2)write_xy, sampling_depth[0]);

			// are all threads in this wave out of bounds?
			bool early_out = WaveActiveAnyTrue(!skip_pixel) == false;

			// WaveGetLaneCount returns the hardware wave size
			if (WaveGetLaneCount() == WAVE_SIZE)
			{
				// Optimal case:
				// If each wavefront is just a single wave, then we can trivially early-out.
				if (early_out == true)
					return;
			}
			else
			{
				// This wavefront is made up of multiple small waves, so we need to coordinate them for all to early-out together.
				// Doing this can make the worst case (all pixels drawn) a bit more expensive (~15%), but the best-case (all early-out) is typically 2-3x better.
				LdsEarlyOut = true;

				GroupMemoryBarrierWithGroupSync();

				[branch] if (early_out == false)
					LdsEarlyOut = false;

				GroupMemoryBarrierWithGroupSync();

				[branch] if (LdsEarlyOut)
					return;
			}
		}

		// Write the shadow depths to LDS
		[unroll] for (i = 0; i < READ_COUNT; i++)
		{
			// Perspective correct the shadowing depth, in this space, all light rays are parallel
			float stored_depth = (shadowing_depth[i] - inParameters.LightCoordinate.z) / sample_distance[i];

			if (i != 0)
			{
				// For pixels within sampling distance of the light, it is possible that sampling will
				// overshoot the light coordinate for extended reads. We want to ignore these samples
				stored_depth = sample_distance[i] > 0 ? stored_depth : 1e10;
			}

			// Store the depth values in groupshared
			int idx = (i * WAVE_SIZE) + inGroupThreadID.x;
			DepthData[idx] = stored_depth;
		}

		// Sync wavefronts now groupshared DepthData is written
		GroupMemoryBarrierWithGroupSync();

		// If the starting depth isn't in depth bounds, then we don't need a shadow
		if (skip_pixel)
			return;

		float start_depth = sampling_depth[0];

		// lerp away from far depth by a tiny fraction?
		if (inParameters.UsePrecisionOffset)
			start_depth = lerp(start_depth, inParameters.FarDepthValue, -1.0 / 0xFFFF);

		// perspective correct the depth
		start_depth = (start_depth - inParameters.LightCoordinate.z) / sample_distance[0];

		// Start by reading the next value
		int sample_index = inGroupThreadID.x + 1;

		float4 shadow_value = 1;
		float hard_shadow = 1;

		// This is the inverse of how large the shadowing window is for the projected sample data. 
		// All values in the LDS sample list are scaled by 1.0 / sample_distance, such that all light directions become parallel.
		// The multiply by sample_distance[0] here is to compensate for the projection divide in the data.
		// The 1.0 / inParameters.SurfaceThickness is to adjust user selected thickness. So a 0.5% thickness will scale depth values from [0,1] to [0,200]. The shadow window is always 1 wide.
		// 1.0 / depth_thickness_scale[0] is because SurfaceThickness is percentage of remaining depth between the sample and the far clip - not a percentage of the full depth range.
		// The min() function is to make sure the window is a minimum width when very close to the light. The +direction term will bias the result so the pixel at the very center of the light is either fully lit or shadowed
		float depth_scale = min(sample_distance[0] + direction, 1.0 / inParameters.SurfaceThickness) * sample_distance[0] / depth_thickness_scale[0];

		start_depth = start_depth * depth_scale - z_sign;
#if SSS_ENABLE_JITTER
		start_depth += SssJitterNoise((int2)write_xy, inParameters.FrameIndex) * inParameters.JitterStrength;
#endif

		// The first number of hard shadow samples, a single pixel can produce a full shadow
		[unroll] for (i = 0; i < HARD_SHADOW_SAMPLES; i++)
		{
			float depth_delta = abs(start_depth - DepthData[sample_index + i] * depth_scale);

			// We want to find the distance of the sample that is closest to the reference depth
			hard_shadow = min(hard_shadow, depth_delta);
		}

		// Brute force go!
		// The main shadow samples, averaged in to a set of 4 shadow values
		[unroll] for (i = HARD_SHADOW_SAMPLES; i < SAMPLE_COUNT - FADE_OUT_SAMPLES; i++)
		{
			float depth_delta = abs(start_depth - DepthData[sample_index + i] * depth_scale);

			// Do the same as the hard_shadow code above, but this will accumulate to 4 separate values.
			// By using 4 values, the average shadow can be taken, which can help soften single-pixel shadows.
			shadow_value[i & 3] = min(shadow_value[i & 3], depth_delta);
		}

		// Final fade out samples
		[unroll] for (i = SAMPLE_COUNT - FADE_OUT_SAMPLES; i < SAMPLE_COUNT; i++)
		{
			float depth_delta = abs(start_depth - DepthData[sample_index + i] * depth_scale);

			// Add the fade value to these samples
			const float fade_out = (float)(i + 1 - (SAMPLE_COUNT - FADE_OUT_SAMPLES)) / (float)(FADE_OUT_SAMPLES + 1) * 0.75;

			shadow_value[i & 3] = min(shadow_value[i & 3], depth_delta + fade_out);
		}

		// Apply the contrast value.
		// A value of 0 indicates a sample was exactly matched to the reference depth (and the result is fully shadowed)
		// We want some boost to this range, so samples don't have to exactly match to produce a full shadow. 
		shadow_value = saturate(shadow_value * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));
		hard_shadow = saturate(hard_shadow * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));

		float result = 0;

		// Take the average of 4 samples, this is useful to reduces aliasing noise in the source depth, especially with long shadows.
		result = dot(shadow_value, 0.25);

		// If the first samples are always producing a hard shadow, then compute this value separately.
		result = min(hard_shadow, result);

		//write the result
		{
			if (inParameters.DebugOutputEdgeMask)
				result = is_edge ? 1 : 0;
			if (inParameters.DebugOutputThreadIndex)
				result = (inGroupThreadID / (float)WAVE_SIZE);
			if (inParameters.DebugOutputWaveIndex)			
				result = frac(inGroupID.x / (float)WAVE_SIZE);
			
			// Asking the GPU to write scattered single-byte pixels isn't great,
			// But thankfully the latency is hidden by all the work we're doing...
#if SSS_OWNED
			if (SssOwns(lightFixed, ringPoint, ownedStep, (int2)write_xy))
				SSS_STORE((int2)write_xy, (int2)write_xy, result);
#else
			SSS_STORE((int2)write_xy, (int2)write_xy, result);
#endif
		}
	}

#endif // macro check

// ---------------------------------------------------------------- 3. min/max block rejection
// Accepted acceleration for 128 and 256 samples. Derived from WriteScreenSpaceShadow() above:
// sample layout, fetch sharing, predicate, accumulation and output are unchanged.
//
// Rejection proof: every accumulator starts at 1 and only takes
// min(acc, |start - d*scale| + fade), fade >= 0. A sample with
// |start - d*scale| >= 1 is therefore neutral. For a fixed scale, d*scale is
// monotonic in d, so [min(d)*scale, max(d)*scale] (either order) encloses all
// candidate products. NaN samples are neutral (min() discards NaN). The margin
// covers contraction (FMA) differences between the bound test and evaluation.

#if SSS_USE_MINMAX

#define BLOCK_SIZE 16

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

void WriteScreenSpaceShadowMinMax(DispatchParameters inParameters, int3 inGroupID, int inGroupThreadID)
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
    float2 write_xy = floor(pixel_xy);
#if SSS_OWNED
    const int2 lightFixed = int2(floor(inParameters.LightCoordinate.xy * float(SSS_LIGHT_ONE)));
    const int2 ringPoint = SssRingPoint(inGroupID, inParameters.WaveOffset);
    const int ownedStep = inGroupThreadID ^ (inParameters.LightCoordinate.w > 0.0f ? 0 : (WAVE_SIZE - 1));
    float ownedFraction;
    const int2 ownedPixel = SssOwnedPixel(lightFixed, ringPoint, ownedStep, ownedFraction);
    write_xy = float2(ownedPixel);
    pixel_xy = x_axis_major ? float2(ownedPixel.x + 0.5, ownedPixel.y + ownedFraction) : float2(ownedPixel.x + ownedFraction, ownedPixel.y + 0.5);
#endif

    [unroll] for (i = 0; i < READ_COUNT; i++)
    {
        float2 read_xy = floor(pixel_xy);
        float minor_axis = x_axis_major ? pixel_xy.y : pixel_xy.x;

        const float edge_skip = 1e20;

        float2 depths;
        float bilinear = frac(minor_axis) - 0.5;
#if SSS_OWNED
        if (i == 0)
        {
            read_xy = write_xy;
            bilinear = ownedFraction - 0.5;
        }
#endif

        read_xy += 0.5;

        float bias = bilinear > 0 ? 1 : -1;
        float2 offset_xy = float2(x_axis_major ? 0 : bias, x_axis_major ? bias : 0);

        depths.x = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, read_xy * inParameters.InvDepthTextureSize, 0);
        depths.y = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, (read_xy + offset_xy) * inParameters.InvDepthTextureSize, 0);

        depth_thickness_scale[i] = abs(inParameters.FarDepthValue - depths.x);

        bool use_point_filter = abs(depths.x - depths.y) > depth_thickness_scale[i] * inParameters.BilinearThreshold;

        if (i == 0) is_edge = use_point_filter;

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

    if (skip_pixel)
        return;

    float start_depth = sampling_depth[0];

    start_depth = (start_depth - inParameters.LightCoordinate.z) / sample_distance[0];

    int sample_index = inGroupThreadID + 1;

    float4 shadow_value = 1;
    float hard_shadow = 1;

    float depth_scale = min(sample_distance[0] + direction, 1.0 / inParameters.SurfaceThickness) * sample_distance[0] / depth_thickness_scale[0];

    start_depth = start_depth * depth_scale - z_sign;
#if SSS_ENABLE_JITTER
    start_depth += SssJitterNoise((int2)write_xy, inParameters.FrameIndex) * inParameters.JitterStrength;
#endif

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
        const bool traverse = !reject;
        [branch] if (traverse)
        {
            [unroll] for (int m = 0; m < BLOCK_SIZE; m++)
            {
                const int s = first + m;
                if (s < SAMPLE_COUNT)
                {
                    float depth_delta = abs(start_depth - DepthData[sample_index + s] * depth_scale);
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

    shadow_value = saturate(shadow_value * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));
    hard_shadow = saturate(hard_shadow * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));

    float result = dot(shadow_value, 0.25);
    result = min(hard_shadow, result);

#if SSS_OWNED
    if (SssOwns(lightFixed, ringPoint, ownedStep, (int2)write_xy))
        SSS_STORE((int2)write_xy, (int2)write_xy, result);
#else
    SSS_STORE((int2)write_xy, (int2)write_xy, result);
#endif

}

#endif // SSS_USE_MINMAX

// ---------------------------------------------------------------- 3b. parallel rays (light at infinity)
// Clip-space w == 0: every ray has the same screen slope and the same depth change per pixel, so
// the dispatch is a sheared grid (host/src/parallel.cpp, docs/phase7_1_design.md):
//   minor pixel = c + ((slope16 * a + 32768) >> 16)      a: major pixel, c: ray index
// Integer arithmetic, one writer per pixel by construction. Constants reinterpreted:
//   LightCoordinate = (asfloat(slope16), depth step per major pixel, +1/-1 light side, x major)
//   WaveOffset = render size
// The predicate is the limit of the finite one: with stored = d - step * n and
// start = d0 - step * t, |start - stored * scale| is unchanged from here on.

#if SSS_PARALLEL

void WriteScreenSpaceShadowParallel(DispatchParameters inParameters, int3 inGroupID, int inGroupThreadID)
{
    const int slope16 = asint(inParameters.LightCoordinate.x);
    const float depthStep = inParameters.LightCoordinate.y;
    const int direction = inParameters.LightCoordinate.z > 0 ? 1 : -1;
    const bool x_axis_major = inParameters.LightCoordinate.w > 0.5;
    const int2 size = inParameters.WaveOffset;
    const float z_sign = inParameters.NearDepthValue > inParameters.FarDepthValue ? -1 : +1;

    const int segment = inGroupID.x * WAVE_SIZE;
    const int drift = max((slope16 * segment + 32768) >> 16, (slope16 * (segment + WAVE_SIZE - 1) + 32768) >> 16);
    const int ray = inGroupID.y - drift;
    const int major = segment + (direction > 0 ? inGroupThreadID : WAVE_SIZE - 1 - inGroupThreadID);

    float sampling_depth = 0;
    float thickness_scale = 0;
    float stored[READ_COUNT];
    int2 write_xy = 0;
    int i;

    [unroll] for (i = 0; i < READ_COUNT; i++)
    {
        const int a = major + direction * WAVE_SIZE * i;
        const int off = slope16 * a + 32768;
        const int minor = ray + (off >> 16);
        float bilinear = float(off & 0xFFFF) * (1.0 / 65536.0) - 0.5;

        const int2 texel = x_axis_major ? int2(a, minor) : int2(minor, a);
        const float2 read_xy = float2(texel) + 0.5;
        const float bias = bilinear > 0 ? 1 : -1;
        const float2 offset_xy = float2(x_axis_major ? 0 : bias, x_axis_major ? bias : 0);

        float2 depths;
        depths.x = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, read_xy * inParameters.InvDepthTextureSize, 0);
        depths.y = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, (read_xy + offset_xy) * inParameters.InvDepthTextureSize, 0);

        const float scale_i = abs(inParameters.FarDepthValue - depths.x);
        const bool use_point_filter = abs(depths.x - depths.y) > scale_i * inParameters.BilinearThreshold;

        float receiver, shadow;
        if (inParameters.BilinearSamplingOffsetMode)
        {
            bilinear = use_point_filter ? 0 : bilinear;
            receiver = lerp(depths.x, depths.y, abs(bilinear));
            shadow = (inParameters.IgnoreEdgePixels && use_point_filter) ? 1e20 : receiver;
        }
        else
        {
            receiver = depths.x;
            const float edge_depth = inParameters.IgnoreEdgePixels ? 1e20 : depths.x;
            shadow = use_point_filter ? edge_depth : depths.x + abs(depths.x - depths.y) * z_sign;
        }

        // A sloped ray can approach the far plane: far-plane and off-screen samples never cast.
        const int n = inGroupThreadID + WAVE_SIZE * i;
        stored[i] = depths.x == inParameters.FarDepthValue ? 1e10 : shadow - depthStep * float(n);

        if (i == 0)
        {
            sampling_depth = receiver;
            thickness_scale = scale_i;
            write_xy = texel;
        }
    }

    const bool on_screen = all(write_xy >= 0) && all(write_xy < size);
    bool skip_pixel = !on_screen;

    if (inParameters.UseEarlyOut)
    {
        skip_pixel = skip_pixel || EarlyOutPixel(inParameters, write_xy, sampling_depth);
        const bool early_out = WaveActiveAnyTrue(!skip_pixel) == false;

        if (WaveGetLaneCount() == WAVE_SIZE)
        {
            if (early_out)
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
        DepthData[i * WAVE_SIZE + inGroupThreadID] = stored[i];

    GroupMemoryBarrierWithGroupSync();

#if SSS_USE_MINMAX
    [loop] for (uint block = uint(inGroupThreadID); block < NUM_BLOCKS; block += WAVE_SIZE)
    {
        float blockMin = DepthData[block * BLOCK_SIZE];
        float blockMax = blockMin;
        [unroll] for (uint j = 1; j < BLOCK_SIZE; j++)
        {
            const float v = DepthData[block * BLOCK_SIZE + j];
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

    float result = 1;
    [branch] if (thickness_scale > 0) // a receiver on the far plane is lit
    {
        const float depth_scale = 1.0 / (inParameters.SurfaceThickness * thickness_scale);
        float start_depth = (sampling_depth - depthStep * float(inGroupThreadID)) * depth_scale - z_sign;
#if SSS_ENABLE_JITTER
        start_depth += SssJitterNoise(write_xy, inParameters.FrameIndex) * inParameters.JitterStrength;
#endif

        const int sample_index = inGroupThreadID + 1;
        float4 shadow_value = 1;
        float hard_shadow = 1;

#if SSS_USE_MINMAX
        [unroll] for (int chunk = 0; chunk < NUM_CHUNKS; chunk++)
        {
            const int first = chunk * BLOCK_SIZE;
            const int last = min(first + BLOCK_SIZE, SAMPLE_COUNT) - 1;
            const uint b0 = uint(sample_index + first) / BLOCK_SIZE;
            const uint b1 = uint(sample_index + last) / BLOCK_SIZE;
            const float boundMin = min(BlockMin[b0], BlockMin[b1]);
            const float boundMax = max(BlockMax[b0], BlockMax[b1]);
            const bool traverse = !RejectBounds(boundMin, boundMax, start_depth, depth_scale);
            [branch] if (traverse)
            {
                [unroll] for (int m = 0; m < BLOCK_SIZE; m++)
                {
                    const int s = first + m;
                    if (s < SAMPLE_COUNT)
                    {
                        const float depth_delta = abs(start_depth - DepthData[sample_index + s] * depth_scale);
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
#else
        [unroll] for (i = 0; i < HARD_SHADOW_SAMPLES; i++)
            hard_shadow = min(hard_shadow, abs(start_depth - DepthData[sample_index + i] * depth_scale));
        [unroll] for (i = HARD_SHADOW_SAMPLES; i < SAMPLE_COUNT - FADE_OUT_SAMPLES; i++)
            shadow_value[i & 3] = min(shadow_value[i & 3], abs(start_depth - DepthData[sample_index + i] * depth_scale));
        [unroll] for (i = SAMPLE_COUNT - FADE_OUT_SAMPLES; i < SAMPLE_COUNT; i++)
        {
            const float fade_out = (float)(i + 1 - (SAMPLE_COUNT - FADE_OUT_SAMPLES)) / (float)(FADE_OUT_SAMPLES + 1) * 0.75;
            shadow_value[i & 3] = min(shadow_value[i & 3], abs(start_depth - DepthData[sample_index + i] * depth_scale) + fade_out);
        }
#endif

        shadow_value = saturate(shadow_value * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));
        hard_shadow = saturate(hard_shadow * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));
        result = min(hard_shadow, dot(shadow_value, 0.25));
    }

    SSS_STORE(write_xy, write_xy, result);
}

#endif // SSS_PARALLEL

// ---------------------------------------------------------------- 4. bindings and entry point

cbuffer Params : register(b0) // 14 dwords
{
    float4 g_LightCoordinate;  // Bend::DispatchList::LightCoordinate_Shader
    int2 g_WaveOffset;         // Bend::DispatchData::WaveOffset_Shader (per dispatch)
    float g_FarDepth;          // depth buffer value at the far plane (reversed-Z: 0)
    float g_NearDepth;         // depth buffer value at the near plane (reversed-Z: 1)
    float2 g_InvDepthSize;     // 1 / depth texture dimensions
    float g_SurfaceThickness;  // upstream default 0.005
    float g_BilinearThreshold; // upstream default 0.02
    float g_ShadowContrast;    // upstream default 4
    uint g_Flags;              // 1: early out, 2: ignore edge pixels, 4: bilinear offset mode
#if SSS_ENABLE_JITTER
    float g_JitterStrength;    // in units of the thickness window; 0 disables the noise
    uint g_FrameIndex;         // caller supplied; a constant value gives a fixed pattern
#endif
};

Texture2D<float> g_Depth : register(t0);
RWTexture2D<float> g_Output : register(u0);
SamplerState g_Border : register(s0); // point, clamp to border, border = far depth

#if SSS_USE_MINMAX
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
#if SSS_ENABLE_JITTER
    p.JitterStrength = g_JitterStrength;
    p.FrameIndex = g_FrameIndex;
#endif

#if SSS_PARALLEL
    WriteScreenSpaceShadowParallel(p, int3(groupId), int(threadId));
#elif SSS_USE_MINMAX
    WriteScreenSpaceShadowMinMax(p, int3(groupId), int(threadId));
#else
    WriteScreenSpaceShadow(p, int3(groupId), int(threadId));
#endif
}
