#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::entity {

struct Identifier {
    static constexpr std::uint32_t index_mask = 0x3FFFF;
    static constexpr std::uint32_t tombstone_version = 0x3FFF;

    std::uint32_t raw{};

    [[nodiscard]] constexpr std::uint32_t index() const {
        return raw & index_mask;
    }

    [[nodiscard]] constexpr std::uint32_t version() const {
        return raw >> 18;
    }

    [[nodiscard]] constexpr bool valid() const {
        return version() != tombstone_version;
    }

    [[nodiscard]] constexpr bool operator==(const Identifier&) const = default;
};

static_assert(sizeof(Identifier) == 0x4);

[[nodiscard]] Identifier identifier_or(Actor actor, Identifier fallback);

}
