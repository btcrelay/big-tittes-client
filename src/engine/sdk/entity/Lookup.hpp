#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace bigtittes::engine::sdk::entity {

[[nodiscard]] constexpr std::uint32_t type_hash(std::string_view name) {
    std::uint32_t hash = 2166136261U;
    for (const char c : name) {
        hash = (hash ^ static_cast<std::uint8_t>(c)) * 16777619U;
    }
    return hash;
}

struct Found {
    std::uint32_t identifier = 0;
    std::uintptr_t component = 0;
};

[[nodiscard]] std::size_t each_with(Actor actor, std::uint32_t owner_hash, std::uint32_t hash,
                                    std::size_t size, std::span<Found> out);
[[nodiscard]] std::uintptr_t find_component(Actor actor, std::uint32_t hash, std::size_t size);
[[nodiscard]] bool has_component(Actor actor, std::uint32_t hash);
[[nodiscard]] std::uintptr_t find_component(Actor actor, std::uint32_t identifier, std::uint32_t hash,
                                            std::size_t size);
[[nodiscard]] bool has_component(Actor actor, std::uint32_t identifier, std::uint32_t hash);
// registry-level lookups, for entities that aren't actors (cameras): the registry is what an actor holds at
// layout::Lookup::ContextRegistry. last_with gives the newest live entity in the type's storage, kNoEntity when none
inline constexpr std::uint32_t kNoEntity = 0xFFFFFFFF;
[[nodiscard]] std::uint32_t last_with(std::uintptr_t registry, std::uint32_t hash);
[[nodiscard]] std::uintptr_t component_in(std::uintptr_t registry, std::uint32_t identifier, std::uint32_t hash,
                                          std::size_t size);
[[nodiscard]] std::uintptr_t registry_of(Actor actor);
[[nodiscard]] bool read_bytes(std::uintptr_t address, void* out, std::size_t size);
bool write_bytes(std::uintptr_t address, const void* in, std::size_t size);
[[nodiscard]] bool read_byte(std::uintptr_t address, std::uint8_t& value);
[[nodiscard]] bool read_floats(std::uintptr_t address, float* values, std::size_t count);

}
