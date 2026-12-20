#pragma once

#include <d3d12.h>

namespace bigtittes::replay::capture {

struct Readback;

void drain(ID3D12Fence* fence);
Readback* begin(ID3D12Device* device, ID3D12Resource* buffer, bool has_modules);
void copy(Readback* frame, ID3D12GraphicsCommandList* commands, ID3D12Resource* buffer,
          D3D12_RESOURCE_STATES state, bool with_modules);
void submit(Readback* frame, UINT64 fence);
void reset();
void stop();

}
