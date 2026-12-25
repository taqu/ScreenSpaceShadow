// Minimal D3D12 compute wrapper for the shadow harness.
#pragma once
#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_6.h>
#undef near
#undef far
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace sss
{
using Microsoft::WRL::ComPtr;

inline void check(HRESULT hr, const char* what)
{
    if (FAILED(hr))
    {
        char msg[256];
        std::snprintf(msg, sizeof(msg), "%s failed: 0x%08lX", what, static_cast<unsigned long>(hr));
        throw std::runtime_error(msg);
    }
}

struct AdapterInfo
{
    std::string name, driver;
    uint32_t vendorId = 0, deviceId = 0;
    uint64_t luid = 0; // valid until reboot
    uint32_t shaderModel = 0, waveMin = 0, waveMax = 0;
    bool waveOps = false, int64Ops = false;
};

class Gpu
{
public:
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12InfoQueue> info;
    HANDLE event = nullptr;
    uint64_t fenceValue = 0;
    uint64_t timestampFrequency = 0;
    AdapterInfo adapterInfo;
    std::string shaderDir;

    void init(const std::string& adapterFilter, bool debugLayer, bool gpuValidation)
    {
        if (debugLayer)
        {
            ComPtr<ID3D12Debug1> debug;
            check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "D3D12GetDebugInterface");
            debug->EnableDebugLayer();
            debug->SetEnableGPUBasedValidation(gpuValidation);
        }
        ComPtr<IDXGIFactory6> factory;
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2");
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0;; i++)
        {
            ComPtr<IDXGIAdapter1> a;
            if (factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a)) != S_OK)
                break;
            DXGI_ADAPTER_DESC1 d;
            a->GetDesc1(&d);
            if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
                continue;
            char name[256];
            WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, sizeof(name), nullptr, nullptr);
            if (adapterFilter.empty() || std::string(name).find(adapterFilter) != std::string::npos)
            {
                adapter = a;
                adapterInfo.name = name;
                adapterInfo.vendorId = d.VendorId;
                adapterInfo.deviceId = d.DeviceId;
                adapterInfo.luid = uint64_t(uint32_t(d.AdapterLuid.HighPart)) << 32 | d.AdapterLuid.LowPart;
                break;
            }
        }
        if (!adapter)
            throw std::runtime_error("No adapter matches '" + adapterFilter + "'");
        LARGE_INTEGER umd;
        if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd)))
        {
            char v[64];
            std::snprintf(v, sizeof(v), "%u.%u.%u.%u", HIWORD(umd.HighPart), LOWORD(umd.HighPart), HIWORD(umd.LowPart), LOWORD(umd.LowPart));
            adapterInfo.driver = v;
        }
        check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "D3D12CreateDevice");
        if (debugLayer)
            device.As(&info);

        D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_6};
        check(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm)), "shader model query");
        adapterInfo.shaderModel = sm.HighestShaderModel;
        D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};
        check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &o1, sizeof(o1)), "options1 query");
        adapterInfo.waveOps = o1.WaveOps;
        adapterInfo.int64Ops = o1.Int64ShaderOps;
        adapterInfo.waveMin = o1.WaveLaneCountMin;
        adapterInfo.waveMax = o1.WaveLaneCountMax;

        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)), "CreateCommandQueue");
        check(queue->GetTimestampFrequency(&timestampFrequency), "GetTimestampFrequency");
        check(device->CreateCommandAllocator(qd.Type, IID_PPV_ARGS(&allocator)), "CreateCommandAllocator");
        check(device->CreateCommandList(0, qd.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "CreateCommandList");
        check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "CreateFence");
        event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        createRootSignature();
    }

    // b0: 32 root constants, t0..t7: table, u0: table, u1..u2: root UAVs, s0: border point sampler.
    void createRootSignature()
    {
        D3D12_DESCRIPTOR_RANGE srv{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 8, 0, 0, 0};
        D3D12_DESCRIPTOR_RANGE uav{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0};
        D3D12_ROOT_PARAMETER p[5]{};
        p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[0].Constants = {0, 0, 32};
        p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[1].DescriptorTable = {1, &srv};
        p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[2].DescriptorTable = {1, &uav};
        p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        p[3].Descriptor = {1, 0};
        p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        p[4].Descriptor = {2, 0};
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        s.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK; // far depth, reversed-Z
        s.MaxLOD = D3D12_FLOAT32_MAX;
        D3D12_ROOT_SIGNATURE_DESC rs{5, p, 1, &s, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob, err;
        check(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err), "SerializeRootSignature");
        check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)), "CreateRootSignature");
    }

    std::map<std::string, ComPtr<ID3D12PipelineState>> psos;

    ID3D12PipelineState* pso(const std::string& name)
    {
        auto it = psos.find(name);
        if (it != psos.end())
            return it->second.Get();
        std::ifstream f(shaderDir + "/" + name + ".cso", std::ios::binary);
        if (!f)
            throw std::runtime_error("Missing shader " + name);
        std::vector<char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
        d.pRootSignature = root.Get();
        d.CS = {bytes.data(), bytes.size()};
        ComPtr<ID3D12PipelineState> p;
        check(device->CreateComputePipelineState(&d, IID_PPV_ARGS(&p)), ("CreateComputePipelineState " + name).c_str());
        psos[name] = p;
        return p.Get();
    }

    ComPtr<ID3D12Resource> buffer(uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, bool uav = false)
    {
        D3D12_HEAP_PROPERTIES hp{heap};
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = size;
        d.Height = 1;
        d.DepthOrArraySize = 1;
        d.MipLevels = 1;
        d.SampleDesc = {1, 0};
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (uav)
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> r;
        check(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r)), "CreateCommittedResource(buffer)");
        return r;
    }

    ComPtr<ID3D12Resource> texture(uint32_t w, uint32_t h, DXGI_FORMAT format, D3D12_RESOURCE_STATES state, bool uav)
    {
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.DepthOrArraySize = 1;
        d.MipLevels = 1;
        d.Format = format;
        d.SampleDesc = {1, 0};
        if (uav)
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> r;
        check(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r)), "CreateCommittedResource(texture)");
        return r;
    }

    void barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
    {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &b);
    }

    void uavBarrier(ID3D12Resource* r = nullptr)
    {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = r;
        list->ResourceBarrier(1, &b);
    }

    void execute() // close, submit, wait, reset
    {
        check(list->Close(), "Close");
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        check(queue->Signal(fence.Get(), ++fenceValue), "Signal");
        if (fence->GetCompletedValue() < fenceValue)
        {
            check(fence->SetEventOnCompletion(fenceValue, event), "SetEventOnCompletion");
            if (WaitForSingleObject(event, 60000) != WAIT_OBJECT_0)
                throw std::runtime_error("GPU wait timed out");
        }
        check(device->GetDeviceRemovedReason(), "device removed");
        check(allocator->Reset(), "allocator reset");
        check(list->Reset(allocator.Get(), nullptr), "list reset");
    }

    // Returns the number of debug-layer errors/warnings since the last call.
    size_t drainMessages()
    {
        if (!info)
            return 0;
        size_t bad = 0;
        const UINT64 n = info->GetNumStoredMessages();
        for (UINT64 i = 0; i < n; i++)
        {
            SIZE_T len = 0;
            info->GetMessage(i, nullptr, &len);
            std::vector<char> storage(len);
            auto* m = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            info->GetMessage(i, m, &len);
            if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
            {
                if (bad < 10)
                    std::fprintf(stderr, "D3D12: %s\n", m->pDescription);
                bad++;
            }
        }
        info->ClearStoredMessages();
        return bad;
    }
};
} // namespace sss
