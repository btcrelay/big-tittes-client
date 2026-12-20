#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace bigtittes::engine::abi {

// address of the value for `key` in a game std::map<std::string, T> living at `map`, or 0
[[nodiscard]] std::uintptr_t map_find(std::uintptr_t map, std::string_view key);
// each key/value pair (key first) of a game std::unordered_map living at `map`, up to out.size(); returns the count
std::size_t unordered_pairs(std::uintptr_t map, std::span<std::uintptr_t> out);

}
