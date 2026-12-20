#include "rendering/world/HumanoidRender.hpp"

#include "engine/sdk/world/PlayerList.hpp"
#include "rendering/ui/Icons.hpp"
#include "rendering/world/View.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace bigtittes::rendering::world::humanoid {
namespace {

constexpr int kFaces[6][4]{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}};

float distance_squared(const float* a, const float* b) {
    float result = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const float delta = a[axis] - b[axis];
        result += delta * delta;
    }
    return result;
}

struct SkinBox {
    int u, v, width, height, depth;
};

void face_uv(const engine::sdk::world::PlayerSkin& skin, const rendering::ui::icons::Icon& texture, int part, int side,
             bool outer, ImVec2* out) {
    const int arm = skin.slim ? 3 : 4;
    const SkinBox base[]{{16, 16, 8, 12, 4},   {0, 0, 8, 8, 8},   {40, 16, arm, 12, 4},
                         {32, 48, arm, 12, 4}, {0, 16, 4, 12, 4}, {16, 48, 4, 12, 4}};
    const SkinBox layers[]{{16, 32, 8, 12, 4},   {32, 0, 8, 8, 8},  {40, 32, arm, 12, 4},
                           {48, 48, arm, 12, 4}, {0, 32, 4, 12, 4}, {0, 48, 4, 12, 4}};
    const bool legacy = skin.height * 2 == skin.width;
    const int source = legacy && part == 3 ? 2 : legacy && part == 5 ? 4 : part;
    const auto box = outer ? layers[source] : base[source];
    int u = box.u, v = box.v + box.depth, width = box.width, height = box.height;
    switch (side) {
    case 0:
        u += box.depth * 2 + box.width;
        break; // back
    case 1:
        u += box.depth;
        break; // front
    case 2:
        u += box.depth + box.width;
        width = box.depth;
        break;
    case 3:
        width = box.depth;
        break;
    case 4:
        u += box.depth + box.width;
        v = box.v;
        height = box.depth;
        break;
    case 5:
        u += box.depth;
        v = box.v;
        height = box.depth;
        break;
    }
    for (int i = 0; i < 4; ++i) {
        const int corner = kFaces[side][i];
        const float x = (corner & 1) ? 1.0F : 0.0F;
        const float y = (corner & 2) ? 1.0F : 0.0F;
        const float z = (corner & 4) ? 1.0F : 0.0F;
        float s = side < 2 ? (side == 0 ? x : 1.0F - x) : side < 4 ? (side == 2 ? 1.0F - z : z) : 1.0F - x;
        const float t = side < 4 ? 1.0F - y : side == 4 ? z : 1.0F - z;
        if (legacy && (part == 3 || part == 5))
            s = 1.0F - s;
        const float atlas_u = (u + width * s) / 64.0F;
        const float atlas_v = (v + height * t) * (static_cast<float>(skin.width) / 64.0F) / skin.height;
        out[i] = {texture.uv0.x + (texture.uv1.x - texture.uv0.x) * atlas_u,
                  texture.uv0.y + (texture.uv1.y - texture.uv0.y) * atlas_v};
    }
}

}

void append_faces(const float (*corners)[3], const float* camera, float alpha, std::vector<Face>& faces,
                  const engine::sdk::world::PlayerSkin* skin, const ui::icons::Icon* texture, int part,
                  bool outer) {
    float center[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        center[axis] = (corners[0][axis] + corners[7][axis]) * 0.5F;
    }
    for (int side = 0; side < 6; ++side) {
        const auto& indices = kFaces[side];
        const float* a = corners[indices[0]];
        const float* b = corners[indices[1]];
        const float* c = corners[indices[2]];
        float u[3]{}, v[3]{}, middle[3]{};
        for (int axis = 0; axis < 3; ++axis) {
            u[axis] = b[axis] - a[axis];
            v[axis] = c[axis] - a[axis];
            middle[axis] = (a[axis] + c[axis]) * 0.5F;
        }
        float normal[3]{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        float outward = 0.0F, facing = 0.0F;
        for (int axis = 0; axis < 3; ++axis) {
            outward += normal[axis] * (middle[axis] - center[axis]);
        }
        for (int axis = 0; axis < 3; ++axis) {
            normal[axis] *= outward < 0.0F ? -1.0F : 1.0F;
            facing += normal[axis] * (camera[axis] - middle[axis]);
        }
        if (facing <= 0.0F) {
            continue;
        }
        Face face;
        bool visible = true;
        for (int corner = 0; corner < 4; ++corner) {
            visible &= rendering::world::project(corners[indices[corner]], face.points[corner]);
        }
        if (!visible) {
            continue;
        }
        face.depth = distance_squared(camera, middle);
        face.alpha = alpha;
        face.outer = outer;
        if (skin != nullptr && texture != nullptr)
            face_uv(*skin, *texture, part, side, outer, face.uv);
        const float length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
        face.shade = length > 0.0F ? 0.8F + 0.2F * std::abs(normal[1]) / length : 1.0F;
        faces.push_back(face);
    }
}

void draw_preview(const Pose& pose, const float* feet, float height, const engine::sdk::world::PlayerSkin* skin) {
    float camera[3]{};
    const float center[]{feet[0], feet[1] + height * 0.5F, feet[2]};
    if (!world::ahead(0.0F, camera) || distance_squared(camera, center) < 1.0F)
        return;

    ui::icons::Icon texture;
    bool textured = false;
    if (skin != nullptr) {
        const std::string name = "player-preview-skin-" + std::to_string(skin->hash);
        if (!ui::icons::has(name)) {
            ui::icons::add(name, skin->rgba.data(), static_cast<int>(skin->width), static_cast<int>(skin->height));
        }
        textured = ui::icons::find(name, texture, static_cast<float>(skin->height));
    }

    std::vector<Face> faces;
    faces.reserve(parts * 6);
    float part_corners[8][3]{};
    const float scale = height / 32.0F;
    for (int part = 0; part < parts; ++part) {
        corners(pose, feet, scale, part, part_corners);
        append_faces(part_corners, camera, 1.0F, faces, textured ? skin : nullptr, textured ? &texture : nullptr,
                     part, false);
        if (textured && (skin->height >= skin->width || part == 1)) {
            corners(pose, feet, scale, part, part_corners, part == 1 ? 0.5F : 0.25F);
            append_faces(part_corners, camera, 1.0F, faces, skin, &texture, part, true);
        }
    }

    std::sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) { return a.depth > b.depth; });
    auto* draw = ImGui::GetBackgroundDrawList();
    for (const Face& face : faces) {
        const float shade = face.shade;
        if (textured) {
            const ImU32 tint = ImGui::ColorConvertFloat4ToU32({shade, shade, shade, 1.0F});
            draw->AddImageQuad(ImGui::GetIO().Fonts->TexRef, face.points[0], face.points[1], face.points[2], face.points[3],
                               face.uv[0], face.uv[1], face.uv[2], face.uv[3], tint);
        } else {
            const ImU32 tint = ImGui::ColorConvertFloat4ToU32({0.52F * shade, 0.67F * shade, 0.76F * shade, 0.75F});
            draw->AddQuadFilled(face.points[0], face.points[1], face.points[2], face.points[3], tint);
        }
    }
}

}
