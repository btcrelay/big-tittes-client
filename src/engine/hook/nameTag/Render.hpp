#pragma once

#include "engine/sdk/Layout.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::name_tag {

// render thread, once per name tag about to be drawn. the tag object holds its world position {x, y, z} at
// tag_position; listeners may move it
using TagListener = void (*)(std::uintptr_t tag);
// false skips drawing the tag; filters see it before listeners move it
using TagFilter = bool (*)(std::uintptr_t tag);

inline constexpr std::uintptr_t tag_position = layout::NameTag::TagPosition;

void listen_tag(TagListener listener);
void filter_tag(TagFilter filter);

}
