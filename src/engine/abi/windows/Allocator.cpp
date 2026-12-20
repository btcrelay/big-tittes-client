#include "engine/abi/Allocator.hpp"

#include "engine/abi/Call.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <cstdint>
#include <cstring>

namespace bigtittes::engine::abi {
namespace {

// Allocator::Free is `mov rcx, [rip+global]; call [vtable+0x10]`, alloc sits one slot before
constexpr std::size_t kGlobalLoad = 0x15;
constexpr std::uintptr_t kAllocSlot = 0x8;
constexpr std::uintptr_t kFreeSlot = 0x10;

std::uintptr_t function(std::uintptr_t slot, std::uintptr_t& object) {
    auto* free = memory::resolve<unsigned char>(offsets::Allocator::Free);
    if (free == nullptr || free[kGlobalLoad] != 0x48 || free[kGlobalLoad + 1] != 0x8B ||
        free[kGlobalLoad + 2] != 0x0D) {
        return 0;
    }
    std::int32_t displacement = 0;
    std::memcpy(&displacement, free + kGlobalLoad + 3, sizeof(displacement));
    const auto global = reinterpret_cast<std::uintptr_t>(free + kGlobalLoad + 7) + displacement;
    std::uintptr_t table = 0;
    std::uintptr_t target = 0;
    if (!sdk::entity::read_bytes(global, &object, sizeof(object)) || object == 0 ||
        !sdk::entity::read_bytes(object, &table, sizeof(table)) ||
        !sdk::entity::read_bytes(table + slot, &target, sizeof(target))) {
        return 0;
    }
    return target;
}

}

void* game_alloc(std::size_t size) {
    std::uintptr_t object = 0;
    const std::uintptr_t alloc = function(kAllocSlot, object);
    using Alloc = void*(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uint64_t);
    return alloc == 0 ? nullptr : reinterpret_cast<Alloc>(alloc)(object, size);
}

void* vector_alloc(std::size_t bytes) {
    constexpr std::size_t kBigBlock = 0x1000;
    constexpr std::size_t kSlack = 0x27;
    if (bytes < kBigBlock) {
        return game_alloc(bytes);
    }
    auto* raw = static_cast<unsigned char*>(game_alloc(bytes + kSlack));
    if (raw == nullptr) {
        return nullptr;
    }
    const auto aligned = (reinterpret_cast<std::uintptr_t>(raw) + kSlack) & ~static_cast<std::uintptr_t>(0x1F);
    reinterpret_cast<void**>(aligned)[-1] = raw;
    return reinterpret_cast<void*>(aligned);
}

void vector_free(void* buffer, std::size_t bytes) {
    if (buffer == nullptr) {
        return;
    }
    game_free(bytes < 0x1000 ? buffer : static_cast<void**>(buffer)[-1]);
}

void game_free(void* memory) {
    std::uintptr_t object = 0;
    const std::uintptr_t release = function(kFreeSlot, object);
    using Release = void(BIGTITTES_GAME_CALL*)(std::uintptr_t, void*);
    if (release != 0 && memory != nullptr) {
        reinterpret_cast<Release>(release)(object, memory);
    }
}

}
