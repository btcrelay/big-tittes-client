#include "modules/visual/trails/Trails.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"
#include "rendering/world/HumanoidRender.hpp"
#include "rendering/ui/Icons.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace bigtittes::client::feature::impl::visual {
namespace {

namespace humanoid = rendering::world::humanoid;
constexpr std::size_t kMaxGhosts = 512;

float distance_squared(const float* a, const float* b) {
    float result = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const float delta = a[axis] - b[axis];
        result += delta * delta;
    }
    return result;
}

using humanoid::Face;
using humanoid::append_faces;

std::string texture_name(const engine::sdk::world::PlayerSkin& skin) {
    return "trails-tinted-skin-" + std::to_string(skin.hash);
}

ImU32 color_of(const setting::Color::Value& color, float alpha, float shade = 1.0F, float white = 0.0F) {
    return ImGui::ColorConvertFloat4ToU32(
        {std::clamp(color[0] * shade + white, 0.0F, 1.0F), std::clamp(color[1] * shade + white, 0.0F, 1.0F),
         std::clamp(color[2] * shade + white, 0.0F, 1.0F), std::clamp(alpha, 0.0F, 1.0F)});
}


}

Trails::Trails() : Base("visual.trails", "Trails", Category::visual) {
    describe("Leaves fading copies of your player skin along your movement path.");
    color_.describe("Afterimage color and opacity.");
    lifetime_.describe("How long each frozen afterimage takes to fade away.");
    spacing_.describe("Time between afterimages while moving.");
    self_.describe("Leaves a trail behind your own player, visible in third person.");
    players_.describe("Also leaves trails behind other players.");
    glow_.describe("Soft bright edges around the translucent afterimages.");
}

void Trails::reset() {
    players_shown_.clear();
    tracks_.clear();
    ghosts_.clear();
    world_ = 0;
    received_ = {};
}

void Trails::on_disable() {
    std::lock_guard lock(mutex_);
    reset();
}

void Trails::publish(std::uintptr_t world, std::vector<Shown> players) {
    std::lock_guard lock(mutex_);
    if (world_ != world) {
        reset();
    }
    world_ = world;
    players_shown_ = std::move(players);
    received_ = Clock::now();
}

void Trails::render() {
    std::lock_guard lock(mutex_);
    if (!rendering::world::ready()) {
        reset();
        return;
    }
    const auto now = Clock::now();
    const float lifetime = static_cast<float>(lifetime_.value());
    std::erase_if(ghosts_, [&](const Ghost& ghost) {
        return std::chrono::duration<float>(now - ghost.born).count() >= lifetime ||
            (ghost.self ? !show_self() : !show_players());
    });
    if (!rendering::is_game_cursor_locked()) {
        // Don't bridge a pause/menu gap with a fresh chain when gameplay resumes.
        tracks_.clear();
        return;
    }
    if (now - received_ < std::chrono::milliseconds(250)) {
        for (const Shown& player : players_shown_) {
            if (player.skin == nullptr || (player.self ? !show_self() : !show_players())) {
                continue;
            }
            float shift[3]{};
            if (!rendering::world::render_offset(player.identifier, player.position, shift)) {
                const float partial = rendering::world::partial_tick();
                for (int axis = 0; axis < 3; ++axis) {
                    shift[axis] = (player.previous[axis] - player.position[axis]) * (1.0F - partial);
                }
            }
            float origin[3]{};
            float scale = 0.0F;
            humanoid::frame(player.low, player.high, origin, scale);
            for (int axis = 0; axis < 3; ++axis) {
                origin[axis] += shift[axis];
            }
            auto [found, inserted] =
                tracks_.try_emplace(player.identifier, Track{{origin[0], origin[1], origin[2]}, now});
            Track& track = found->second;
            const float distance = distance_squared(origin, track.position.data());
            if (inserted || distance > 16.0F) {
                // Teleports start a new trail instead of leaving a bridge across the map.
                if (!inserted) {
                    std::erase_if(ghosts_, [&](const Ghost& ghost) {
                        return ghost.identifier == player.identifier;
                    });
                }
                track = {{origin[0], origin[1], origin[2]}, now};
                continue;
            }
            if (distance < 0.0064F || std::chrono::duration<float>(now - track.sampled).count() < spacing_.value()) {
                continue;
            }
            Ghost ghost;
            ghost.identifier = player.identifier;
            ghost.self = player.self;
            ghost.skin = player.skin;
            ghost.born = now;
            for (int axis = 0; axis < 3; ++axis)
                ghost.center[axis] = origin[axis];
            ghost.center[1] += scale * 16.0F;
            for (int part = 0; part < humanoid::parts; ++part) {
                humanoid::corners(player, origin, scale, part, ghost.corners[part]);
                humanoid::corners(player, origin, scale, part, ghost.outer[part], part == 1 ? 0.5F : 0.25F);
            }
            ghosts_.push_back(ghost);
            track = {{origin[0], origin[1], origin[2]}, now};
        }
        std::erase_if(tracks_, [&](const auto& entry) {
            return std::none_of(players_shown_.begin(), players_shown_.end(), [&](const Shown& player) {
                return player.identifier == entry.first;
            });
        });
    }
    while (ghosts_.size() > kMaxGhosts)
        ghosts_.pop_front();
    float camera[3]{};
    if (!rendering::world::ahead(0.0F, camera))
        return;
    const auto& color = color_.value();
    // Upload before resolving UVs: growing the font atlas can move earlier rectangles.
    for (const Ghost& ghost : ghosts_) {
        const auto name = texture_name(*ghost.skin);
        if (!rendering::ui::icons::has(name) && skin_textures_.size() < 64) {
            auto pixels = ghost.skin->rgba;
            for (std::size_t at = 0; at < pixels.size(); at += 4) {
                const float luminance =
                    (0.2126F * pixels[at] + 0.7152F * pixels[at + 1] + 0.0722F * pixels[at + 2]) / 255.0F;
                // Keep the skin's detail while the selected color owns the hue.
                const auto brightness = static_cast<std::uint8_t>((0.55F + 0.45F * std::sqrt(luminance)) * 255.0F);
                pixels[at] = pixels[at + 1] = pixels[at + 2] = brightness;
            }
            if (rendering::ui::icons::add(name, pixels.data(), static_cast<int>(ghost.skin->width),
                                          static_cast<int>(ghost.skin->height))) {
                skin_textures_.insert(ghost.skin->hash);
            }
        }
    }
    std::vector<Face> faces;
    faces.reserve(ghosts_.size() * 18);
    for (const Ghost& ghost : ghosts_) {
        if (distance_squared(camera, ghost.center) < 1.0F)
            continue;
        rendering::ui::icons::Icon texture;
        if (!rendering::ui::icons::find(texture_name(*ghost.skin), texture, static_cast<float>(ghost.skin->height)))
            continue;
        const float age = std::chrono::duration<float>(now - ghost.born).count() / lifetime;
        const float fade = (1.0F - age) * (1.0F - age);
        for (int part = 0; part < humanoid::parts; ++part) {
            append_faces(ghost.corners[part], camera, color[3] * fade, faces, ghost.skin.get(), &texture, part, false);
            if (ghost.skin->height >= ghost.skin->width || part == 1) {
                append_faces(ghost.outer[part], camera, color[3] * fade, faces, ghost.skin.get(), &texture, part, true);
            }
        }
    }
    // Translucent faces must be sorted together, including faces from different ghosts.
    std::sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) {
        return a.depth > b.depth;
    });
    auto* draw = ImGui::GetBackgroundDrawList();
    for (const Face& face : faces) {
        draw->AddImageQuad(ImGui::GetIO().Fonts->TexRef, face.points[0], face.points[1], face.points[2], face.points[3],
                           face.uv[0], face.uv[1], face.uv[2], face.uv[3], color_of(color, face.alpha, face.shade));
        if (glow_.value() && !face.outer) {
            draw->AddPolyline(face.points, 4, color_of(color, face.alpha * 0.14F, 1.0F, 0.2F), ImDrawFlags_Closed,
                              5.0F);
            draw->AddPolyline(face.points, 4, color_of(color, face.alpha * 0.65F, 1.0F, 0.25F), ImDrawFlags_Closed,
                              1.0F);
        }
    }
}

const Registration<Trails> registration;

}
