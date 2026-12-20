#pragma once

#include <cstddef>

namespace bigtittes::engine::abi {

// the game's operator new/delete, so memory can change hands with game objects
[[nodiscard]] void* game_alloc(std::size_t size);
void game_free(void* memory);

// a buffer the game's std::vector can free; msvc over-aligns blocks of 4096 bytes and more and keeps the raw pointer
// just before them, so the byte size has to match what the vector will hand back
[[nodiscard]] void* vector_alloc(std::size_t bytes);
void vector_free(void* buffer, std::size_t bytes);

}
