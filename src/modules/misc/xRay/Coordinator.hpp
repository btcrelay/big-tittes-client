#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::impl::xray {

// hands xray the RenderChunkCoordinator to rebuild chunks with, for targets where no area change reveals it
void note_coordinator(void* self);
// rebuilds the render chunks around the player on the next game tick, for anything that changed how blocks draw
void request_rebuild();
// whether xray is on right now, for hooks that gate themselves
[[nodiscard]] bool is_active();
// true when xray hides this block from chunk geometry
[[nodiscard]] bool hides(void* block);
// how xray wants this block drawn: -1 hidden, 255 a target, anything else the fade alpha
[[nodiscard]] int block_alpha(void* block);
// bracket one block's tessellation with the alpha block_alpha returned
void begin_block(int alpha);
// switch this render layer byte to blend for the fade (applied between rebuilds, restored when xray stops)
void queue_layer_byte(std::uintptr_t address);
void end_block();
// state of the block being tessellated on this thread, for the arm64 face loop hooks
[[nodiscard]] float block_colour_fade();
[[nodiscard]] bool block_faces_open();

}
