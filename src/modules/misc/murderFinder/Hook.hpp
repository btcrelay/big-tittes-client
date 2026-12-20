#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::impl::murder_finder {

// a player seen holding a murderer item this round, while MurdererFinder is on
[[nodiscard]] bool is_murderer(std::uint32_t identifier);

}
