// Dispatch for a light at infinity in screen space (clip-space w == 0): all rays are parallel.
// Independent of the upstream dispatch builder; see docs/shader_configuration.md.
#include "sss/screen_space_shadows.h"

#include <cmath>
#include <cstring>

namespace sss
{
bool isParallelLight(const float lightProjection[4]) { return lightProjection[3] == 0.0f; }

bool buildParallelDispatchList(const float lightProjection[4], uint32_t width, uint32_t height, DispatchList& out, std::string& error)
{
    out = {};
    if (width == 0 || height == 0 || width > 16384 || height > 16384)
    {
        error = "viewport dimensions must be 1..16384";
        return false;
    }
    for (int i = 0; i < 3; i++)
        if (!std::isfinite(lightProjection[i]))
        {
            error = "light projection must be finite";
            return false;
        }
    if (lightProjection[3] != 0.0f)
    {
        error = "the parallel path needs a light projection with w == 0";
        return false;
    }
    // Pixels moved per unit towards the light (times the receiver's w, which cancels).
    const double vx = double(lightProjection[0]) * width * 0.5, vy = -double(lightProjection[1]) * height * 0.5;
    const bool xMajor = std::fabs(vx) > std::fabs(vy);
    const double major = xMajor ? vx : vy, minor = xMajor ? vy : vx;
    if (major == 0.0)
    {
        error = "the light is along the view axis: there is no screen-space ray (treat as lit)";
        return false;
    }
    const int32_t slope = int32_t(std::floor(minor / major * 65536.0 + 0.5)); // 16.16, |slope| <= 65536
    const float depthStep = float(double(lightProjection[2]) / std::fabs(major));
    if (!std::isfinite(depthStep))
    {
        error = "the light is too close to the view axis";
        return false;
    }
    std::memcpy(&out.lightCoordinate[0], &slope, sizeof(slope));
    out.lightCoordinate[1] = depthStep;
    out.lightCoordinate[2] = major > 0 ? 1.0f : -1.0f;
    out.lightCoordinate[3] = xMajor ? 1.0f : 0.0f;

    const uint32_t majorSize = xMajor ? width : height, minorSize = xMajor ? height : width;
    const uint32_t drift = uint32_t((int64_t(slope < 0 ? -slope : slope) * 63 + 65535) >> 16); // rows a segment drifts
    out.count = 1;
    out.dispatch[0] = {(majorSize + 63) / 64, minorSize + drift + 2, 1, {int32_t(width), int32_t(height)}};
    return true;
}
} // namespace sss
