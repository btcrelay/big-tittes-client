#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <imgui.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bigtittes::rendering::world {

// rebuilds the camera from the local player once per frame, before anything draws in 3D
void update();
// snapshots the game's camera while it renders the level, so the overlay projects with the frame actually on screen
void capture();

struct CameraEye {
    engine::sdk::LocalPlayer player;
    std::uintptr_t registry = 0;
    std::array<float, 3> position{};
};

// The newest native frame for game-thread world queries.
[[nodiscard]] std::optional<CameraEye> latest_camera_eye(engine::sdk::LocalPlayer player);
// The native eye used by the overlay's current projection after update().
[[nodiscard]] std::optional<CameraEye> rendered_camera_eye();

// false outside a world or before the player is readable
[[nodiscard]] bool ready();

// how far the frame is between the last game tick and the next, 0 to 1
[[nodiscard]] float partial_tick();

[[nodiscard]] bool project(const float* point, ImVec2& out);
// the world point `distance` blocks straight ahead of the camera, which lands in the middle of the screen
[[nodiscard]] bool ahead(float distance, float* out);

// how far an entity is drawn from its tick position this frame, from the game's own interpolated render position;
// false when the game hasn't placed it this frame
[[nodiscard]] bool render_offset(std::uint32_t identifier, const float* tick_position, float* offset);

#ifdef _WIN32
// Uses the current overlay camera after update(). Returns UV and clip-W translation and the source's inverse W.
[[nodiscard]] bool mask_translation(const float* from, const float* to, std::array<float, 4>& translation);
// Per-pixel view rays for full-screen passes, after update(). A pixel offset (x - center.x, center.y - y, 1) times the
// row-major inverse gives the ray direction; eye and point come back relative to the same origin.
struct ScreenRays {
    std::array<float, 9> inverse{};
    std::array<float, 3> eye{};
    std::array<float, 3> point{};
    std::array<float, 2> center{};
};
[[nodiscard]] bool screen_rays(const float* point, ScreenRays& out);
#endif

// see-through primitives drawn on the background list, like the game drawing with depth off
void box_filled(ImDrawList* draw, const float* low, const float* high, ImU32 color);
void box_outline(ImDrawList* draw, const float* low, const float* high, ImU32 color, float thickness = 1.5F);
void line(ImDrawList* draw, const float* from, const float* to, ImU32 color, float thickness = 1.5F);
void text(ImDrawList* draw, const float* point, std::string_view label, ImU32 color, float scale = 1.0F);

}
