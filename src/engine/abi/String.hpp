#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace bigtittes::engine::abi {

// std::string as the game's standard library lays it out (msvc on windows, libc++ on ios)
struct String {
    alignas(8) unsigned char storage[32]{};
};

[[nodiscard]] std::string read_string(std::uintptr_t address, std::size_t limit = 4096);
// rewrites the game string in place, growing it through the game allocator when needed
bool write_string(std::uintptr_t address, std::string_view text);

// a game string living on our side, for passing to game functions; long text uses the game heap
[[nodiscard]] String make_string(std::string_view text);
[[nodiscard]] std::string to_string(const String& value);
void release(String& value);

}
