#pragma once

#include "modules/visual/chams/Chams.hpp"

#include <array>
#include <cstdint>

// which actors get the chams / esp marker and what it encodes, same on every platform
namespace bigtittes::engine::hook::impl::chams::style {

struct Draw {
    client::feature::impl::visual::Chams::Style style;
    unsigned mask_flags = 0;
    bool apply = false;
    bool gloss = false;
};

void install();
[[nodiscard]] client::feature::impl::visual::Chams* module();
[[nodiscard]] std::array<float, 4> shader_color(const client::feature::impl::visual::Chams::Style& style, bool hurt,
                                                unsigned mask_flags = 0);
[[nodiscard]] Draw draw(std::uintptr_t actor, bool item = false);

}
