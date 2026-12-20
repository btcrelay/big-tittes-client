#pragma once
#include "engine/sdk/Layout.hpp"
#include <array>
#include <cstdint>

namespace bigtittes::rendering::entity_mask::native {
// native cached PSO bind, RDX=PSO and RBX=submit frame; per target in Layout.hpp
inline constexpr std::uintptr_t pipeline_bind = layout::EntityMask::PipelineBind;
inline constexpr auto pipeline_bytes = layout::EntityMask::PipelineBytes;
inline constexpr std::uintptr_t frame_context = layout::EntityMask::FrameContext,
                                frame_program = layout::EntityMask::FrameProgram;
inline constexpr std::uintptr_t programs = layout::EntityMask::Programs,
                                program_stride = layout::EntityMask::ProgramStride;
// Program {Shader* vertex, Shader* fragment}; Shader starts with bgfx Memory*.
// Memory {const byte* data, uint32 size} contains the actual DXBC/DXIL program.
}
