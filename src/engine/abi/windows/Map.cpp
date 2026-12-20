#include "engine/abi/Map.hpp"

#include "engine/abi/String.hpp"
#include "engine/sdk/entity/Lookup.hpp"

namespace bigtittes::engine::abi {
namespace {

// msvc _Tree: map = {head, size}; node = {left, parent, right, color, isnil, key string, value}
constexpr std::uintptr_t kLeft = 0x0;
constexpr std::uintptr_t kParent = 0x8;
constexpr std::uintptr_t kRight = 0x10;
constexpr std::uintptr_t kIsNil = 0x19;
constexpr std::uintptr_t kKey = 0x20;
constexpr std::uintptr_t kValue = 0x40;
constexpr int kMaxDepth = 48;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

}

std::uintptr_t map_find(std::uintptr_t map, std::string_view key) {
    std::uintptr_t head = 0;
    std::uintptr_t node = 0;
    if (map == 0 || !read(map, head) || head == 0 || !read(head + kParent, node)) {
        return 0;
    }
    for (int depth = 0; depth < kMaxDepth && node != 0 && node != head; ++depth) {
        std::uint8_t nil = 1;
        if (!read(node + kIsNil, nil) || nil != 0) {
            return 0;
        }
        const std::string name = read_string(node + kKey, 256);
        if (name == key) {
            return node + kValue;
        }
        if (!read(node + (key < name ? kLeft : kRight), node)) {
            return 0;
        }
    }
    return 0;
}

// msvc unordered_map: {traits, list head, list size, buckets...}; the list is circular through the head, node =
// {next, prev, pair}
std::size_t unordered_pairs(std::uintptr_t map, std::span<std::uintptr_t> out) {
    constexpr std::uintptr_t kListHead = 0x8;
    constexpr std::uintptr_t kNodePair = 0x10;
    std::uintptr_t head = 0;
    std::uintptr_t node = 0;
    if (map == 0 || !read(map + kListHead, head) || head == 0 || !read(head, node)) {
        return 0;
    }
    std::size_t count = 0;
    while (node != 0 && node != head && count < out.size()) {
        out[count++] = node + kNodePair;
        if (!read(node, node)) {
            break;
        }
    }
    return count;
}

}
