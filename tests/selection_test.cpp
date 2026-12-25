// Host policy tests; no GPU needed. Exit code 0 on success.
//   selection_test [shader_dir]   with a directory, every selectable shader file must exist
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <limits>

#include "sss/screen_space_shadows.h"

static int failures = 0;
#define CHECK(x) \
    do \
    { \
        if (!(x)) \
        { \
            std::printf("FAIL line %d: %s\n", __LINE__, #x); \
            failures++; \
        } \
    } while (0)

int main(int argc, char** argv)
{
    using namespace sss;
    const Caps wave32{true, 0x66, 32, 32}, wave16{true, 0x66, 16, 16}, ranged{true, 0x66, 8, 64}, sm60{true, 0x60, 32, 32};
    const Caps noWave{false, 0x66, 32, 32}, sm51{true, 0x51, 32, 32};

    for (int n : {std::numeric_limits<int>::min(), -1, 0, 1, 11, 64, 96, 127, 129, 192, 255, 257, 100000})
    {
        const Selection s = select(n, wave32);
        CHECK(s.status == Status::UnsupportedSampleCount);
        CHECK(s.message.find("12..63, 128, 256") != std::string::npos);
        CHECK(s.samples == n);
    }
    for (int n = 12; n <= 63; n++)
        for (const Caps& caps : {wave32, wave16, sm60})
        {
            const Selection s = select(n, caps);
            CHECK(s.status == Status::Ok && s.path == Path::Original && !s.fallback && s.samples == n);
        }
    for (int n : {128, 256})
    {
        Selection s = select(n, wave32);
        CHECK(s.status == Status::Ok && s.path == Path::MinMax16 && !s.fallback && s.samples == n);
        for (const Caps& caps : {wave16, ranged, sm60})
        {
            s = select(n, caps);
            CHECK(s.status == Status::Ok && s.path == Path::Original && s.fallback && s.samples == n);
        }
        s = select(n, wave32, true);
        CHECK(s.path == Path::Original && s.fallback && s.samples == n);
        CHECK(select(n, noWave).status == Status::UnsupportedDevice);
        CHECK(select(n, sm51).status == Status::UnsupportedDevice);

        // Min/max pipeline failure keeps the count; both failing is an error.
        s = createPipeline(n, wave32, false, [](const std::string& f) { return f.rfind("sssmm16", 0) != 0; });
        CHECK(s.status == Status::Ok && s.path == Path::Original && s.fallback && s.samples == n);
        s = createPipeline(n, wave32, false, [](const std::string&) { return false; });
        CHECK(s.status == Status::PipelineCreationFailed);
    }
    CHECK(createPipeline(60, wave32, false, [](const std::string&) { return false; }).status == Status::PipelineCreationFailed);
    CHECK(createPipeline(64, wave32, false, [](const std::string&) { return true; }).status == Status::UnsupportedSampleCount);
    CHECK(shaderFile(60, Path::Original) == "sss_s60.cso");
    CHECK(shaderFile(256, Path::MinMax16) == "sssmm16_s256.cso");

    DispatchList list;
    std::string error;
    const float light[4] = {0.3f, 0.5f, 0.001f, 0.8f}, zero[4] = {0, 0, 0, 0};
    const float nan[4] = {std::nanf(""), 0, 0, 1}, huge[4] = {1e30f, 0, 0, 0};
    CHECK(buildDispatchList(light, 1920, 1080, list, error) && list.count > 0 && list.count <= 8);
    const Constants c = makeConstants(list, 0, 1920, 1080, Settings{});
    CHECK(c.flags == 0 && c.shadowContrast == 4.0f && c.waveOffset[0] == list.dispatch[0].waveOffset[0]);
    CHECK(!buildDispatchList(light, 0, 1080, list, error));
    CHECK(!buildDispatchList(light, 1920, 20000, list, error));
    CHECK(!buildDispatchList(zero, 1920, 1080, list, error));
    CHECK(!buildDispatchList(nan, 1920, 1080, list, error));
    CHECK(!buildDispatchList(huge, 1920, 1080, list, error) && !error.empty());

    // Finite input whose pixel position does not fit upstream's integer arithmetic.
    const float farX[4] = {1e6f, 0, 0, 0}, farY[4] = {0, -1e6f, 0, 1e-9f}, sideways[4] = {1.5f, -2.0f, 0, 0};
    CHECK(!buildDispatchList(farX, 1280, 720, list, error) && list.count == 0);
    CHECK(!buildDispatchList(farY, 1280, 720, list, error));
    CHECK(buildDispatchList(sideways, 16384, 16384, list, error)); // w = 0 is a normal directional light

    // Options: parallel rays and ownership.
    const Caps full{true, 0x66, 32, 32, true}, noInt64{true, 0x66, 32, 32, false}, intel{true, 0x66, 16, 16, false};
    Options owned, parallel;
    owned.owned = true;
    parallel.parallel = true;
    for (int n : {60, 128, 256})
    {
        Selection s = select(n, full, owned);
        CHECK(s.status == Status::Ok && s.owned && !s.parallel);
        CHECK(shaderFile(s) == (n >= 128 ? "sssmm16_own_s" : "sss_own_s") + std::to_string(n) + ".cso");
        CHECK(select(n, noInt64, owned).status == Status::UnsupportedDevice);
        CHECK(select(n, intel, owned).status == Status::UnsupportedDevice); // never silently unowned
        s = select(n, intel, parallel);
        CHECK(s.status == Status::Ok && s.parallel && s.owned && s.path == Path::Original);
        CHECK(shaderFile(s) == "sss_par_s" + std::to_string(n) + ".cso");
        s = createPipeline(n, full, owned, [](const std::string& f) { return f.find("_own") != std::string::npos && f.rfind("sssmm16", 0) != 0; });
        CHECK(s.status == Status::Ok && s.owned && s.path == Path::Original);
        CHECK(createPipeline(n, full, owned, [](const std::string& f) { return f.find("_own") == std::string::npos; }).status == Status::PipelineCreationFailed);
    }
    CHECK(shaderFile(select(60, full, Options{})) == shaderFile(60, Path::Original));

    const float atInfinity[4] = {0.5f, 1.0f, 0, 0};
    CHECK(isParallelLight(atInfinity) && !isParallelLight(light));
    CHECK(buildParallelDispatchList(atInfinity, 1920, 1080, list, error) && list.count == 1);
    CHECK(list.dispatch[0].waveOffset[0] == 1920 && list.dispatch[0].waveOffset[1] == 1080);
    CHECK(!buildParallelDispatchList(light, 1920, 1080, list, error));
    // w == 0 with the finite dispatch: the light is on the side the direction points to.
    CHECK(buildDispatchList(atInfinity, 1920, 1080, list, error) && list.lightCoordinate[3] == 1.0f);
    const float behind[4] = {0.5f, 1.0f, 0.01f, -0.5f};
    CHECK(buildDispatchList(behind, 1920, 1080, list, error) && list.lightCoordinate[3] == -1.0f);
    CHECK(!buildParallelDispatchList(zero, 1920, 1080, list, error));
    CHECK(!buildParallelDispatchList(nan, 1920, 1080, list, error));
    CHECK(!buildParallelDispatchList(atInfinity, 0, 1080, list, error));
    CHECK(buildDispatchList(light, 1920, 1080, list, error, true) && list.count > 0);
    CHECK(!buildDispatchList(sideways, 1920, 1080, list, error, true)); // beyond 2^20 pixels

    if (argc > 1)
        for (int n : {16, 32, 60, 128, 256})
        {
            CHECK(std::filesystem::exists(std::filesystem::path(argv[1]) / shaderFile(n, Path::Original)));
            if (isExtendedCount(n))
                CHECK(std::filesystem::exists(std::filesystem::path(argv[1]) / shaderFile(n, Path::MinMax16)));
        }
    std::printf("selection_test: %d failures\n", failures);
    return failures ? 1 : 0;
}
