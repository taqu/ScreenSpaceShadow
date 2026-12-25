// Test only: the product shader with every store counted per pixel. Writer buffer: uint2 per pixel,
// x = number of stores, y = fetched receiver texel of the last store (x | y << 16).
RWByteAddressBuffer g_Writers : register(u2);
#define SSS_STORE(pixel, fetched, value) \
    { \
        uint sssW, sssH; \
        inParameters.OutputTexture.GetDimensions(sssW, sssH); \
        if (all((pixel) >= 0) && (pixel).x < int(sssW) && (pixel).y < int(sssH)) \
        { \
            const uint sssAt = (uint((pixel).y) * sssW + uint((pixel).x)) * 8; \
            g_Writers.InterlockedAdd(sssAt, 1); \
            g_Writers.Store(sssAt + 4, uint((fetched).x) | (uint((fetched).y) << 16)); \
            inParameters.OutputTexture[pixel] = value; \
        } \
    }
#include "../../shaders/ScreenSpaceShadows.hlsl"
