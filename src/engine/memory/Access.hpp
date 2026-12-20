#pragma once

#include <cstddef>
#include <cstdint>

namespace bigtittes::engine::memory {

// fault-safe copies, false instead of crashing on unmapped or protected memory
[[nodiscard]] bool read(std::uintptr_t address, void* out, std::size_t size);
bool write(std::uintptr_t address, const void* in, std::size_t size);
// overwrites instructions in the game image (protection lifted around the copy, icache flushed)
bool write_code(std::uintptr_t address, const void* in, std::size_t size);
// true when address sits inside the main game image
[[nodiscard]] bool in_image(std::uintptr_t address);

}
