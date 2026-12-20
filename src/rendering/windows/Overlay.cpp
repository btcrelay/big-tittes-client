#include "rendering/Overlay.hpp"
#include "rendering/windows/MethodHook.hpp"
#include "rendering/windows/ReplayTexture.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/instantInventory/State.hpp"
#include "modules/hud/replay/Editor.hpp"
#include "modules/hud/replay/Render.hpp"
#include "modules/hud/replay/windows/Capture.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/windows/Fingerprints.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/ArrayList.hpp"
#include "rendering/world/View.hpp"
#include "rendering/entityMask/windows/Capture.hpp"
#include "rendering/ui/hud/Render.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "platform/Input.hpp"
#include "platform/Log.hpp"
#include "rendering/ui/ClickGui.hpp"
#include "rendering/ui/Notification.hpp"
#include "rendering/ui/Preferences.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>
#include <safetyhook.hpp>

#include <atomic>
#include <mutex>
#include <array>
#include <cstring>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message, WPARAM wparam, LPARAM lparam);

namespace bigtittes::rendering {
namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT kSrvDescriptorCount = 64;
// overlay submissions kept in flight, decoupled from the swap chain: tying them to the 2-3 back buffers made the CPU
// wait on the previous frame's GPU work every frame, which under D3DMetal cost ~10 fps
// Outline frames now submit mask clear, contour and ImGui separately. Six slots
// retain the same two-frame allocator headroom as the previous two-pass path.
constexpr std::size_t kInFlight = 6;

bool defer_shader_esp() {
    // On 26.70 and 26.71, compose gameplay ESP after Bedrock resolves the world color.
    // Native menus still use the pre-UI pass, where their opacity covers the contour.
    constexpr auto build = engine::hook::windows::game_build;
    return (build == "1.26.70.3" || build == "1.26.71.1") && is_game_cursor_locked();
}

struct Frame {
    ComPtr<ID3D12Resource> back_buffer;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
};

struct Submission {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12Resource> replay_upload;
    UINT64 fence_value = 0;
};

struct ReplayTexture {
    ComPtr<ID3D12Resource> resource;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    D3D12_GPU_DESCRIPTOR_HANDLE descriptor{};
    UINT64 upload_size = 0;
    const replay::Image* pending = nullptr;
    std::uint64_t pending_revision = 0;
    std::uint64_t revision = 0;
};

struct State {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    ComPtr<ID3D12DescriptorHeap> srv_heap;
    ComPtr<ID3D12DescriptorHeap> world_rtv_heap;
    ComPtr<ID3D12Resource> world_color;
    ComPtr<ID3D12GraphicsCommandList> command_list;
    ComPtr<ID3D12Fence> fence;
    HANDLE fence_event = nullptr;
    UINT64 fence_counter = 0;
    IDXGISwapChain3* swap_chain = nullptr;
    std::vector<Frame> frames;
    std::array<Submission, kInFlight> submissions;
    std::size_t submission_index = 0;
    ReplayTexture replay;
    UINT srv_next = 0;
    HWND window = nullptr;
    WNDPROC original_wndproc = nullptr;
    bool imgui_ready = false;
};

State state;
std::mutex state_mutex;
std::atomic_bool overlay_ready = false;
std::atomic_bool menu_visible = false;
std::atomic_bool hooks_installed = false;

MethodHook present_hook;
MethodHook resize_buffers_hook;
MethodHook resize_buffers1_hook;
MethodHook execute_command_lists_hook;
safetyhook::InlineHook clip_cursor_hook;
safetyhook::InlineHook set_cursor_pos_hook;
safetyhook::InlineHook raw_input_hook;
safetyhook::InlineHook show_cursor_hook;
safetyhook::InlineHook set_cursor_hook;

std::mutex cursor_mutex;
bool game_clipped = false;
RECT game_clip{};

BOOL WINAPI clip_cursor(const RECT* rect) {
    {
        std::lock_guard lock(cursor_mutex);
        game_clipped = rect != nullptr;
        if (rect != nullptr) {
            game_clip = *rect;
        }
    }
    if (is_menu_visible()) {
        return clip_cursor_hook.stdcall<BOOL>(nullptr);
    }
    return clip_cursor_hook.stdcall<BOOL>(rect);
}

constexpr UINT kPointerFirst = 0x0241;
constexpr UINT kPointerLast = 0x0251;
constexpr USHORT kRightShiftScancode = 0x36;
constexpr USHORT kMouseReleases = RI_MOUSE_LEFT_BUTTON_UP | RI_MOUSE_RIGHT_BUTTON_UP | RI_MOUSE_MIDDLE_BUTTON_UP |
    RI_MOUSE_BUTTON_4_UP | RI_MOUSE_BUTTON_5_UP;

bool is_menu_bind(USHORT scancode) {
    return ui::preferences::get().bind == ImGuiKey_RightShift && scancode == kRightShiftScancode;
}

UINT WINAPI get_raw_input_data(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header_size) {
    const UINT result = raw_input_hook.stdcall<UINT>(input, command, data, size, header_size);
    if (command != RID_INPUT || data == nullptr || result == static_cast<UINT>(-1) || result < sizeof(RAWINPUTHEADER)) {
        return result;
    }
    auto* raw = static_cast<RAWINPUT*>(data);
    const bool menu_open = is_menu_visible();
    const bool syncing_inventory = !menu_open && instant_inventory::waiting_for_server();
    const bool captured = menu_open || syncing_inventory;
    if (raw->header.dwType == RIM_TYPEMOUSE && result >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
        if (!captured) {
            if (platform::input::wheel_captured()) {
                raw->data.mouse.usButtonFlags &= ~(RI_MOUSE_WHEEL | RI_MOUSE_HWHEEL);
                raw->data.mouse.usButtonData = 0;
            }
            return result;
        }
        raw->data.mouse.lLastX = 0;
        raw->data.mouse.lLastY = 0;
        raw->data.mouse.usButtonFlags &= kMouseReleases;
        raw->data.mouse.usButtonData = 0;
        raw->data.mouse.ulRawButtons = 0;
    } else if (raw->header.dwType == RIM_TYPEKEYBOARD && result >= sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD)) {
        const bool release = (raw->data.keyboard.Flags & RI_KEY_BREAK) != 0;
        constexpr USHORT escape_scancode = 0x01;
        const auto scancode = raw->data.keyboard.MakeCode;
        if (is_menu_bind(scancode) || (!release && (menu_open || (syncing_inventory && scancode != escape_scancode)))) {
            raw->data.keyboard.VKey = 0xFF;
            raw->data.keyboard.MakeCode = 0;
            raw->data.keyboard.Message = 0;
        }
    }
    return result;
}

BOOL WINAPI set_cursor_pos(int x, int y) {
    if (is_menu_visible()) {
        return TRUE;
    }
    return set_cursor_pos_hook.stdcall<BOOL>(x, y);
}

void release_cursor() {
    clip_cursor_hook.stdcall<BOOL>(nullptr);
}

void restore_cursor() {
    std::lock_guard lock(cursor_mutex);
    clip_cursor_hook.stdcall<BOOL>(game_clipped ? &game_clip : nullptr);
}

std::atomic<bool> cursor_pending{false};
int held_shows = 0;
HCURSOR game_cursor = nullptr;
bool game_cursor_known = false;

bool called_by_game(void* return_address) {
    HMODULE module = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              static_cast<LPCWSTR>(return_address), &module) &&
        module == GetModuleHandleW(nullptr);
}

int WINAPI show_cursor(BOOL show) {
    if (is_menu_visible() && called_by_game(__builtin_return_address(0))) {
        held_shows += show ? 1 : -1;
        return show ? 0 : -1;
    }
    return show_cursor_hook.stdcall<int>(show);
}

HCURSOR WINAPI set_cursor(HCURSOR cursor) {
    if (called_by_game(__builtin_return_address(0))) {
        game_cursor = cursor;
        game_cursor_known = true;
        if (is_menu_visible()) {
            return cursor;
        }
    }
    return set_cursor_hook.stdcall<HCURSOR>(cursor);
}

int cursor_shows = 0;

void sync_cursor_visibility() {
    if (!cursor_pending.exchange(false)) {
        return;
    }
    if (is_menu_visible()) {
        held_shows = 0;
        for (cursor_shows = 0; cursor_shows < 16 && show_cursor_hook.stdcall<int>(TRUE) < 0;) {
            ++cursor_shows;
        }
        ++cursor_shows;
        set_cursor_hook.stdcall<HCURSOR>(LoadCursorW(nullptr, IDC_ARROW));
    } else {
        for (; cursor_shows > 0; --cursor_shows) {
            show_cursor_hook.stdcall<int>(FALSE);
        }
        for (; held_shows > 0; --held_shows) {
            show_cursor_hook.stdcall<int>(TRUE);
        }
        for (; held_shows < 0; ++held_shows) {
            show_cursor_hook.stdcall<int>(FALSE);
        }
        if (game_cursor_known) {
            set_cursor_hook.stdcall<HCURSOR>(game_cursor);
        }
    }
}

void allocate_srv(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
    const UINT size = state.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const UINT index = state.srv_next < kSrvDescriptorCount ? state.srv_next++ : kSrvDescriptorCount - 1;
    *cpu = state.srv_heap->GetCPUDescriptorHandleForHeapStart();
    *gpu = state.srv_heap->GetGPUDescriptorHandleForHeapStart();
    cpu->ptr += static_cast<SIZE_T>(index) * size;
    gpu->ptr += static_cast<UINT64>(index) * size;
}

void free_srv(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE) {
}

bool create_replay_texture() {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = replay::kFootageWidth;
    desc.Height = replay::kFootageHeight;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    auto& texture = state.replay;
    if (state.srv_next >= kSrvDescriptorCount - 1 ||
        FAILED(state.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                     D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                                     IID_PPV_ARGS(&texture.resource))))
        return false;
    state.device->GetCopyableFootprints(&desc, 0, 1, 0, &texture.layout, nullptr, nullptr, &texture.upload_size);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    allocate_srv(nullptr, &cpu, &texture.descriptor);
    state.device->CreateShaderResourceView(texture.resource.Get(), nullptr, cpu);
    return true;
}

bool allocate_replay_upload(Submission& slot) {
    if (slot.replay_upload)
        return true;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = state.replay.upload_size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return SUCCEEDED(state.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                           D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                           IID_PPV_ARGS(&slot.replay_upload)));
}

bool upload_replay_texture(ID3D12GraphicsCommandList* commands, const Submission& slot) {
    auto& texture = state.replay;
    if (!texture.pending)
        return true;
    const D3D12_RANGE no_read{0, 0};
    void* memory = nullptr;
    if (FAILED(slot.replay_upload->Map(0, &no_read, &memory)))
        return false;
    const auto& image = *texture.pending;
    const auto* pixels = image.pixels.data();
    const auto pitch = texture.layout.Footprint.RowPitch;
    const auto row_bytes = static_cast<std::size_t>(image.width) * sizeof(replay::Color);
    for (int y = 0; y < image.height; ++y) {
        std::memcpy(static_cast<std::byte*>(memory) + y * pitch, pixels + y * image.width, row_bytes);
    }
    slot.replay_upload->Unmap(0, nullptr);

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {texture.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = slot.replay_upload.Get();
    source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    source.PlacedFootprint = texture.layout;
    D3D12_TEXTURE_COPY_LOCATION destination{};
    destination.pResource = texture.resource.Get();
    destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    commands->ResourceBarrier(1, &barrier);
    const D3D12_BOX rect{0, 0, 0, static_cast<UINT>(image.width), static_cast<UINT>(image.height), 1};
    commands->CopyTextureRegion(&destination, 0, 0, 0, &source, &rect);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    commands->ResourceBarrier(1, &barrier);
    return true;
}

WPARAM sided_shift(UINT message, WPARAM wparam, LPARAM lparam) {
    const bool key = message == WM_KEYDOWN || message == WM_KEYUP || message == WM_SYSKEYDOWN || message == WM_SYSKEYUP;
    if (!key || wparam != VK_SHIFT) {
        return wparam;
    }
    return ((lparam >> 16) & 0xFF) == 0x36 ? VK_RSHIFT : VK_LSHIFT;
}

std::atomic_bool hud_hidden = false;
std::atomic_bool input_held = false;

LRESULT CALLBACK wndproc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_KEYDOWN && wparam == VK_TAB && (lparam & (1 << 30)) == 0) {
        platform::input::note_tab_press();
    }
    if (message == WM_KEYDOWN || message == WM_KEYUP) {
        platform::input::note_key(static_cast<unsigned>((lparam >> 16) & 0xFF), message == WM_KEYDOWN);
    } else if (message == WM_KILLFOCUS) {
        platform::input::release_noted_keys();
    }
    if (!is_menu_visible() && instant_inventory::waiting_for_server()) {
        const bool key_press = (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && wparam != VK_ESCAPE;
        const bool press = key_press || message == WM_CHAR ||
            message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN ||
            message == WM_XBUTTONDOWN || message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL ||
            message == WM_POINTERDOWN;
        if (press) {
            return 0;
        }
    }
    sync_cursor_visibility();
    if (message == WM_MOUSEWHEEL && platform::input::wheel_captured() && !is_menu_visible()) {
        platform::input::note_wheel(static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) / WHEEL_DELTA);
        return 0;
    }
    if (message == WM_KEYDOWN && wparam == VK_F1 && (lparam & (1 << 30)) == 0 && !is_menu_visible()) {
        hud_hidden = !hud_hidden;
    }
    if (is_menu_visible() && message == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT) {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        return TRUE;
    }
    const bool keyboard = message >= WM_KEYFIRST && message <= WM_KEYLAST;
    // raw input carries the mouse buttons and movement the game reads, the window messages the clicks on a screen
    if (input_held.load() &&
        (message == WM_INPUT || (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
         (message >= kPointerFirst && message <= kPointerLast))) {
        return message == WM_INPUT ? DefWindowProcW(window, message, wparam, lparam) : 0;
    }
    if (state.imgui_ready && (is_menu_visible() || keyboard)) {
        ImGui_ImplWin32_WndProcHandler(window, message, sided_shift(message, wparam, lparam), lparam);
        const bool mouse = message >= WM_MOUSEFIRST && message <= WM_MOUSELAST;
        if (is_menu_visible() && message == WM_INPUT) {
            return DefWindowProcW(window, message, wparam, lparam);
        }
        const bool release = message == WM_KEYUP || message == WM_SYSKEYUP || message == WM_LBUTTONUP ||
            message == WM_RBUTTONUP || message == WM_MBUTTONUP || message == WM_XBUTTONUP;
        const bool pointer = message >= kPointerFirst && message <= kPointerLast && message != WM_POINTERUP;
        if (is_menu_visible() && (mouse || keyboard || pointer) && !release) {
            return 0;
        }
    }
    if (keyboard && is_menu_bind(static_cast<USHORT>((lparam >> 16) & 0xFF))) {
        return 0;
    }

    return CallWindowProcW(state.original_wndproc, window, message, wparam, lparam);
}

void wait_for_fence(UINT64 value) {
    if (state.fence != nullptr && state.fence->GetCompletedValue() < value) {
        state.fence->SetEventOnCompletion(value, state.fence_event);
        WaitForSingleObject(state.fence_event, 1000);
    }
}

void release_frames() {
    wait_for_fence(state.fence_counter);
    if (state.fence)
        replay::capture::drain(state.fence.Get());
    replay::capture::reset();
    entity_mask::release_buffers();
    state.world_color.Reset();
    state.world_rtv_heap.Reset();
    for (auto& frame : state.frames) {
        frame.back_buffer.Reset();
    }
    state.swap_chain = nullptr;
}

bool create_frames(IDXGISwapChain3* swap_chain) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swap_chain->GetDesc(&desc)) || desc.BufferCount == 0) {
        return false;
    }

    if (state.frames.size() != desc.BufferCount) {
        state.frames.clear();
        state.frames.resize(desc.BufferCount);
        state.rtv_heap.Reset();

        D3D12_DESCRIPTOR_HEAP_DESC rtv_desc{};
        rtv_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtv_desc.NumDescriptors = desc.BufferCount;
        if (FAILED(state.device->CreateDescriptorHeap(&rtv_desc, IID_PPV_ARGS(&state.rtv_heap)))) {
            return false;
        }
    }

    const UINT rtv_size = state.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = state.rtv_heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < desc.BufferCount; ++index) {
        auto& frame = state.frames[index];
        if (FAILED(swap_chain->GetBuffer(index, IID_PPV_ARGS(&frame.back_buffer)))) {
            return false;
        }
        frame.rtv = rtv;
        state.device->CreateRenderTargetView(frame.back_buffer.Get(), nullptr, rtv);
        rtv.ptr += rtv_size;
    }
    state.swap_chain = swap_chain;
    return true;
}

bool init_imgui(IDXGISwapChain3* swap_chain) {
    if (FAILED(swap_chain->GetDevice(IID_PPV_ARGS(&state.device)))) {
        return false;
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swap_chain->GetDesc(&desc)) || !create_frames(swap_chain)) {
        return false;
    }
    for (auto& submission : state.submissions) {
        if (FAILED(state.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                        IID_PPV_ARGS(&submission.allocator)))) {
            return false;
        }
    }

    D3D12_DESCRIPTOR_HEAP_DESC srv_desc{};
    srv_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srv_desc.NumDescriptors = kSrvDescriptorCount;
    srv_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(state.device->CreateDescriptorHeap(&srv_desc, IID_PPV_ARGS(&state.srv_heap))) ||
        FAILED(state.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, state.submissions[0].allocator.Get(),
                                               nullptr, IID_PPV_ARGS(&state.command_list))) ||
        FAILED(state.command_list->Close()) ||
        FAILED(state.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&state.fence)))) {
        return false;
    }
    state.fence_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    state.window = desc.OutputWindow;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();
    ui::init();
    ui::canvas::set_shadows(false);

    ImGui_ImplDX12_InitInfo info;
    info.Device = state.device.Get();
    info.CommandQueue = state.queue.Get();
    info.NumFramesInFlight = static_cast<int>(kInFlight);
    info.RTVFormat = desc.BufferDesc.Format;
    info.SrvDescriptorHeap = state.srv_heap.Get();
    info.SrvDescriptorAllocFn = allocate_srv;
    info.SrvDescriptorFreeFn = free_srv;
    if (!ImGui_ImplWin32_Init(state.window) || !ImGui_ImplDX12_Init(&info)) {
        return false;
    }

    state.original_wndproc =
        reinterpret_cast<WNDPROC>(SetWindowLongPtrW(state.window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(wndproc)));
    state.imgui_ready = true;
    overlay_ready.store(true, std::memory_order_release);
    return true;
}

void render(IDXGISwapChain3* swap_chain) {
    if (!state.imgui_ready && (state.queue == nullptr || !init_imgui(swap_chain))) {
        return;
    }
    if (swap_chain != state.swap_chain) {
        release_frames();
        if (!create_frames(swap_chain)) {
            return;
        }
    }

    replay::capture::drain(state.fence.Get());
    state.replay.pending = nullptr;
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    engine::hook::tick();
    ui::tick();
    world::update();
    client::feature::Manager::instance().render();
    if (!engine::sdk::actor::in_world()) {
        hud_hidden = false;
    }
    if (engine::sdk::actor::in_world() && (is_menu_visible() || (!hud_hidden && is_game_cursor_locked()))) {
        ui::hud::render();
        ui::array_list::render();
    }
    if (is_menu_visible()) {
        ui::render();
    }
    ui::notification::render();
    ImGui::Render();

    const auto buffer_desc =
        state.frames[swap_chain->GetCurrentBackBufferIndex() % state.frames.size()].back_buffer->GetDesc();
    entity_mask::prepare(state.device.Get(), static_cast<UINT>(buffer_desc.Width), buffer_desc.Height,
                         buffer_desc.Format);
    auto* draw_data = ImGui::GetDrawData();
    const bool imgui_drawn = draw_data && draw_data->TotalVtxCount > 0;
    const bool modules_drawn = imgui_drawn || entity_mask::pending();
    auto& frame = state.frames[swap_chain->GetCurrentBackBufferIndex() % state.frames.size()];
    auto* captured = replay::capture::begin(state.device.Get(), frame.back_buffer.Get(), modules_drawn);
    if (!modules_drawn && !captured)
        return;

    auto& submission = state.submissions[state.submission_index % kInFlight];
    wait_for_fence(submission.fence_value);
    if (submission.fence_value > state.fence->GetCompletedValue() || FAILED(submission.allocator->Reset()) ||
        FAILED(state.command_list->Reset(submission.allocator.Get(), nullptr))) {
        return;
    }
    ++state.submission_index;
    auto* commands = state.command_list.Get();
    // The upload rides this submission. The allocator fence also protects its staging buffer.
    const bool uploaded = upload_replay_texture(commands, submission);
    auto* target = frame.back_buffer.Get();
    replay::capture::copy(captured, commands, target, D3D12_RESOURCE_STATE_PRESENT, false);
    if (modules_drawn) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {target, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
        commands->ResourceBarrier(1, &barrier);
        commands->OMSetRenderTargets(1, &frame.rtv, FALSE, nullptr);
        // ScreenBlit frames consume their masks before UI composition. Frames without
        // that batch (e.g. hidden HUD) can still draw their remaining contours here.
        entity_mask::composite(commands, state.queue.Get(), frame.rtv, buffer_desc.Format, {1, 0}, defer_shader_esp());
        entity_mask::composite_back_buffer(commands, frame.rtv, buffer_desc.Format);
        ID3D12DescriptorHeap* heaps[] = {state.srv_heap.Get()};
        commands->SetDescriptorHeaps(1, heaps);
        if (imgui_drawn)
            ImGui_ImplDX12_RenderDrawData(draw_data, commands);
        replay::capture::copy(captured, commands, target, D3D12_RESOURCE_STATE_RENDER_TARGET, true);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        commands->ResourceBarrier(1, &barrier);
    }
    if (FAILED(commands->Close()))
        return;
    ID3D12CommandList* lists[] = {commands};
    execute_command_lists_hook.call<void>(state.queue.Get(), 1u, lists);
    if (uploaded && state.replay.pending)
        state.replay.revision = state.replay.pending_revision;
    state.queue->Signal(state.fence.Get(), ++state.fence_counter);
    submission.fence_value = state.fence_counter;
    replay::capture::submit(captured, submission.fence_value);
}

HRESULT STDMETHODCALLTYPE present(IDXGISwapChain3* swap_chain, UINT sync_interval, UINT flags) {
    {
        std::lock_guard lock(state_mutex);
        render(swap_chain);
    }
    return present_hook.call<HRESULT>(swap_chain, sync_interval, flags);
}

HRESULT STDMETHODCALLTYPE resize_buffers(IDXGISwapChain3* swap_chain, UINT count, UINT width, UINT height,
                                         DXGI_FORMAT format, UINT flags) {
    {
        std::lock_guard lock(state_mutex);
        release_frames();
    }
    return resize_buffers_hook.call<HRESULT>(swap_chain, count, width, height, format, flags);
}

HRESULT STDMETHODCALLTYPE resize_buffers1(IDXGISwapChain3* swap_chain, UINT count, UINT width, UINT height,
                                          DXGI_FORMAT format, UINT flags, const UINT* node_masks,
                                          IUnknown* const* queues) {
    {
        std::lock_guard lock(state_mutex);
        release_frames();
    }
    return resize_buffers1_hook.call<HRESULT>(swap_chain, count, width, height, format, flags, node_masks, queues);
}

Submission& begin_overlay_commands() {
    auto& submission = state.submissions[state.submission_index++ % kInFlight];
    wait_for_fence(submission.fence_value);
    submission.allocator->Reset();
    state.command_list->Reset(submission.allocator.Get(), nullptr);
    return submission;
}
void submit_overlay_commands(ID3D12CommandQueue* queue, Submission& submission) {
    state.command_list->Close();
    ID3D12CommandList* lists[]{state.command_list.Get()};
    execute_command_lists_hook.call<void>(queue, 1u, lists);
    queue->Signal(state.fence.Get(), ++state.fence_counter);
    submission.fence_value = state.fence_counter;
}
void STDMETHODCALLTYPE execute_command_lists(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) {
    if (state.queue == nullptr && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        std::lock_guard lock(state_mutex);
        if (state.queue == nullptr) {
            state.queue = queue;
        }
    }
    const auto boundary = entity_mask::ui_boundary(count, lists);
    const bool clear_mask = entity_mask::needs_clear(count, lists);
    if (clear_mask || boundary.index < count) {
        std::lock_guard lock(state_mutex);
        if (clear_mask && state.imgui_ready && queue == state.queue.Get()) {
            auto& submission = begin_overlay_commands();
            entity_mask::clear(state.command_list.Get());
            submit_overlay_commands(queue, submission);
        }
        bool back_buffer = false;
        for (const auto& frame : state.frames)
            back_buffer |= frame.back_buffer.Get() == boundary.target;
        if (state.imgui_ready && queue == state.queue.Get() && back_buffer) {
            const auto desc = boundary.source->GetDesc();
            if (state.world_color.Get() != boundary.source) {
                wait_for_fence(state.fence_counter);
                if (!state.world_rtv_heap) {
                    D3D12_DESCRIPTOR_HEAP_DESC heap{};
                    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
                    heap.NumDescriptors = 1;
                    state.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&state.world_rtv_heap));
                }
                if (state.world_rtv_heap) {
                    state.world_color = boundary.source;
                    state.device->CreateRenderTargetView(boundary.source, nullptr,
                                                         state.world_rtv_heap->GetCPUDescriptorHandleForHeapStart());
                }
            }
            if (state.world_color.Get() == boundary.source && state.world_rtv_heap) {
                entity_mask::submitted(queue, boundary.index, lists);
                execute_command_lists_hook.call<void>(queue, boundary.index, lists);
                auto& submission = begin_overlay_commands();
                entity_mask::screen_effect(state.command_list.Get(),
                                           state.world_rtv_heap->GetCPUDescriptorHandleForHeapStart(), desc.Format,
                                           desc.SampleDesc);
                entity_mask::composite(state.command_list.Get(), queue,
                                       state.world_rtv_heap->GetCPUDescriptorHandleForHeapStart(), desc.Format,
                                       desc.SampleDesc, defer_shader_esp());
                submit_overlay_commands(queue, submission);
                execute_command_lists_hook.call<void>(queue, count - boundary.index, lists + boundary.index);
                return;
            }
        }
    }
    entity_mask::submitted(queue, count, lists);
    execute_command_lists_hook.call<void>(queue, count, lists);
}

bool install_hooks() {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = DefWindowProcW;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = L"BigTittesProbe";
    RegisterClassExW(&window_class);
    HWND probe = CreateWindowExW(0, window_class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr,
                                 nullptr, window_class.hInstance, nullptr);
    if (probe == nullptr) {
        return false;
    }

    bool installed = false;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> capture_allocator;
    ComPtr<ID3D12GraphicsCommandList> capture_list;
    ComPtr<IDXGISwapChain1> swap_chain;
    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    DXGI_SWAP_CHAIN_DESC1 swap_desc{};
    swap_desc.Width = 64;
    swap_desc.Height = 64;
    swap_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swap_desc.SampleDesc.Count = 1;
    swap_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swap_desc.BufferCount = 2;
    swap_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
        SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))) &&
        SUCCEEDED(factory->CreateSwapChainForHwnd(queue.Get(), probe, &swap_desc, nullptr, nullptr, &swap_chain))) {
        present_hook.attach(swap_chain.Get(), 8, reinterpret_cast<void*>(&present));
        resize_buffers_hook.attach(swap_chain.Get(), 13, reinterpret_cast<void*>(&resize_buffers));
        resize_buffers1_hook.attach(swap_chain.Get(), 39, reinterpret_cast<void*>(&resize_buffers1));
        execute_command_lists_hook.attach(queue.Get(), 10, reinterpret_cast<void*>(&execute_command_lists));
        if (SUCCEEDED(
                device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&capture_allocator))) &&
            SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, capture_allocator.Get(), nullptr,
                                                IID_PPV_ARGS(&capture_list)))) {
            capture_list->Close();
            entity_mask::install(device.Get(), capture_list.Get());
        }
        installed = present_hook && resize_buffers_hook && resize_buffers1_hook && execute_command_lists_hook;
    }

    swap_chain.Reset();
    queue.Reset();
    device.Reset();
    factory.Reset();
    DestroyWindow(probe);
    UnregisterClassW(window_class.lpszClassName, window_class.hInstance);
    return installed;
}

}

void init() {
    if (!hooks_installed.exchange(true)) {
        if (!install_hooks()) {
            platform::log::write("overlay", "d3d12 overlay hooks failed");
        }
        RECT current{};
        if (GetClipCursor(&current)) {
            const LONG screen_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            const LONG screen_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            std::lock_guard lock(cursor_mutex);
            game_clipped = current.right - current.left < screen_w || current.bottom - current.top < screen_h;
            game_clip = current;
        }
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
            clip_cursor_hook = safetyhook::create_inline(reinterpret_cast<void*>(GetProcAddress(user32, "ClipCursor")),
                                                         reinterpret_cast<void*>(&clip_cursor));
            set_cursor_pos_hook =
                safetyhook::create_inline(reinterpret_cast<void*>(GetProcAddress(user32, "SetCursorPos")),
                                          reinterpret_cast<void*>(&set_cursor_pos));
            raw_input_hook =
                safetyhook::create_inline(reinterpret_cast<void*>(GetProcAddress(user32, "GetRawInputData")),
                                          reinterpret_cast<void*>(&get_raw_input_data));
            show_cursor_hook = safetyhook::create_inline(reinterpret_cast<void*>(GetProcAddress(user32, "ShowCursor")),
                                                         reinterpret_cast<void*>(&show_cursor));
            set_cursor_hook = safetyhook::create_inline(reinterpret_cast<void*>(GetProcAddress(user32, "SetCursor")),
                                                        reinterpret_cast<void*>(&set_cursor));
        }
    }
}

void shutdown() {
    if (!hooks_installed.exchange(false)) {
        return;
    }

    present_hook.reset();
    resize_buffers_hook.reset();
    resize_buffers1_hook.reset();
    execute_command_lists_hook.reset();
    set_menu_visible(false);
    clip_cursor_hook = {};
    set_cursor_pos_hook = {};
    raw_input_hook = {};
    show_cursor_hook = {};
    set_cursor_hook = {};

    std::lock_guard lock(state_mutex);
    if (state.original_wndproc != nullptr) {
        SetWindowLongPtrW(state.window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(state.original_wndproc));
    }
    Sleep(100);

    if (state.imgui_ready) {
        wait_for_fence(state.fence_counter);
        replay::capture::stop();
        entity_mask::remove();
        ImGui_ImplDX12_Shutdown();
        ImGui_ImplWin32_Shutdown();
        replay::editor::release_viewport();
        ImGui::DestroyContext();
    }
    if (state.fence_event != nullptr) {
        CloseHandle(state.fence_event);
    }
    state = {};
    overlay_ready.store(false, std::memory_order_release);
    menu_visible.store(false, std::memory_order_release);
}

bool is_ready() {
    return overlay_ready.load(std::memory_order_acquire);
}

std::uint64_t replay_texture(const replay::Image& image, std::uint64_t revision) {
    auto& texture = state.replay;
    if (!texture.resource && !create_replay_texture())
        return 0;
    if (revision != texture.revision) {
        auto& slot = state.submissions[state.submission_index % kInFlight];
        if (!allocate_replay_upload(slot))
            return 0;
        texture.pending = &image;
        texture.pending_revision = revision;
    }
    return texture.descriptor.ptr;
}

bool is_game_cursor_locked() {
    std::lock_guard lock(cursor_mutex);
    return game_clipped;
}

bool is_menu_visible() {
    return menu_visible.load(std::memory_order_acquire);
}

void set_menu_visible(bool visible) {
    if (menu_visible.exchange(visible, std::memory_order_acq_rel) == visible || !clip_cursor_hook) {
        return;
    }
    cursor_pending.store(true);
    if (visible) {
        release_cursor();
        if (state.window != nullptr) {
            PostMessageW(state.window, WM_NULL, 0, 0);
        }
    } else {
        restore_cursor();
        if (state.window != nullptr) {
            PostMessageW(state.window, WM_ACTIVATE, MAKEWPARAM(WA_CLICKACTIVE, 0), 0);
            PostMessageW(state.window, WM_SETFOCUS, 0, 0);
        }
    }
}

bool is_hud_hidden() {
    return hud_hidden.load();
}

void set_game_input_held(bool held) {
    input_held.store(held);
}

}
