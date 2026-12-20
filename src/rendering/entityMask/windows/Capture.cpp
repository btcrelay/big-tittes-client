#include "rendering/windows/MethodHook.hpp"
#include "rendering/entityMask/windows/Capture.hpp"
#include "rendering/entityMask/windows/Native.hpp"
#include "modules/Manager.hpp"
#include "modules/player/backTrack/BackTrack.hpp"
#include "modules/visual/esp/ESP.hpp"
#include "modules/visual/chams/Chams.hpp"
#include "modules/visual/chams/Inside.hpp"
#include "platform/Log.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <safetyhook.hpp>

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <set>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace bigtittes::rendering::entity_mask {
namespace {
using client::feature::impl::visual::Chams;
using client::feature::impl::visual::ESP;
using client::feature::impl::player::BackTrack;
using Microsoft::WRL::ComPtr;

struct Mask {
    ComPtr<ID3D12Resource> texture;
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    ComPtr<ID3D12DescriptorHeap> srv_heap;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv() const {
        return rtv_heap->GetCPUDescriptorHandleForHeapStart();
    }
};
struct Pipeline {
    ComPtr<ID3D12PipelineState> mask;
};
struct Glow {
    std::shared_ptr<Mask> source, horizontal, vertical;
    ComPtr<ID3D12DescriptorHeap> srv_heap;
    UINT width = 0, height = 0;
};
// Every root/IA state change since Reset, plus the draws that still need a mask
// pass. Switching render targets per draw splits the render pass on every actor
// draw (D3DMetal ends a Metal encoder each time), so mask draws are replayed in
// one batch when the pass ends instead.
struct Op {
    enum Kind : std::uint8_t {
        heaps,
        signature,
        table,
        constant,
        constants,
        cbv,
        srv,
        uav,
        index,
        vertex,
        topology,
        draw,
        indexed
    } kind;
    UINT a = 0, b = 0, c = 0, d = 0;
    INT e = 0;
    std::uint64_t x = 0;
    ID3D12PipelineState* mask = nullptr;
    std::size_t extra = 0;
};
struct Commands {
    std::shared_ptr<Pipeline> pipeline;
    bool recording = false;
    std::vector<Op> ops;
    std::vector<std::uint8_t> extra;
    std::size_t pending = 0, first_pending = SIZE_MAX;
    ID3D12PipelineState* original = nullptr;
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 8> targets{};
    D3D12_CPU_DESCRIPTOR_HANDLE depth{};
    UINT count = 0;
    std::shared_ptr<Mask> mask;
    bool dirty = false;
    bool ui = false;
    ID3D12Resource* resolve_source = nullptr;
    ID3D12Resource* resolve_target = nullptr;
};
struct Submitted {
    ID3D12CommandQueue* queue;
    std::shared_ptr<Mask> mask;
};
struct Deferred {
    std::shared_ptr<Mask> mask;
    bool esp = false;
    bool backtrack = false;
};

// These native COM references must outlive already recorded game command lists.
// The process cache reuses them across DLL reloads and contains no DLL callbacks.
struct Slot {
    std::uint64_t kind, shape;
    std::uintptr_t device, key, a, b, c, owner;
};
struct Leases {
    std::uint64_t magic;
    SRWLOCK lock;
    UINT count;
    Slot slots[1024];
};
Leases* leases = nullptr;
std::mutex mutex;
std::unordered_map<ID3D12PipelineState*, std::shared_ptr<Pipeline>> pipelines;
std::unordered_map<ID3D12GraphicsCommandList*, Commands> commands;
std::unordered_map<std::uint64_t, std::vector<char>> programs;
std::set<std::pair<std::uint64_t, std::uint64_t>> ui_programs;
std::set<ID3D12PipelineState*> ui_pipelines;
std::set<ID3D12PipelineState*> inspected_pipelines;
std::vector<Submitted> submitted_masks;
std::shared_ptr<Mask> frame_mask;
Deferred deferred;
ComPtr<ID3D12GraphicsCommandList> mask_owner;
bool frame_cleared = false;
thread_local bool internal_commands = false;
std::atomic_bool active{false};
std::atomic<unsigned> callbacks{0};
std::atomic<UINT> width{0}, height{0};
ComPtr<ID3D12RootSignature> root;
ComPtr<ID3D12PipelineState> merge_pipeline, overlay_pipeline;
ComPtr<ID3D12PipelineState> glow_overlay_pipeline;
ComPtr<ID3D12PipelineState> backtrack_pipeline;
std::map<std::tuple<DXGI_FORMAT, UINT, UINT>, ComPtr<ID3D12PipelineState>> nebula_pipelines;
ComPtr<ID3D12PipelineState> blur_horizontal_pipeline, blur_vertical_pipeline;
std::vector<Glow> glows;
std::map<std::tuple<DXGI_FORMAT, UINT, UINT>, ComPtr<ID3D12PipelineState>> overlay_pipelines;
std::map<std::tuple<DXGI_FORMAT, UINT, UINT>, ComPtr<ID3D12PipelineState>> glow_overlay_pipelines;
std::map<std::tuple<DXGI_FORMAT, UINT, UINT>, ComPtr<ID3D12PipelineState>> backtrack_pipelines;
std::map<std::string, ComPtr<ID3DBlob>> composite_programs;
ComPtr<ID3D12Device> composite_device;
DXGI_FORMAT composite_format = DXGI_FORMAT_UNKNOWN;
std::filesystem::path material_dir;
MethodHook create_hook, reset_hook, pipeline_hook, targets_hook, draw_hook, indexed_hook;
MethodHook resolve_hook;
MethodHook close_hook, barrier_hook, heaps_hook, signature_hook, table_hook, constant_hook, constants_hook, cbv_hook,
    srv_hook, uav_hook, index_hook, vertex_hook, topology_hook;
MethodHook resolve_region_hook;
safetyhook::MidHook native_pipeline_hook;
Commands* recording(ID3D12GraphicsCommandList* list);
void flush(ID3D12GraphicsCommandList* list);

struct Call {
    Call() {
        ++callbacks;
    }
    ~Call() {
        --callbacks;
    }
};
struct InternalScope {
    bool previous = internal_commands;
    InternalScope() {
        internal_commands = true;
    }
    ~InternalScope() {
        internal_commands = previous;
    }
};
void log(const std::string& value) {
    platform::log::write("entity-mask", value);
}
std::uint64_t hash(const void* bytes, std::size_t count) {
    std::uint64_t value = 0xcbf29ce484222325ULL;
    const auto* data = static_cast<const unsigned char*>(bytes);
    for (std::size_t i = 0; i < count; ++i)
        value = (value ^ data[i]) * 0x100000001b3ULL;
    return value;
}
template <class T>
bool read_native(std::uintptr_t address, T& value) {
    SIZE_T copied = 0;
    return address &&
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), &value, sizeof(value), &copied) &&
        copied == sizeof(value);
}
std::uint64_t shader_hash(std::uintptr_t shader) {
    std::uintptr_t memory = 0, data = 0;
    UINT size = 0;
    if (!read_native(shader, memory) || !read_native(memory, data) || !read_native(memory + 8, size) || size < 32 ||
        size > 1024 * 1024)
        return 0;
    std::vector<unsigned char> bytes(size);
    SIZE_T copied = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(data), bytes.data(), size, &copied) ||
        copied != size || std::memcmp(bytes.data(), "DXBC", 4))
        return 0;
    return hash(bytes.data(), bytes.size());
}
void native_pipeline(safetyhook::Context& context) {
    Call call;
    auto* pipeline = reinterpret_cast<ID3D12PipelineState*>(context.rdx);
    if (!pipeline)
        return;
    std::lock_guard lock(mutex);
    if (inspected_pipelines.contains(pipeline))
        return;
    std::uintptr_t renderer = 0, vertex = 0, pixel = 0;
    std::uint16_t program = 0;
    if (!read_native(context.rbx + native::frame_context, renderer) ||
        !read_native(context.rbx + native::frame_program, program) || program == 0xffff)
        return;
    const auto entry = renderer + native::programs + (program & 0x7FF) * native::program_stride;
    if (!read_native(entry, vertex) || !read_native(entry + 8, pixel))
        return;
    const auto vs = shader_hash(vertex), ps = shader_hash(pixel);
    if (!vs || !ps)
        return;
    inspected_pipelines.insert(pipeline);
    if (ui_programs.contains({vs, ps})) {
        ui_pipelines.insert(pipeline);
        log("identified cached native UI pipeline");
    }
}
bool open_leases() {
    wchar_t name[96]{};
    std::swprintf(name, 96, L"Local\\BigTittesEntityMask-v1-%lu", GetCurrentProcessId());
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Leases), name);
    if (!mapping)
        return false;
    const bool existing = GetLastError() == ERROR_ALREADY_EXISTS;
    auto* view = static_cast<Leases*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Leases)));
    if (!view) {
        CloseHandle(mapping);
        return false;
    }
    constexpr std::uint64_t magic = 0x434F52544D415331ULL;
    if (!existing) {
        InitializeSRWLock(&view->lock);
        view->magic = magic;
    } else
        CloseHandle(mapping);
    if (view->magic != magic || view->count > 1024) {
        UnmapViewOfFile(view);
        return false;
    }
    leases = view;
    return true;
}

std::shared_ptr<Mask> create_mask(ID3D12Device* device, UINT w, UINT h,
                                  DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM) {
    auto result = std::make_shared<Mask>();
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = w;
    desc.Height = h;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = desc.Format;
    D3D12_DESCRIPTOR_HEAP_DESC rtv{};
    rtv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtv.NumDescriptors = 1;
    D3D12_DESCRIPTOR_HEAP_DESC srv{};
    srv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srv.NumDescriptors = 2;
    srv.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    const bool ready = SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                                 D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
                                                                 IID_PPV_ARGS(&result->texture))) &&
        SUCCEEDED(device->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&result->rtv_heap))) &&
        SUCCEEDED(device->CreateDescriptorHeap(&srv, IID_PPV_ARGS(&result->srv_heap)));
    if (ready) {
        device->CreateRenderTargetView(result->texture.Get(), nullptr, result->rtv());
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = desc.Format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        auto handle = result->srv_heap->GetCPUDescriptorHandleForHeapStart();
        device->CreateShaderResourceView(result->texture.Get(), &view, handle);
        handle.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        device->CreateShaderResourceView(result->texture.Get(), &view, handle);
    }
    return ready ? result : nullptr;
}

std::shared_ptr<Mask> mask_for(ID3D12Device* device, ID3D12GraphicsCommandList* owner, UINT w, UINT h, UINT kind = 2) {
    if (!leases || !w || !h)
        return {};
    const auto key = kind == 3 ? std::uintptr_t(0) : reinterpret_cast<std::uintptr_t>(owner),
               dev = reinterpret_cast<std::uintptr_t>(device);
    const std::uint64_t shape = (std::uint64_t(w) << 32) | h;
    auto result = std::make_shared<Mask>();
    AcquireSRWLockExclusive(&leases->lock);
    for (UINT i = 0; i < leases->count; ++i) {
        const auto& slot = leases->slots[i];
        if (slot.kind == kind && slot.device == dev && slot.key == key && slot.shape == shape &&
            reinterpret_cast<ID3D12DescriptorHeap*>(slot.c)->GetDesc().NumDescriptors >= 2) {
            result->texture = reinterpret_cast<ID3D12Resource*>(slot.a);
            result->rtv_heap = reinterpret_cast<ID3D12DescriptorHeap*>(slot.b);
            result->srv_heap = reinterpret_cast<ID3D12DescriptorHeap*>(slot.c);
            ReleaseSRWLockExclusive(&leases->lock);
            return result;
        }
    }
    if (leases->count == 1024) {
        ReleaseSRWLockExclusive(&leases->lock);
        return {};
    }
    result = create_mask(device, w, h);
    const bool ready = bool(result);
    if (ready) {
        device->AddRef();
        owner->AddRef();
        result->texture->AddRef();
        result->rtv_heap->AddRef();
        result->srv_heap->AddRef();
        leases->slots[leases->count++] = {kind,
                                          shape,
                                          dev,
                                          key,
                                          reinterpret_cast<std::uintptr_t>(result->texture.Get()),
                                          reinterpret_cast<std::uintptr_t>(result->rtv_heap.Get()),
                                          reinterpret_cast<std::uintptr_t>(result->srv_heap.Get()),
                                          reinterpret_cast<std::uintptr_t>(owner)};
    }
    ReleaseSRWLockExclusive(&leases->lock);
    return ready ? result : nullptr;
}

HRESULT STDMETHODCALLTYPE create_graphics(ID3D12Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc,
                                          REFIID iid, void** output) {
    Call call;
    const auto status = create_hook.call<HRESULT>(device, desc, iid, output);
    if (internal_commands || FAILED(status) || !desc || !output || !*output || !leases || !desc->PS.pShaderBytecode)
        return status;
    std::vector<char> program;
    const auto color_hash = hash(desc->PS.pShaderBytecode, desc->PS.BytecodeLength);
    {
        std::lock_guard lock(mutex);
        inspected_pipelines.erase(static_cast<ID3D12PipelineState*>(*output));
        ui_pipelines.erase(static_cast<ID3D12PipelineState*>(*output));
        const auto vertex_hash = hash(desc->VS.pShaderBytecode, desc->VS.BytecodeLength);
        if (ui_programs.contains({vertex_hash, color_hash})) {
            auto* pipeline = static_cast<ID3D12PipelineState*>(*output);
            ui_pipelines.insert(pipeline);
            AcquireSRWLockExclusive(&leases->lock);
            if (leases->count < 1024) {
                pipeline->AddRef();
                device->AddRef();
                leases->slots[leases->count++] = {4,
                                                  vertex_hash,
                                                  reinterpret_cast<std::uintptr_t>(device),
                                                  reinterpret_cast<std::uintptr_t>(pipeline),
                                                  color_hash,
                                                  0,
                                                  0,
                                                  0};
            }
            ReleaseSRWLockExclusive(&leases->lock);
            log("identified native UI pipeline");
        }
        const auto found = programs.find(color_hash);
        if (found == programs.end())
            return status;
        program = found->second;
    }
    auto* original = static_cast<ID3D12PipelineState*>(*output);
    auto result = std::make_shared<Pipeline>();
    const auto key = reinterpret_cast<std::uintptr_t>(original), dev = reinterpret_cast<std::uintptr_t>(device);
    AcquireSRWLockExclusive(&leases->lock);
    for (UINT i = 0; i < leases->count; ++i) {
        const auto& slot = leases->slots[i];
        if (slot.kind == 1 && slot.device == dev && slot.key == key &&
            slot.shape == hash(program.data(), program.size()))
            result->mask = reinterpret_cast<ID3D12PipelineState*>(slot.a);
    }
    if (!result->mask && leases->count < 1024) {
        auto mask_desc = *desc;
        mask_desc.PS = {program.data(), program.size()};
        mask_desc.NumRenderTargets = 1;
        for (auto& format : mask_desc.RTVFormats)
            format = DXGI_FORMAT_UNKNOWN;
        mask_desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        mask_desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
        mask_desc.DepthStencilState.DepthEnable = FALSE;
        mask_desc.DepthStencilState.StencilEnable = FALSE;
        mask_desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        mask_desc.SampleDesc = {1, 0};
        mask_desc.CachedPSO = {};
        mask_desc.BlendState.AlphaToCoverageEnable = FALSE;
        mask_desc.BlendState.IndependentBlendEnable = FALSE;
        auto& blend = mask_desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.LogicOpEnable = FALSE;
        blend.SrcBlend = blend.DestBlend = D3D12_BLEND_ONE;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_MAX;
        blend.SrcBlendAlpha = blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        if (SUCCEEDED(create_hook.call<HRESULT>(device, &mask_desc, __uuidof(ID3D12PipelineState),
                                                reinterpret_cast<void**>(result->mask.GetAddressOf())))) {
            result->mask->AddRef();
            original->AddRef();
            device->AddRef();
            if (desc->pRootSignature)
                desc->pRootSignature->AddRef();
            leases->slots[leases->count++] = {1,
                                              hash(program.data(), program.size()),
                                              dev,
                                              key,
                                              reinterpret_cast<std::uintptr_t>(result->mask.Get()),
                                              reinterpret_cast<std::uintptr_t>(desc->pRootSignature),
                                              color_hash,
                                              key};
        }
    }
    ReleaseSRWLockExclusive(&leases->lock);
    if (result->mask) {
        std::lock_guard lock(mutex);
        pipelines[original] = std::move(result);
        log("paired native actor/item pipeline");
    } else
        log("native mask pipeline creation failed");
    return status;
}

HRESULT STDMETHODCALLTYPE reset(ID3D12GraphicsCommandList* list, ID3D12CommandAllocator* allocator,
                                ID3D12PipelineState* initial) {
    Call call;
    const auto status = reset_hook.call<HRESULT>(list, allocator, initial);
    if (SUCCEEDED(status)) {
        std::lock_guard lock(mutex);
        auto& state = commands[list];
        state.original = initial;
        state.pipeline = {};
        state.count = 0;
        state.depth = {};
        state.dirty = false;
        state.ui = false;
        state.resolve_source = nullptr;
        state.resolve_target = nullptr;
        state.recording = active.load(std::memory_order_acquire) && list->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT;
        state.ops.clear();
        state.extra.clear();
        state.pending = 0;
        state.first_pending = SIZE_MAX;
        if (state.recording) {
            if (const auto found = pipelines.find(initial); found != pipelines.end())
                state.pipeline = found->second;
        }
    }
    return status;
}
void STDMETHODCALLTYPE set_pipeline(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline) {
    Call call;
    auto* state = internal_commands ? nullptr : recording(list);
    if (!state) {
        pipeline_hook.call<void>(list, pipeline);
        return;
    }
    {
        std::lock_guard lock(mutex);
        state->original = pipeline;
        const auto found = pipelines.find(pipeline);
        state->pipeline = found == pipelines.end() ? nullptr : found->second;
    }
    pipeline_hook.call<void>(list, pipeline);
}
void STDMETHODCALLTYPE set_targets(ID3D12GraphicsCommandList* list, UINT count,
                                   const D3D12_CPU_DESCRIPTOR_HANDLE* targets, BOOL range,
                                   const D3D12_CPU_DESCRIPTOR_HANDLE* depth) {
    Call call;
    auto* state = internal_commands ? nullptr : recording(list);
    if (!state) {
        targets_hook.call<void>(list, count, targets, range, depth);
        return;
    }
    flush(list);
    {
        std::lock_guard lock(mutex);
        state->count = std::min(count, 8u);
        state->depth = depth ? *depth : D3D12_CPU_DESCRIPTOR_HANDLE{};
        UINT stride = 0;
        if (range && count > 1) {
            ComPtr<ID3D12Device> device;
            list->GetDevice(IID_PPV_ARGS(&device));
            if (device)
                stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        }
        for (UINT i = 0; i < state->count; ++i)
            state->targets[i] = range ? D3D12_CPU_DESCRIPTOR_HANDLE{targets[0].ptr + i * stride} : targets[i];
    }
    targets_hook.call<void>(list, count, targets, range, depth);
}

Commands* recording(ID3D12GraphicsCommandList* list) {
    thread_local ID3D12GraphicsCommandList* cached_list = nullptr;
    thread_local Commands* cached = nullptr;
    if (cached_list != list) {
        std::lock_guard lock(mutex);
        const auto found = commands.find(list);
        if (found == commands.end())
            return nullptr;
        cached_list = list;
        cached = &found->second;
    }
    return cached->recording ? cached : nullptr;
}
void record(ID3D12GraphicsCommandList* list, Op op, const void* data = nullptr, std::size_t size = 0) {
    auto* state = recording(list);
    if (!state)
        return;
    if (data) {
        op.extra = state->extra.size();
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        state->extra.insert(state->extra.end(), bytes, bytes + size);
    }
    state->ops.push_back(op);
}
// Replay the whole state log so each pending draw sees the bindings it had, and
// the list ends in its current state; only the pending draws run, with the mask PSO.
void flush(ID3D12GraphicsCommandList* list) {
    auto* state = recording(list);
    if (!state || !state->pending)
        return;
    std::shared_ptr<Mask> mask;
    {
        std::lock_guard lock(mutex);
        mask = frame_mask;
    }
    if (mask) {
        const auto target = mask->rtv();
        targets_hook.call<void>(list, 1u, &target, FALSE, static_cast<const D3D12_CPU_DESCRIPTOR_HANDLE*>(nullptr));
        for (std::size_t i = 0; i < state->ops.size(); ++i) {
            const auto& op = state->ops[i];
            const auto* extra = state->extra.data() + op.extra;
            switch (op.kind) {
            case Op::heaps:
                heaps_hook.call<void>(list, op.a, reinterpret_cast<ID3D12DescriptorHeap* const*>(extra));
                break;
            case Op::signature:
                signature_hook.call<void>(list, reinterpret_cast<ID3D12RootSignature*>(op.x));
                break;
            case Op::table:
                table_hook.call<void>(list, op.a, D3D12_GPU_DESCRIPTOR_HANDLE{op.x});
                break;
            case Op::constant:
                constant_hook.call<void>(list, op.a, op.b, op.c);
                break;
            case Op::constants:
                constants_hook.call<void>(list, op.a, op.b, static_cast<const void*>(extra), op.c);
                break;
            case Op::cbv:
                cbv_hook.call<void>(list, op.a, static_cast<D3D12_GPU_VIRTUAL_ADDRESS>(op.x));
                break;
            case Op::srv:
                srv_hook.call<void>(list, op.a, static_cast<D3D12_GPU_VIRTUAL_ADDRESS>(op.x));
                break;
            case Op::uav:
                uav_hook.call<void>(list, op.a, static_cast<D3D12_GPU_VIRTUAL_ADDRESS>(op.x));
                break;
            case Op::index:
                index_hook.call<void>(list, op.a ? reinterpret_cast<const D3D12_INDEX_BUFFER_VIEW*>(extra) : nullptr);
                break;
            case Op::vertex:
                vertex_hook.call<void>(list, op.a, op.b,
                                       op.c ? reinterpret_cast<const D3D12_VERTEX_BUFFER_VIEW*>(extra) : nullptr);
                break;
            case Op::topology:
                topology_hook.call<void>(list, static_cast<D3D12_PRIMITIVE_TOPOLOGY>(op.a));
                break;
            case Op::draw:
                if (i >= state->first_pending) {
                    pipeline_hook.call<void>(list, op.mask);
                    draw_hook.call<void>(list, op.a, op.b, op.c, op.d);
                }
                break;
            case Op::indexed:
                if (i >= state->first_pending) {
                    pipeline_hook.call<void>(list, op.mask);
                    indexed_hook.call<void>(list, op.a, op.b, op.c, op.e, op.d);
                }
                break;
            }
        }
        targets_hook.call<void>(list, state->count, state->targets.data(), FALSE,
                                state->depth.ptr ? &state->depth : nullptr);
        pipeline_hook.call<void>(list, state->original);
        std::lock_guard lock(mutex);
        state->mask = mask;
        state->dirty = true;
    }
    // drop the replayed draws; state ops stay so later replays rebuild bindings
    std::erase_if(state->ops, [](const Op& op) {
        return op.kind == Op::draw || op.kind == Op::indexed;
    });
    state->pending = 0;
    state->first_pending = SIZE_MAX;
}
void capture(ID3D12GraphicsCommandList* list, Op op) {
    if (!active.load(std::memory_order_acquire))
        return;
    auto* state = recording(list);
    if (!state)
        return;
    std::lock_guard lock(mutex);
    state->ui |= ui_pipelines.contains(state->original);
    if (!state->pipeline || !state->count || !frame_mask)
        return;
    op.mask = state->pipeline->mask.Get();
    if (state->first_pending == SIZE_MAX)
        state->first_pending = state->ops.size();
    state->ops.push_back(op);
    ++state->pending;
}
void STDMETHODCALLTYPE draw(ID3D12GraphicsCommandList* list, UINT vertices, UINT instances, UINT first, UINT instance) {
    Call call;
    if (internal_commands) {
        draw_hook.call<void>(list, vertices, instances, first, instance);
        return;
    }
    draw_hook.call<void>(list, vertices, instances, first, instance);
    capture(list, {Op::draw, vertices, instances, first, instance});
}
void STDMETHODCALLTYPE draw_indexed(ID3D12GraphicsCommandList* list, UINT indices, UINT instances, UINT first,
                                    INT vertex, UINT instance) {
    Call call;
    if (internal_commands) {
        indexed_hook.call<void>(list, indices, instances, first, vertex, instance);
        return;
    }
    indexed_hook.call<void>(list, indices, instances, first, vertex, instance);
    capture(list, {Op::indexed, indices, instances, first, instance, vertex});
}
void STDMETHODCALLTYPE resolve(ID3D12GraphicsCommandList* list, ID3D12Resource* target, UINT target_subresource,
                               ID3D12Resource* source, UINT source_subresource, DXGI_FORMAT format) {
    Call call;
    if (auto* state = internal_commands ? nullptr : recording(list)) {
        flush(list);
        std::lock_guard lock(mutex);
        state->resolve_source = source;
        state->resolve_target = target;
    }
    resolve_hook.call<void>(list, target, target_subresource, source, source_subresource, format);
}
void STDMETHODCALLTYPE resolve_region(ID3D12GraphicsCommandList1* list, ID3D12Resource* target, UINT target_subresource,
                                      UINT x, UINT y, ID3D12Resource* source, UINT source_subresource,
                                      const D3D12_RECT* rect, DXGI_FORMAT format, D3D12_RESOLVE_MODE mode) {
    Call call;
    if (auto* state = internal_commands ? nullptr : recording(list)) {
        flush(list);
        std::lock_guard lock(mutex);
        state->resolve_source = source;
        state->resolve_target = target;
    }
    resolve_region_hook.call<void>(list, target, target_subresource, x, y, source, source_subresource, rect, format,
                                   mode);
}

HRESULT STDMETHODCALLTYPE close(ID3D12GraphicsCommandList* list) {
    Call call;
    if (!internal_commands)
        flush(list);
    return close_hook.call<HRESULT>(list);
}
void STDMETHODCALLTYPE barrier(ID3D12GraphicsCommandList* list, UINT count, const D3D12_RESOURCE_BARRIER* barriers) {
    Call call;
    if (!internal_commands)
        flush(list);
    barrier_hook.call<void>(list, count, barriers);
}
void STDMETHODCALLTYPE set_heaps(ID3D12GraphicsCommandList* list, UINT count, ID3D12DescriptorHeap* const* heaps) {
    Call call;
    if (!internal_commands)
        record(list, {Op::heaps, count}, heaps, sizeof(*heaps) * count);
    heaps_hook.call<void>(list, count, heaps);
}
void STDMETHODCALLTYPE set_signature(ID3D12GraphicsCommandList* list, ID3D12RootSignature* signature) {
    Call call;
    if (!internal_commands)
        record(list, {.kind = Op::signature, .x = reinterpret_cast<std::uint64_t>(signature)});
    signature_hook.call<void>(list, signature);
}
void STDMETHODCALLTYPE set_table(ID3D12GraphicsCommandList* list, UINT index, D3D12_GPU_DESCRIPTOR_HANDLE handle) {
    Call call;
    if (!internal_commands)
        record(list, {.kind = Op::table, .a = index, .x = handle.ptr});
    table_hook.call<void>(list, index, handle);
}
void STDMETHODCALLTYPE set_constant(ID3D12GraphicsCommandList* list, UINT index, UINT value, UINT offset) {
    Call call;
    if (!internal_commands)
        record(list, {Op::constant, index, value, offset});
    constant_hook.call<void>(list, index, value, offset);
}
void STDMETHODCALLTYPE set_constants(ID3D12GraphicsCommandList* list, UINT index, UINT count, const void* data,
                                     UINT offset) {
    Call call;
    if (!internal_commands)
        record(list, {Op::constants, index, count, offset}, data, count * 4u);
    constants_hook.call<void>(list, index, count, data, offset);
}
template <Op::Kind kind, MethodHook* hook>
void STDMETHODCALLTYPE set_view(ID3D12GraphicsCommandList* list, UINT index, D3D12_GPU_VIRTUAL_ADDRESS address) {
    Call call;
    if (!internal_commands)
        record(list, {.kind = kind, .a = index, .x = address});
    hook->call<void>(list, index, address);
}
void STDMETHODCALLTYPE set_index(ID3D12GraphicsCommandList* list, const D3D12_INDEX_BUFFER_VIEW* view) {
    Call call;
    if (!internal_commands)
        record(list, {Op::index, view != nullptr}, view, view ? sizeof(*view) : 0);
    index_hook.call<void>(list, view);
}
void STDMETHODCALLTYPE set_vertex(ID3D12GraphicsCommandList* list, UINT slot, UINT count,
                                  const D3D12_VERTEX_BUFFER_VIEW* views) {
    Call call;
    if (!internal_commands)
        record(list, {Op::vertex, slot, count, views != nullptr}, views, views ? sizeof(*views) * count : 0);
    vertex_hook.call<void>(list, slot, count, views);
}
void STDMETHODCALLTYPE set_topology(ID3D12GraphicsCommandList* list, D3D12_PRIMITIVE_TOPOLOGY topology) {
    Call call;
    if (!internal_commands)
        record(list, {Op::topology, static_cast<UINT>(topology)});
    topology_hook.call<void>(list, topology);
}

ComPtr<ID3DBlob> compile(const char* entry, const char* target) {
    const auto key = std::string(entry) + "@" + target;
    if (const auto found = composite_programs.find(key); found != composite_programs.end())
        return found->second;
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompileFromFile((material_dir / L"bigtittes-entity-overlay.hlsl").c_str(), nullptr, nullptr, entry,
                                  target, 0, 0, &code, &errors))) {
        log(errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize())
                   : "overlay shader unavailable");
        return {};
    }
    composite_programs.emplace(key, code);
    return code;
}
bool create_composite(ID3D12Device* device, DXGI_FORMAT format, DXGI_SAMPLE_DESC samples = {1, 0}) {
    const auto key = std::make_tuple(format, samples.Count, samples.Quality);
    if (const auto found = overlay_pipelines.find(key); found != overlay_pipelines.end()) {
        overlay_pipeline = found->second;
        const auto glow = glow_overlay_pipelines.find(key);
        glow_overlay_pipeline = glow == glow_overlay_pipelines.end() ? nullptr : glow->second;
        const auto backtrack = backtrack_pipelines.find(key);
        backtrack_pipeline = backtrack == backtrack_pipelines.end() ? nullptr : backtrack->second;
        return true;
    }
    auto vertex = compile("vertex", "vs_5_0"), merge = compile("merge", "ps_5_0"),
         overlay = compile("overlay", "ps_5_0");
    if (!vertex || !merge || !overlay)
        return false;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = {1, &range};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants = {0, 0, 36};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC signature{2, parameters, 1, &sampler,
                                        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> serialized, errors;
    if (!root &&
        (FAILED(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors)) ||
         FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
                                            IID_PPV_ARGS(&root)))))
        return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root.Get();
    desc.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    desc.PS = {merge->GetBufferPointer(), merge->GetBufferSize()};
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.DepthStencilState.StencilReadMask = desc.DepthStencilState.StencilWriteMask = 0xFF;
    desc.DepthStencilState.FrontFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
                                        D3D12_COMPARISON_FUNC_ALWAYS};
    desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    auto& blend = desc.BlendState.RenderTarget[0];
    blend.BlendEnable = TRUE;
    blend.LogicOp = D3D12_LOGIC_OP_NOOP;
    blend.SrcBlend = blend.DestBlend = blend.SrcBlendAlpha = blend.DestBlendAlpha = D3D12_BLEND_ONE;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_MAX;
    desc.SampleMask = UINT_MAX;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    if (!merge_pipeline && FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&merge_pipeline))))
        return false;
    if (!blur_horizontal_pipeline || !blur_vertical_pipeline) {
        auto horizontal = compile("blur_horizontal", "ps_5_0"), vertical = compile("blur_vertical", "ps_5_0");
        if (horizontal && vertical) {
            auto blur_desc = desc;
            blur_desc.BlendState.RenderTarget[0].BlendEnable = FALSE;
            blur_desc.RTVFormats[0] = DXGI_FORMAT_R8_UNORM;
            blur_desc.PS = {horizontal->GetBufferPointer(), horizontal->GetBufferSize()};
            device->CreateGraphicsPipelineState(&blur_desc, IID_PPV_ARGS(&blur_horizontal_pipeline));
            blur_desc.PS = {vertical->GetBufferPointer(), vertical->GetBufferSize()};
            device->CreateGraphicsPipelineState(&blur_desc, IID_PPV_ARGS(&blur_vertical_pipeline));
        }
    }
    desc.PS = {overlay->GetBufferPointer(), overlay->GetBufferSize()};
    desc.RTVFormats[0] = format;
    blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    desc.SampleDesc = samples;
    ComPtr<ID3D12PipelineState> pipeline;
    if (FAILED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline))))
        return false;
    overlay_pipeline = pipeline;
    overlay_pipelines.emplace(key, std::move(pipeline));
    blend.SrcBlend = D3D12_BLEND_ONE;
    ComPtr<ID3D12PipelineState> glow_pipeline;
    if (SUCCEEDED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&glow_pipeline)))) {
        glow_overlay_pipeline = glow_pipeline;
        glow_overlay_pipelines.emplace(key, std::move(glow_pipeline));
    } else
        glow_overlay_pipeline.Reset();
    backtrack_pipeline.Reset();
    if (const auto backtrack = samples.Count == 1 ? compile("backtrack", "ps_5_0") : nullptr) {
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        desc.PS = {backtrack->GetBufferPointer(), backtrack->GetBufferSize()};
        if (SUCCEEDED(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&backtrack_pipeline)))) {
            backtrack_pipelines.emplace(key, backtrack_pipeline);
        } else {
            log("BackTrack outline pipeline creation failed; samples=" + std::to_string(samples.Count));
        }
    }
    composite_device = device;
    composite_format = format;
    return true;
}
void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, bool sample) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore =
        sample ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.StateAfter =
        sample ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_RENDER_TARGET;
    list->ResourceBarrier(1, &barrier);
}
void bind_mask(ID3D12GraphicsCommandList* list, const Mask& mask) {
    ID3D12DescriptorHeap* heaps[]{mask.srv_heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootDescriptorTable(0, mask.srv_heap->GetGPUDescriptorHandleForHeapStart());
}
void draw_esp(ID3D12GraphicsCommandList* list, const ESP::ShaderStyle& style) {
    const float constants[8]{style.color[0], style.color[1], style.color[2], 1,
                             style.line_width, style.outline_alpha, style.fill_alpha, 0};
    list->SetPipelineState(overlay_pipeline.Get());
    list->SetGraphicsRoot32BitConstants(1, 8, constants, 0);
    list->DrawInstanced(3, 1, 0, 0);
}
Glow* glow_for(const std::shared_ptr<Mask>& source) {
    if (!blur_horizontal_pipeline || !blur_vertical_pipeline)
        return nullptr;
    for (auto& glow : glows)
        if (glow.source->texture.Get() == source->texture.Get())
            return &glow;
    Glow glow;
    glow.source = source;
    glow.width = std::max(1u, (width.load() + 3) / 4);
    glow.height = std::max(1u, (height.load() + 3) / 4);
    glow.horizontal = create_mask(composite_device.Get(), glow.width, glow.height, DXGI_FORMAT_R8_UNORM);
    glow.vertical = create_mask(composite_device.Get(), glow.width, glow.height, DXGI_FORMAT_R8_UNORM);
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = 2;
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (!glow.horizontal || !glow.vertical ||
        FAILED(composite_device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&glow.srv_heap))))
        return nullptr;
    auto handle = glow.srv_heap->GetCPUDescriptorHandleForHeapStart();
    composite_device->CopyDescriptorsSimple(1, handle, source->srv_heap->GetCPUDescriptorHandleForHeapStart(),
                                            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    handle.ptr += composite_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    composite_device->CopyDescriptorsSimple(1, handle, glow.vertical->srv_heap->GetCPUDescriptorHandleForHeapStart(),
                                            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    // Keep previous sizes until our submissions drain on resize/unload; resizing must
    // not free descriptors or blur targets still borrowed by an older GPU frame.
    glows.push_back(std::move(glow));
    return &glows.back();
}
}

bool install(ID3D12Device* device, ID3D12GraphicsCommandList* list) {
    mask_owner = list;
    wchar_t executable[32768]{};
    GetModuleFileNameW(nullptr, executable, 32768);
    material_dir = std::filesystem::path(executable).parent_path() / "data/renderer/materials";
    std::ifstream manifest(material_dir / "bigtittes-entity-mask.txt");
    std::string digest, name;
    while (manifest >> digest >> name) {
        if (digest.size() != 16 || name.find_first_of("/\\:") != std::string::npos)
            continue;
        std::ifstream file(material_dir / name, std::ios::binary);
        std::vector<char> binary{std::istreambuf_iterator<char>(file), {}};
        if (binary.size() > 32)
            programs.emplace(std::stoull(digest, nullptr, 16), std::move(binary));
    }
    if (programs.empty() || !open_leases()) {
        log("mask assets missing; capture stays unavailable");
        return false;
    }
    std::ifstream ui_manifest(material_dir / "bigtittes-entity-ui.txt");
    std::string vertex_digest, pixel_digest;
    while (ui_manifest >> vertex_digest >> pixel_digest) {
        if (vertex_digest.size() == 16 && pixel_digest.size() == 16)
            ui_programs.emplace(std::stoull(vertex_digest, nullptr, 16), std::stoull(pixel_digest, nullptr, 16));
    }
    AcquireSRWLockExclusive(&leases->lock);
    for (UINT i = 0; i < leases->count; ++i) {
        const auto& slot = leases->slots[i];
        if (slot.kind == 4 && ui_programs.contains({slot.shape, slot.a}))
            ui_pipelines.insert(reinterpret_cast<ID3D12PipelineState*>(slot.key));
        const auto found = programs.find(slot.c);
        if (slot.kind == 1 && found != programs.end() &&
            slot.shape == hash(found->second.data(), found->second.size())) {
            auto pipeline = std::make_shared<Pipeline>();
            pipeline->mask = reinterpret_cast<ID3D12PipelineState*>(slot.a);
            pipelines[reinterpret_cast<ID3D12PipelineState*>(slot.key)] = std::move(pipeline);
        }
    }
    ReleaseSRWLockExclusive(&leases->lock);
    create_hook.attach(device, 10, reinterpret_cast<void*>(&create_graphics));
    reset_hook.attach(list, 10, reinterpret_cast<void*>(&reset));
    pipeline_hook.attach(list, 25, reinterpret_cast<void*>(&set_pipeline));
    targets_hook.attach(list, 46, reinterpret_cast<void*>(&set_targets));
    draw_hook.attach(list, 12, reinterpret_cast<void*>(&draw));
    indexed_hook.attach(list, 13, reinterpret_cast<void*>(&draw_indexed));
    resolve_hook.attach(list, 19, reinterpret_cast<void*>(&resolve));
    close_hook.attach(list, 9, reinterpret_cast<void*>(&close));
    topology_hook.attach(list, 20, reinterpret_cast<void*>(&set_topology));
    barrier_hook.attach(list, 26, reinterpret_cast<void*>(&barrier));
    heaps_hook.attach(list, 28, reinterpret_cast<void*>(&set_heaps));
    signature_hook.attach(list, 30, reinterpret_cast<void*>(&set_signature));
    table_hook.attach(list, 32, reinterpret_cast<void*>(&set_table));
    constant_hook.attach(list, 34, reinterpret_cast<void*>(&set_constant));
    constants_hook.attach(list, 36, reinterpret_cast<void*>(&set_constants));
    cbv_hook.attach(list, 38, reinterpret_cast<void*>(&set_view<Op::cbv, &cbv_hook>));
    srv_hook.attach(list, 40, reinterpret_cast<void*>(&set_view<Op::srv, &srv_hook>));
    uav_hook.attach(list, 42, reinterpret_cast<void*>(&set_view<Op::uav, &uav_hook>));
    index_hook.attach(list, 43, reinterpret_cast<void*>(&set_index));
    vertex_hook.attach(list, 44, reinterpret_cast<void*>(&set_vertex));
    ComPtr<ID3D12GraphicsCommandList1> list1;
    if (SUCCEEDED(list->QueryInterface(IID_PPV_ARGS(&list1))))
        resolve_region_hook.attach(list1.Get(), 64, reinterpret_cast<void*>(&resolve_region));
    const auto native_site = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + native::pipeline_bind;
    std::array<unsigned char, 12> bytes{};
    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(native_site), bytes.data(), bytes.size(),
                          nullptr) &&
        bytes == native::pipeline_bytes)
        native_pipeline_hook = safetyhook::create_mid(reinterpret_cast<void*>(native_site), &native_pipeline);
    log("native capture hooks installed; " + std::to_string(programs.size()) + " paired pixel programs");
    return create_hook && reset_hook && pipeline_hook && targets_hook && draw_hook && indexed_hook && close_hook &&
        barrier_hook && heaps_hook && signature_hook && table_hook && constant_hook && constants_hook && cbv_hook &&
        srv_hook && uav_hook && index_hook && vertex_hook && topology_hook;
}
void prepare(ID3D12Device* device, UINT w, UINT h, DXGI_FORMAT format) {
    auto& manager = client::feature::Manager::instance();
    const auto* esp = manager.find<ESP>();
    const auto* chams = manager.find<Chams>();
    const auto* backtrack = manager.find<BackTrack>();
    const auto shader = esp ? esp->shader_style() : ESP::ShaderStyle{};
    const auto style = chams ? chams->style() : Chams::Style{};
    const bool outline = backtrack && backtrack->silhouette().has_value();
    active = (shader.enabled && (shader.fill_alpha > 0 || shader.outline_alpha > 0)) ||
        (style.enabled && style.outline && style.color[3] > 0) || outline ||
        engine::hook::impl::chams::inside::nebula_strength() > 0.0F;
    deferred.esp &= shader.enabled;
    deferred.backtrack &= outline;
    if (!deferred.esp && !deferred.backtrack)
        deferred = {};
    if (!active) {
        std::lock_guard lock(mutex);
        submitted_masks.clear();
    }
    width = w;
    height = h;
    {
        std::lock_guard lock(mutex);
        frame_cleared = false;
        if (active &&
            (!frame_mask || frame_mask->texture->GetDesc().Width != w || frame_mask->texture->GetDesc().Height != h))
            frame_mask = mask_for(device, mask_owner.Get(), w, h, 3);
    }
    if (active && (!root || composite_device.Get() != device || composite_format != format))
        create_composite(device, format);
}
void submitted(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) {
    if (!active || queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT)
        return;
    std::lock_guard lock(mutex);
    for (UINT i = 0; i < count; ++i) {
        auto found = commands.find(static_cast<ID3D12GraphicsCommandList*>(lists[i]));
        if (found != commands.end() && found->second.dirty && found->second.mask) {
            const auto mask = found->second.mask;
            bool duplicate = false;
            for (const auto& previous : submitted_masks)
                duplicate |= previous.queue == queue && previous.mask->texture.Get() == mask->texture.Get();
            if (!duplicate)
                submitted_masks.push_back({queue, mask});
        }
    }
}
bool pending() {
    std::lock_guard lock(mutex);
    return active && (!submitted_masks.empty() || deferred.mask);
}
Boundary ui_boundary(UINT count, ID3D12CommandList* const* lists) {
    Boundary result{count};
    if (!active)
        return result;
    std::lock_guard lock(mutex);
    bool world = false;
    for (UINT i = 0; i < count; ++i) {
        const auto found = commands.find(static_cast<ID3D12GraphicsCommandList*>(lists[i]));
        if (found == commands.end())
            continue;
        const auto& state = found->second;
        if (state.ui && world && result.index == count)
            result.index = i;
        world |= state.dirty && !state.ui;
        if (state.resolve_source && state.resolve_target) {
            const auto desc = state.resolve_source->GetDesc();
            if (desc.Width == width && desc.Height == height) {
                result.source = state.resolve_source;
                result.target = state.resolve_target;
            }
        }
    }
    if (!result.source || !result.target)
        result.index = count;
    static unsigned reported = 0;
    if (result.index < count && reported++ < 4)
        log("native UI boundary at list " + std::to_string(result.index) + " of " + std::to_string(count));
    return result;
}
void discard() {
    std::lock_guard lock(mutex);
    submitted_masks.clear();
    deferred = {};
}
void release_buffers() {
    glows.clear();
    deferred = {};
}
bool needs_clear(UINT count, ID3D12CommandList* const* lists) {
    if (!active)
        return false;
    std::lock_guard lock(mutex);
    if (frame_cleared || !frame_mask)
        return false;
    for (UINT i = 0; i < count; ++i) {
        const auto found = commands.find(static_cast<ID3D12GraphicsCommandList*>(lists[i]));
        if (found != commands.end() && found->second.dirty)
            return true;
    }
    return false;
}
void clear(ID3D12GraphicsCommandList* list) {
    InternalScope scope;
    std::lock_guard lock(mutex);
    if (!frame_mask)
        return;
    const float value[4]{};
    list->ClearRenderTargetView(frame_mask->rtv(), value, 0, nullptr);
    frame_cleared = true;
}
void composite(ID3D12GraphicsCommandList* list, ID3D12CommandQueue* queue, D3D12_CPU_DESCRIPTOR_HANDLE target,
               DXGI_FORMAT format, DXGI_SAMPLE_DESC samples, bool defer_esp) {
    InternalScope scope;
    std::vector<Submitted> masks;
    {
        std::lock_guard lock(mutex);
        masks.swap(submitted_masks);
    }
    if (!active || masks.empty())
        return;
    masks.erase(std::remove_if(masks.begin(), masks.end(),
                               [&](const Submitted& value) {
                                   return value.queue != queue;
                               }),
                masks.end());
    if (masks.empty())
        return;
    auto& manager = client::feature::Manager::instance();
    const auto* backtrack = manager.find<BackTrack>();
    const bool outline = backtrack && backtrack->silhouette().has_value();
    const auto* esp = manager.find<ESP>();
    const auto esp_style = esp ? esp->shader_style() : ESP::ShaderStyle{};
    const bool late_esp = esp_style.enabled && defer_esp;
    const bool draw_world_esp = esp_style.enabled && !defer_esp;
    const auto* chams = manager.find<Chams>();
    const auto chams_style = chams ? chams->style() : Chams::Style{};
    if (masks.size() == 1 && (outline || late_esp)) {
        deferred = {masks.front().mask, late_esp, outline};
        if (!draw_world_esp && !(chams_style.enabled && chams_style.outline))
            return;
    }

    if (!root || !composite_device || !merge_pipeline || !overlay_pipeline ||
        !create_composite(composite_device.Get(), format == DXGI_FORMAT_UNKNOWN ? composite_format : format, samples))
        return;
    static unsigned reported = 0;
    if (reported++ < 4)
        log("world contour composite; samples=" + std::to_string(samples.Count));
    // MAX blending into a shared frame mask is the same union as the old
    // per-list textures, without N full-resolution merge passes.
    auto combined = masks.size() == 1 ? masks.front().mask : mask_for(composite_device.Get(), list, width, height);
    if (!combined)
        return;
    auto* glow = chams_style.enabled && chams_style.outline && chams_style.glow && chams_style.color[3] > 0 &&
            glow_overlay_pipeline
        ? glow_for(combined)
        : nullptr;
    const D3D12_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
    const D3D12_RECT scissor{0, 0, LONG(width), LONG(height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->SetGraphicsRootSignature(root.Get());
    if (masks.size() > 1) {
        const auto combined_target = combined->rtv();
        list->OMSetRenderTargets(1, &combined_target, FALSE, nullptr);
        const float value[4]{};
        list->ClearRenderTargetView(combined_target, value, 0, nullptr);
        list->SetPipelineState(merge_pipeline.Get());
        for (const auto& submitted : masks) {
            transition(list, submitted.mask->texture.Get(), true);
            bind_mask(list, *submitted.mask);
            list->DrawInstanced(3, 1, 0, 0);
            transition(list, submitted.mask->texture.Get(), false);
        }
    }
    transition(list, combined->texture.Get(), true);
    bind_mask(list, *combined);
    if (glow) {
        const D3D12_VIEWPORT blur_viewport{0, 0, float(glow->width), float(glow->height), 0, 1};
        const D3D12_RECT blur_scissor{0, 0, LONG(glow->width), LONG(glow->height)};
        list->RSSetViewports(1, &blur_viewport);
        list->RSSetScissorRects(1, &blur_scissor);
        const auto horizontal = glow->horizontal->rtv(), vertical = glow->vertical->rtv();
        list->OMSetRenderTargets(1, &horizontal, FALSE, nullptr);
        list->SetPipelineState(blur_horizontal_pipeline.Get());
        const float horizontal_step[4]{1.0F / glow->width, 0, 0, 0};
        list->SetGraphicsRoot32BitConstants(1, 4, horizontal_step, 4);
        list->DrawInstanced(3, 1, 0, 0);
        transition(list, glow->horizontal->texture.Get(), true);
        bind_mask(list, *glow->horizontal);
        list->OMSetRenderTargets(1, &vertical, FALSE, nullptr);
        list->SetPipelineState(blur_vertical_pipeline.Get());
        const float vertical_step[4]{0, 1.0F / glow->height, 0, 0};
        list->SetGraphicsRoot32BitConstants(1, 4, vertical_step, 4);
        list->DrawInstanced(3, 1, 0, 0);
        transition(list, glow->horizontal->texture.Get(), false);
        transition(list, glow->vertical->texture.Get(), true);
        ID3D12DescriptorHeap* heaps[]{glow->srv_heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootDescriptorTable(0, glow->srv_heap->GetGPUDescriptorHandleForHeapStart());
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
    }
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->SetPipelineState(overlay_pipeline.Get());
    if (draw_world_esp)
        draw_esp(list, esp_style);
    if (chams != nullptr) {
        const auto& config = chams_style;
        if (config.enabled && config.outline) {
            if (glow)
                list->SetPipelineState(glow_overlay_pipeline.Get());
            const float constants[8]{config.color[0],   config.color[1], config.color[2], 1, 1.75F, config.color[3], 0,
                                     glow ? 2.0F : 1.0F};
            list->SetGraphicsRoot32BitConstants(1, 8, constants, 0);
            list->DrawInstanced(3, 1, 0, 0);
        }
    }
    if (glow)
        transition(list, glow->vertical->texture.Get(), false);
    if (outline || late_esp)
        deferred = {combined, late_esp, outline};
    transition(list, combined->texture.Get(), false);
}

void screen_effect(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE target, DXGI_FORMAT format,
                   DXGI_SAMPLE_DESC samples) {
    const float strength = engine::hook::impl::chams::inside::nebula_strength();
    if (strength <= 0.0F || !composite_device || !create_composite(composite_device.Get(), format, samples))
        return;
    InternalScope scope;
    const auto key = std::make_tuple(format, samples.Count, samples.Quality);
    auto found = nebula_pipelines.find(key);
    if (found == nebula_pipelines.end()) {
        ComPtr<ID3D12PipelineState> pipeline;
        const auto vertex = compile("vertex", "vs_5_0"), pixel = compile("nebula", "ps_5_0");
        if (vertex && pixel) {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature = root.Get();
            desc.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
            desc.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
            desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            desc.RasterizerState.DepthClipEnable = TRUE;
            desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            auto& blend = desc.BlendState.RenderTarget[0];
            blend.BlendEnable = TRUE;
            blend.LogicOp = D3D12_LOGIC_OP_NOOP;
            blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
            blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            blend.SrcBlendAlpha = D3D12_BLEND_ONE;
            blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
            blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN |
                D3D12_COLOR_WRITE_ENABLE_BLUE;
            desc.SampleMask = UINT_MAX;
            desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            desc.NumRenderTargets = 1;
            desc.RTVFormats[0] = format;
            desc.SampleDesc = samples;
            if (FAILED(composite_device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline))))
                log("Nebula screen pipeline creation failed");
        }
        found = nebula_pipelines.emplace(key, pipeline).first;
    }
    if (!found->second)
        return;
    const auto part = engine::hook::impl::chams::inside::nebula_part();
    world::ScreenRays rays;
    if (!world::screen_rays(part.center, rays))
        return;
    const auto* chams = client::feature::Manager::instance().find<Chams>();
    const auto color = chams ? chams->style().color : Chams::Style{}.color;
    static const auto started = std::chrono::steady_clock::now();
    const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count();
    // same layout as OverlayParameters: color, parameters, then the float4s only nebula() reads
    const float constants[36]{color[0], color[1], color[2], 1,
                              std::fmod(seconds, 3600.0F), strength, rays.center[0], rays.center[1],
                              rays.inverse[0], rays.inverse[1], rays.inverse[2], rays.eye[0],
                              rays.inverse[3], rays.inverse[4], rays.inverse[5], rays.eye[1],
                              rays.inverse[6], rays.inverse[7], rays.inverse[8], rays.eye[2],
                              rays.point[0], rays.point[1], rays.point[2], 0,
                              part.axes[0][0], part.axes[0][1], part.axes[0][2], part.half[0],
                              part.axes[1][0], part.axes[1][1], part.axes[1][2], part.half[1],
                              part.axes[2][0], part.axes[2][1], part.axes[2][2], part.half[2]};
    const D3D12_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
    const D3D12_RECT scissor{0, 0, LONG(width), LONG(height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->SetGraphicsRootSignature(root.Get());
    list->SetPipelineState(found->second.Get());
    list->SetGraphicsRoot32BitConstants(1, 36, constants, 0);
    list->DrawInstanced(3, 1, 0, 0);
}

void composite_back_buffer(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE target, DXGI_FORMAT format) {
    InternalScope scope;
    const auto pass = std::exchange(deferred, {});
    if (!pass.mask || !composite_device || !create_composite(composite_device.Get(), format))
        return;
    auto& manager = client::feature::Manager::instance();
    const auto* esp = pass.esp ? manager.find<ESP>() : nullptr;
    const auto esp_style = esp ? esp->shader_style() : ESP::ShaderStyle{};
    const auto* backtrack = pass.backtrack ? manager.find<BackTrack>() : nullptr;
    const auto silhouette = backtrack ? backtrack->silhouette() : std::nullopt;
    std::array<float, 4> translation{};
    const bool draw_backtrack = backtrack_pipeline && silhouette &&
        world::mask_translation(silhouette->live_center.data(), silhouette->server_center.data(), translation);
    if (!esp_style.enabled && !draw_backtrack)
        return;

    const D3D12_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
    const D3D12_RECT scissor{0, 0, LONG(width), LONG(height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->SetGraphicsRootSignature(root.Get());
    transition(list, pass.mask->texture.Get(), true);
    bind_mask(list, *pass.mask);
    if (esp_style.enabled) {
        draw_esp(list, esp_style);
        static bool reported = false;
        if (!std::exchange(reported, true))
            log("Shader ESP submitted on the back buffer");
    }
    if (draw_backtrack) {
        list->SetPipelineState(backtrack_pipeline.Get());
        list->SetGraphicsRoot32BitConstants(1, 4, translation.data(), 0);
        list->DrawInstanced(3, 1, 0, 0);
    }
    transition(list, pass.mask->texture.Get(), false);
}
void remove() {
    active = false;
    if (native_pipeline_hook)
        (void)native_pipeline_hook.disable();
    for (auto* hook :
         {&create_hook,  &reset_hook,          &pipeline_hook,  &targets_hook, &draw_hook,  &indexed_hook,
          &resolve_hook, &resolve_region_hook, &close_hook,     &barrier_hook, &heaps_hook, &signature_hook,
          &table_hook,   &constant_hook,       &constants_hook, &cbv_hook,     &srv_hook,   &uav_hook,
          &index_hook,   &vertex_hook,         &topology_hook})
        if (*hook)
            hook->reset();
    while (callbacks.load())
        Sleep(1);
    std::lock_guard lock(mutex);
    commands.clear();
    pipelines.clear();
    programs.clear();
    submitted_masks.clear();
    frame_mask.reset();
    deferred = {};
    mask_owner.Reset();
    frame_cleared = false;
    ui_programs.clear();
    ui_pipelines.clear();
    inspected_pipelines.clear();
    if (leases) {
        UnmapViewOfFile(leases);
        leases = nullptr;
    }
    glows.clear();
    blur_horizontal_pipeline.Reset();
    blur_vertical_pipeline.Reset();
    overlay_pipelines.clear();
    backtrack_pipelines.clear();
    backtrack_pipeline.Reset();
    nebula_pipelines.clear();
    merge_pipeline.Reset();
    overlay_pipeline.Reset();
    root.Reset();
    composite_device.Reset();
    glow_overlay_pipelines.clear();
    glow_overlay_pipeline.Reset();
    composite_programs.clear();
}
}
