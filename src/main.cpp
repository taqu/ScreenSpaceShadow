// sss_harness: deterministic screen-space shadow runner.
//   sss_harness caps [options]
//   sss_harness run <jobs.txt> --out <results.jsonl> [options]
//   sss_harness selftest
// Options: --adapter <substring> --shaders <dir> --debug --gbv
// A job is one line of space separated key=value pairs (see tools/benchmark).
#define _CRT_SECURE_NO_WARNINGS
#include "gpu.h"
#include "scenes.h"

#include <algorithm>
#include <sstream>

#pragma warning(push, 0)
#include "../third_party/bend_sss/bend_sss_cpu.h"
#pragma warning(pop)

void harnessParallelDispatch(const float lightProjection[4], unsigned width, unsigned height, float lightCoordinate[4], unsigned groups[3]);
void harnessHostDispatch(const float lightProjection[4], unsigned width, unsigned height, bool owned, float lightCoordinate[4], int& count,
                         int (*groups)[3], int (*waveOffsets)[2]);

using namespace sss;

namespace
{
constexpr int kGroupWidth = 64; // upstream WAVE_SIZE (logical sharing width)
constexpr int kBatch = 25;      // measured iterations per command list

struct Job
{
    std::map<std::string, std::string> kv;
    std::string str(const std::string& k, const std::string& def = "") const
    {
        auto it = kv.find(k);
        return it == kv.end() ? def : it->second;
    }
    int num(const std::string& k, int def) const { return kv.count(k) ? std::stoi(kv.at(k)) : def; }
    float real(const std::string& k, float def) const { return kv.count(k) ? std::stof(kv.at(k)) : def; }
    Vec3 vec(const std::string& k, Vec3 def) const
    {
        if (!kv.count(k))
            return def;
        Vec3 v{};
        if (std::sscanf(kv.at(k).c_str(), "%f,%f,%f", &v.x, &v.y, &v.z) != 3)
            throw std::runtime_error("bad vector " + k);
        return v;
    }
};

std::vector<std::string> split(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string t;
    while (std::getline(ss, t, sep))
        if (!t.empty())
            out.push_back(t);
    return out;
}

struct Constants // must match shaders/common.hlsli
{
    float light[4];
    int waveOffset[2];
    float farDepth, nearDepth;
    float invSize[2];
    float thickness, bilinearThreshold, contrast;
    uint32_t flags;
    int size[2];
    uint32_t writerBase, groupsX, groupsY;
    float biasConstant, biasSlope, biasMax;
};

struct FarConstants // must match shaders/pyramid.hlsli
{
    float light[4];
    float thickness, bias;
    uint32_t firstStep, lastStep;
    int size[2];
    uint32_t level, maxLevel;
    float tau;
};

struct TemporalConstants // must match shaders/temporal.hlsl
{
    float reproject[16];
    int size[2];
    float alpha, depthTolerance;
    uint32_t reset;
};

struct Frame // all resources for one resolution
{
    uint32_t w = 0, h = 0;
    DXGI_FORMAT maskFormat = DXGI_FORMAT_R32_FLOAT;
    ComPtr<ID3D12Resource> depth, mask, upload, readback, diag, diagReadback, diagZero;
    ComPtr<ID3D12DescriptorHeap> heap, clearHeap;
    ComPtr<ID3D12Resource> pyramid, history[2], bufferReadback;
    ComPtr<ID3D12Resource> owner; // deterministic near results + half-resolution far results
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}, maskFootprint{};
    bool depthUploaded = false;
};

constexpr int kDiagStride = 7;

// Exact cell count of levels 1..maxLevel with ceil-divided sizes.
uint64_t pyramidCells(uint32_t w, uint32_t h, uint32_t maxLevel = 31)
{
    uint64_t total = 0;
    for (uint32_t l = 1; l <= maxLevel; l++)
    {
        const uint64_t lw = (uint64_t(w) + (1ull << l) - 1) >> l, lh = (uint64_t(h) + (1ull << l) - 1) >> l;
        total += lw * lh;
        if (lw == 1 && lh == 1)
            break;
    }
    return std::max<uint64_t>(total, 1);
}

Frame createFrame(Gpu& g, uint32_t w, uint32_t h, DXGI_FORMAT maskFormat, bool withDiag)
{
    Frame f;
    f.w = w;
    f.h = h;
    f.maskFormat = maskFormat;
    f.depth = g.texture(w, h, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_STATE_COPY_DEST, false);
    f.mask = g.texture(w, h, maskFormat, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true);

    D3D12_RESOURCE_DESC dd = f.depth->GetDesc(), md = f.mask->GetDesc();
    uint64_t depthBytes = 0, maskBytes = 0;
    g.device->GetCopyableFootprints(&dd, 0, 1, 0, &f.footprint, nullptr, nullptr, &depthBytes);
    g.device->GetCopyableFootprints(&md, 0, 1, 0, &f.maskFootprint, nullptr, nullptr, &maskBytes);
    f.upload = g.buffer(depthBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    f.readback = g.buffer(maskBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);

    const uint64_t diagBytes = withDiag ? uint64_t(w) * h * kDiagStride * 4 : 256;
    f.diag = g.buffer(diagBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
    if (withDiag)
    {
        f.diagReadback = g.buffer(diagBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        f.diagZero = g.buffer(diagBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        void* p = nullptr;
        check(f.diagZero->Map(0, nullptr, &p), "Map");
        std::memset(p, 0, diagBytes);
        f.diagZero->Unmap(0, nullptr);
    }

    f.pyramid = g.buffer(pyramidCells(w, h) * 8, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
    for (auto& history : f.history)
        history = g.buffer(uint64_t(w) * h * 8, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
    f.bufferReadback = g.buffer(std::max(uint64_t(w) * h, pyramidCells(w, h)) * 8, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);

    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 9, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    check(g.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&f.heap)), "CreateDescriptorHeap");
    hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    check(g.device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&f.clearHeap)), "CreateDescriptorHeap");

    const UINT inc = g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto cpu = f.heap->GetCPUDescriptorHandleForHeapStart();
    for (int i = 0; i < 8; i++, cpu.ptr += inc)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R32_FLOAT;
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels = 1;
        g.device->CreateShaderResourceView(i == 0 ? f.depth.Get() : nullptr, &sv, cpu);
    }
    g.device->CreateUnorderedAccessView(f.mask.Get(), nullptr, nullptr, cpu);
    g.device->CreateUnorderedAccessView(f.mask.Get(), nullptr, nullptr, f.clearHeap->GetCPUDescriptorHandleForHeapStart());
    return f;
}

void uploadDepth(Gpu& g, Frame& f, const std::vector<float>& depth)
{
    uint8_t* p = nullptr;
    D3D12_RANGE none{0, 0};
    check(f.upload->Map(0, &none, reinterpret_cast<void**>(&p)), "Map upload");
    for (uint32_t y = 0; y < f.h; y++)
        std::memcpy(p + y * f.footprint.Footprint.RowPitch, depth.data() + size_t(y) * f.w, f.w * 4);
    f.upload->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION dst{f.depth.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION src{f.upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    src.PlacedFootprint = f.footprint;
    g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    g.barrier(f.depth.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    g.execute();
}

struct Setup // a fully described shadow problem
{
    uint32_t w, h;
    Camera cam;
    Vec3 light;
    Constants constants{};
    float clipLight[4]{};
    Bend::DispatchList dispatches{};
};

Setup makeSetup(const Job& job)
{
    Setup s;
    s.w = job.num("w", 1920);
    s.h = job.num("h", 1080);
    s.cam.pos = job.vec("cam", s.cam.pos);
    s.cam.target = job.vec("target", s.cam.target);
    s.light = normalize(job.vec("light", {0.5f, 0.6f, 0.3f}));
    const View v = makeView(s.cam, s.w, s.h);
    float* lp = s.clipLight;
    projectDirection(v, s.light, lp);
    if (job.kv.count("clip_w")) // explicit clip-space light for the finite dispatch: (clip.xyz, clip_w)
    {
        const Vec3 clip = job.vec("clip", {});
        lp[0] = clip.x;
        lp[1] = clip.y;
        lp[2] = clip.z;
        lp[3] = job.real("clip_w", 0);
    }
    int viewport[2] = {int(s.w), int(s.h)}, mn[2] = {0, 0}, mx[2] = {int(s.w), int(s.h)};
    // Owned modes pad the render bounds by one pixel: upstream rounds the light position
    // when bounding quadrants but floors it in the shader, leaving edge columns undispatched.
    // Only the near kernel name decides dispatch and constants, not "#tag" aliases or passes.
    const std::string requested = job.str("variant", "orig");
    const std::string variant = requested.substr(0, requested.find_first_of("/+#"));
    if (variant.find("own") != std::string::npos)
    {
        mn[0] = mn[1] = -1;
        mx[0] += 1;
        mx[1] += 1;
    }
    s.dispatches = Bend::BuildDispatchList(lp, viewport, mn, mx, false, kGroupWidth);
    Constants& c = s.constants;
    std::memcpy(c.light, s.dispatches.LightCoordinate_Shader, sizeof(c.light));
    if (lp[3] == 0 && job.num("light_side", 0)) // the host library's w == 0 correction
        c.light[3] = 1;
    c.farDepth = 0;
    c.nearDepth = 1;
    c.invSize[0] = 1.0f / s.w;
    c.invSize[1] = 1.0f / s.h;
    c.thickness = job.real("thickness", 0.005f); // upstream defaults
    c.bilinearThreshold = job.real("bilinear", 0.02f);
    c.contrast = job.real("contrast", 4.0f);
    c.flags = job.num("flags", 0);
    c.size[0] = s.w;
    c.size[1] = s.h;
    c.biasConstant = job.real("bias_const", 0);
    c.biasSlope = job.real("bias_slope", 0);
    c.biasMax = job.real("bias_max", 0.01f);
    // host=1: list and light coordinate come from the shipping host library, not the calls above.
    if (job.num("host", 0) && variant.find("par") == std::string::npos)
    {
        int groups[8][3], offsets[8][2];
        s.dispatches = {};
        harnessHostDispatch(lp, s.w, s.h, variant.find("own") != std::string::npos, c.light, s.dispatches.DispatchCount, groups, offsets);
        for (int i = 0; i < s.dispatches.DispatchCount; i++)
        {
            std::memcpy(s.dispatches.Dispatch[i].WaveCount, groups[i], sizeof(groups[i]));
            std::memcpy(s.dispatches.Dispatch[i].WaveOffset_Shader, offsets[i], sizeof(offsets[i]));
        }
        std::memcpy(s.dispatches.LightCoordinate_Shader, c.light, sizeof(c.light));
    }
    // "par" kernels: one sheared-grid dispatch built by the host (clip w must be 0).
    if (variant.find("par") != std::string::npos)
    {
        if (job.kv.count("clip"))
        {
            const Vec3 clip = job.vec("clip", {});
            lp[0] = clip.x;
            lp[1] = clip.y;
            lp[2] = clip.z;
            lp[3] = 0;
        }
        unsigned groups[3];
        s.dispatches = {};
        harnessParallelDispatch(lp, s.w, s.h, c.light, groups);
        s.dispatches.DispatchCount = 1;
        Bend::DispatchData& d = s.dispatches.Dispatch[0];
        for (int i = 0; i < 3; i++)
            d.WaveCount[i] = int(groups[i]);
        d.WaveOffset_Shader[0] = int(s.w);
        d.WaveOffset_Shader[1] = int(s.h);
    }
    // "jit" kernels read strength and frame index where the research kernels read the size.
    if (variant.find("jit") != std::string::npos)
    {
        const float strength = job.real("jitter", 0.5f);
        std::memcpy(&c.size[0], &strength, 4);
        c.size[1] = job.num("frame", 0);
    }
    return s;
}

// "orig" keeps the upstream wave size; all other variants are compiled for Wave32.
// A "#tag" suffix times the same kernel under a second name (A/A control).
std::string shaderName(const std::string& variant, int samples) { return variant.substr(0, variant.find('#')) + "_s" + std::to_string(samples); }

// Diagnostic kernels write large UAVs through unsized root descriptors, so they may
// only run in diagnostic jobs, which allocate those buffers.
void requireKernel(const std::string& variant, bool diagnosticJob)
{
    const bool diagnosticKernel = variant.rfind("diag", 0) == 0 || variant.rfind("rec", 0) == 0;
    if (diagnosticKernel != diagnosticJob)
        throw std::runtime_error("variant '" + variant + "' is not allowed in a " + (diagnosticJob ? "diagnostic" : "production") + " job");
}

void bindCommon(Gpu& g, Frame& f, ID3D12Resource* writers = nullptr)
{
    ID3D12DescriptorHeap* heaps[] = {f.heap.Get()};
    g.list->SetDescriptorHeaps(1, heaps);
    g.list->SetComputeRootSignature(g.root.Get());
    auto gpu = f.heap->GetGPUDescriptorHandleForHeapStart();
    const UINT inc = g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g.list->SetComputeRootDescriptorTable(1, gpu);
    gpu.ptr += 8 * inc;
    g.list->SetComputeRootDescriptorTable(2, gpu);
    g.list->SetComputeRootUnorderedAccessView(3, f.diag->GetGPUVirtualAddress());
    g.list->SetComputeRootUnorderedAccessView(4, (writers ? writers : f.diag.Get())->GetGPUVirtualAddress());
}

void clearMask(Gpu& g, Frame& f, float value)
{
    const float c[4] = {value, value, value, value};
    auto gpu = f.heap->GetGPUDescriptorHandleForHeapStart();
    gpu.ptr += 8 * g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    g.list->ClearUnorderedAccessViewFloat(gpu, f.clearHeap->GetCPUDescriptorHandleForHeapStart(), f.mask.Get(), c, 0, nullptr);
    g.uavBarrier(f.mask.Get());
}

// Initialises the deterministic-mode owner buffer (not part of timed work: the
// composite pass keeps it reset afterwards).
void clearOwner(Gpu& g, Frame& f)
{
    if (!f.owner) // allocated on first use: other variants carry no extra memory
        f.owner = g.buffer((uint64_t(f.w) * f.h + uint64_t((f.w + 1) / 2) * ((f.h + 1) / 2)) * 4, D3D12_HEAP_TYPE_DEFAULT,
                           D3D12_RESOURCE_STATE_COMMON, true);
    FarConstants c{};
    c.size[0] = f.w;
    c.size[1] = f.h;
    g.list->SetPipelineState(g.pso("owner_clear"));
    g.list->SetComputeRootUnorderedAccessView(3, f.owner->GetGPUVirtualAddress());
    g.list->SetComputeRoot32BitConstants(0, sizeof(c) / 4, &c, 0);
    g.list->Dispatch((f.w + 7) / 8, (f.h + 7) / 8, 1);
    g.uavBarrier(f.owner.Get());
}

// Number of threads in dispatches [0, count).
uint32_t writerBase(const Setup& s, int count)
{
    uint32_t n = 0;
    for (int i = 0; i < count; i++)
    {
        const int* w = s.dispatches.Dispatch[i].WaveCount;
        n += uint32_t(w[0]) * w[1] * w[2] * kGroupWidth;
    }
    return n;
}

void dispatchShadow(Gpu& g, const Setup& s, ID3D12PipelineState* pso, int only = -1, bool serialize = false)
{
    g.list->SetPipelineState(pso);
    for (int i = 0; i < s.dispatches.DispatchCount; i++)
    {
        if (only >= 0 && i != only)
            continue;
        if (serialize && i)
            g.uavBarrier(); // diagnostic only; upstream does not require ordering between dispatches
        const Bend::DispatchData& d = s.dispatches.Dispatch[i];
        Constants c = s.constants;
        c.writerBase = writerBase(s, i);
        c.waveOffset[0] = d.WaveOffset_Shader[0];
        c.waveOffset[1] = d.WaveOffset_Shader[1];
        c.groupsX = d.WaveCount[0];
        c.groupsY = d.WaveCount[1];
        g.list->SetComputeRoot32BitConstants(0, sizeof(c) / 4, &c, 0);
        g.list->Dispatch(d.WaveCount[0], d.WaveCount[1], d.WaveCount[2]);
    }
}

// "NEAR[/SC][+FAR/REACH][+TEMPORAL]", e.g. "orig/32+hiz/256+clamp".
// NEAR: a near-field kernel or "none". FAR: lin, hiz, hizr (pyramid reused), lind, hizd.
struct Spec
{
    std::string near, far, temporal;
    bool ignoreEdges = false;
    // Deterministic near ("det", "detmm16", "auto" resolved to them) only:
    bool skip0 = false; // no far march where the near result is exactly 0
    int farFirst = 0;   // "fromK": first far step; 0 selects n - 8
    int half = 0;       // 0 full resolution, 1 half with depth fallback, 2 without
    float tau = 0;      // "tauK": half-resolution depth fallback threshold K/1000 (0: job default)
    int sc = 60, reach = 0;
};

Spec parseSpec(const std::string& text, int defaultSamples)
{
    Spec s;
    s.sc = defaultSamples;
    const std::string body = text.substr(0, text.find('#')); // "#tag": A/A alias
    const std::vector<std::string> parts = split(body, '+');
    for (size_t i = 0; i < parts.size(); i++)
    {
        const std::vector<std::string> p = split(parts[i], '/');
        if (i == 0)
        {
            s.near = p.at(0);
            if (p.size() > 1)
                s.sc = std::stoi(p[1]);
        }
        else if (p[0] == "edges")
            s.ignoreEdges = true;
        else if (p[0] == "skip0")
            s.skip0 = true;
        else if (p[0].rfind("from", 0) == 0)
            s.farFirst = std::stoi(p[0].substr(4));
        else if (p[0] == "half" || p[0] == "halfnf")
            s.half = p[0] == "half" ? 1 : 2;
        else if (p[0].rfind("tau", 0) == 0)
            s.tau = std::stoi(p[0].substr(3)) / 1000.0f;
        else if (p[0] == "reproj" || p[0] == "clamp")
            s.temporal = p[0];
        else
        {
            s.far = p.at(0);
            s.reach = std::stoi(p.at(1));
        }
    }
    return s;
}

bool isDiagnostic(const std::string& kernel) { return kernel.rfind("diag", 0) == 0 || kernel.rfind("rec", 0) == 0 || kernel == "lind" || kernel == "hizd"; }

// Near and far diagnostics use the same UAV slots with different layouts, and a
// reused pyramid (hizr) is only valid where the benchmark builds it first.
bool isDeterministic(const Spec& s) { return s.near.rfind("det", 0) == 0; }

// The owned modes' float32 ownership is only declared valid for projected lights within
// 2^20 pixels; beyond that the atomic deterministic path is selected.
void applyOwnedRange(Spec& spec, const Setup& s)
{
    constexpr float kLimit = float(1 << 20);
    if (spec.near.find("sown") != std::string::npos &&
        (std::fabs(s.constants.light[0]) > kLimit || std::fabs(s.constants.light[1]) > kLimit))
        throw std::runtime_error("projected light outside the owned range");
    if (spec.near.rfind("owned", 0) != 0 || (std::fabs(s.constants.light[0]) <= kLimit && std::fabs(s.constants.light[1]) <= kLimit))
        return;
    const std::string replacement = "det" + spec.near.substr(5);
    std::fprintf(stderr, "note: projected light (%g, %g) outside the owned range; using %s\n", s.constants.light[0], s.constants.light[1],
                 replacement.c_str());
    spec.near = replacement;
}

void requireSpec(const Spec& s, bool diagnosticJob, bool benchmark = false)
{
    if ((s.skip0 || s.half) && (!isDeterministic(s) || s.far.empty()))
        throw std::runtime_error("skip0 and half need a deterministic near pass and a far pass");
    if (s.half && s.skip0)
        throw std::runtime_error("half already applies skip0; do not combine them");
    if (isDeterministic(s) && (diagnosticJob || !s.temporal.empty() || (!s.far.empty() && s.far != "lin" && s.far != "hiz")))
        throw std::runtime_error("unsupported deterministic pipeline");
    if (diagnosticJob && s.near != "none" && !s.far.empty())
        throw std::runtime_error("combined near/far diagnostics are not supported");
    if (s.far == "hizr" && !benchmark)
        throw std::runtime_error("hizr is a timing-only variant");
    if (s.near != "none")
        requireKernel(s.near, diagnosticJob);
    if (!s.far.empty())
    {
        if (s.far != "lin" && s.far != "hiz" && s.far != "hizr" && s.far != "lind" && s.far != "hizd")
            throw std::runtime_error("unknown far kernel " + s.far);
        if (isDiagnostic(s.far) != diagnosticJob)
            throw std::runtime_error("far kernel " + s.far + " does not match the job type");
    }
}

FarConstants farConstants(const Job& job, const Setup& s, const Spec& spec)
{
    FarConstants c{};
    const float* lp = s.clipLight;
    c.light[0] = (lp[0] * 0.5f + lp[3] * 0.5f) * s.w;
    c.light[1] = (-lp[1] * 0.5f + lp[3] * 0.5f) * s.h;
    c.light[2] = lp[2];
    c.light[3] = lp[3];
    c.thickness = job.real("far_thickness", 0.01f);
    c.bias = job.real("far_bias", 0.002f);
    // Overlap the near kernel's fade-out samples so no gap opens at the split.
    c.firstStep = job.num("far_first", spec.farFirst ? spec.farFirst : spec.near == "none" ? 1 : std::max(1, spec.sc - 8));
    c.lastStep = spec.reach;
    c.size[0] = s.w;
    c.size[1] = s.h;
    uint32_t levels = 0;
    while (((s.w - 1) >> levels) || ((s.h - 1) >> levels))
        levels++;
    c.maxLevel = std::min<uint32_t>(job.num("maxlevel", 6), levels);
    c.tau = spec.tau > 0 ? spec.tau : job.real("far_tau", 0.005f);
    return c;
}

void buildPyramid(Gpu& g, Frame& f, FarConstants c)
{
    g.list->SetPipelineState(g.pso("pyramid"));
    g.list->SetComputeRootUnorderedAccessView(4, f.pyramid->GetGPUVirtualAddress());
    for (uint32_t level = 1; level <= c.maxLevel; level++)
    {
        c.level = level;
        g.list->SetComputeRoot32BitConstants(0, sizeof(c) / 4, &c, 0);
        const uint32_t w = (f.w + (1u << level) - 1) >> level, h = (f.h + (1u << level) - 1) >> level;
        g.list->Dispatch((w + 7) / 8, (h + 7) / 8, 1);
        g.uavBarrier(f.pyramid.Get());
    }
}

// "auto" is the accepted selection rule (docs/phase1_report.md): block rejection only
// pays off for long reaches and needs a fixed 32-lane device; otherwise upstream.
constexpr int kAutoBlockSamples = 128;
std::string resolveKernel(const Gpu& g, const std::string& name, int samples)
{
    if (name != "auto")
        return name;
    const bool wave32 = g.adapterInfo.waveMin == 32 && g.adapterInfo.waveMax == 32;
    return wave32 && samples >= kAutoBlockSamples ? "mm16" : "orig";
}

// Records the spatial passes. Expects bindCommon() and a cleared mask.
void recordSpatial(Gpu& g, const Job& job, const Setup& s, Frame& f, const Spec& spec, int only = -1, bool serialize = false)
{
    const bool wave32 = g.adapterInfo.waveMin == 32 && g.adapterInfo.waveMax == 32;
    const std::string nearKernel = resolveKernel(g, spec.near, spec.sc);
    const bool det = isDeterministic(spec);
    if (!wave32 && (!spec.far.empty() || (nearKernel != "orig" && nearKernel != "sss" && nearKernel != "par" && nearKernel != "jit" && nearKernel != "parjit" && nearKernel != "none")))
        throw std::runtime_error("this mode requires a fixed 32-lane device (found " + std::to_string(g.adapterInfo.waveMin) + "-" +
                                 std::to_string(g.adapterInfo.waveMax) + " lanes); use 'auto' or 'orig'");
    if (nearKernel.find("own") != std::string::npos && !g.adapterInfo.int64Ops)
        throw std::runtime_error("the owned modes need Int64ShaderOps; use 'det', 'auto' or 'orig'");
    const FarConstants far = spec.far.empty() && !det ? FarConstants{} : farConstants(job, s, spec);
    if (det && writerBase(s, s.dispatches.DispatchCount) >= (1u << 24))
        throw std::runtime_error("too many writer threads for the deterministic mode");
    if (spec.far == "hiz" || spec.far == "hizd")
        buildPyramid(g, f, far);
    if (det)
        g.list->SetComputeRootUnorderedAccessView(3, f.owner->GetGPUVirtualAddress());
    if (spec.near != "none")
    {
        Setup configured = s;
        configured.constants.flags |= spec.ignoreEdges ? 2u : 0u;
        dispatchShadow(g, configured, g.pso(shaderName(resolveKernel(g, spec.near, spec.sc), spec.sc)), only, serialize);
    }
    if (det)
    {
        g.uavBarrier(); // near owner entries before they are consumed
        const std::string farName = spec.far == "hizr" ? "hiz" : spec.far; // hizr only reuses the pyramid
        auto pass = [&](const std::string& kernel, uint32_t w, uint32_t h) {
            g.list->SetPipelineState(g.pso(kernel));
            g.list->SetComputeRootUnorderedAccessView(4, f.pyramid->GetGPUVirtualAddress());
            g.list->SetComputeRoot32BitConstants(0, sizeof(far) / 4, &far, 0);
            g.list->Dispatch((w + 7) / 8, (h + 7) / 8, 1);
        };
        if (spec.far.empty())
            pass("resolve", s.w, s.h);
        else if (!spec.half)
            pass("far_" + farName + (spec.skip0 ? "_skip" : "_det"), s.w, s.h);
        else
        {
            pass("far_" + farName + "_half", (s.w + 1) / 2, (s.h + 1) / 2);
            g.uavBarrier(f.owner.Get());
            pass("far_" + farName + (spec.half == 1 ? "_comp" : "_compn"), s.w, s.h);
        }
        g.uavBarrier(f.owner.Get()); // entries are reset for the next frame
    }
    else if (!spec.far.empty())
    {
        g.uavBarrier(); // near writes before far overwrites
        g.list->SetPipelineState(g.pso("far_" + std::string(spec.far == "hizr" ? "hiz" : spec.far)));
        g.list->SetComputeRootUnorderedAccessView(4, f.pyramid->GetGPUVirtualAddress());
        g.list->SetComputeRoot32BitConstants(0, sizeof(far) / 4, &far, 0);
        g.list->Dispatch((s.w + 7) / 8, (s.h + 7) / 8, 1);
    }
}

void recordTemporal(Gpu& g, Frame& f, const Spec& spec, const TemporalConstants& c, int current)
{
    g.uavBarrier();
    g.list->SetPipelineState(g.pso("temporal_" + spec.temporal));
    g.list->SetComputeRootUnorderedAccessView(3, f.history[current]->GetGPUVirtualAddress());
    g.list->SetComputeRootUnorderedAccessView(4, f.history[1 - current]->GetGPUVirtualAddress());
    g.list->SetComputeRoot32BitConstants(0, sizeof(c) / 4, &c, 0);
    g.list->Dispatch((f.w + 7) / 8, (f.h + 7) / 8, 1);
    g.uavBarrier();
}

// Maps (ndc.xy, device depth, 1) of the current camera to previous clip space.
void reprojectionMatrix(const Camera& cam, const Camera& prevCam, int w, int h, float out[16])
{
    const View v = makeView(cam, w, h), p = makeView(prevCam, w, h);
    const Vec3 world[4] = {v.right * (1.0f / v.sx), v.up * (1.0f / v.sy), cam.pos * (1.0f / v.a), cam.pos * (v.b / v.a) + v.forward};
    const float worldW[4] = {0, 0, 1.0f / v.a, v.b / v.a};
    for (int i = 0; i < 4; i++)
    {
        const Vec3 q = world[i] - prevCam.pos * worldW[i];
        const float z = dot(q, p.forward);
        out[i * 4] = dot(q, p.right) * p.sx;
        out[i * 4 + 1] = dot(q, p.up) * p.sy;
        out[i * 4 + 2] = p.a * worldW[i] - p.b * z;
        out[i * 4 + 3] = z;
    }
}

std::vector<float> readMask(Gpu& g, Frame& f)
{
    g.barrier(f.mask.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{f.readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint = f.maskFootprint;
    D3D12_TEXTURE_COPY_LOCATION src{f.mask.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    g.barrier(f.mask.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    g.execute();
    std::vector<float> out(size_t(f.w) * f.h);
    uint8_t* p = nullptr;
    check(f.readback->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map readback");
    for (uint32_t y = 0; y < f.h; y++)
    {
        const uint8_t* row = p + y * f.maskFootprint.Footprint.RowPitch;
        for (uint32_t x = 0; x < f.w; x++)
            out[size_t(y) * f.w + x] = f.maskFormat == DXGI_FORMAT_R32_FLOAT ? reinterpret_cast<const float*>(row)[x] : row[x] / 255.0f;
    }
    f.readback->Unmap(0, nullptr);
    return out;
}

void writeRaw(const std::string& path, uint32_t w, uint32_t h, const std::vector<float>& data)
{
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(&w), 4);
    f.write(reinterpret_cast<const char*>(&h), 4);
    f.write(reinterpret_cast<const char*>(data.data()), data.size() * 4);
    if (!f)
        throw std::runtime_error("cannot write " + path);
}

std::vector<float> readRaw(const std::string& path, uint32_t w, uint32_t h)
{
    std::ifstream f(path, std::ios::binary);
    uint32_t rw = 0, rh = 0;
    f.read(reinterpret_cast<char*>(&rw), 4);
    f.read(reinterpret_cast<char*>(&rh), 4);
    if (!f || rw != w || rh != h)
        throw std::runtime_error("reference missing or size mismatch: " + path);
    std::vector<float> d(size_t(w) * h);
    f.read(reinterpret_cast<char*>(d.data()), d.size() * 4);
    return d;
}

std::string compareJson(const std::vector<float>& a, const std::vector<float>& ref)
{
    double sum = 0, sq = 0, maxErr = 0;
    size_t changed = 0, above = 0;
    for (size_t i = 0; i < a.size(); i++)
    {
        const double d = std::fabs(double(a[i]) - ref[i]);
        sum += d;
        sq += d * d;
        maxErr = std::max(maxErr, d);
        changed += a[i] != ref[i];
        above += d > 1.0 / 255.0;
    }
    std::ostringstream o;
    o << "{\"mae\":" << sum / a.size() << ",\"rmse\":" << std::sqrt(sq / a.size()) << ",\"max\":" << maxErr
      << ",\"changed\":" << changed << ",\"above_1lsb\":" << above << "}";
    return o.str();
}

std::string maskStats(const std::vector<float>& m)
{
    size_t unwritten = 0, invalid = 0, shadowed = 0;
    double sum = 0;
    for (float v : m)
    {
        if (v == -1.0f)
        {
            unwritten++;
            continue;
        }
        if (!(v >= 0.0f && v <= 1.0f))
            invalid++;
        shadowed += v < 0.999f;
        sum += v;
    }
    std::ostringstream o;
    o << "\"unwritten\":" << unwritten << ",\"invalid\":" << invalid << ",\"shadowed\":" << shadowed << ",\"mean\":" << sum / m.size();
    return o.str();
}

// Geometric normal of the analytic surface containing p.
Vec3 surfaceNormal(const Scene& scene, Vec3 p, float eps)
{
    for (const Cylinder& c : scene.cylinders)
    {
        const Vec3 r = p - c.centre;
        const int k = c.axis, i = (k + 1) % 3, j = (k + 2) % 3;
        const float ri = component(r, i), rj = component(r, j), rk = component(r, k);
        const float radial = std::sqrt(ri * ri + rj * rj);
        if (radial > c.radius + eps || std::fabs(rk) > c.halfLength + eps)
            continue;
        float n[3] = {0, 0, 0};
        if (std::fabs(std::fabs(rk) - c.halfLength) <= eps)
            n[k] = rk > 0 ? 1.0f : -1.0f;
        else if (std::fabs(radial - c.radius) <= eps && radial > 0)
        {
            n[i] = ri / radial;
            n[j] = rj / radial;
        }
        else
            continue;
        return {n[0], n[1], n[2]};
    }
    for (const Box& b : scene.boxes)
    {
        if (p.x < b.lo.x - eps || p.x > b.hi.x + eps || p.y < b.lo.y - eps || p.y > b.hi.y + eps || p.z < b.lo.z - eps || p.z > b.hi.z + eps)
            continue;
        const float d[6] = {std::fabs(p.x - b.lo.x), std::fabs(p.x - b.hi.x), std::fabs(p.y - b.lo.y),
                            std::fabs(p.y - b.hi.y), std::fabs(p.z - b.lo.z), std::fabs(p.z - b.hi.z)};
        const Vec3 n[6] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
        const size_t i = std::min_element(d, d + 6) - d;
        if (d[i] <= eps)
            return n[i];
    }
    if (scene.slopeZ != 0 && p.z > 2.0f)
        return normalize({0.0f, 1.0f, -scene.slopeZ});
    return {0, 1, 0};
}

// Independent geometric visibility from the analytic scene (not the depth buffer).
// 1 = lit or background, 0 = shadowed by an occluder visible in the depth input,
// 0.5 = shadowed only by geometry the depth input cannot represent,
// 0.25 = receiver faces away from the light (left to N.L; excluded from metrics).
// Per-pixel description of the nearest reference occluder, for region metrics.
struct Occluder
{
    float pixels = 0; // projected major-axis distance from the receiver to the hit
    bool thin = false;
};
constexpr float kThinExtent = 0.06f, kContactPixels = 32.0f; // configs/phase6/policy.json

std::vector<float> traceReference(const Scene& scene, const Setup& s, const std::vector<float>& depth, float maxLength,
                                  std::vector<Occluder>* occluders = nullptr)
{
    if (occluders)
        occluders->assign(depth.size(), {});
    const View v = makeView(s.cam, s.w, s.h);
    std::vector<float> out(depth.size(), 1.0f);
    const Vec3 L = s.light;
    const Vec3 inv{1.0f / L.x, 1.0f / L.y, 1.0f / L.z};
    const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < threads; t++)
    {
        pool.emplace_back([&, t] {
            for (uint32_t y = t; y < s.h; y += threads)
                for (uint32_t x = 0; x < s.w; x++)
                {
                    const size_t i = size_t(y) * s.w + x;
                    if (depth[i] <= 0)
                        continue;
                    const float z = v.a / (depth[i] + v.b);
                    const float nx = (x + 0.5f) / s.w * 2.0f - 1.0f, ny = 1.0f - (y + 0.5f) / s.h * 2.0f;
                    const Vec3 p = s.cam.pos + (v.forward + v.right * (nx / v.sx) + v.up * (ny / v.sy)) * z;
                    if (dot(surfaceNormal(scene, p, z * 1e-3f), L) <= 0.02f)
                    {
                        out[i] = 0.25f;
                        continue;
                    }
                    const Vec3 o = p + L * (z * 1e-4f);
                    float best = maxLength;
                    bool thin = false;
                    for (const Box& b : scene.boxes)
                    {
                        const float hit = intersectBox(b, o, inv);
                        if (hit >= 0 && hit < best)
                        {
                            best = hit;
                            thin = std::min({b.hi.x - b.lo.x, b.hi.y - b.lo.y, b.hi.z - b.lo.z}) <= kThinExtent;
                        }
                    }
                    for (const Cylinder& c : scene.cylinders)
                    {
                        const float hit = intersectCylinder(c, o, L);
                        if (hit >= 0 && hit < best)
                        {
                            best = hit;
                            thin = 2.0f * std::min(c.radius, c.halfLength) <= kThinExtent;
                        }
                    }
                    if (scene.ground && scene.slopeZ != 0)
                    {
                        const float denom = L.y - scene.slopeZ * L.z;
                        const float hit = (scene.slopeZ * (o.z - 2.0f) - o.y) / denom;
                        if (hit > 1e-3f && o.z + L.z * hit > 2.0f && hit < best)
                        {
                            best = hit;
                            thin = false;
                        }
                    }
                    if (best >= maxLength)
                        continue;
                    const Vec3 h = o + L * best - s.cam.pos;
                    const float hz = dot(h, v.forward);
                    bool visible = false;
                    if (hz > s.cam.nearZ)
                    {
                        const int px = int((dot(h, v.right) * v.sx / hz * 0.5f + 0.5f) * s.w);
                        const int py = int((0.5f - dot(h, v.up) * v.sy / hz * 0.5f) * s.h);
                        if (occluders)
                        {
                            const float fx = (dot(h, v.right) * v.sx / hz * 0.5f + 0.5f) * s.w;
                            const float fy = (0.5f - dot(h, v.up) * v.sy / hz * 0.5f) * s.h;
                            (*occluders)[i] = {std::max(std::fabs(fx - (x + 0.5f)), std::fabs(fy - (y + 0.5f))), thin};
                        }
                        if (px >= 0 && py >= 0 && px < int(s.w) && py < int(s.h))
                        {
                            const float sz = v.a / (depth[size_t(py) * s.w + px] + v.b);
                            visible = std::fabs(sz - hz) < 0.05f * hz;
                        }
                    }
                    out[i] = visible ? 0.0f : 0.5f;
                }
        });
    }
    for (auto& th : pool)
        th.join();
    return out;
}

// Independent double-precision evaluation of the far-pass contract (ray setup,
// termination and leaf predicate), written from docs/phase6_design.md, not shared
// with the shader. Returns the number of pixels whose far-only result differs.
template <class real> size_t marchOracle(const std::vector<float>& mask, const std::vector<float>& depth, const FarConstants& c)
{
    const int w = c.size[0], h = c.size[1];
    size_t differ = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            const real receiver = depth[size_t(y) * w + x];
            bool shadowed = false;
            const real ox = x + real(0.5), oy = y + real(0.5);
            const real tx = c.light[0] - ox * c.light[3], ty = c.light[1] - oy * c.light[3];
            const real major = std::max(std::fabs(tx), std::fabs(ty));
            if (receiver > 0 && major >= real(1e-6))
            {
                const real dz = (c.light[2] - receiver * c.light[3]) / major;
                real last = real(c.lastStep);
                if (c.light[3] > 0)
                    last = std::min(last, std::floor(major / c.light[3]));
                for (int k = int(c.firstStep); real(k) <= last && !shadowed; k++)
                {
                    const int px = int(std::floor(ox + tx / major * real(k))), py = int(std::floor(oy + ty / major * real(k)));
                    const real ray = receiver + dz * real(k);
                    if (px < 0 || py < 0 || px >= w || py >= h || ray > real(1) || ray < real(0))
                        break;
                    const real s = depth[size_t(py) * w + px];
                    shadowed = ray < s * (real(1) - c.bias) && ray > s * (real(1) - c.thickness);
                }
            }
            differ += (mask[size_t(y) * w + x] < 0.5f) != shadowed;
        }
    return differ;
}

// Binary classification of a soft mask (shadowed if < 0.5) against the reference.
// Regions are defined from geometry and depth only, never from the candidate output.
std::string referenceMetrics(const std::vector<float>& mask, const std::vector<float>& ref, const std::vector<float>& depth,
                             const std::vector<Occluder>& occluders, const Setup& s, float reach)
{
    struct Counts
    {
        size_t tp = 0, fp = 0, fn = 0, tn = 0;
        void add(bool m, bool r) { (r ? (m ? tp : fn) : (m ? fp : tn))++; }
        std::string json() const
        {
            std::ostringstream o;
            o << "{\"tp\":" << tp << ",\"fp\":" << fp << ",\"fn\":" << fn << ",\"tn\":" << tn << '}';
            return o.str();
        }
    };
    const View v = makeView(s.cam, s.w, s.h);
    const int w = int(s.w), h = int(s.h);
    std::vector<uint8_t> edge(depth.size(), 0); // within 2 px of a > 5 % view-depth step
    auto viewZ = [&](size_t i) { return depth[i] > 0 ? v.a / (depth[i] + v.b) : 1e30f; };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            const size_t i = size_t(y) * w + x;
            for (const size_t j : {x + 1 < w ? i + 1 : i, y + 1 < h ? i + w : i})
            {
                const float a = viewZ(i), b = viewZ(j);
                if (std::fabs(a - b) <= 0.05f * std::min(a, b))
                    continue;
                for (const size_t side : {i, j}) // both sides of the step
                {
                    const int sx = int(side % w), sy = int(side / w);
                    for (int dy = -2; dy <= 2; dy++)
                        for (int dx = -2; dx <= 2; dx++)
                            if (sx + dx >= 0 && sx + dx < w && sy + dy >= 0 && sy + dy < h)
                                edge[size_t(sy + dy) * w + sx + dx] = 1;
                }
            }
        }
    Counts all, contact, farField, thin, withinReach, edges, flat;
    size_t hidden = 0;
    double absSum = 0, sqSum = 0;
    for (size_t i = 0; i < mask.size(); i++)
    {
        if (depth[i] <= 0 || ref[i] == 0.25f)
            continue;
        if (ref[i] == 0.5f)
        {
            hidden++;
            continue;
        }
        const bool m = mask[i] < 0.5f, r = ref[i] < 0.5f;
        all.add(m, r);
        absSum += std::fabs(mask[i] - ref[i]);
        sqSum += double(mask[i] - ref[i]) * (mask[i] - ref[i]);
        if (edge[i])
            edges.add(m, r);
        else if (!r)
            flat.add(m, r);
        if (r)
        {
            (occluders[i].pixels <= kContactPixels ? contact : farField).add(m, r);
            if (occluders[i].thin)
                thin.add(m, r);
            if (occluders[i].pixels <= reach)
                withinReach.add(m, r);
        }
    }
    const size_t valid = all.tp + all.fp + all.fn + all.tn;
    std::ostringstream o;
    o << "{\"valid\":" << valid << ",\"tp\":" << all.tp << ",\"fp\":" << all.fp << ",\"fn\":" << all.fn << ",\"hidden_occluder\":" << hidden
      << ",\"mae\":" << absSum / std::max<size_t>(1, valid) << ",\"rmse\":" << std::sqrt(sqSum / std::max<size_t>(1, valid))
      << ",\"contact\":" << contact.json() << ",\"far\":" << farField.json() << ",\"thin\":" << thin.json()
      << ",\"within_reach\":" << withinReach.json() << ",\"depth_edge\":" << edges.json() << ",\"flat\":" << flat.json() << '}';
    return o.str();
}

class Runner
{
public:
    Gpu g;
    std::map<std::string, Frame> frames;
    std::map<std::string, std::vector<float>> depthCache;
    std::string uploaded;
    bool gpuReady = false;
    std::string referenceKey;
    std::vector<float> referenceValues;
    std::vector<Occluder> referenceOccluders;

    Frame& frame(uint32_t w, uint32_t h, DXGI_FORMAT fmt, bool diag)
    {
        const std::string key = std::to_string(w) + "x" + std::to_string(h) + ":" + std::to_string(fmt) + (diag ? "d" : "");
        if (!frames.count(key))
        {
            frames.clear(); // keep a single resolution resident
            uploaded.clear();
            frames[key] = createFrame(g, w, h, fmt, diag);
        }
        return frames[key];
    }

    const std::vector<float>& depthFor(const Job& job, const Setup& s)
    {
        std::ostringstream key;
        key << job.str("scene", "box") << ':' << job.num("seed", 1) << ':' << s.w << 'x' << s.h << ':' << s.cam.pos.x << ',' << s.cam.pos.y << ','
            << s.cam.pos.z << ':' << s.cam.target.x << ',' << s.cam.target.y << ',' << s.cam.target.z;
        lastDepthKey = key.str();
        if (job.kv.count("depth_in")) // analytic input written by a test (same format as depth_out)
            lastDepthKey = job.str("depth_in") + ':' + std::to_string(s.w) + 'x' + std::to_string(s.h);
        auto it = depthCache.find(lastDepthKey);
        if (it != depthCache.end())
            return it->second;
        if (depthCache.size() > 4)
            depthCache.clear();
        if (job.kv.count("depth_in"))
            return depthCache[lastDepthKey] = readRaw(job.str("depth_in"), s.w, s.h);
        Scene scene;
        if (!makeScene(job.str("scene", "box"), job.num("seed", 1), scene))
            throw std::runtime_error("unknown scene " + job.str("scene"));
        return depthCache[lastDepthKey] = renderDepth(scene, s.cam, s.w, s.h);
    }
    std::string lastDepthKey;

    void bindDepth(Frame& f, const std::vector<float>& depth)
    {
        if (uploaded == lastDepthKey)
            return;
        if (f.depthUploaded)
            g.barrier(f.depth.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        uploadDepth(g, f, depth);
        f.depthUploaded = true;
        uploaded = lastDepthKey;
    }

    std::string mask(const Job& job, bool diagnostic)
    {
        Spec spec = parseSpec(job.str("variant", "orig"), job.num("sc", 60));
        requireSpec(spec, diagnostic);
        const Setup s = makeSetup(job);
        applyOwnedRange(spec, s);
        const std::vector<float>& depth = depthFor(job, s);
        Frame& f = frame(s.w, s.h, DXGI_FORMAT_R32_FLOAT, diagnostic);
        bindDepth(f, depth);
        const int samples = spec.sc;

        ComPtr<ID3D12Resource> writers, writersReadback;
        const uint32_t writerCount = writerBase(s, s.dispatches.DispatchCount);
        if (diagnostic)
        {
            const uint64_t bytes = uint64_t(writerCount) * 8;
            writers = g.buffer(bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true); // zero initialised
            writersReadback = g.buffer(bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
            g.barrier(writers.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            g.barrier(f.diag.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
            g.list->CopyResource(f.diag.Get(), f.diagZero.Get());
            g.barrier(f.diag.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        }
        bindCommon(g, f, writers.Get());
        // -1 marks pixels the near pass never wrote. The owned modes leave exactly the
        // projected-light pixel unwritten and define it as lit, so their normal output
        // clears to 1; coverage tests ask for the sentinel with sentinel=1.
        const bool neutralClear = spec.near == "none" || (spec.near.rfind("owned", 0) == 0 && !job.num("sentinel", 0));
        clearMask(g, f, neutralClear ? 1.0f : -1.0f);
        if (isDeterministic(spec))
            clearOwner(g, f);
        recordSpatial(g, job, s, f, spec, job.num("dispatch", -1), job.num("serialize", 0) != 0);
        g.uavBarrier();
        if (diagnostic)
        {
            g.barrier(f.diag.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            g.list->CopyResource(f.diagReadback.Get(), f.diag.Get());
            g.barrier(f.diag.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
            g.barrier(writers.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            g.list->CopyResource(writersReadback.Get(), writers.Get());
        }
        const std::vector<float> result = readMask(g, f);

        std::ostringstream o;
        o << maskStats(result);
        o.precision(9); // the light coordinate is an input of the CPU scalar reference
        o << ",\"dispatches\":" << s.dispatches.DispatchCount << ",\"light_coordinate\":[";
        for (int i = 0; i < 4; i++) // the parallel kernels carry integer bits here
            o << (i ? "," : "") << (std::isfinite(s.constants.light[i]) ? s.constants.light[i] : 0.0f);
        o << ']';
        if (job.kv.count("out"))
            writeRaw(job.str("out"), s.w, s.h, result);
        if (job.num("march_oracle", 0))
        {
            if (spec.near != "none" || spec.far.empty())
                throw std::runtime_error("march_oracle needs a far-only variant");
            o << ",\"march_oracle_differ\":" << marchOracle<double>(result, depth, farConstants(job, s, spec))
              << ",\"march_oracle32_differ\":" << marchOracle<float>(result, depth, farConstants(job, s, spec));
        }
        if (job.kv.count("depth_out"))
            writeRaw(job.str("depth_out"), s.w, s.h, depth);
        if (job.kv.count("compare"))
            o << ",\"compare\":" << compareJson(result, readRaw(job.str("compare"), s.w, s.h));
        if (job.kv.count("reference"))
        {
            Scene scene;
            makeScene(job.str("scene", "box"), job.num("seed", 1), scene);
            std::ostringstream lightKey; // exact: 9 digits round-trip a float
            lightKey.precision(9);
            lightKey << s.light.x << ',' << s.light.y << ',' << s.light.z;
            const std::string key = lastDepthKey + ':' + lightKey.str() + ':' + job.str("ray_length", "100");
            if (key != referenceKey) // jobs of one case are submitted consecutively
            {
                referenceValues = traceReference(scene, s, depth, job.real("ray_length", 100.0f), &referenceOccluders);
                referenceKey = key;
            }
            const std::vector<float>& ref = referenceValues;
            const std::vector<Occluder>& occluders = referenceOccluders;
            const float reach = float(job.num("reach", spec.reach ? spec.reach : samples));
            o << ",\"reference\":" << referenceMetrics(result, ref, depth, occluders, s, reach);
            if (job.str("reference") != "-")
                writeRaw(job.str("reference"), s.w, s.h, ref);
            if (job.kv.count("distance_out")) // projected pixels to the reference occluder
            {
                std::vector<float> distance(occluders.size());
                for (size_t i = 0; i < occluders.size(); i++)
                    distance[i] = occluders[i].pixels;
                writeRaw(job.str("distance_out"), s.w, s.h, distance);
            }
        }
        if (diagnostic)
            if (diagnostic && spec.near != "none")
            o << canonical(job, f, writersReadback.Get(), writerCount);
        if (diagnostic && spec.near.rfind("diag", 0) == 0)
            o << ',' << diagStats(f, samples);
        if (diagnostic && !spec.far.empty())
            o << ',' << farStats(f);
        return o.str();
    }

    // Exact, race-free comparison of per-writer records.
    std::string canonical(const Job& job, const Frame& f, ID3D12Resource* readback, uint32_t count)
    {
        std::vector<uint32_t> rec(size_t(count) * 2);
        uint32_t* p = nullptr;
        check(readback->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map writers");
        std::memcpy(rec.data(), p, rec.size() * 4);
        readback->Unmap(0, nullptr);
        std::ostringstream o;
        o << ",\"writers\":" << count;
        if (job.kv.count("canon_out"))
        {
            std::ofstream out(job.str("canon_out"), std::ios::binary);
            out.write(reinterpret_cast<const char*>(rec.data()), rec.size() * 4);
            if (!out)
                throw std::runtime_error("cannot write writer records");
        }
        if (job.kv.count("canon_compare"))
        {
            std::ifstream in(job.str("canon_compare"), std::ios::binary | std::ios::ate);
            if (!in || size_t(in.tellg()) != rec.size() * 4)
                throw std::runtime_error("writer reference missing or size mismatch");
            in.seekg(0);
            std::vector<uint32_t> ref(rec.size());
            in.read(reinterpret_cast<char*>(ref.data()), ref.size() * 4);
            size_t differ = 0;
            for (size_t i = 0; i < count; i++)
                differ += rec[i * 2] != ref[i * 2] || rec[i * 2 + 1] != ref[i * 2 + 1];
            o << ",\"canon_differ\":" << differ;
        }
        if (job.kv.count("mask_check"))
        {
            // Every mask value must be bit-identical to one of that pixel's writers.
            const std::vector<float> mask = readRaw(job.str("mask_check"), f.w, f.h);
            std::vector<uint64_t> values; // (pixel << 32) | result bits
            values.reserve(count);
            for (size_t i = 0; i < count; i++)
                if (rec[i * 2])
                    values.push_back(uint64_t(rec[i * 2] - 1) << 32 | rec[i * 2 + 1]);
            std::sort(values.begin(), values.end());
            size_t outside = 0, ambiguous = 0, next = 0;
            size_t zeroWriters = 0, oneWriter = 0, manyWriters = 0, ambiguousBinary = 0;
            for (size_t i = 0; i < mask.size(); i++)
            {
                uint32_t bits;
                std::memcpy(&bits, &mask[i], 4);
                const size_t begin = next;
                bool found = false, mixed = false, lit = false, dark = false;
                for (; next < values.size() && (values[next] >> 32) == i; next++)
                {
                    found |= uint32_t(values[next]) == bits;
                    mixed |= values[next] != values[begin];
                    float value;
                    const uint32_t raw = uint32_t(values[next]);
                    std::memcpy(&value, &raw, 4);
                    (value < 0.5f ? dark : lit) = true;
                }
                ambiguous += mixed;
                ambiguousBinary += lit && dark;
                (next - begin == 0 ? zeroWriters : next - begin == 1 ? oneWriter : manyWriters)++;
                outside += begin == next ? mask[i] != -1.0f : !found;
            }
            o << ",\"mask_outside\":" << outside << ",\"ambiguous_pixels\":" << ambiguous << ",\"ambiguous_binary\":" << ambiguousBinary
              << ",\"writers_zero\":" << zeroWriters << ",\"writers_one\":" << oneWriter << ",\"writers_many\":" << manyWriters;
        }
        return o.str();
    }

    std::string farStats(Frame& f)
    {
        uint32_t* p = nullptr;
        check(f.diagReadback->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map diag");
        uint64_t sum[4] = {};
        for (size_t i = 0; i < size_t(f.w) * f.h; i++)
            for (int k = 0; k < 4; k++)
                sum[k] += p[i * 4 + k];
        f.diagReadback->Unmap(0, nullptr);
        std::ostringstream o;
        o << "\"far\":{\"cell_visits\":" << sum[0] << ",\"cell_rejects\":" << sum[1] << ",\"leaf_tests\":" << sum[2]
          << ",\"fallback_pixels\":" << sum[3] << '}';
        return o.str();
    }

    // Compares every GPU pyramid cell with an exhaustive reduction over its texels.
    std::string pyramidCheck(const Job& job)
    {
        const Setup s = makeSetup(job);
        const std::vector<float>& depth = depthFor(job, s);
        Frame& f = frame(s.w, s.h, DXGI_FORMAT_R32_FLOAT, false);
        bindDepth(f, depth);
        FarConstants c = farConstants(job, s, parseSpec("none+hiz/64", 60));
        c.maxLevel = farConstants(Job{{{"maxlevel", "31"}}}, s, parseSpec("none+hiz/64", 60)).maxLevel;
        bindCommon(g, f);
        buildPyramid(g, f, c);
        g.barrier(f.pyramid.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        size_t total = 0;
        for (uint32_t l = 1; l <= c.maxLevel; l++)
            total += size_t((s.w + (1u << l) - 1) >> l) * ((s.h + (1u << l) - 1) >> l);
        g.list->CopyBufferRegion(f.bufferReadback.Get(), 0, f.pyramid.Get(), 0, total * 8);
        g.execute();
        float* p = nullptr;
        check(f.bufferReadback->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map pyramid");
        size_t offset = 0, wrong = 0;
        for (uint32_t l = 1; l <= c.maxLevel; l++)
        {
            const uint32_t w = (s.w + (1u << l) - 1) >> l, h = (s.h + (1u << l) - 1) >> l;
            std::vector<float> lo(size_t(w) * h, 1.0f), hi(size_t(w) * h, 0.0f);
            for (uint32_t y = 0; y < s.h; y++)
                for (uint32_t x = 0; x < s.w; x++)
                {
                    const size_t cell = size_t(y >> l) * w + (x >> l);
                    lo[cell] = std::min(lo[cell], depth[size_t(y) * s.w + x]);
                    hi[cell] = std::max(hi[cell], depth[size_t(y) * s.w + x]);
                }
            for (size_t i = 0; i < lo.size(); i++)
                wrong += p[(offset + i) * 2] != lo[i] || p[(offset + i) * 2 + 1] != hi[i];
            offset += lo.size();
        }
        f.bufferReadback->Unmap(0, nullptr);
        std::ostringstream o;
        o << "\"levels\":" << c.maxLevel << ",\"cells\":" << total << ",\"wrong_cells\":" << wrong << ",\"bytes\":" << total * 8;
        return o.str();
    }

    std::vector<float> readHistory(Frame& f, int index)
    {
        // Buffers decayed to COMMON after the previous submission; the copy promotes implicitly.
        g.list->CopyResource(f.bufferReadback.Get(), f.history[index].Get());
        g.execute();
        std::vector<float> out(size_t(f.w) * f.h);
        float* p = nullptr;
        check(f.bufferReadback->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map history");
        for (size_t i = 0; i < out.size(); i++)
            out[i] = p[i * 2];
        f.bufferReadback->Unmap(0, nullptr);
        return out;
    }

    // Scripted camera/light/object sequence: spatial pass, optional temporal pass,
    // metrics against per-frame geometric visibility.
    std::string sequence(const Job& job)
    {
        const Spec spec = parseSpec(job.str("variant", "orig"), job.num("sc", 60));
        requireSpec(spec, false);
        const std::string motion = job.str("motion", "static");
        const int frameCount = job.num("frames", 24), cutFrame = frameCount / 2;
        const float alpha = job.real("alpha", 0.2f), tolerance = job.real("depth_tol", 0.02f);

        std::vector<float> prevOut, prevRef, prevDepth;
        std::vector<int> lagAge; // frames the output has trailed the spatial result since a transition; -1: none
        Camera prevCam;
        Vec3 prevLight{};
        double errorSum = 0, residualSum = 0, changedSum = 0, resetDiff = 0;
        size_t errorCount = 0, residualCount = 0, changedCount = 0, disagreePixels = 0, lateRuns = 0, transitions = 0;
        int resets = 0, maxLag = 0;

        for (int i = 0; i < frameCount; i++)
        {
            Job fj = job;
            Camera base;
            base.pos = job.vec("cam", base.pos);
            base.target = job.vec("target", base.target);
            Vec3 offset{0, 0, 0};
            if (motion == "subpixel")
                offset = {0.002f * std::sin(i * 2.4f), 0.002f * std::cos(i * 1.7f), 0};
            else if (motion == "pan")
                offset = {-0.4f + 0.035f * i, 0, 0};
            else if (motion == "cut" && i >= cutFrame)
                offset = {1.6f, 0.4f, 0.5f};
            const Vec3 cam = base.pos + offset, target = base.target + (motion == "cut" ? Vec3{0, 0, 0} : offset);
            auto text = [](Vec3 v) {
                std::ostringstream o;
                o.precision(9);
                o << v.x << ',' << v.y << ',' << v.z;
                return o.str();
            };
            fj.kv["cam"] = text(cam);
            fj.kv["target"] = text(target);
            Vec3 light = normalize(job.vec("light", {0.6f, 0.6f, 0.5f}));
            float angle = motion == "light" ? 0.012f * i + (i >= cutFrame ? 0.6f : 0.0f) : 0.0f;
            light = {light.x * std::cos(angle) - light.z * std::sin(angle), light.y, light.x * std::sin(angle) + light.z * std::cos(angle)};
            fj.kv["light"] = text(light);

            const Setup s = makeSetup(fj);
            Spec frameSpec = spec;
            applyOwnedRange(frameSpec, s);
            Scene scene;
            if (!makeScene(job.str("scene", "box"), job.num("seed", 1), scene))
                throw std::runtime_error("unknown scene");
            if (motion == "object" && !scene.boxes.empty())
            {
                scene.boxes[0].lo.x += -0.8f + 0.07f * i;
                scene.boxes[0].hi.x += -0.8f + 0.07f * i;
            }
            const std::vector<float> depth = renderDepth(scene, s.cam, s.w, s.h);
            const std::vector<float> ref = traceReference(scene, s, depth, 100.0f);
            Frame& f = frame(s.w, s.h, DXGI_FORMAT_R32_FLOAT, false);
            lastDepthKey = "sequence" + std::to_string(++sequenceUploads);
            bindDepth(f, depth);

            // History is invalid on the first frame, a camera cut or a light jump.
            const bool reset = i == 0 || dot(light, prevLight) < std::cos(0.05f) || (motion == "cut" && i == cutFrame);
            resets += reset;
            bindCommon(g, f);
            clearMask(g, f, 1.0f);
            if (isDeterministic(frameSpec))
                clearOwner(g, f);
            recordSpatial(g, fj, s, f, frameSpec);
            std::vector<float> spatial, out;
            if (spec.temporal.empty())
                out = spatial = readMask(g, f);
            else
            {
                TemporalConstants c{};
                reprojectionMatrix(s.cam, i ? prevCam : s.cam, s.w, s.h, c.reproject);
                c.size[0] = s.w;
                c.size[1] = s.h;
                c.alpha = alpha;
                c.depthTolerance = tolerance;
                c.reset = reset;
                g.uavBarrier();
                recordTemporal(g, f, spec, c, i & 1);
                spatial = readMask(g, f); // submits the list
                out = readHistory(f, i & 1);
            }
            if (reset)
                for (size_t p = 0; p < out.size(); p++)
                    resetDiff = std::max(resetDiff, double(std::fabs(out[p] - spatial[p])));

            std::vector<int> age(out.size(), -1);
            const View v = makeView(s.cam, s.w, s.h);
            float m[16];
            reprojectionMatrix(s.cam, i ? prevCam : s.cam, s.w, s.h, m);
            for (size_t p = 0; p < out.size(); p++)
            {
                const bool known = depth[p] > 0 && (ref[p] == 0.0f || ref[p] == 1.0f);
                disagreePixels += (out[p] < 0.5f) != (spatial[p] < 0.5f);
                if (!known)
                    continue;
                errorSum += std::fabs(out[p] - ref[p]);
                errorCount++;
                if (!i || reset)
                    continue;
                const float nx = (float(p % s.w) + 0.5f) / s.w * 2 - 1, ny = 1 - (float(p / s.w) + 0.5f) / s.h * 2;
                float clip[4];
                for (int k = 0; k < 4; k++)
                    clip[k] = nx * m[k] + ny * m[4 + k] + depth[p] * m[8 + k] + m[12 + k];
                if (clip[3] <= 0)
                    continue;
                const int px = int((clip[0] / clip[3] * 0.5f + 0.5f) * s.w), py = int((0.5f - clip[1] / clip[3] * 0.5f) * s.h);
                if (px < 0 || py < 0 || px >= int(s.w) || py >= int(s.h))
                    continue;
                const size_t q = size_t(py) * s.w + px;
                const float expected = clip[2] / clip[3];
                if (std::fabs(prevDepth[q] - expected) > tolerance * expected || (prevRef[q] != 0.0f && prevRef[q] != 1.0f))
                    continue;
                if (prevRef[q] == ref[p])
                {
                    residualSum += std::fabs(out[p] - prevOut[q]);
                    residualCount++;
                }
                else
                {
                    changedSum += std::fabs(out[p] - ref[p]);
                    changedCount++;
                }
                // Lag is attributable to history only while the current spatial mask
                // already shows the new visibility and the output does not.
                const bool changed = prevRef[q] != ref[p];
                if (changed || lagAge[q] >= 0)
                {
                    const bool nowShadowed = ref[p] < 0.5f;
                    if ((spatial[p] < 0.5f) == nowShadowed && (out[p] < 0.5f) != nowShadowed)
                    {
                        age[p] = changed ? 1 : lagAge[q] + 1;
                        transitions += changed;
                        lateRuns += age[p] == 3;
                        maxLag = std::max(maxLag, age[p]);
                    }
                }
            }
            prevOut = out;
            lagAge = age;
            prevRef = ref;
            prevDepth = depth;
            prevCam = s.cam;
            prevLight = light;
        }
        std::ostringstream o;
        o << "\"frames\":" << frameCount << ",\"resets\":" << resets << ",\"reset_max_diff\":" << resetDiff
          << ",\"error_mae\":" << errorSum / std::max<size_t>(1, errorCount) << ",\"residual_stable\":" << residualSum / std::max<size_t>(1, residualCount)
          << ",\"stable_pixels\":" << residualCount << ",\"error_changed\":" << changedSum / std::max<size_t>(1, changedCount)
          << ",\"changed_pixels\":" << changedCount << ",\"disagree_pixel_frames\":" << disagreePixels
          << ",\"runs_longer_than_2\":" << lateRuns << ",\"lagging_transitions\":" << transitions << ",\"max_lag_frames\":" << maxLag
          << ",\"history_bytes\":" << uint64_t(job.num("w", 1920)) * job.num("h", 1080) * 8 * 2;
        return o.str();
    }
    int sequenceUploads = 0;

    std::string diagStats(Frame& f, int samples)
    {
        uint32_t* p = nullptr;
        check(f.diagReadback->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map diag");
        uint64_t pixels = 0, multiWrite = 0, evaluated = 0, contributing = 0, queries = 0, rejected = 0, violations = 0, waveRejected = 0;
        std::vector<uint64_t> evalHist(samples + 1), contribHist(samples + 1);
        for (size_t i = 0; i < size_t(f.w) * f.h; i++)
        {
            const uint32_t* c = p + i * kDiagStride;
            violations += c[5];
            if (!c[0])
                continue;
            pixels++;
            multiWrite += c[0] > 1;
            evaluated += c[1];
            contributing += c[2];
            queries += c[3];
            rejected += c[4];
            waveRejected += c[6];
            evalHist[std::min<uint32_t>(c[1], samples)]++;
            contribHist[std::min<uint32_t>(c[2], samples)]++;
        }
        f.diagReadback->Unmap(0, nullptr);
        auto percentile = [&](const std::vector<uint64_t>& h, double q) {
            uint64_t acc = 0;
            for (size_t i = 0; i < h.size(); i++)
            {
                acc += h[i];
                if (acc >= q * pixels)
                    return int(i);
            }
            return int(h.size() - 1);
        };
        std::ostringstream o;
        o << "\"diag\":{\"pixels\":" << pixels << ",\"multi_write_pixels\":" << multiWrite << ",\"evaluated\":" << evaluated
          << ",\"contributing\":" << contributing << ",\"block_queries\":" << queries << ",\"block_rejects\":" << rejected
          << ",\"wave_rejects\":" << waveRejected << ",\"violations\":" << violations << ",\"eval_p50\":" << percentile(evalHist, 0.5) << ",\"eval_p95\":" << percentile(evalHist, 0.95)
          << ",\"contrib_p50\":" << percentile(contribHist, 0.5) << ",\"contrib_p95\":" << percentile(contribHist, 0.95) << '}';
        return o.str();
    }

    // Timestamps per iteration: t0, clear+barrier, t1, dispatches, t2, UAV barrier, t3.
    // "dispatch" = t2 - t1, "complete" = t3 - t0.
    std::string bench(const Job& job)
    {
        const Setup s = makeSetup(job);
        const std::vector<float>& depth = depthFor(job, s);
        Frame& f = frame(s.w, s.h, DXGI_FORMAT_R8_UNORM, false);
        bindDepth(f, depth);
        const int samples = job.num("sc", 60), warmup = job.num("warmup", 100), iters = job.num("iters", 200), runs = job.num("runs", 5);
        const std::vector<std::string> variants = split(job.str("variants", "orig"), ',');
        std::map<std::string, Spec> specs;
        for (const auto& v : variants)
        {
            specs[v] = parseSpec(v, samples);
            requireSpec(specs[v], false, true);
        }
        std::map<std::string, Setup> setups; // ownership and parallel kernels dispatch differently
        for (auto& [name, spec] : specs)
        {
            Job variantJob = job;
            variantJob.kv["variant"] = name;
            setups[name] = makeSetup(variantJob);
            applyOwnedRange(spec, setups[name]);
        }

        ComPtr<ID3D12QueryHeap> queries;
        D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, kBatch * 4, 0};
        check(g.device->CreateQueryHeap(&qd, IID_PPV_ARGS(&queries)), "CreateQueryHeap");
        ComPtr<ID3D12Resource> results = g.buffer(kBatch * 4 * 8, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);

        // alternate=1: consecutive iterations use different depth and mask resources.
        Frame second;
        const bool alternate = job.num("alternate", 0) != 0;
        if (alternate)
        {
            for (const auto& [name, spec] : specs) // the second set has no owner buffer or pyramid
                if (isDeterministic(spec) || !spec.far.empty() || !spec.temporal.empty())
                    throw std::runtime_error("alternate=1 supports near-field kernels only: " + name);
            second = createFrame(g, s.w, s.h, DXGI_FORMAT_R8_UNORM, false);
            uploadDepth(g, second, depth);
        }

        int frameIndex = 0;
        uint32_t iteration = 0; // counts across command lists, so batches keep alternating
        auto record = [&](const Spec& spec, const Setup& dispatchSetup, int count, bool timed) {
            bindCommon(g, f);
            TemporalConstants temporal{};
            reprojectionMatrix(s.cam, s.cam, s.w, s.h, temporal.reproject);
            temporal.size[0] = s.w;
            temporal.size[1] = s.h;
            temporal.alpha = 0.2f;
            temporal.depthTolerance = 0.02f;
            if (spec.far == "hizr") // a renderer-provided pyramid: built outside the timed region
                buildPyramid(g, f, farConstants(job, s, spec));
            if (isDeterministic(spec))
                clearOwner(g, f);
            for (int i = 0; i < count; i++)
            {
                Frame& target = alternate && (iteration++ & 1) ? second : f;
                if (alternate)
                    bindCommon(g, target);
                if (timed)
                    g.list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 4);
                clearMask(g, target, 1.0f);
                if (timed)
                    g.list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 4 + 1);
                recordSpatial(g, job, dispatchSetup, target, spec);
                if (!spec.temporal.empty())
                    recordTemporal(g, f, spec, temporal, frameIndex++ & 1);
                if (timed)
                    g.list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 4 + 2);
                g.uavBarrier(target.mask.Get());
                if (timed)
                    g.list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 4 + 3);
            }
            if (timed)
                g.list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, count * 4, results.Get(), 0);
        };

        // Variants alternate every `batch` iterations (shuffled each round) so that
        // background GPU load and clock drift affect all of them alike.
        std::map<std::string, std::vector<std::vector<double>>> dispatch, complete;
        Rng rng(job.num("order_seed", 1234));
        const int batch = std::clamp(job.num("batch", 10), 1, kBatch);
        for (const auto& v : variants)
            for (int done = 0; done < warmup; done += kBatch)
            {
                record(specs[v], setups[v], std::min(kBatch, warmup - done), false);
                g.execute();
            }
        for (int run = 0; run < runs; run++)
        {
            for (const auto& v : variants)
            {
                dispatch[v].emplace_back();
                complete[v].emplace_back();
            }
            std::vector<std::string> order = variants;
            for (int done = 0; done < iters; done += batch)
            {
                for (size_t i = order.size(); i > 1; i--)
                    std::swap(order[i - 1], order[size_t(rng.next() * i)]);
                for (const auto& v : order)
                {
                    const int n = std::min(batch, iters - done);
                    record(specs[v], setups[v], 2, false); // re-warm after the kernel switch
                    record(specs[v], setups[v], n, true);
                    g.execute();
                    uint64_t* t = nullptr;
                    check(results->Map(0, nullptr, reinterpret_cast<void**>(&t)), "Map queries");
                    for (int i = 0; i < n; i++)
                    {
                        const double toUs = 1e6 / double(g.timestampFrequency);
                        dispatch[v].back().push_back(double(t[i * 4 + 2] - t[i * 4 + 1]) * toUs);
                        complete[v].back().push_back(double(t[i * 4 + 3] - t[i * 4]) * toUs);
                    }
                    D3D12_RANGE none{0, 0};
                    results->Unmap(0, &none);
                }
            }
        }

        // CPU cost of building the dispatch list.
        LARGE_INTEGER freq, a, b;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&a);
        int total = 0;
        for (int i = 0; i < 1000; i++)
            total += makeDispatchCount(job, s);
        QueryPerformanceCounter(&b);

        std::ostringstream o;
        o << "\"dispatches\":" << s.dispatches.DispatchCount << ",\"groups\":[";
        for (int i = 0; i < s.dispatches.DispatchCount; i++)
        {
            const int* w = s.dispatches.Dispatch[i].WaveCount;
            o << (i ? "," : "") << '[' << w[0] << ',' << w[1] << ',' << w[2] << ']';
        }
        o << "],\"cpu_dispatch_list_us\":" << double(b.QuadPart - a.QuadPart) * 1e6 / freq.QuadPart / 1000.0 << ",\"check\":" << total
          << ",\"timer_hz\":" << g.timestampFrequency << ",\"warmup\":" << warmup << ",\"iterations\":" << iters << ",\"runs\":" << runs << ",\"samples\":{";
        bool firstV = true;
        for (const auto& v : variants)
        {
            o << (firstV ? "" : ",") << '"' << v << "\":{";
            firstV = false;
            const char* names[2] = {"dispatch_us", "complete_us"};
            const std::vector<std::vector<double>>* data[2] = {&dispatch[v], &complete[v]};
            for (int k = 0; k < 2; k++)
            {
                o << (k ? "," : "") << '"' << names[k] << "\":[";
                for (size_t r = 0; r < data[k]->size(); r++)
                {
                    o << (r ? "," : "") << '[';
                    for (size_t i = 0; i < (*data[k])[r].size(); i++)
                        o << (i ? "," : "") << (*data[k])[r][i];
                    o << ']';
                }
                o << ']';
            }
            o << '}';
        }
        o << '}';
        return o.str();
    }

    static int makeDispatchCount(const Job& job, const Setup& s)
    {
        float lp[4];
        projectDirection(makeView(s.cam, s.w, s.h), s.light, lp);
        (void)job;
        int viewport[2] = {int(s.w), int(s.h)}, mn[2] = {0, 0}, mx[2] = {int(s.w), int(s.h)};
        return Bend::BuildDispatchList(lp, viewport, mn, mx, false, kGroupWidth).DispatchCount;
    }

    std::string probe()
    {
        std::ostringstream o;
        const AdapterInfo& a = g.adapterInfo;
        o << "{\"adapter\":\"" << a.name << "\",\"vendor\":" << a.vendorId << ",\"device\":" << a.deviceId << ",\"luid\":" << a.luid << ",\"driver\":\"" << a.driver
          << "\",\"shader_model\":\"" << (a.shaderModel >> 4) << '.' << (a.shaderModel & 15) << "\",\"wave_ops\":" << (a.waveOps ? "true" : "false")
          << ",\"wave_min\":" << a.waveMin << ",\"wave_max\":" << a.waveMax << ",\"timer_hz\":" << g.timestampFrequency;
        for (const char* name : {"probe_default", "probe_wave32"})
        {
            o << ",\"" << name << "\":";
            try
            {
                ID3D12PipelineState* pso = g.pso(name);
                auto uav = g.buffer(256, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, true);
                auto rb = g.buffer(256, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
                g.barrier(uav.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                g.list->SetComputeRootSignature(g.root.Get());
                g.list->SetPipelineState(pso);
                g.list->SetComputeRootUnorderedAccessView(3, uav->GetGPUVirtualAddress());
                g.list->Dispatch(1, 1, 1);
                g.barrier(uav.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                g.list->CopyResource(rb.Get(), uav.Get());
                g.execute();
                uint32_t* p = nullptr;
                check(rb->Map(0, nullptr, reinterpret_cast<void**>(&p)), "Map probe");
                const uint32_t lo = *std::min_element(p, p + 64), hi = *std::max_element(p, p + 64);
                rb->Unmap(0, nullptr);
                o << "{\"lanes_min\":" << lo << ",\"lanes_max\":" << hi << '}';
            }
            catch (const std::exception& e)
            {
                o << "{\"error\":\"" << e.what() << "\"}";
            }
        }
        o << '}';
        return o.str();
    }
};

// CPU mirror of RejectBounds() in shaders/sss_minmax.hlsli.
bool rejectBounds(float boundMin, float boundMax, float start, float scale)
{
    const float a = boundMin * scale, b = boundMax * scale;
    const float lo = std::fmin(a, b), hi = std::fmax(a, b);
    const float margin = 4.8e-7f * (std::fabs(start) + std::fmax(std::fabs(a), std::fabs(b)));
    return (start - hi >= 1.0f + margin) || (start - lo <= -(1.0f + margin));
}

// intersectCylinder() against brute-force marching of point membership.
bool cylinderSelftest()
{
    Rng r(7);
    int hits = 0, bad = 0;
    for (int t = 0; t < 3000; t++)
    {
        const Cylinder c{{r.range(-0.5f, 0.5f), r.range(-0.5f, 0.5f), r.range(-0.5f, 0.5f)}, r.range(0.05f, 0.5f), r.range(0.05f, 0.8f),
                         int(r.next() * 3)};
        const Vec3 o{r.range(-2, 2), r.range(-2, 2), r.range(-2, 2)};
        const Vec3 aim = c.centre + Vec3{r.range(-0.6f, 0.6f), r.range(-0.6f, 0.6f), r.range(-0.6f, 0.6f)};
        const Vec3 d = normalize(aim - o);
        auto inside = [&](Vec3 p) {
            const Vec3 q = p - c.centre;
            const float a = component(q, (c.axis + 1) % 3), b = component(q, (c.axis + 2) % 3);
            return a * a + b * b <= c.radius * c.radius && std::fabs(component(q, c.axis)) <= c.halfLength;
        };
        if (inside(o))
            continue;
        float marched = -1;
        for (float s = 0; s < 6.0f && marched < 0; s += 0.0005f)
            if (inside(o + d * s))
                marched = s;
        const float exact = intersectCylinder(c, o, d);
        if (marched >= 0)
        {
            hits++;
            bad += exact < 0 || std::fabs(exact - marched) > 0.001f;
        }
    }
    std::printf("{\"cylinder_hits\":%d,\"cylinder_mismatches\":%d}\n", hits, bad);
    return bad == 0 && hits > 500;
}

// Exhaustive oracle: a rejected block must contain no contributing sample,
// with the candidate delta evaluated fused and unfused.
int selftest()
{
    Rng r(99);
    uint64_t trials = 0, rejects = 0, violations = 0;
    const float specials[] = {0.0f, -0.0f, 1.0f, 1e10f, 1e20f, -1e20f, INFINITY, -INFINITY, NAN, 1e-40f};
    for (int t = 0; t < 4000000; t++)
    {
        float scale = std::exp(r.range(-8.0f, 20.0f)) * (r.next() < 0.1f ? -1.0f : 1.0f);
        const float centre = r.range(-2.0f, 2.0f) / (1.0f + r.range(0.0f, 500.0f));
        float start = centre * scale + (r.next() < 0.5f ? -1.0f : 1.0f);
        const int n = 1 + int(r.next() * 16);
        float d[16];
        for (int i = 0; i < n; i++)
        {
            const float kind = r.next();
            if (kind < 0.05f)
                d[i] = specials[size_t(r.next() * 10)];
            else if (kind < 0.6f) // within a few ulps of the predicate boundary
            {
                d[i] = (start + (r.next() < 0.5f ? -1.0f : 1.0f)) / scale;
                for (int u = int(r.range(-6.0f, 7.0f)); u != 0; u += u > 0 ? -1 : 1)
                    d[i] = std::nextafter(d[i], u > 0 ? INFINITY : -INFINITY);
            }
            else
                d[i] = centre + r.range(-4.0f, 4.0f) / std::fabs(scale);
        }
        if (r.next() < 0.02f)
            scale = specials[size_t(r.next() * 10)];
        if (r.next() < 0.02f)
            start = specials[size_t(r.next() * 10)];
        float mn = d[0], mx = d[0];
        for (int i = 1; i < n; i++)
        {
            mn = std::fmin(mn, d[i]); // same NaN behaviour as HLSL min/max
            mx = std::fmax(mx, d[i]);
        }
        trials++;
        if (!rejectBounds(mn, mx, start, scale))
            continue;
        rejects++;
        for (int i = 0; i < n; i++)
        {
            const float unfused = std::fabs(start - d[i] * scale);
            const float fused = std::fabs(std::fma(-d[i], scale, start));
            violations += (unfused < 1.0f) || (fused < 1.0f);
        }
    }
    std::printf("{\"trials\":%llu,\"rejects\":%llu,\"violations\":%llu}\n", static_cast<unsigned long long>(trials),
                static_cast<unsigned long long>(rejects), static_cast<unsigned long long>(violations));
    return violations || !rejects ? 1 : 0;
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        std::vector<std::string> args(argv + 1, argv + argc);
        std::string adapter, shaders = "shaders", out, jobs, command = args.empty() ? "" : args[0];
        bool debug = false, gbv = false;
        for (size_t i = 1; i < args.size(); i++)
        {
            const std::string& a = args[i];
            if (a == "--adapter")
                adapter = args.at(++i);
            else if (a == "--shaders")
                shaders = args.at(++i);
            else if (a == "--out")
                out = args.at(++i);
            else if (a == "--debug")
                debug = true;
            else if (a == "--gbv")
                debug = gbv = true;
            else
                jobs = a;
        }
        if (command == "selftest")
            return cylinderSelftest() ? selftest() : 1;
        if (command != "caps" && command != "run")
        {
            std::fprintf(stderr, "usage: sss_harness caps|run <jobs> --out <jsonl>|selftest [--adapter s] [--shaders dir] [--debug] [--gbv]\n");
            return 2;
        }
        Runner r;
        r.g.shaderDir = shaders;
        r.g.init(adapter, debug, gbv);
        if (command == "caps")
        {
            std::printf("%s\n", r.probe().c_str());
            return 0;
        }
        std::ifstream in(jobs);
        std::ofstream results(out);
        if (!in || !results)
            throw std::runtime_error("cannot open job or result file");
        results << "{\"type\":\"caps\",\"data\":" << r.probe() << "}\n";
        r.g.drainMessages(); // the Wave32 probe is expected to fail on devices without 32 lanes
        std::string line;
        int failures = 0, count = 0;
        while (std::getline(in, line))
        {
            if (line.empty() || line[0] == '#')
                continue;
            Job job;
            for (const auto& tok : split(line, ' '))
            {
                const size_t eq = tok.find('=');
                if (eq == std::string::npos)
                    throw std::runtime_error("malformed job token: " + tok);
                job.kv[tok.substr(0, eq)] = tok.substr(eq + 1);
            }
            const std::string type = job.str("type", "mask");
            std::string body = type == "bench"     ? r.bench(job)
                               : type == "pyramid" ? r.pyramidCheck(job)
                               : type == "seq"     ? r.sequence(job)
                                                   : r.mask(job, type == "diag");
            const size_t messages = r.g.drainMessages();
            failures += messages != 0;
            results << "{\"type\":\"" << type << "\",\"id\":\"" << job.str("id") << "\",\"variant\":\"" << job.str("variant") << "\",\"sc\":" << job.num("sc", 60)
                    << ",\"w\":" << job.num("w", 1920) << ",\"h\":" << job.num("h", 1080) << ",\"debug_messages\":" << messages << ',' << body << "}\n";
            results.flush();
            if (++count % 50 == 0)
                std::fprintf(stderr, "%d jobs\n", count);
        }
        std::fprintf(stderr, "done: %d jobs, %d with debug-layer messages\n", count, failures);
        return failures ? 1 : 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
