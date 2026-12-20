#pragma once

#include <cstdint>

namespace bigtittes::replay {
struct Image;
}

namespace bigtittes::rendering {

// Called while building the overlay draw list. Zero selects the regular ImGui upload.
std::uint64_t replay_texture(const replay::Image& image, std::uint64_t revision);

}
