#include "sss/screen_space_shadows.h"

#include <cmath>
#include <cstring>

// Unmodified upstream header; it defines a function, so include it in one file only.
#pragma warning(push)
#pragma warning(disable : 4244) // upstream int to float conversions
#include "../../third_party/bend_sss/bend_sss_cpu.h"
#pragma warning(pop)

namespace sss
{
namespace
{
constexpr uint32_t kShaderModel60 = 0x60, kShaderModel66 = 0x66;
constexpr uint32_t kMaxDimension = 16384;
// Upstream converts the light position in pixels to int and adds screen bounds to it.
constexpr float kMaxLightPixel = 1e9f;
constexpr float kUpstreamMinW = 0.000002f * 64; // upstream clamps |w| to this before dividing
const char* kChoices = "supported sample counts: 12..63, 128, 256";
} // namespace

bool isShortCount(int samples) { return samples >= 12 && samples <= 63; }
bool isExtendedCount(int samples) { return samples == 128 || samples == 256; }

std::string shaderFile(int samples, Path path)
{
    return (path == Path::MinMax16 ? "sssmm16_s" : "sss_s") + std::to_string(samples) + ".cso";
}

std::string shaderFile(const Selection& s)
{
    std::string name = s.path == Path::MinMax16 ? "sssmm16" : "sss";
    name += s.parallel ? "_par" : s.owned ? "_own" : "";
    return name + "_s" + std::to_string(s.samples) + ".cso";
}

Selection select(int samples, const Caps& caps, const Options& options)
{
    Selection s;
    s.samples = samples;
    s.parallel = options.parallel;
    s.owned = options.owned || options.parallel;
    if (!isShortCount(samples) && !isExtendedCount(samples))
    {
        s.message = "unsupported sample count " + std::to_string(samples) + "; " + kChoices;
        return s;
    }
    if (!caps.waveOps || caps.shaderModel < kShaderModel60)
    {
        s.status = Status::UnsupportedDevice;
        s.message = "device needs shader model 6.0 with wave operations";
        return s;
    }
    const bool fixed32 = caps.waveLaneMin == 32 && caps.waveLaneMax == 32;
    if (options.owned && !options.parallel && !(caps.int64Ops && fixed32))
    {
        s.status = Status::UnsupportedDevice;
        s.message = "owned mode needs 64-bit integer shader operations and a fixed 32-lane device; request it off to use "
                    "the non-owned traversal";
        return s;
    }
    s.status = Status::Ok;
    if (isShortCount(samples))
    {
        s.message = "original traversal";
    }
    else if (fixed32 && caps.shaderModel >= kShaderModel66 && !options.forceOriginal)
    {
        s.path = Path::MinMax16;
        s.message = "min/max 16 (wave32)";
    }
    else
    {
        s.fallback = true;
        s.message = options.forceOriginal ? "original traversal requested" : "original traversal: min/max needs shader model 6.6 and a fixed 32-lane device";
    }
    if (s.parallel)
        s.message += ", parallel rays";
    else if (s.owned)
        s.message += ", owned";
    return s;
}

Selection select(int samples, const Caps& caps, bool forceOriginal)
{
    Options options;
    options.forceOriginal = forceOriginal;
    return select(samples, caps, options);
}

Selection createPipeline(int samples, const Caps& caps, const Options& options, const std::function<bool(const std::string&)>& create)
{
    Selection s = select(samples, caps, options);
    if (s.status != Status::Ok || create(shaderFile(s)))
        return s;
    if (s.path == Path::MinMax16) // the same options on the original traversal, never weaker ones
    {
        s.path = Path::Original;
        s.fallback = true;
        s.message = "original traversal: the min/max pipeline could not be created";
        if (create(shaderFile(s)))
            return s;
    }
    s.status = Status::PipelineCreationFailed;
    s.message = "no pipeline for " + std::to_string(samples) + " samples: " + shaderFile(s) +
                " is missing or was rejected. Packaged: 16, 32, 60, 128, 256; other short counts must be compiled with -D SSS_SAMPLE_COUNT=" +
                std::to_string(samples);
    return s;
}

Selection createPipeline(int samples, const Caps& caps, bool forceOriginal, const std::function<bool(const std::string&)>& create)
{
    Options options;
    options.forceOriginal = forceOriginal;
    return createPipeline(samples, caps, options, create);
}

bool buildDispatchList(const float lightProjection[4], uint32_t width, uint32_t height, DispatchList& out, std::string& error, bool owned)
{
    out = {};
    if (width == 0 || height == 0 || width > kMaxDimension || height > kMaxDimension)
    {
        error = "viewport dimensions must be 1..16384";
        return false;
    }
    float light[4];
    std::memcpy(light, lightProjection, sizeof(light));
    for (float v : light)
        if (!std::isfinite(v) || std::fabs(v) > 1e6f) // upstream converts the light pixel to int
        {
            error = "light projection must be finite and within +-1e6";
            return false;
        }
    if (light[0] == 0 && light[1] == 0 && light[2] == 0 && light[3] == 0)
    {
        error = "light projection is zero";
        return false;
    }
    const float w = light[3] >= 0 ? std::fmax(light[3], kUpstreamMinW) : std::fmin(light[3], -kUpstreamMinW);
    const float pixelX = (light[0] / w * 0.5f + 0.5f) * float(width), pixelY = (light[1] / w * -0.5f + 0.5f) * float(height);
    if (!(std::fabs(pixelX) <= kMaxLightPixel && std::fabs(pixelY) <= kMaxLightPixel))
    {
        error = "light position in pixels exceeds +-1e9";
        return false;
    }
    constexpr float kOwnedLimit = float(1 << 20);
    if (owned && !(std::fabs(pixelX) <= kOwnedLimit && std::fabs(pixelY) <= kOwnedLimit))
    {
        error = "owned mode supports a light position within +-2^20 pixels";
        return false;
    }
    int viewport[2] = {int(width), int(height)}, lo[2] = {0, 0}, hi[2] = {int(width), int(height)};
    if (owned) // upstream rounds the light position when bounding quadrants, the shader floors it
    {
        lo[0] = lo[1] = -1;
        hi[0]++;
        hi[1]++;
    }
    const Bend::DispatchList list = Bend::BuildDispatchList(light, viewport, lo, hi, false, 64);
    std::memcpy(out.lightCoordinate, list.LightCoordinate_Shader, sizeof(out.lightCoordinate));
    // Upstream places the light on the positive side for w == 0 (it clamps w to a small positive
    // value) but flags it as behind the camera, which marches every ray away from the light.
    if (light[3] == 0)
        out.lightCoordinate[3] = 1;
    out.count = list.DispatchCount;
    for (int i = 0; i < list.DispatchCount; i++)
    {
        const Bend::DispatchData& d = list.Dispatch[i];
        out.dispatch[i] = {uint32_t(d.WaveCount[0]), uint32_t(d.WaveCount[1]), uint32_t(d.WaveCount[2]),
                           {d.WaveOffset_Shader[0], d.WaveOffset_Shader[1]}};
    }
    return true;
}

Constants makeConstants(const DispatchList& list, int index, uint32_t width, uint32_t height, const Settings& settings)
{
    Constants c{};
    std::memcpy(c.lightCoordinate, list.lightCoordinate, sizeof(c.lightCoordinate));
    c.waveOffset[0] = list.dispatch[index].waveOffset[0];
    c.waveOffset[1] = list.dispatch[index].waveOffset[1];
    c.farDepth = settings.farDepth;
    c.nearDepth = settings.nearDepth;
    c.invDepthSize[0] = 1.0f / float(width);
    c.invDepthSize[1] = 1.0f / float(height);
    c.surfaceThickness = settings.surfaceThickness;
    c.bilinearThreshold = settings.bilinearThreshold;
    c.shadowContrast = settings.shadowContrast;
    c.flags = (settings.earlyOut ? 1u : 0u) | (settings.ignoreEdgePixels ? 2u : 0u) | (settings.bilinearSamplingOffsetMode ? 4u : 0u);
    return c;
}
} // namespace sss
