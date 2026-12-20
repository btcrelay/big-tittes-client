#pragma once

#include "rendering/world/Humanoid.hpp"

#include <imgui.h>

#include <vector>

namespace bigtittes::engine::sdk::world {
struct PlayerSkin;
}

namespace bigtittes::rendering::ui::icons {
struct Icon;
}

namespace bigtittes::rendering::world::humanoid {

struct Face {
    ImVec2 points[4];
    ImVec2 uv[4];
    float depth = 0.0F;
    float alpha = 0.0F;
    float shade = 1.0F;
    bool outer = false;
};

void append_faces(const float (*corners)[3], const float* camera, float alpha, std::vector<Face>& faces,
                  const engine::sdk::world::PlayerSkin* skin, const ui::icons::Icon* texture, int part, bool outer);
void draw_preview(const Pose& pose, const float* feet, float height, const engine::sdk::world::PlayerSkin* skin);

}
