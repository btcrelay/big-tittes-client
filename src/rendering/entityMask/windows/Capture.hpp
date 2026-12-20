#pragma once

#include <d3d12.h>
#include <dxgi.h>

namespace bigtittes::rendering::entity_mask {

// Captures only paired native actor/item PSOs; no reconstructed boxes or meshes.
bool install(ID3D12Device* device, ID3D12GraphicsCommandList* list);
void prepare(ID3D12Device* device, UINT width, UINT height, DXGI_FORMAT format);
void submitted(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists);
struct Boundary {
    UINT index = 0;
    ID3D12Resource* source = nullptr;
    ID3D12Resource* target = nullptr;
};
[[nodiscard]] Boundary ui_boundary(UINT count, ID3D12CommandList* const* lists);
void discard();
[[nodiscard]] bool needs_clear(UINT count, ID3D12CommandList* const* lists);
void clear(ID3D12GraphicsCommandList* list);
// Only after the overlay's submission fences have drained.
void release_buffers();
void composite(ID3D12GraphicsCommandList* list, ID3D12CommandQueue* queue, D3D12_CPU_DESCRIPTOR_HANDLE target,
               DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN, DXGI_SAMPLE_DESC samples = {1, 0}, bool defer_esp = false);
// full-screen Chams Nebula while the camera is inside a player; call at the native UI boundary only
void screen_effect(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE target, DXGI_FORMAT format,
                   DXGI_SAMPLE_DESC samples);
void composite_back_buffer(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE target, DXGI_FORMAT format);
[[nodiscard]] bool pending();
void remove();

}
