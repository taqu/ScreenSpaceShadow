// Minimal D3D12 integration of ScreenSpaceShadows.hlsl.
//
//   sss_example [--samples N] [--original] [--owned] [--adapter NAME] [--width W] [--height H]
//               [--shaders DIR] [--out mask.bmp] [--debug] [--light x,y,z] [--clear 0|1]
//
// --clear changes the mask clear value (integration default 1). Pixels that differ between a
// --clear 0 and a --clear 1 run are those no thread writes.
//
// Renders a procedural depth buffer (ground plane and boxes), computes the shadow mask of a
// directional light and writes it as a greyscale BMP (white = lit).
#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "sss/screen_space_shadows.h"

using Microsoft::WRL::ComPtr;

namespace
{
void check(HRESULT hr, const char* what)
{
    if (FAILED(hr))
    {
        char text[128];
        std::snprintf(text, sizeof(text), "%s failed (0x%08lx)", what, static_cast<unsigned long>(hr));
        throw std::runtime_error(text);
    }
}

// ---------------------------------------------------------------- scene

struct V3
{
    float x, y, z;
};
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 normalize(V3 a)
{
    const float l = std::sqrt(dot(a, a));
    return {a.x / l, a.y / l, a.z / l};
}

struct Camera // left handed, reversed-Z: depth = near at 1, far at 0
{
    V3 pos{0, 3.0f, -5.0f}, right{}, up{}, forward{};
    float sx = 0, sy = 0, a = 0, b = 0; // ndc.xy = view.xy * s / view.z, depth = a / view.z - b
    Camera(uint32_t w, uint32_t h)
    {
        forward = normalize(V3{0, 0.3f, 2.0f} - pos);
        right = normalize(cross({0, 1, 0}, forward));
        up = cross(forward, right);
        sy = 1.0f / std::tan(1.0471975512f * 0.5f); // 60 degrees vertical
        sx = sy * float(h) / float(w);
        const float nearZ = 0.1f, farZ = 100.0f;
        a = nearZ * farZ / (farZ - nearZ);
        b = nearZ / (farZ - nearZ);
    }
    // {direction to the light, 0} * viewProjection, without the w divide.
    void projectDirection(V3 l, float out[4]) const
    {
        const V3 v{dot(l, right), dot(l, up), dot(l, forward)};
        out[0] = v.x * sx;
        out[1] = v.y * sy;
        out[2] = -b * v.z;
        out[3] = v.z;
    }
};

struct Box
{
    V3 lo, hi;
};

std::vector<float> renderDepth(const Camera& cam, uint32_t w, uint32_t h)
{
    std::vector<Box> boxes{{{-0.6f, 0, 1.2f}, {0.2f, 1.1f, 1.8f}}, {{0.8f, 0, 2.4f}, {1.6f, 0.5f, 3.2f}}};
    for (int i = 0; i < 9; i++) // thin posts
    {
        const float x = -2.6f + 0.6f * float(i);
        boxes.push_back({{x, 0, 3.6f}, {x + 0.04f, 0.9f, 3.64f}});
    }
    std::vector<float> depth(size_t(w) * h, 0.0f);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++)
        {
            const float nx = (float(x) + 0.5f) / float(w) * 2 - 1, ny = 1 - (float(y) + 0.5f) / float(h) * 2;
            // Ray with view depth equal to the parameter t.
            const V3 dir{cam.forward.x + cam.right.x * nx / cam.sx + cam.up.x * ny / cam.sy,
                         cam.forward.y + cam.right.y * nx / cam.sx + cam.up.y * ny / cam.sy,
                         cam.forward.z + cam.right.z * nx / cam.sx + cam.up.z * ny / cam.sy};
            float best = dir.y < 0 ? -cam.pos.y / dir.y : 1e30f;
            const float o[3] = {cam.pos.x, cam.pos.y, cam.pos.z}, d[3] = {dir.x, dir.y, dir.z};
            for (const Box& box : boxes)
            {
                const float lo[3] = {box.lo.x, box.lo.y, box.lo.z}, hi[3] = {box.hi.x, box.hi.y, box.hi.z};
                float t0 = 0, t1 = best;
                for (int i = 0; i < 3 && t0 <= t1; i++)
                {
                    const float inv = 1.0f / d[i], p = (lo[i] - o[i]) * inv, q = (hi[i] - o[i]) * inv;
                    t0 = std::max(t0, std::min(p, q));
                    t1 = std::min(t1, std::max(p, q));
                }
                if (t0 <= t1)
                    best = std::min(best, t0);
            }
            if (best < 100.0f)
                depth[size_t(y) * w + x] = cam.a / best - cam.b;
        }
    return depth;
}

void writeBmp(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& grey)
{
    const uint32_t row = (w * 3 + 3) & ~3u, size = 54 + row * h;
    std::vector<uint8_t> file(size, 0);
    auto put = [&](size_t at, uint32_t v) { std::memcpy(&file[at], &v, 4); };
    file[0] = 'B';
    file[1] = 'M';
    put(2, size);
    put(10, 54);
    put(14, 40);
    put(18, w);
    put(22, h);
    file[26] = 1;
    file[28] = 24;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++)
            std::memset(&file[54 + size_t(h - 1 - y) * row + size_t(x) * 3], grey[size_t(y) * w + x], 3);
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), std::streamsize(file.size()));
    if (!out)
        throw std::runtime_error("cannot write " + path);
}

// ---------------------------------------------------------------- D3D12

struct Options
{
    int samples = 60;
    bool original = false, owned = false, debug = false;
    uint32_t width = 1280, height = 720;
    std::string adapter, shaders, out = "mask.bmp";
    V3 light{0.55f, 0.55f, 0.35f}; // direction to the light
    float clear = 1.0f;
};

Options parse(int argc, char** argv)
{
    Options o;
    std::string exe = argv[0];
    const size_t slash = exe.find_last_of("\\/");
    o.shaders = (slash == std::string::npos ? std::string(".") : exe.substr(0, slash)) + "/shaders";
    for (int i = 1; i < argc; i++)
    {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (++i >= argc)
                throw std::runtime_error("missing value for " + a);
            return argv[i];
        };
        if (a == "--samples")
            o.samples = std::stoi(value());
        else if (a == "--original")
            o.original = true;
        else if (a == "--owned")
            o.owned = true;
        else if (a == "--debug")
            o.debug = true;
        else if (a == "--width")
            o.width = uint32_t(std::stoul(value()));
        else if (a == "--height")
            o.height = uint32_t(std::stoul(value()));
        else if (a == "--adapter")
            o.adapter = value();
        else if (a == "--shaders")
            o.shaders = value();
        else if (a == "--out")
            o.out = value();
        else if (a == "--clear")
            o.clear = std::stof(value());
        else if (a == "--light")
        {
            const std::string v = value();
            if (sscanf_s(v.c_str(), "%f,%f,%f", &o.light.x, &o.light.y, &o.light.z) != 3)
                throw std::runtime_error("--light needs x,y,z");
        }
        else
            throw std::runtime_error("unknown argument " + a);
    }
    return o;
}

ComPtr<ID3D12Resource> createResource(ID3D12Device* device, D3D12_HEAP_TYPE heapType, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap{heapType};
    ComPtr<ID3D12Resource> r;
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r)), "CreateCommittedResource");
    return r;
}

D3D12_RESOURCE_DESC bufferDesc(uint64_t size)
{
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc = {1, 0};
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return d;
}

D3D12_RESOURCE_DESC textureDesc(uint32_t w, uint32_t h, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags)
{
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = w;
    d.Height = h;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.Format = format;
    d.SampleDesc = {1, 0};
    d.Flags = flags;
    return d;
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &b);
}

int run(const Options& o)
{
    if (o.debug)
    {
        ComPtr<ID3D12Debug> debug;
        check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "debug layer");
        debug->EnableDebugLayer();
    }
    ComPtr<IDXGIFactory6> factory;
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2");
    ComPtr<IDXGIAdapter1> adapter;
    std::string adapterName;
    for (UINT i = 0;; i++)
    {
        ComPtr<IDXGIAdapter1> a;
        if (factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a)) != S_OK)
            break;
        DXGI_ADAPTER_DESC1 d;
        a->GetDesc1(&d);
        char name[256];
        WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, sizeof(name), nullptr, nullptr);
        if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && std::string(name).find(o.adapter) != std::string::npos)
        {
            adapter = a;
            adapterName = name;
            break;
        }
    }
    if (!adapter)
        throw std::runtime_error("no adapter matches '" + o.adapter + "'");
    ComPtr<ID3D12Device> device;
    check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "D3D12CreateDevice");

    // 1. Capabilities.
    sss::Caps caps;
    // A runtime that does not know a model value fails the query, so try from the highest one used.
    D3D12_FEATURE_DATA_SHADER_MODEL sm{};
    HRESULT smResult = E_INVALIDARG;
    for (int model = D3D_SHADER_MODEL_6_6; model >= D3D_SHADER_MODEL_6_0 && FAILED(smResult); model--)
    {
        sm.HighestShaderModel = D3D_SHADER_MODEL(model);
        smResult = device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm));
    }
    check(smResult, "shader model");
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 options{};
    check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &options, sizeof(options)), "options1");
    caps.shaderModel = uint32_t(sm.HighestShaderModel);
    caps.waveOps = options.WaveOps != 0;
    caps.waveLaneMin = options.WaveLaneCountMin;
    caps.waveLaneMax = options.WaveLaneCountMax;
    caps.int64Ops = options.Int64ShaderOps != 0;

    // The light decides the dispatch: a light perpendicular to the view axis has no finite screen
    // position (clip w == 0), and its rays are parallel.
    const uint32_t w = o.width, h = o.height;
    const Camera camera(w, h);
    float lightProjection[4];
    camera.projectDirection(normalize(o.light), lightProjection);
    if (std::fabs(dot(normalize(o.light), camera.forward)) < 1e-6f) // rounding of an exact case
        lightProjection[2] = lightProjection[3] = 0;

    // 2. Root signature: b0 = 14 root constants, t0 and u0 in tables, s0 = point/border sampler.
    D3D12_DESCRIPTOR_RANGE srvRange{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_DESCRIPTOR_RANGE uavRange{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, sizeof(sss::Constants) / 4};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable = {1, &srvRange};
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable = {1, &uavRange};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK; // far depth with reversed-Z
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC rootDesc{3, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob, error;
    check(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "root signature");
    ComPtr<ID3D12RootSignature> root;
    check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)), "CreateRootSignature");

    // 3. Pipeline selection.
    ComPtr<ID3D12PipelineState> pso;
    sss::Options request;
    request.forceOriginal = o.original;
    request.owned = o.owned;
    request.parallel = sss::isParallelLight(lightProjection);
    const sss::Selection selection = sss::createPipeline(o.samples, caps, request, [&](const std::string& file) {
        std::ifstream in(o.shaders + "/" + file, std::ios::binary);
        if (!in)
            return false;
        const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
        d.pRootSignature = root.Get();
        d.CS = {bytes.data(), bytes.size()};
        return SUCCEEDED(device->CreateComputePipelineState(&d, IID_PPV_ARGS(pso.ReleaseAndGetAddressOf())));
    });
    std::printf("adapter: %s\nsamples: %d\nselection: %s%s\n", adapterName.c_str(), o.samples, selection.message.c_str(),
                selection.fallback ? " [fallback]" : "");
    if (selection.status != sss::Status::Ok)
        return 2;

    // 4. Inputs and dispatch list.
    sss::DispatchList list;
    std::string problem;
    if (selection.parallel ? !sss::buildParallelDispatchList(lightProjection, w, h, list, problem)
                           : !sss::buildDispatchList(lightProjection, w, h, list, problem, selection.owned))
        throw std::runtime_error(problem);
    const std::vector<float> depth = renderDepth(camera, w, h);

    // 5. Resources: depth SRV (R32_FLOAT), mask UAV (R8_UNORM).
    const D3D12_RESOURCE_DESC depthDesc = textureDesc(w, h, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_NONE);
    const D3D12_RESOURCE_DESC maskDesc = textureDesc(w, h, DXGI_FORMAT_R8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    auto depthTexture = createResource(device.Get(), D3D12_HEAP_TYPE_DEFAULT, depthDesc, D3D12_RESOURCE_STATE_COPY_DEST);
    auto mask = createResource(device.Get(), D3D12_HEAP_TYPE_DEFAULT, maskDesc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT depthLayout{}, maskLayout{};
    uint64_t depthBytes = 0, maskBytes = 0;
    device->GetCopyableFootprints(&depthDesc, 0, 1, 0, &depthLayout, nullptr, nullptr, &depthBytes);
    device->GetCopyableFootprints(&maskDesc, 0, 1, 0, &maskLayout, nullptr, nullptr, &maskBytes);
    auto upload = createResource(device.Get(), D3D12_HEAP_TYPE_UPLOAD, bufferDesc(depthBytes), D3D12_RESOURCE_STATE_GENERIC_READ);
    auto readback = createResource(device.Get(), D3D12_HEAP_TYPE_READBACK, bufferDesc(maskBytes), D3D12_RESOURCE_STATE_COPY_DEST);
    uint8_t* mapped = nullptr;
    check(upload->Map(0, nullptr, reinterpret_cast<void**>(&mapped)), "Map upload");
    for (uint32_t y = 0; y < h; y++)
        std::memcpy(mapped + size_t(y) * depthLayout.Footprint.RowPitch, &depth[size_t(y) * w], size_t(w) * 4);
    upload->Unmap(0, nullptr);

    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    ComPtr<ID3D12DescriptorHeap> heap, clearHeap;
    check(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)), "CreateDescriptorHeap");
    heapDesc = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    check(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&clearHeap)), "CreateDescriptorHeap");
    const UINT increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto cpu = heap->GetCPUDescriptorHandleForHeapStart();
    device->CreateShaderResourceView(depthTexture.Get(), nullptr, cpu);
    cpu.ptr += increment;
    device->CreateUnorderedAccessView(mask.Get(), nullptr, nullptr, cpu);
    device->CreateUnorderedAccessView(mask.Get(), nullptr, nullptr, clearHeap->GetCPUDescriptorHandleForHeapStart());

    // 6. Record.
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    check(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)), "CreateCommandQueue");
    check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "CreateCommandAllocator");
    check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&commands)), "CreateCommandList");

    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = upload.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint = depthLayout;
    to.pResource = depthTexture.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    commands->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(commands.Get(), depthTexture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    ID3D12DescriptorHeap* heaps[] = {heap.Get()};
    commands->SetDescriptorHeaps(1, heaps);
    auto gpu = heap->GetGPUDescriptorHandleForHeapStart();
    const auto srvTable = gpu;
    gpu.ptr += increment;
    const float lit[4] = {o.clear, o.clear, o.clear, o.clear}; // 1: pixels no thread writes stay lit
    commands->ClearUnorderedAccessViewFloat(gpu, clearHeap->GetCPUDescriptorHandleForHeapStart(), mask.Get(), lit, 0, nullptr);
    D3D12_RESOURCE_BARRIER uav{};
    uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    uav.UAV.pResource = mask.Get();
    commands->ResourceBarrier(1, &uav);

    commands->SetComputeRootSignature(root.Get());
    commands->SetPipelineState(pso.Get());
    commands->SetComputeRootDescriptorTable(1, srvTable);
    commands->SetComputeRootDescriptorTable(2, gpu);
    const sss::Settings settings;
    for (int i = 0; i < list.count; i++) // no barrier is needed between the dispatches of one light
    {
        const sss::Constants constants = sss::makeConstants(list, i, w, h, settings);
        commands->SetComputeRoot32BitConstants(0, sizeof(constants) / 4, &constants, 0);
        commands->Dispatch(list.dispatch[i].groupsX, list.dispatch[i].groupsY, list.dispatch[i].groupsZ);
    }
    commands->ResourceBarrier(1, &uav);

    transition(commands.Get(), mask.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    from = {};
    from.pResource = mask.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to = {};
    to.pResource = readback.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = maskLayout;
    commands->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    check(commands->Close(), "Close");

    // 7. Submit, wait, save.
    ID3D12CommandList* lists[] = {commands.Get()};
    queue->ExecuteCommandLists(1, lists);
    ComPtr<ID3D12Fence> fence;
    check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "CreateFence");
    check(queue->Signal(fence.Get(), 1), "Signal");
    check(fence->SetEventOnCompletion(1, nullptr), "wait"); // a null event blocks
    check(device->GetDeviceRemovedReason(), "device removed");

    check(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)), "Map readback");
    std::vector<uint8_t> grey(size_t(w) * h);
    for (uint32_t y = 0; y < h; y++)
        std::memcpy(&grey[size_t(y) * w], mapped + size_t(y) * maskLayout.Footprint.RowPitch, w);
    readback->Unmap(0, nullptr);
    const size_t shadowed = size_t(std::count_if(grey.begin(), grey.end(), [](uint8_t v) { return v < 128; }));
    writeBmp(o.out, w, h, grey);
    std::printf("dispatches: %d\nshadowed pixels: %zu\nwrote %s\n", list.count, shadowed, o.out.c_str());

    if (o.debug)
    {
        ComPtr<ID3D12InfoQueue> info;
        if (SUCCEEDED(device.As(&info)) && info->GetNumStoredMessages() > 0)
        {
            UINT64 bad = 0;
            for (UINT64 i = 0; i < info->GetNumStoredMessages(); i++)
            {
                SIZE_T length = 0;
                info->GetMessage(i, nullptr, &length);
                std::vector<char> storage(length);
                auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
                info->GetMessage(i, m, &length);
                if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
                {
                    std::printf("D3D12: %s\n", m->pDescription);
                    bad++;
                }
            }
            if (bad)
                return 3;
        }
    }
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        return run(parse(argc, argv));
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
