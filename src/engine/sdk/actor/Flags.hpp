#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::actor {

// ActorDataFlagComponent bit indices, 26.52
namespace flag {

inline constexpr std::uint32_t sneaking = 1;
inline constexpr std::uint32_t riding = 2;
inline constexpr std::uint32_t sprinting = 3;
inline constexpr std::uint32_t using_item = 4;
inline constexpr std::uint32_t invisible = 5;
inline constexpr std::uint32_t gliding = 32;
// only set once a raised shield actually blocks, about 5 ticks in
inline constexpr std::uint32_t blocking = 72;

}

// the actor's own ActorDataFlagComponent, 0 when unreadable
[[nodiscard]] std::uintptr_t flags_of(Actor actor);
// a bit in a component already found by flags_of
[[nodiscard]] bool has_flag_in(std::uintptr_t flags, std::uint32_t flag);
[[nodiscard]] bool has_flag(Actor actor, std::uint32_t flag);
// another entity, looked up by identifier in the actor's registry
[[nodiscard]] bool has_flag(Actor actor, std::uint32_t identifier, std::uint32_t flag);

}
