// Host side of ScreenSpaceShadows.hlsl: configuration selection, dispatch list and constants.
// API version 0.2 (additive over 0.1). Independent of D3D12 headers; see docs/integration.md.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace sss
{
// Device capabilities, queried with CheckFeatureSupport.
struct Caps
{
    bool waveOps = false;       // D3D12_FEATURE_DATA_D3D12_OPTIONS1::WaveOps
    uint32_t shaderModel = 0;   // D3D_SHADER_MODEL value, e.g. 0x60, 0x66
    uint32_t waveLaneMin = 0;   // ::WaveLaneCountMin
    uint32_t waveLaneMax = 0;   // ::WaveLaneCountMax
    bool int64Ops = false;      // D3D12_FEATURE_DATA_D3D12_OPTIONS1::Int64ShaderOps (owned mode)
};

enum class Path
{
    Original, // unmodified Bend traversal
    MinMax16, // wave-local 1D min/max block rejection (Wave32, 128 or 256 samples)
};

enum class Status
{
    Ok,
    UnsupportedSampleCount,
    UnsupportedDevice,
    PipelineCreationFailed,
};

struct Options
{
    bool forceOriginal = false; // no min/max traversal
    bool parallel = false;      // light at infinity on screen (isParallelLight); one writer per pixel
    bool owned = false;         // one writer per pixel for finite lights; opt-in, never dropped silently
};

struct Selection
{
    Status status = Status::UnsupportedSampleCount;
    int samples = 0;
    Path path = Path::Original;
    bool fallback = false; // an extended count runs the original traversal
    std::string message;   // diagnostic, always set
    bool parallel = false; // dispatch with buildParallelDispatchList
    bool owned = false;    // one writer per pixel is guaranteed (owned or parallel)
};

bool isShortCount(int samples);    // 12..63
bool isExtendedCount(int samples); // 128 or 256

// Compiled shader file of a successful selection, e.g. "sss_s60.cso", "sssmm16_s128.cso".
// Also the pipeline cache key (with the compiler version and root signature).
std::string shaderFile(int samples, Path path);

// File of any successful selection; equals shaderFile(samples, path) without options.
std::string shaderFile(const Selection& selection);

Selection select(int samples, const Caps& caps, const Options& options);
Selection createPipeline(int samples, const Caps& caps, const Options& options, const std::function<bool(const std::string&)>& create);

// Never changes the sample count. forceOriginal selects the original traversal for 128/256.
Selection select(int samples, const Caps& caps, bool forceOriginal = false);

// select(), then create the pipeline. A failed Min/Max pipeline falls back to the original
// traversal at the same sample count; a failed original pipeline is an error.
Selection createPipeline(int samples, const Caps& caps, bool forceOriginal, const std::function<bool(const std::string&)>& create);

struct Settings // upstream defaults
{
    float surfaceThickness = 0.005f;
    float bilinearThreshold = 0.02f;
    float shadowContrast = 4.0f;
    bool earlyOut = false;
    bool ignoreEdgePixels = false;
    bool bilinearSamplingOffsetMode = false;
    float farDepth = 0.0f; // reversed-Z (validated convention)
    float nearDepth = 1.0f;
};

struct Constants // cbuffer b0, 14 dwords
{
    float lightCoordinate[4];
    int32_t waveOffset[2];
    float farDepth, nearDepth;
    float invDepthSize[2];
    float surfaceThickness, bilinearThreshold, shadowContrast;
    uint32_t flags;
};
static_assert(sizeof(Constants) == 56);

struct DispatchList
{
    struct Dispatch
    {
        uint32_t groupsX, groupsY, groupsZ;
        int32_t waveOffset[2];
    };
    float lightCoordinate[4];
    Dispatch dispatch[8];
    int count = 0;
};

// lightProjection: {direction to the light, 0} * viewProjection (row vector, no w divide) for a
// directional light. Returns false, with `error` set, for unusable input.
// owned: padded bounds for the owned kernels; needs the light within +-2^20 pixels.
bool buildDispatchList(const float lightProjection[4], uint32_t width, uint32_t height, DispatchList& out, std::string& error, bool owned = false);

// A light at infinity on screen (clip w == 0): use the parallel dispatch with SSS_PARALLEL=1.
bool isParallelLight(const float lightProjection[4]);
bool buildParallelDispatchList(const float lightProjection[4], uint32_t width, uint32_t height, DispatchList& out, std::string& error);

Constants makeConstants(const DispatchList& list, int index, uint32_t width, uint32_t height, const Settings& settings);
} // namespace sss
