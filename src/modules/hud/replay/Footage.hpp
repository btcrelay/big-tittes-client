#pragma once

#include "modules/hud/replay/Render.hpp"

namespace bigtittes::replay {

[[nodiscard]] bool use_footage(const Clip& clip);
[[nodiscard]] const FootageFrame* footage_at(const Clip& clip, double time);
[[nodiscard]] bool decode_footage(const FootageFrame& frame, bool hide_modules, Image& image);
[[nodiscard]] bool encode_footage(const Image& image, std::vector<std::uint8_t>& jpeg);
[[nodiscard]] Image resample_footage(const std::uint8_t* pixels, int width, int height, std::size_t pitch,
                                    bool bgra, int output_width, int output_height);

}
