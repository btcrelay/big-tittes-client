#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::impl::screen_view {

// render thread, before a screen view draws (the hud and every screen above it); false skips drawing that view
using RenderFilter = bool (*)(std::uintptr_t view);

void filter_render(RenderFilter filter);

// render thread: true lets the view set up (and its screen tick) as usual while every draw call is dropped
using HideFilter = bool (*)(std::uintptr_t view);

void hide_render(HideFilter filter);

// Current thread only, scoped to the native screen draw (including nested views).
[[nodiscard]] bool rendering();

}
